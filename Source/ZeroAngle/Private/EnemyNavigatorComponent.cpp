#include "EnemyNavigatorComponent.h"

#include "AIController.h"
#include "CameraCorridorSubsystem.h"
#include "DrawDebugHelpers.h"
#include "EnemyAIUtils.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"

UEnemyNavigatorComponent::UEnemyNavigatorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyNavigatorComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerCharacter = Cast<ACharacter>(GetOwner());
}

AAIController* UEnemyNavigatorComponent::GetAI() const
{
	return OwnerCharacter ? Cast<AAIController>(OwnerCharacter->GetController()) : nullptr;
}

void UEnemyNavigatorComponent::MoveTo(const FVector& Location, float InAcceptRadius)
{
	Goal = Location;
	GoalAcceptRadius = InAcceptRadius;
	DetourCount = 0;
	bRequested = true;
	IssueMove();
}

void UEnemyNavigatorComponent::IssueMove()
{
	AAIController* AI = GetAI();
	bUsingDetour = false;

	if (!AI || !OwnerCharacter)
	{
		bMoving = false;
		bFailed = true;
		return;
	}

	FVector Destination = Goal;
	FVector Detour;
	if (DetourCount < MaxDetoursPerMove && FindCorridorDetour(OwnerCharacter->GetActorLocation(), Goal, Detour))
	{
		Destination = Detour;
		DetourPoint = Detour;
		bUsingDetour = true;
		++DetourCount;
	}

	const EPathFollowingRequestResult::Type Result =
		AI->MoveToLocation(Destination, bUsingDetour ? 60.f : GoalAcceptRadius, true, true, true, true);

	bFailed = Result == EPathFollowingRequestResult::Failed;
	bMoving = Result == EPathFollowingRequestResult::RequestSuccessful;
	RecheckTimer = CorridorRecheckInterval;

	if (bUsingDetour && !bMoving)
	{
		// 우회 지점에 이미 있거나 갈 수 없음 → 원래 목적지로 직행
		DetourCount = MaxDetoursPerMove;
		IssueMove();
	}
}

void UEnemyNavigatorComponent::StopMove()
{
	if (AAIController* AI = GetAI())
		AI->StopMovement();

	bRequested = bMoving = bFailed = bUsingDetour = false;
}

void UEnemyNavigatorComponent::SetSpeed(float Speed)
{
	if (OwnerCharacter)
		OwnerCharacter->GetCharacterMovement()->MaxWalkSpeed = Speed;
}

bool UEnemyNavigatorComponent::FindCorridorDetour(const FVector& From, const FVector& To, FVector& OutDetour) const
{
	if (!bAvoidCameraCorridor)
		return false;

	const UCameraCorridorSubsystem* Corridor = GetWorld()->GetSubsystem<UCameraCorridorSubsystem>();
	if (!Corridor)
		return false;

	// 이미 통로 안이거나 목적지가 통로 안이면 우회하지 않음 (빠져나가는 게 우선)
	if (Corridor->IsPointInCorridor(From) || Corridor->IsPointInCorridor(To))
		return false;

	TArray<FVector> Points;
	if (const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(
		GetWorld(), From, To, OwnerCharacter))
	{
		if (Path->IsValid())
			Points = Path->PathPoints;
	}
	if (Points.Num() < 2)
		Points = {From, To};

	for (int32 i = 0; i + 1 < Points.Num(); ++i)
	{
		FVector Detour;
		if (!Corridor->FindDetour(Points[i], Points[i + 1], CorridorMargin, Detour))
			continue;

		FVector Projected;
		if (EnemyAI::ProjectToNav(this, Detour, Projected) && !Corridor->IsPointInCorridor(Projected))
		{
			OutDetour = Projected;
			return true;
		}
		return false;
	}
	return false;
}

void UEnemyNavigatorComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                             FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!OwnerCharacter)
		return;

	if (bMoving)
	{
		AAIController* AI = GetAI();
		if (!AI || AI->GetMoveStatus() == EPathFollowingStatus::Idle)
		{
			bMoving = false;
			if (bUsingDetour)
				IssueMove();	// 우회 지점 도착 → 원래 목적지로
		}
		else if (!bUsingDetour && bAvoidCameraCorridor && DetourCount < MaxDetoursPerMove)
		{
			RecheckTimer -= DeltaTime;
			if (RecheckTimer <= 0.f)
			{
				RecheckTimer = CorridorRecheckInterval;
				FVector Detour;
				if (FindCorridorDetour(OwnerCharacter->GetActorLocation(), Goal, Detour))
					IssueMove();
			}
		}
	}

	UpdateRotation(DeltaTime);

#if ENABLE_DRAW_DEBUG
	if (EnemyAI::IsDebugEnabled() && bUsingDetour)
		DrawDebugSphere(GetWorld(), DetourPoint, 30.f, 8, FColor::Magenta);
#endif
}

void UEnemyNavigatorComponent::UpdateRotation(float DeltaTime)
{
	if (bHasFocus)
	{
		FVector Dir = FocusLocation - OwnerCharacter->GetActorLocation();
		Dir.Z = 0.f;
		if (!Dir.IsNearlyZero())
		{
			OwnerCharacter->SetActorRotation(
				FMath::RInterpTo(OwnerCharacter->GetActorRotation(), Dir.Rotation(), DeltaTime, TurnSpeed));
		}
	}
	else if (bLookAround && !bMoving)
	{
		LookTime += DeltaTime;
		const float Yaw = LookBaseYaw + FMath::Sin(LookTime * LookAroundSpeed) * LookAroundAngle;
		OwnerCharacter->SetActorRotation(
			FMath::RInterpTo(OwnerCharacter->GetActorRotation(), FRotator(0.f, Yaw, 0.f), DeltaTime, TurnSpeed * 0.5f));
	}
}

void UEnemyNavigatorComponent::SetFocus(const FVector& Location)
{
	FocusLocation = Location;
	if (!bHasFocus && OwnerCharacter)
		OwnerCharacter->GetCharacterMovement()->bOrientRotationToMovement = false;
	bHasFocus = true;
}

void UEnemyNavigatorComponent::ClearFocus()
{
	if (bHasFocus && OwnerCharacter)
		OwnerCharacter->GetCharacterMovement()->bOrientRotationToMovement = true;
	bHasFocus = false;
}

bool UEnemyNavigatorComponent::IsFacing(const FVector& Location, float ToleranceDeg) const
{
	if (!OwnerCharacter)
		return false;

	FVector Dir = Location - OwnerCharacter->GetActorLocation();
	Dir.Z = 0.f;
	if (Dir.IsNearlyZero())
		return true;

	const float Delta = FRotator::NormalizeAxis(Dir.Rotation().Yaw - OwnerCharacter->GetActorRotation().Yaw);
	return FMath::Abs(Delta) <= ToleranceDeg;
}

void UEnemyNavigatorComponent::StartLookAround()
{
	bLookAround = true;
	LookTime = 0.f;
	LookBaseYaw = OwnerCharacter ? OwnerCharacter->GetActorRotation().Yaw : 0.f;
}