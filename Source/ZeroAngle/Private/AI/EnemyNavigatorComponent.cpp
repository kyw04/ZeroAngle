#include "AI/EnemyNavigatorComponent.h"

#include "AI/Enemy.h"
#include "AI/EnemyWeaponComponent.h"
#include "AI/ShooterAIDriver.h"
#include "AI/CameraCorridorSubsystem.h"
#include "DrawDebugHelpers.h"
#include "AI/EnemyAIUtils.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "HAL/IConsoleManager.h"

// 1이면 적은 달리지 않고 늘 걷는다 (달리기 시작 클립이 몸을 숙였다 펴며 어색하다)
static TAutoConsoleVariable<int32> CVarAIWalkOnly(TEXT("ai.WalkOnly"), 0, TEXT("1이면 적은 달리지 않고 늘 걷는다"));


UEnemyNavigatorComponent::UEnemyNavigatorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyNavigatorComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerEnemy = Cast<AEnemy>(GetOwner());
}

UShooterAIDriver* UEnemyNavigatorComponent::GetDriver() const
{
	return OwnerEnemy ? OwnerEnemy->Driver.Get() : nullptr;
}

void UEnemyNavigatorComponent::MoveTo(const FVector& Location, float InAcceptRadius)
{
	// 진단: 가던 길을 다른 목적지로 바꾸면 남긴다 (갈까 말까 찾기)
	if (bMoving && GetOwner() && FVector::Dist2D(GetOwner()->GetActorLocation(), Goal) > 150.f && FVector::Dist2D(Goal, Location) > 100.f)
		UE_LOG(LogTemp, Verbose, TEXT("[MoveCut] %s 가던 길 바꿈: 남은거리=%.0f 새목적지까지=%.0f"), *GetOwner()->GetName(),
			FVector::Dist2D(GetOwner()->GetActorLocation(), Goal), FVector::Dist2D(GetOwner()->GetActorLocation(), Location));
	Goal = Location;
	GoalAcceptRadius = InAcceptRadius;
	DetourCount = 0;
	bRequested = true;
	IssueMove();
}

void UEnemyNavigatorComponent::IssueMove()
{
	UShooterAIDriver* Driver = GetDriver();
	bUsingDetour = false;
	if (!Driver)
	{
		bMoving = false;
		bFailed = true;
		return;
	}

	FVector Destination = Goal;
	FVector Detour;
	if (DetourCount < MaxDetoursPerMove && FindCorridorDetour(OwnerEnemy->GetActorLocation(), Goal, Detour))
	{
		Destination = Detour;
		DetourPoint = Detour;
		bUsingDetour = true;
		++DetourCount;
	}

	bMoving = Driver->MoveTo(Destination, bUsingDetour ? 60.f : GoalAcceptRadius);
	bFailed = !bMoving;
	RecheckTimer = CorridorRecheckInterval;

	// 우회 지점으로 못 가면 원래 목적지로
	if (bUsingDetour && !bMoving)
	{
		DetourCount = MaxDetoursPerMove;
		IssueMove();
	}
}

void UEnemyNavigatorComponent::StopMove(const TCHAR* Why)
{
	if (bMoving && GetOwner() && FVector::Dist2D(GetOwner()->GetActorLocation(), Goal) > 150.f)
		UE_LOG(LogTemp, Verbose, TEXT("[MoveCut] %s 가다 멈춤(%s): 남은거리=%.0f"), *GetOwner()->GetName(), Why,
			FVector::Dist2D(GetOwner()->GetActorLocation(), Goal));
	if (UShooterAIDriver* Driver = GetDriver())
		Driver->StopMove();
	bRequested = bMoving = bFailed = bUsingDetour = false;
}

void UEnemyNavigatorComponent::SetSpeed(float Speed)
{
	// 속도는 몸의 보행 상태(걷기·달리기·전력질주)로 정해진다. 요청 속도에 가까운 쪽을 고른다.
	if (UShooterAIDriver* Driver = GetDriver())
		Driver->SetGait(CVarAIWalkOnly.GetValueOnGameThread() != 0 || Speed <= WalkSpeedMax ? EGait::Walk : Speed < SprintSpeedMin ? EGait::Run : EGait::Sprint);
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
		GetWorld(), From, To, OwnerEnemy))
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

	UShooterAIDriver* Driver = GetDriver();
	if (!OwnerEnemy || !Driver)
		return;

	if (bMoving && !Driver->IsMoving())
	{
		bMoving = false;
		if (Driver->MoveFailed())
			bFailed = true;
		else if (bUsingDetour)
			IssueMove();	// 우회 지점 도착 → 원래 목적지로
	}
	else if (bMoving && !bUsingDetour && bAvoidCameraCorridor && DetourCount < MaxDetoursPerMove)
	{
		RecheckTimer -= DeltaTime;
		if (RecheckTimer <= 0.f)
		{
			RecheckTimer = CorridorRecheckInterval;
			FVector Detour;
			if (FindCorridorDetour(OwnerEnemy->GetActorLocation(), Goal, Detour))
				IssueMove();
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
	UShooterAIDriver* Driver = GetDriver();
	// 사격 중엔 무기 쪽이 조준점(오차 포함)을 정한다
	if (OwnerEnemy->Weapon && OwnerEnemy->Weapon->IsTriggerHeld())
		return;
	if (bHasFocus)
	{
		Driver->SetAimLocation(FocusLocation);
	}
	else if (bLookAround && !bMoving)
	{
		LookTime += DeltaTime;
		const float Yaw = LookBaseYaw + FMath::Sin(LookTime * LookAroundSpeed) * LookAroundAngle;
		FVector Eye, Dir;
		OwnerEnemy->GetAimView(Eye, Dir);
		Driver->SetAimLocation(Eye + FRotator(0.f, Yaw, 0.f).Vector() * 1000.f);
	}
	else
	{
		Driver->ClearAimLocation();
	}
}

void UEnemyNavigatorComponent::SetFocus(const FVector& Location)
{
	FocusLocation = Location;
	bHasFocus = true;
}

void UEnemyNavigatorComponent::ClearFocus()
{
	bHasFocus = false;
}

bool UEnemyNavigatorComponent::IsFacing(const FVector& Location, float ToleranceDeg) const
{
	if (!OwnerEnemy)
		return false;
	// 몸이 아니라 조준(컨트롤 회전) 방향 기준: 총이 그쪽을 보고 있나
	FVector Dir = Location - OwnerEnemy->GetActorLocation();
	Dir.Z = 0.f;
	if (Dir.IsNearlyZero())
		return true;
	const float Delta = FRotator::NormalizeAxis(Dir.Rotation().Yaw - OwnerEnemy->GetControlRotation().Yaw);
	return FMath::Abs(Delta) <= ToleranceDeg;
}

void UEnemyNavigatorComponent::StartLookAround()
{
	bLookAround = true;
	LookTime = 0.f;
	LookBaseYaw = OwnerEnemy ? OwnerEnemy->GetControlRotation().Yaw : 0.f;
}
