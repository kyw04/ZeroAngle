#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PatrolRouteComponent.generated.h"

/** 순찰 경로/범위. 이동은 하지 않고 "어디로 갈지"만 알려줌 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPatrolRouteComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPatrolRouteComponent();

	/** 레벨에 TargetPoint 등을 배치해 지정. 비어있으면 Home 주변 PatrolRadius 안에서 랜덤 순찰 */
	UPROPERTY(EditAnywhere, Category = "Patrol")
	TArray<TObjectPtr<AActor>> PatrolPoints;

	/** true: A→B→C→B→A, false: A→B→C→A */
	UPROPERTY(EditAnywhere, Category = "Patrol")
	bool bPingPong = false;

	UPROPERTY(EditAnywhere, Category = "Patrol")
	float PatrolRadius = 1000.f;

	UPROPERTY(EditAnywhere, Category = "Patrol")
	float MinRandomPointDistance = 300.f;

	UPROPERTY(EditAnywhere, Category = "Patrol")
	float AcceptRadius = 50.f;

	UPROPERTY(EditAnywhere, Category = "Patrol")
	float WaitTime = 2.f;

	UPROPERTY(EditAnywhere, Category = "Patrol")
	float WaitRandomDeviation = 1.f;

	/** 조사/수색 시 Home 에서 이 거리 이상 벗어나지 않음. 0 = 제한 없음 */
	UPROPERTY(EditAnywhere, Category = "Patrol")
	float LeashRadius = 0.f;

	FVector GetHomeLocation() const { return Home; }
	FVector GetCurrentDestination();
	void Advance();
	void SnapToNearest(const FVector& From);
	float GetRandomWaitTime() const;
	FVector ClampToLeash(const FVector& Location) const;

protected:
	virtual void BeginPlay() override;

private:
	FVector Home = FVector::ZeroVector;
	FVector CachedDestination = FVector::ZeroVector;
	bool bHasCached = false;
	int32 PointIndex = 0;
	int32 Direction = 1;
};