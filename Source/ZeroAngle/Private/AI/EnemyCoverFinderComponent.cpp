#include "AI/EnemyCoverFinderComponent.h"

#include "Cover/CoverMath.h"
#include "DrawDebugHelpers.h"
#include "AI/Enemy.h"
#include "AI/EnemyCombatPositionComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Cover/ShooterCoverComponent.h"
#include "AI/ShooterAIMath.h"
#include "AI/TacticalPositionSubsystem.h"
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
	// 선 자세 캡슐 반높이. 엄폐에서 앉으면 캡슐이 줄어 발·머리 높이 계산이 틀어지므로 시작할 때 값을 쓴다
	if (OwnerEnemy)
		StandHalfHeight = OwnerEnemy->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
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

void UEnemyCoverFinderComponent::MarkFailed(const FVector& StandPoint)
{
	const float Now = GetWorld()->GetTimeSeconds();
	FailedSpots.RemoveAll([Now](const FFailedSpot& F) { return F.Until < Now; });
	FailedSpots.Add({ StandPoint, Now + FailedSpotMemory });
}

bool UEnemyCoverFinderComponent::IsRecentlyFailed(const FVector& StandPoint) const
{
	const float Now = GetWorld()->GetTimeSeconds();
	return FailedSpots.ContainsByPredicate([&](const FFailedSpot& F)
	{
		return F.Until >= Now && FVector::Dist2D(F.Location, StandPoint) < FailedSpotRadius;
	});
}

float UEnemyCoverFinderComponent::FootZ(const FVector& CapsuleCenter) const
{
	return CapsuleCenter.Z - StandHalfHeight;
}

FVector UEnemyCoverFinderComponent::GetTargetEye(const AActor* Target) const
{
	if (const APawn* Pawn = Cast<APawn>(Target))
		return Pawn->GetPawnViewLocation();
	return Target->GetActorLocation() + FVector(0.f, 0.f, 60.f);
}

bool UEnemyCoverFinderComponent::IsBlocked(const FVector& From, const FVector& To, const AActor* Target) const
{
	// 벽 같은 월드 물체만 가린다. 사람(다른 적·목표)과 들고 있는 총은 엄폐가 아니다
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyCoverSight), false, OwnerEnemy);
	TArray<AActor*> Attached;
	OwnerEnemy->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	if (Target)
	{
		Params.AddIgnoredActor(Target);
		Attached.Reset();
		Target->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
	}
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	return GetWorld()->LineTraceTestByObjectType(From, To, Objects, Params);
}

float UEnemyCoverFinderComponent::FindEdgeDistance(const FVector& Stand, const FVector& WallNormal, float Sign) const
{
	const FVector R = FCoverMath::WallRight(WallNormal);
	const float Radius = OwnerEnemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const UShooterCoverComponent* Cover = OwnerEnemy->GetCoverComp();
	const float Waist = Cover ? Cover->WaistTraceHeight : 70.f;
	const float Length = Radius + (Cover ? Cover->TraceDistance : 60.f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyCoverEdge), false, OwnerEnemy);
	auto Misses = [&](float D)
	{
		FVector P = Stand + R * Sign * D;
		P.Z = FootZ(Stand) + Waist;
		FHitResult Hit;
		return !GetWorld()->LineTraceSingleByChannel(Hit, P, P - WallNormal * Length, ECC_Visibility, Params);
	};
	for (float D = EdgeStep; D <= EdgeSearchDistance; D += EdgeStep)
	{
		if (!Misses(D))
			continue;
		// 끝을 2cm 안쪽까지 좁힌다 (D - EdgeStep은 맞았다)
		float Lo = D - EdgeStep, Hi = D;
		while (Hi - Lo > 2.f)
		{
			const float Mid = 0.5f * (Lo + Hi);
			(Misses(Mid) ? Hi : Lo) = Mid;
		}
		return Hi;
	}
	return -1.f;
}

const UPrimitiveComponent* UEnemyCoverFinderComponent::FindTargetCoverWall(const AActor* Target) const
{
	const AShooterCharacter* Body = Cast<AShooterCharacter>(Target);
	const UShooterCoverComponent* TargetCover = Body ? Body->GetCoverComp() : nullptr;
	if (!TargetCover || !TargetCover->IsInCover())
		return nullptr;
	// 목표 허리에서 붙은 벽 쪽(법선 반대)으로 찔러 벽 부품을 얻는다
	const FCoverInfo& Info = TargetCover->GetCoverInfo();
	const FVector From(Target->GetActorLocation().X, Target->GetActorLocation().Y, Info.WallPoint.Z);
	const FVector To = From - Info.WallNormal.GetSafeNormal2D() * 200.f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyCoverTargetWall), false, Target);
	Params.AddIgnoredActor(OwnerEnemy);
	FHitResult Hit;
	return GetWorld()->LineTraceSingleByChannel(Hit, From, To, ECC_Visibility, Params) ? Hit.GetComponent() : nullptr;
}

bool UEnemyCoverFinderComponent::BuildSpot(const FVector& Origin, const AActor* Target, const FVector& TargetEye, const UPrimitiveComponent* TargetWall, FEnemyCoverSpot& Out, FCoverSearchStats& Stats) const
{
	UShooterCoverComponent* Cover = OwnerEnemy->GetCoverComp();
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
		// 플레이어가 붙어 있는 벽에는 붙지 않는다 (벽 하나를 사이에 두고 마주 붙음)
		if (TargetWall && Hit.GetComponent() == TargetWall
			&& FVector::Dist2D(Hit.ImpactPoint, Target->GetActorLocation()) < TargetWallExcludeRadius)
		{
			++Stats.TargetWall;
			return false;
		}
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
		// 엄폐 컴포넌트는 옆으로 EdgeProbeOffset 떨어진 트레이스가 빗나가야 끝으로 본다(그래야 내밀어 조준할 수 있다):
		// 그 트레이스가 끝 바깥 EdgeOvershoot에 떨어지게 선다
		Stand += R * Sign * FMath::Max(0.f, D - Cover->EdgeProbeOffset + EdgeOvershoot);
		Spot.PeekPoint = Stand + R * Sign * Cover->PeekSideDistance;
		Spot.PeekPoint.Z = Stand.Z;
		Spot.PeekSide = Sign > 0.f ? ECoverSide::Right : ECoverSide::Left;
		// 옮긴 자리에서 벽을 다시 잰다. 거기서 벽이 안 잡히면 붙을 수 없다
		FCoverInfo EdgeInfo;
		if (!Cover->ProbeWall(Stand, Info.WallNormal, EdgeInfo) || EdgeInfo.Height != ECoverHeight::High)
		{
			++Stats.NoEdge;
			return false;
		}
		Info = EdgeInfo;
	}
	else
	{
		// 낮은 엄폐는 서는 곳 양옆으로 벽이 이어져야 한다 (벽 끝에 붙으면 붙기 클립·옆걸음에 끝을 벗어나 엄폐가 풀린다)
		const float DR = FindEdgeDistance(Stand, Info.WallNormal, 1.f);
		const float DL = FindEdgeDistance(Stand, Info.WallNormal, -1.f);
		if ((DR >= 0.f && DR < LowEdgeMargin) || (DL >= 0.f && DL < LowEdgeMargin))
		{
			++Stats.NearEnd;
			return false;
		}
	}
	if (IsRecentlyFailed(Stand))
	{
		++Stats.Failed;
		return false;
	}
	Spot.Info = Info;
	Spot.StandPoint = Stand;

	bool bHides = false, bPeekOpen = false;
	EvaluateSpot(Target, Spot, bHides, bPeekOpen, true);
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

void UEnemyCoverFinderComponent::EvaluateSpot(const AActor* Target, const FEnemyCoverSpot& Spot, bool& bOutHides, bool& bOutPeekOpen, bool bStrict) const
{
	bOutHides = bOutPeekOpen = false;
	if (!OwnerEnemy || !Target)
		return;
	const FVector TargetEye = GetTargetEye(Target);
	const FVector Hidden(Spot.StandPoint.X, Spot.StandPoint.Y, FootZ(Spot.StandPoint) + (Spot.bHigh ? StandHead : HiddenHeadLow));
	const FVector Peek(Spot.PeekPoint.X, Spot.PeekPoint.Y, FootZ(Spot.PeekPoint) + StandHead);
	// 겨우 가려지는 자리(벽 끝·벽 위 스침)를 버리게 머리 위와 좌우에 여유를 두고 다 막혀야 숨은 것으로 본다
	// 높은 엄폐는 일부러 끝에 붙어 서므로(내밀기 자리) 좌우 여유는 낮은 엄폐에만 둔다
	const FVector Along = FCoverMath::WallRight(Spot.Info.WallNormal) * (bStrict && !Spot.bHigh ? HiddenSideMargin : 0.f);
	// 낮은 엄폐는 앉은 머리가 벽 위 바로 아래라 위쪽 여유는 높은 엄폐에만 둔다
	const FVector Up(0.f, 0.f, bStrict && Spot.bHigh ? HiddenTopMargin : 0.f);
	bOutHides = IsBlocked(TargetEye, Hidden + Up, Target)
		&& IsBlocked(TargetEye, Hidden + Along, Target)
		&& IsBlocked(TargetEye, Hidden - Along, Target);
	bOutPeekOpen = !IsBlocked(Peek, TargetEye, Target);
	if (!bStrict && !bOutHides && CVarEnemyCoverDebug.GetValueOnGameThread() != 0)
		UE_LOG(LogTemp, Log, TEXT("[%s] 엄폐 안 가림: 목표=%s 목표눈=%s 숨은머리=%s 높음=%d"), *GetOwner()->GetName(), *GetNameSafe(Target),
			*TargetEye.ToCompactString(), *Hidden.ToCompactString(), Spot.bHigh ? 1 : 0);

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
	const float HalfH = StandHalfHeight;
	const FVector TargetEye = GetTargetEye(Target);
	const FVector TargetLoc = Target->GetActorLocation();
	const UPrimitiveComponent* TargetWall = FindTargetCoverWall(Target);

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
		if (!BuildSpot(Origin, Target, TargetEye, TargetWall, Spot, LastStats))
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
		// 교전 거리에서 너무 먼 엄폐는 쓰지 않는다 (차라리 열린 사격 위치에서 싸운다)
		if (In.TargetDist < BandMin - MaxOutOfBand || In.TargetDist > BandMax + MaxOutOfBand)
		{
			++LastStats.OutOfBand;
			continue;
		}
		In.BandMin = BandMin;
		In.BandMax = BandMax;
		In.bHasToken = bHasToken;
		In.bHigh = Spot.bHigh;
		// 길 노출은 점수를 더하기만 하므로, 노출 없이도 지금 최선보다 나쁘면 길을 구하지 않는다 (길 찾기가 비싸다)
		if (bFound && FShooterAIMath::ScoreCover(In) >= Best.Score)
			continue;
		// 가는 길: 실제 길을 구해, 목표 눈에 몸(발 위 ExposureBodyHeight)이 보이는 길이를 잰다
		{
			const UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(World, OwnerEnemy->GetNavAgentLocation(), StandNav.Location, OwnerEnemy);
			if (!Path || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 2)
			{
				++LastStats.NoPath;
				continue;
			}
			const float BodyUp = ExposureBodyHeight;
			In.ExposedDist = FShooterAIMath::ExposedLength(Path->PathPoints, ExposureStep,
				[&](const FVector& P) { return !IsBlocked(TargetEye, P + FVector(0.f, 0.f, BodyUp), Target); });
			if (In.ExposedDist > MaxExposedPath)
			{
				++LastStats.Exposed;
				continue;
			}
		}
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
	{
		// 못 찾은 이유 (적마다 3초에 한 번)
		const double Now = World->GetTimeSeconds();
		if (Now - LastFailLogTime >= 3.0)
		{
			LastFailLogTime = Now;
			const FCoverSearchStats& St = LastStats;
			UE_LOG(LogTemp, Log, TEXT("[%s] 엄폐 못 찾음 | 샘플=%d 벽=%d 끝없음=%d 끝가까움=%d 실패=%d 안숨김=%d 안보임=%d 목표벽=%d 예약=%d 거리밖=%d 길없음=%d 가는길보임=%d"),
				*OwnerEnemy->GetName(), St.Samples, St.Walls, St.NoEdge, St.NearEnd, St.Failed, St.NotHidden, St.NoPeek, St.TargetWall, St.Reserved,
				St.OutOfBand, St.NoPath, St.Exposed);
		}
		return false;
	}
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
