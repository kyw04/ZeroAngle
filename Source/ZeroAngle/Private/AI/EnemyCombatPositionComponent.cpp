#include "AI/EnemyCombatPositionComponent.h"

#include "AI/CameraCorridorSubsystem.h"
#include "DrawDebugHelpers.h"
#include "AI/EnemyAIUtils.h"
#include "AI/TacticalPositionSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

UEnemyCombatPositionComponent::UEnemyCombatPositionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UEnemyCombatPositionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ReleaseReservation();
	Super::EndPlay(EndPlayReason);
}

void UEnemyCombatPositionComponent::ReleaseReservation()
{
	if (UWorld* World = GetWorld())
	{
		if (UTacticalPositionSubsystem* Tactical = World->GetSubsystem<UTacticalPositionSubsystem>())
			Tactical->Release(this);
	}
}

bool UEnemyCombatPositionComponent::FindPosition(AActor* Target, bool bHasToken, FVector& OutLocation)
{
	const APawn* Me = Cast<APawn>(GetOwner());
	UWorld* World = GetWorld();
	if (!Target || !Me || !World)
		return false;

	const UCameraCorridorSubsystem* Corridor = World->GetSubsystem<UCameraCorridorSubsystem>();
	UTacticalPositionSubsystem* Tactical = World->GetSubsystem<UTacticalPositionSubsystem>();

	const float MinR = bHasToken ? AttackRangeMin : WaitRangeMin;
	const float MaxR = bHasToken ? AttackRangeMax : WaitRangeMax;
	const float MidR = (MinR + MaxR) * 0.5f;

	const FVector TargetLoc = Target->GetActorLocation();
	const FVector MyLoc = Me->GetActorLocation();
	const float BaseYaw = (MyLoc - TargetLoc).Rotation().Yaw;
	const float EyeOffset = Me->GetSimpleCollisionHalfHeight() + Me->BaseEyeHeight;

	FVector CamLoc, CamFwd;
	const bool bHasCam = Corridor && Corridor->GetCameraView(CamLoc, CamFwd);

	float BestScore = -TNumericLimits<float>::Max();
	bool bFound = false;

	for (int32 i = 0; i < SampleCount; ++i)
	{
		const float Yaw = BaseYaw + FMath::FRandRange(-SampleArcHalfAngle, SampleArcHalfAngle);
		const float Dist = FMath::FRandRange(MinR, MaxR);
		const FVector Raw = TargetLoc + FRotator(0.f, Yaw, 0.f).Vector() * Dist;

		FVector Candidate;
		if (!EnemyAI::ProjectToNav(this, Raw, Candidate))
			continue;

		const float Travel = FVector::Dist2D(MyLoc, Candidate);
		if (Travel > MaxTravelDistance || Travel < MinTravelDistance)
			continue;
		if (Corridor && Corridor->IsPointInCorridor(Candidate, CorridorExtraMargin))
			continue;
		if (Tactical && !Tactical->IsFree(Candidate, ReservationRadius, this))
			continue;
		if (!EnemyAI::HasLineOfSight(World, Candidate + FVector(0.f, 0.f, EyeOffset), Target, Me))
			continue;

		float Score = -Travel * TravelWeight
			- FMath::Abs(FVector::Dist2D(Candidate, TargetLoc) - MidR) * 0.3f;

		if (bHasCam)
		{
			const float OnScreen = FVector::DotProduct(CamFwd.GetSafeNormal2D(), (Candidate - CamLoc).GetSafeNormal2D());
			Score += OnScreen * OnScreenWeight;
		}

		if (Score > BestScore)
		{
			BestScore = Score;
			OutLocation = Candidate;
			bFound = true;
		}
	}

	if (bFound && Tactical)
		Tactical->Reserve(this, OutLocation);

#if ENABLE_DRAW_DEBUG
	if (bFound && EnemyAI::IsDebugEnabled())
		DrawDebugSphere(World, OutLocation, 40.f, 8, bHasToken ? FColor::Red : FColor::Blue, false, 2.f);
#endif
	return bFound;
}