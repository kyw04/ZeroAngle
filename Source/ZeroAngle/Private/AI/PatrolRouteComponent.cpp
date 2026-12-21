#include "AI/PatrolRouteComponent.h"

#include "AI/EnemyAIUtils.h"
#include "GameFramework/Actor.h"

UPatrolRouteComponent::UPatrolRouteComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UPatrolRouteComponent::BeginPlay()
{
	Super::BeginPlay();
	Home = GetOwner()->GetActorLocation();
}

FVector UPatrolRouteComponent::GetCurrentDestination()
{
	if (bHasCached)
		return CachedDestination;
	bHasCached = true;

	// 1) 지정된 순찰 포인트
	const int32 Num = PatrolPoints.Num();
	for (int32 i = 0; i < Num; ++i)
	{
		const int32 Idx = (PointIndex + i) % Num;
		if (IsValid(PatrolPoints[Idx]))
		{
			PointIndex = Idx;
			CachedDestination = PatrolPoints[Idx]->GetActorLocation();
			return CachedDestination;
		}
	}

	// 2) 범위 내 랜덤 (너무 가까운 지점은 다시 뽑음)
	CachedDestination = Home;
	const FVector From = GetOwner()->GetActorLocation();
	for (int32 Try = 0; Try < 6; ++Try)
	{
		FVector Point;
		if (EnemyAI::RandomReachablePoint(this, Home, PatrolRadius, Point) &&
			FVector::Dist2D(Point, From) >= MinRandomPointDistance)
		{
			CachedDestination = Point;
			break;
		}
	}
	return CachedDestination;
}

void UPatrolRouteComponent::Advance()
{
	bHasCached = false;

	const int32 Num = PatrolPoints.Num();
	if (Num < 2)
		return;

	if (bPingPong)
	{
		if (PointIndex + Direction < 0 || PointIndex + Direction >= Num)
			Direction = -Direction;
		PointIndex += Direction;
	}
	else
	{
		PointIndex = (PointIndex + 1) % Num;
	}
}

void UPatrolRouteComponent::SnapToNearest(const FVector& From)
{
	bHasCached = false;

	float BestDistSq = TNumericLimits<float>::Max();
	for (int32 i = 0; i < PatrolPoints.Num(); ++i)
	{
		if (!IsValid(PatrolPoints[i]))
			continue;

		const float DistSq = FVector::DistSquared(PatrolPoints[i]->GetActorLocation(), From);
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			PointIndex = i;
		}
	}
}

float UPatrolRouteComponent::GetRandomWaitTime() const
{
	return FMath::Max(0.f, WaitTime + FMath::FRandRange(-WaitRandomDeviation, WaitRandomDeviation));
}

FVector UPatrolRouteComponent::ClampToLeash(const FVector& Location) const
{
	if (LeashRadius <= 0.f)
		return Location;

	FVector Offset = Location - Home;
	Offset.Z = 0.f;
	if (Offset.Size() <= LeashRadius)
		return Location;

	const FVector Clamped = Home + Offset.GetSafeNormal() * LeashRadius;
	return EnemyAI::ProjectToNavOrSelf(this, FVector(Clamped.X, Clamped.Y, Location.Z));
}