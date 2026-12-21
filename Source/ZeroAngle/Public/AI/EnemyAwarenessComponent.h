#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AI/EnemyAITypes.h"
#include "EnemyAwarenessComponent.generated.h"

class UEnemyPerceptionComponent;

/** 인지: 지각 결과 → 의심도 / 경계 / 대상 위치 기억. 이동·전투는 모름 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyAwarenessComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyAwarenessComponent();

	// ---------- 의심 ----------
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float MaxSuspicion = 100.f;

	/** 이 이상이면 멈춰서 주시 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float SuspiciousThreshold = 30.f;

	/** 이 이상이면 조사하러 이동 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float InvestigateThreshold = 60.f;

	/** 시야 기본 증가량 (초당) */
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float SightSuspicionRate = 35.f;

	/** 소리 1회 기본 증가량 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float HearingSuspicionAmount = 35.f;

	/** 이 거리 안에서 보이면 즉시 발견 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float InstantDetectDistance = 500.f;

	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float DecayRate = 8.f;

	/** 마지막 자극 후 이 시간이 지나야 감소 시작 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Suspicion")
	float DecayDelay = 3.f;

	// ---------- 경계 ----------
	/** 교전 후 경계 모드 유지 시간 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Alert")
	float AlertDuration = 30.f;

	UPROPERTY(EditAnywhere, Category = "Awareness|Alert")
	float AlertedSuspicionMultiplier = 2.f;

	UPROPERTY(EditAnywhere, Category = "Awareness|Alert")
	float AlertedSightRangeMultiplier = 1.3f;

	// ---------- 기억 ----------
	/** 시야를 잃어도 대상 위치를 아는 시간 (단기 기억) */
	UPROPERTY(EditAnywhere, Category = "Awareness|Memory")
	float MemoryTime = 1.5f;

	/** 놓쳤을 때 마지막 속도로 몇 초 뒤 위치를 예측할지 */
	UPROPERTY(EditAnywhere, Category = "Awareness|Memory")
	float PredictionTime = 1.f;

	UPROPERTY(EditAnywhere, Category = "Awareness|Memory")
	float MaxPredictionDistance = 600.f;

	void SetEngaged(bool bInEngaged) { bEngaged = bInEngaged; }
	void NotifyDamaged(AActor* Attacker);
	void ClampSuspicion(float Limit) { Suspicion = FMath::Min(Suspicion, Limit); }

	/** 새 자극이 있었는지 (읽으면 초기화) */
	bool ConsumeNewStimulus();

	AActor* GetTarget() const;
	bool CanSeeTarget() const;
	bool IsTargetConfirmed() const { return CanSeeTarget() && Suspicion >= MaxSuspicion; }
	bool HasFreshTargetInfo() const { return CanSeeTarget() || TimeSinceSeen < MemoryTime; }
	float GetTimeSinceSeen() const { return TimeSinceSeen; }
	bool IsAlerted() const { return AlertRemaining > 0.f; }

	float GetSuspicion() const { return Suspicion; }

	UFUNCTION(BlueprintPure, Category = "AI")
	float GetSuspicionRatio() const { return MaxSuspicion > 0.f ? Suspicion / MaxSuspicion : 0.f; }

	FVector GetStimulusLocation() const { return StimulusLocation; }
	FVector GetLastKnownLocation() const { return LastKnownLocation; }
	FVector GetLastKnownVelocity() const { return LastKnownVelocity; }
	FVector PredictTargetLocation() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	void HandleStimulus(const FEnemyStimulus& Stimulus);
	void AddSuspicion(float Amount, const FVector& Location);

	UPROPERTY()
	TObjectPtr<UEnemyPerceptionComponent> Perception;

	UPROPERTY(VisibleInstanceOnly, Category = "Awareness|Runtime")
	float Suspicion = 0.f;
	float DiagTimer = 0.f;

	float AlertRemaining = 0.f;
	float TimeSinceSeen = 999.f;
	float TimeSinceStimulus = 999.f;
	bool bEngaged = false;
	bool bNewStimulus = false;

	FVector StimulusLocation = FVector::ZeroVector;
	FVector LastKnownLocation = FVector::ZeroVector;
	FVector LastKnownVelocity = FVector::ZeroVector;
};