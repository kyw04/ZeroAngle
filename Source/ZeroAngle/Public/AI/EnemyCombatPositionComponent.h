#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyCombatPositionComponent.generated.h"

/**
 * 사격 위치 선정. 조건:
 *  - 대상이 보임 / 카메라 통로 밖 / 다른 적이 예약하지 않음 / 너무 멀지 않음
 *  - 토큰 있으면 가까이, 없으면 멀리서 대기
 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyCombatPositionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyCombatPositionComponent();

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float AttackRangeMin = 500.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float AttackRangeMax = 1100.f;

	/** 토큰이 없을 때 대기 거리 */
	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float WaitRangeMin = 1100.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float WaitRangeMax = 1600.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	int32 SampleCount = 16;

	/** 현재 방향 기준 좌우 샘플 각도 */
	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float SampleArcHalfAngle = 110.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float MaxTravelDistance = 1500.f;

	/** 이보다 가까운 자리로는 옮기지 않는다. 몇십 cm 옮기면 출발 클립이 나오자마자 정지 클립으로 끊겨 움찔거린다 */
	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float MinTravelDistance = 200.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float ReservationRadius = 200.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float CorridorExtraMargin = 50.f;

	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float TravelWeight = 0.5f;

	/** 플레이어 화면 안쪽 위치 선호도 (공정성: 안 보이는 곳에서 쏘지 않게) */
	UPROPERTY(EditAnywhere, Category = "CombatPosition")
	float OnScreenWeight = 300.f;

	bool FindPosition(AActor* Target, bool bHasToken, FVector& OutLocation);
	void ReleaseReservation();

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
};