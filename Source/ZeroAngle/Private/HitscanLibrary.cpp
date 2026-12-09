#include "HitscanLibrary.h"

#include "Engine/World.h"
#include "CollisionQueryParams.h"

FHitscanResult UHitscanLibrary::Trace(UWorld* World, const FVector& CameraLoc, const FVector& AimDir,
                                      const FVector& MuzzleLoc, float Range, const TArray<AActor*>& Ignore)
{
	FHitscanResult Result;
	if (!World)
	{
		return Result;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(Hitscan), true);
	Params.AddIgnoredActors(Ignore);
	Params.bReturnPhysicalMaterial = true;

	const FVector CamEnd = CameraLoc + AimDir.GetSafeNormal() * Range;
	FHitResult CamHit;
	const FVector Target = World->LineTraceSingleByChannel(CamHit, CameraLoc, CamEnd, ECC_Visibility, Params)
		                       ? CamHit.ImpactPoint
		                       : CamEnd;

	const FVector MuzzleDir = (Target - MuzzleLoc).GetSafeNormal();
	const FVector MuzzleEnd = MuzzleLoc + MuzzleDir * Range;
	Result.bHit = World->LineTraceSingleByChannel(Result.Hit, MuzzleLoc, MuzzleEnd, ECC_Visibility, Params);
	Result.TraceEnd = Result.bHit ? FVector(Result.Hit.ImpactPoint) : MuzzleEnd;
	return Result;
}
