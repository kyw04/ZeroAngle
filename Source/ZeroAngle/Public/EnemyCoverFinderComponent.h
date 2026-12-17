#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CoverTypes.h"
#include "EnemyCoverFinderComponent.generated.h"

class AEnemy;

// 적이 고른 엄폐 자리
USTRUCT(BlueprintType)
struct FEnemyCoverSpot
{
	GENERATED_BODY()

	// 서는 자리에서 잰 벽 정보
	UPROPERTY(BlueprintReadOnly)
	FCoverInfo Info;

	// 벽 앞에 붙어 서는 자리 (캡슐 중심 높이)
	UPROPERTY(BlueprintReadOnly)
	FVector StandPoint = FVector::ZeroVector;

	// 내밀어 쏘는 자리. 낮은 엄폐는 서는 자리 그대로(일어서서 쏜다), 높은 엄폐는 끝에서 옆으로 나간 자리.
	UPROPERTY(BlueprintReadOnly)
	FVector PeekPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	bool bHigh = false;

	// 높은 엄폐에서 내미는 쪽 (벽을 바라볼 때 기준)
	UPROPERTY(BlueprintReadOnly)
	ECoverSide PeekSide = ECoverSide::Right;

	UPROPERTY(BlueprintReadOnly)
	float Score = 0.f;
};

// 마지막 검색에서 후보가 어디서 걸러졌는지 (테스트·디버그용)
struct FCoverSearchStats
{
	int32 Samples = 0;		// 내비 위 샘플 점
	int32 Walls = 0;		// 목표 쪽으로 벽이 있던 점
	int32 NoEdge = 0;		// 높은 엄폐인데 가까이에 끝이 없음
	int32 NotHidden = 0;	// 숨은 머리가 목표에게 보임
	int32 NoPeek = 0;		// 내밀어도 목표가 안 보임
	int32 Reserved = 0;		// 다른 적이 예약함
	int32 Candidates = 0;	// 다 통과
};

/** 목표를 가리고, 내밀면 목표가 보이는 엄폐 자리를 찾는다. 벽 판정은 몸의 엄폐 컴포넌트(ProbeWall)를 쓴다. */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyCoverFinderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyCoverFinderComponent();

	// 찾으면 그 자리를 예약하고 true. 예전 예약은 풀린다. 토큰이 없으면 먼 교전 거리(대기 밴드)를 쓴다.
	bool FindCover(const AActor* Target, FEnemyCoverSpot& Out, bool bHasToken = true);
	void Release();

	// 이 자리가 지금도 목표를 가리고(bOutHides) 내밀면 목표가 보이는지(bOutPeekOpen)
	void EvaluateSpot(const AActor* Target, const FEnemyCoverSpot& Spot, bool& bOutHides, bool& bOutPeekOpen) const;

	const FCoverSearchStats& GetLastStats() const { return LastStats; }

	UPROPERTY(EditAnywhere, Category = "Cover")
	float SearchRadius = 1500.f;

	// 링 간격과 링마다 샘플 수
	UPROPERTY(EditAnywhere, Category = "Cover")
	float RingStep = 250.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	int32 RingSamples = 16;
	// 링 말고 무작위로 더 뽑는 갈 수 있는 점
	UPROPERTY(EditAnywhere, Category = "Cover")
	int32 RandomSamples = 8;

	UPROPERTY(EditAnywhere, Category = "Cover")
	float ReservationRadius = 120.f;

	// 숨었을 때 머리 높이 (발 기준): 낮은 엄폐는 앉은 머리, 높은 엄폐는 선 머리
	UPROPERTY(EditAnywhere, Category = "Cover")
	float HiddenHeadLow = 95.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float StandHead = 160.f;

	// 높은 엄폐에서 끝을 찾는 최대 거리와 간격
	UPROPERTY(EditAnywhere, Category = "Cover")
	float EdgeSearchDistance = 400.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float EdgeStep = 20.f;

	// 샘플 점에서 목표 쪽으로 벽을 찾는 거리
	UPROPERTY(EditAnywhere, Category = "Cover")
	float WallSeekDistance = 400.f;

	// 서로 이만큼 가까운 후보는 하나로 본다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float DedupeDistance = 60.f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// 서는 자리 하나를 만들고 검사한다. 통과하면 Out을 채우고 true.
	bool BuildSpot(const FVector& Origin, const AActor* Target, const FVector& TargetEye, FEnemyCoverSpot& Out, FCoverSearchStats& Stats) const;
	// 높은 엄폐 끝까지의 거리 (Sign 방향, 못 찾으면 -1)
	float FindEdgeDistance(const FVector& Stand, const FVector& WallNormal, float Sign) const;
	bool IsBlocked(const FVector& From, const FVector& To, const AActor* Target) const;
	FVector GetTargetEye(const AActor* Target) const;
	float FootZ(const FVector& CapsuleCenter) const;

	UPROPERTY()
	TObjectPtr<AEnemy> OwnerEnemy;

	FCoverSearchStats LastStats;
};
