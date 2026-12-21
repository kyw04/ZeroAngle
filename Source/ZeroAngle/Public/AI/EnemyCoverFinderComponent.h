#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Cover/CoverTypes.h"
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
	int32 NoEdge = 0;		// 높은 엄폐인데 가까이에 끝이 없음 (또는 끝 쪽 자리에서 벽이 안 잡힘)
	int32 NearEnd = 0;		// 낮은 엄폐인데 벽 끝에 너무 가까움
	int32 Failed = 0;		// 얼마 전 못 붙은 자리
	int32 OutOfBand = 0;	// 교전 거리에서 너무 멂
	int32 NotHidden = 0;	// 숨은 머리가 목표에게 보임
	int32 NoPeek = 0;		// 내밀어도 목표가 안 보임
	int32 Reserved = 0;		// 다른 적이 예약함
	int32 TargetWall = 0;	// 목표가 붙어 있는 벽
	int32 NoPath = 0;		// 길이 없음
	int32 Exposed = 0;		// 가는 길이 목표에게 너무 오래 보임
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

	// 이 자리가 지금도 목표를 가리고(bOutHides) 내밀면 목표가 보이는지(bOutPeekOpen).
	// bStrict: 고를 때는 머리 위·좌우 여유까지 가려져야 한다. 이미 잡은 자리를 다시 잴 땐 여유 없이 (경계에서 깜빡이지 않게)
	void EvaluateSpot(const AActor* Target, const FEnemyCoverSpot& Spot, bool& bOutHides, bool& bOutPeekOpen, bool bStrict = false) const;

	const FCoverSearchStats& GetLastStats() const { return LastStats; }

	// 이 자리에 못 가거나 붙었다 풀렸다: 한동안 고르지 않는다
	void MarkFailed(const FVector& StandPoint);
	bool IsRecentlyFailed(const FVector& StandPoint) const;

	UPROPERTY(EditAnywhere, Category = "Cover")
	float SearchRadius = 800.f;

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
	float HiddenHeadLow = 90.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float StandHead = 160.f;

	// 숨김 판정 여유: 머리보다 이만큼 위, 벽을 따라 좌우로 이만큼도 가려져야 한다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float HiddenTopMargin = 10.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float HiddenSideMargin = 25.f;

	// 높은 엄폐에서 끝을 찾는 최대 거리와 간격
	UPROPERTY(EditAnywhere, Category = "Cover")
	float EdgeSearchDistance = 400.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float EdgeStep = 20.f;
	// 높은 엄폐에 설 때 엄폐 컴포넌트의 끝 검사 트레이스가 끝 바깥 이만큼에 떨어지게 한다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float EdgeOvershoot = 10.f;

	// 샘플 점에서 목표 쪽으로 벽을 찾는 거리
	UPROPERTY(EditAnywhere, Category = "Cover")
	float WallSeekDistance = 400.f;

	// 목표까지 거리가 교전 거리(밴드)에서 이만큼 넘게 벗어나면 후보가 아니다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float MaxOutOfBand = 800.f;

	// 가는 길 중 목표 눈에 보이는 길이가 이보다 길면 그 엄폐는 쓰지 않는다 (짧으면 점수만 깎는다)
	UPROPERTY(EditAnywhere, Category = "Cover")
	float MaxExposedPath = 400.f;
	// 가는 길 노출을 재는 간격과 몸 높이(발 기준)
	UPROPERTY(EditAnywhere, Category = "Cover")
	float ExposureStep = 50.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float ExposureBodyHeight = 120.f;

	// 낮은 엄폐는 서는 곳 양옆으로 벽이 이만큼은 이어져야 한다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float LowEdgeMargin = 80.f;

	// 못 붙은 자리를 기억하는 시간과 반경
	UPROPERTY(EditAnywhere, Category = "Cover")
	float FailedSpotMemory = 10.f;
	UPROPERTY(EditAnywhere, Category = "Cover")
	float FailedSpotRadius = 100.f;

	// 서로 이만큼 가까운 후보는 하나로 본다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float DedupeDistance = 60.f;

	// 목표(플레이어)가 엄폐로 붙어 있는 벽은 이 반경 안에서 쓰지 않는다 (벽 하나를 사이에 두고 마주 붙지 않게).
	// 레벨 벽이 큰 메시 하나로 합쳐져 있어도 먼 곳까지 막지 않게 반경을 둔다.
	UPROPERTY(EditAnywhere, Category = "Cover")
	float TargetWallExcludeRadius = 600.f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// 서는 자리 하나를 만들고 검사한다. 통과하면 Out을 채우고 true.
	bool BuildSpot(const FVector& Origin, const AActor* Target, const FVector& TargetEye, const UPrimitiveComponent* TargetWall, FEnemyCoverSpot& Out, FCoverSearchStats& Stats) const;
	// 목표가 엄폐 중이면 붙어 있는 벽 부품 (아니면 null)
	const UPrimitiveComponent* FindTargetCoverWall(const AActor* Target) const;
	// 높은 엄폐 끝까지의 거리 (Sign 방향, 못 찾으면 -1)
	float FindEdgeDistance(const FVector& Stand, const FVector& WallNormal, float Sign) const;
	bool IsBlocked(const FVector& From, const FVector& To, const AActor* Target) const;
	FVector GetTargetEye(const AActor* Target) const;
	float FootZ(const FVector& CapsuleCenter) const;

	UPROPERTY()
	TObjectPtr<AEnemy> OwnerEnemy;

	FCoverSearchStats LastStats;
	double LastFailLogTime = -100.0;
	float StandHalfHeight = 88.f;

	struct FFailedSpot
	{
		FVector Location;
		float Until;
	};
	TArray<FFailedSpot> FailedSpots;
};
