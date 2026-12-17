#include "EnemyCoverFinderComponent.h"

#include "CoverMath.h"
#include "DrawDebugHelpers.h"
#include "Enemy.h"
#include "EnemyCombatPositionComponent.h"
#include "NavigationSystem.h"
#include "PlayerCoverComponent.h"
#include "ShooterAIMath.h"
#include "TacticalPositionSubsystem.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

static TAutoConsoleVariable<int32> CVarEnemyCoverDebug(
	TEXT("za.EnemyCoverDebug"), 0,
	TEXT("1이면 적 엄폐 찾기 후보(초록=고름, 노랑=통과, 빨강=걸러짐)와 숨김·내밀기 시선을 그린다."));

UEnemyCoverFinderComponent::UEnemyCoverFinderComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UEnemyCoverFinderComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerEnemy = Cast<AEnemy>(GetOwner());
}

void UEnemyCoverFinderComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Release();
	Super::EndPlay(EndPlayReason);
}

void UEnemyCoverFinderComponent::Release()
{
	if (UWorld* World = GetWorld())
		if (UTacticalPositionSubsystem* Tactical = World->GetSubsystem<UTacticalPositionSubsystem>())
			Tactical->Release(this);
}

float UEnemyCoverFinderComponent::FootZ(const FVector& CapsuleCenter) const
{
	return CapsuleCenter.Z - OwnerEnemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
}

FVector UEnemyCoverFinderComponent::GetTargetEye(const AActor* Target) const
{
	if (const APawn* Pawn = Cast<APawn>(Target))
		return Pawn->GetPawnViewLocation();
	return Target->GetActorLocation() + FVector(0.f, 0.f, 60.f);
}

bool UEnemyCoverFinderComponent::IsBlocked(const FVector& From, const FVector& To, const AActor* Target) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyCoverSight), false, OwnerEnemy);
	TArray<AActor*> Attached;
	OwnerEnemy->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	if (Target)
		Params.AddIgnoredActor(Target);
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params);
}

float UEnemyCoverFinderComponent::FindEdgeDistance(const FVector& Stand, const FVector& WallNormal, float Sign) const
{
	const FVector R = FCoverMath::WallRight(WallNormal);
	const float Radius = OwnerEnemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const UPlayerCoverComponent* Cover = OwnerEnemy->GetCoverComp();
	const float Waist = Cover ? Cover->WaistTraceHeight : 70.f;
	const float Length = Radius + (Cover ? Cover->TraceDistance : 60.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyCoverEdge), false, OwnerEnemy);
	for (float D = EdgeStep; D <= EdgeSearchDistance; D += EdgeStep)
	{
		FVector P = Stand + R * Sign * D;
		P.Z = FootZ(Stand) + Waist;
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, P, P - WallNormal * Length, ECC_Visibility, Params))
			return D;
	}
	return -1.f;
}

bool UEnemyCoverFinderComponent::BuildSpot(const FVector& Origin, const AActor* Target, const FVector& TargetEye, FEnemyCoverSpot& Out, FCoverSearchStats& Stats) const
{
	UPlayerCoverComponent* Cover = OwnerEnemy->GetCoverComp();
	const FVector AwayDir = (Origin - Target->GetActorLocation()).GetSafeNormal2D();
	const float Radius = OwnerEnemy->GetCapsuleComponent()->GetScaledCapsuleRadius();

	// 샘플 점에서 목표 쪽으로 벽을 찾아 그 앞으로 옮긴다 (벽 앞 좁은 띠에 샘플이 떨어지길 기다리지 않는다)
	FVector Probe = Origin;
	{
		const FVector Waist(Origin.X, Origin.Y, FootZ(Origin) + Cover->WaistTraceHeight);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyCoverSeek), false, OwnerEnemy);
		Params.AddIgnoredActor(Target);
		FHitResult Hit;
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Waist, Waist - AwayDir * WallSeekDistance, ECC_Visibility, Params)
			|| FMath::Abs(Hit.ImpactNormal.Z) > 0.3f)
			return false;
		const FVector N = Hit.ImpactNormal.GetSafeNormal2D();
		Probe = Hit.ImpactPoint + N * (Radius + Cover->WallGap);
		Probe.Z = Origin.Z;
	}

	FCoverInfo Info;
	// 목표 쪽으로 벽이 있고, 그 벽이 목표 반대쪽(나)을 보고 있어야 한다
	if (!Cover->ProbeWall(Probe, AwayDir, Info) || Info.Height == ECoverHeight::None || FVector::DotProduct(Info.WallNormal, AwayDir) < 0.5f)
		return false;
	++Stats.Walls;

	FVector Stand = Info.WallPoint + Info.WallNormal * (Radius + Cover->WallGap);
	Stand.Z = Origin.Z;

	FEnemyCoverSpot Spot;
	Spot.bHigh = Info.Height == ECoverHeight::High;
	Spot.PeekPoint = Stand;
	if (Spot.bHigh)
	{
		// 높은 엄폐는 가운데서 내밀 수 없다: 가까운 끝으로 옮겨 옆으로 내민다
		const float DR = FindEdgeDistance(Stand, Info.WallNormal, 1.f);
		const float DL = FindEdgeDistance(Stand, Info.WallNormal, -1.f);
		if (DR < 0.f && DL < 0.f)
		{
			++Stats.NoEdge;
			return false;
		}
		const float Sign = (DL < 0.f || (DR >= 0.f && DR <= DL)) ? 1.f : -1.f;
		const float D = Sign > 0.f ? DR : DL;
		const FVector R = FCoverMath::WallRight(Info.WallNormal);
		// 엄폐 컴포넌트는 EdgeProbeOffset 앞 트레이스가 빗나가면 끝으로 본다: 그 안쪽에 선다
		Stand += R * Sign * FMath::Max(0.f, D - EdgeStep - Cover->EdgeProbeOffset);
		Spot.PeekPoint = Stand + R * Sign * Cover->PeekSideDistance;
		Spot.PeekPoint.Z = Stand.Z;
		Spot.PeekSide = Sign > 0.f ? ECoverSide::Right : ECoverSide::Left;
		// 옮긴 자리에서 벽을 다시 잰다
		FCoverInfo EdgeInfo;
		if (Cover->ProbeWall(Stand, Info.WallNormal, EdgeInfo) && EdgeInfo.Height != ECoverHeight::None)
			Info = EdgeInfo;
	}
	Spot.Info = Info;
	Spot.StandPoint = Stand;

	bool bHides = false, bPeekOpen = false;
	EvaluateSpot(Target, Spot, bHides, bPeekOpen);
	if (!bHides)
	{
		++Stats.NotHidden;
		return false;
	}
	if (!bPeekOpen)
	{
		++Stats.NoPeek;
		return false;
	}
	Out = Spot;
	return true;
}

void UEnemyCoverFinderComponent::EvaluateSpot(const AActor* Target, const FEnemyCoverSpot& Spot, bool& bOutHides, bool& bOutPeekOpen) const
{
	bOutHides = bOutPeekOpen = false;
	if (!OwnerEnemy || !Target)
		return;
	const FVector TargetEye = GetTargetEye(Target);
	const FVector Hidden(Spot.StandPoint.X, Spot.StandPoint.Y, FootZ(Spot.StandPoint) + (Spot.bHigh ? StandHead : HiddenHeadLow));
	const FVector Peek(Spot.PeekPoint.X, Spot.PeekPoint.Y, FootZ(Spot.PeekPoint) + StandHead);
	bOutHides = IsBlocked(TargetEye, Hidden, Target);
	bOutPeekOpen = !IsBlocked(Peek, TargetEye, Target);

	if (CVarEnemyCoverDebug.GetValueOnGameThread() != 0)
	{
		DrawDebugLine(GetWorld(), TargetEye, Hidden, bOutHides ? FColor::Blue : FColor::Red, false, 3.f, 0, 1.f);
		DrawDebugLine(GetWorld(), Peek, TargetEye, bOutPeekOpen ? FColor::Cyan : FColor::Red, false, 3.f, 0, 1.f);
	}
}

bool UEnemyCoverFinderComponent::FindCover(const AActor* Target, FEnemyCoverSpot& Out, bool bHasToken)
{
	LastStats = FCoverSearchStats();
	UWorld* World = GetWorld();
	if (!OwnerEnemy || !Target || !World || !OwnerEnemy->GetCoverComp())
		return false;
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav)
		return false;
	UTacticalPositionSubsystem* Tactical = World->GetSubsystem<UTacticalPositionSubsystem>();

	const FVector MyLoc = OwnerEnemy->GetActorLocation();
	const float HalfH = OwnerEnemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector TargetEye = GetTargetEye(Target);
	const FVector TargetLoc = Target->GetActorLocation();

	float BandMin = 500.f, BandMax = 1100.f;
	if (const UEnemyCombatPositionComponent* Pos = OwnerEnemy->CombatPosition)
	{
		BandMin = bHasToken ? Pos->AttackRangeMin : Pos->WaitRangeMin;
		BandMax = bHasToken ? Pos->AttackRangeMax : Pos->WaitRangeMax;
	}

	// 샘플: 내 주변 링 + 갈 수 있는 무작위 점
	TArray<FVector> Points;
	const FVector Extent(50.f, 50.f, 250.f);
	for (float R = RingStep; R <= SearchRadius + 1.f; R += RingStep)
	{
		for (int32 i = 0; i < RingSamples; ++i)
		{
			const float A = 2.f * PI * (i + (FMath::RoundToInt(R / RingStep) % 2) * 0.5f) / RingSamples;
			FNavLocation P;
			if (Nav->ProjectPointToNavigation(MyLoc + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * R, P, Extent))
				Points.Add(P.Location);
		}
	}
	for (int32 i = 0; i < RandomSamples; ++i)
	{
		FNavLocation P;
		if (Nav->GetRandomReachablePointInRadius(MyLoc, SearchRadius, P))
			Points.Add(P.Location);
	}
	LastStats.Samples = Points.Num();

	const bool bDebug = CVarEnemyCoverDebug.GetValueOnGameThread() != 0;
	TArray<FEnemyCoverSpot> Accepted;
	bool bFound = false;
	FEnemyCoverSpot Best;
	for (const FVector& P : Points)
	{
		const FVector Origin(P.X, P.Y, P.Z + HalfH);
		FEnemyCoverSpot Spot;
		if (!BuildSpot(Origin, Target, TargetEye, Spot, LastStats))
		{
			if (bDebug)
				DrawDebugPoint(World, Origin, 6.f, FColor::Red, false, 3.f);
			continue;
		}
		if (Accepted.ContainsByPredicate([&](const FEnemyCoverSpot& S) { return FVector::Dist2D(S.StandPoint, Spot.StandPoint) < DedupeDistance; }))
			continue;
		Accepted.Add(Spot);
		if (Tactical && !Tactical->IsFree(Spot.StandPoint, ReservationRadius, this))
		{
			++LastStats.Reserved;
			continue;
		}
		FNavLocation StandNav;
		if (!Nav->ProjectPointToNavigation(Spot.StandPoint, StandNav, FVector(60.f, 60.f, 250.f)))
			continue;
		++LastStats.Candidates;

		FCoverScoreInput In;
		In.TravelDist = FVector::Dist2D(MyLoc, Spot.StandPoint);
		In.TargetDist = FVector::Dist2D(Spot.StandPoint, TargetLoc);
		In.BandMin = BandMin;
		In.BandMax = BandMax;
		In.bHasToken = bHasToken;
		In.bHigh = Spot.bHigh;
		Spot.Score = FShooterAIMath::ScoreCover(In);
		if (bDebug)
			DrawDebugSphere(World, Spot.StandPoint, 20.f, 8, FColor::Yellow, false, 3.f);
		if (!bFound || Spot.Score < Best.Score)
		{
			Best = Spot;
			bFound = true;
		}
	}

	if (!bFound)
		return false;
	Out = Best;
	if (Tactical)
	{
		Tactical->Release(this);
		Tactical->Reserve(this, Best.StandPoint);
	}
	if (bDebug)
	{
		DrawDebugSphere(World, Best.StandPoint, 35.f, 12, FColor::Green, false, 3.f, 0, 2.f);
		DrawDebugLine(World, Best.StandPoint, Best.PeekPoint, FColor::Green, false, 3.f, 0, 2.f);
	}
	return true;
}
