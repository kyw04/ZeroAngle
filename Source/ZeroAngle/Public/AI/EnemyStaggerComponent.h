#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyStaggerComponent.generated.h"

class UDamageType;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnStaggerEvent, float /*Duration*/);

/**
 * 저지력 게이지.
 *  - 게이지만큼 탄 퍼짐 증가 (못 맞춤)
 *  - 일정 이상이면 사격 중단 + 토큰 반납 (안 쏨)
 *  - 한 방이 세면 움찔(사격 끊김), 게이지가 가득 차면 경직
 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyStaggerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyStaggerComponent();

	UPROPERTY(EditAnywhere, Category = "Stagger")
	float MaxGauge = 100.f;

	/** DamageType 이 UStoppingPowerDamageType 이 아닐 때 쓰는 값 */
	UPROPERTY(EditAnywhere, Category = "Stagger")
	float DefaultStoppingPower = 20.f;

	UPROPERTY(EditAnywhere, Category = "Stagger")
	float GaugeDecayRate = 30.f;

	/** 마지막 피격 후 이 시간이 지나야 회복 시작 */
	UPROPERTY(EditAnywhere, Category = "Stagger")
	float DecayDelay = 0.6f;

	/** 게이지가 가득일 때 탄 퍼짐 배율 */
	UPROPERTY(EditAnywhere, Category = "Stagger")
	float MaxSpreadMultiplier = 3.f;

	/** 한 발 저지력이 이 이상이면 움찔 */
	UPROPERTY(EditAnywhere, Category = "Stagger")
	float FlinchThreshold = 15.f;

	UPROPERTY(EditAnywhere, Category = "Stagger")
	float FlinchTime = 0.35f;

	UPROPERTY(EditAnywhere, Category = "Stagger")
	float StaggerDuration = 1.2f;

	/** 경직 후 이 시간 동안은 다시 경직되지 않음 (무한 경직 방지) */
	UPROPERTY(EditAnywhere, Category = "Stagger")
	float StaggerImmunityTime = 3.f;

	void ApplyHit(float StoppingPower);
	float ResolveStoppingPower(TSubclassOf<UDamageType> DamageTypeClass) const;

	UFUNCTION(BlueprintPure, Category = "Stagger")
	float GetGaugeRatio() const { return MaxGauge > 0.f ? Gauge / MaxGauge : 0.f; }

	float GetSpreadMultiplier() const { return FMath::Lerp(1.f, MaxSpreadMultiplier, GetGaugeRatio()); }

	/** 0~1. 높을수록 사격 의지 감소 */
	float GetSuppression() const { return GetGaugeRatio(); }

	bool IsStaggered() const { return StaggerRemaining > 0.f; }

	FOnStaggerEvent OnFlinch;
	FOnStaggerEvent OnStaggered;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Stagger")
	float Gauge = 0.f;

	float TimeSinceHit = 999.f;
	float StaggerRemaining = 0.f;
	float ImmunityRemaining = 0.f;
};