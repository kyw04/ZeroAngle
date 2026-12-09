#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HitscanLibrary.generated.h"

USTRUCT(BlueprintType)
struct FHitscanResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly)
	bool bHit = false;

	UPROPERTY(BlueprintReadOnly)
	FHitResult Hit;

	// 탄선의 끝. 맞았으면 맞은 지점, 아니면 사거리 끝
	UPROPERTY(BlueprintReadOnly)
	FVector TraceEnd = FVector::ZeroVector;
};

UCLASS()
class ZEROANGLE_API UHitscanLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// 1차: 카메라에서 조준 방향으로 트레이스해 목표점(없으면 사거리 끝)을 구한다.
	// 2차: 총구에서 목표점 방향으로 다시 트레이스한다. 총구 쪽이 막히면 막힌 곳에 맞는다.
	static FHitscanResult Trace(UWorld* World, const FVector& CameraLoc, const FVector& AimDir,
	                            const FVector& MuzzleLoc, float Range, const TArray<AActor*>& Ignore);
};
