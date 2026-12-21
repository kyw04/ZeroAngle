#include "AI/EnemyAIUtils.h"

#include "NavigationSystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"

const FName EnemyAI::EnemyTag(TEXT("EnemyAI"));

static TAutoConsoleVariable<int32> CVarEnemyAIDebug(
	TEXT("ai.EnemyDebug"), 0, TEXT("Enemy AI debug draw (0 = off, 1 = on)"));

static TAutoConsoleVariable<int32> CVarEnemyAIDebugSight(
	TEXT("ai.EnemyDebugSight"), 0, TEXT("적 시야 원뿔 그리기 (0 = 끔, 1 = 켬). ai.EnemyDebug도 켜져 있어야 그린다"));

bool EnemyAI::IsDebugEnabled()
{
	return CVarEnemyAIDebug.GetValueOnGameThread() != 0;
}

bool EnemyAI::IsSightDebugEnabled()
{
	return IsDebugEnabled() && CVarEnemyAIDebugSight.GetValueOnGameThread() != 0;
}

bool EnemyAI::IsEnemyAI(const AActor* Actor)
{
	return Actor && Actor->ActorHasTag(EnemyTag);
}

bool EnemyAI::HasLineOfSight(const UWorld* World, const FVector& From, const AActor* Target,
                             const AActor* Ignore, ECollisionChannel Channel)
{
	if (!World || !Target)
		return false;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyLOS), false, Ignore);

	const float HalfHeight = Target->GetSimpleCollisionHalfHeight();
	const FVector Base = Target->GetActorLocation();
	const FVector Points[] = {
		Base + FVector(0.f, 0.f, HalfHeight * 0.8f),	// 머리
		Base,											// 몸통
		Base - FVector(0.f, 0.f, HalfHeight * 0.6f)		// 다리
	};

	for (const FVector& Point : Points)
	{
		FHitResult Hit;
		const bool bHit = World->LineTraceSingleByChannel(Hit, From, Point, Channel, Params);
		if (!bHit || Hit.GetActor() == Target)
			return true;
	}
	return false;
}

bool EnemyAI::ProjectToNav(const UObject* WorldContext, const FVector& In, FVector& Out, const FVector& Extent)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav)
		return false;

	FNavLocation NavLocation;
	if (!Nav->ProjectPointToNavigation(In, NavLocation, Extent))
		return false;

	Out = NavLocation.Location;
	return true;
}

FVector EnemyAI::ProjectToNavOrSelf(const UObject* WorldContext, const FVector& In)
{
	FVector Out;
	return ProjectToNav(WorldContext, In, Out) ? Out : In;
}

bool EnemyAI::RandomReachablePoint(const UObject* WorldContext, const FVector& Origin, float Radius, FVector& Out)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!Nav)
		return false;

	FNavLocation NavLocation;
	if (!Nav->GetRandomReachablePointInRadius(Origin, Radius, NavLocation))
		return false;

	Out = NavLocation.Location;
	return true;
}