#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AI/EnemyAITypes.h"
#include "AI/EnemyNoiseSubsystem.h"
#include "EnemyPerceptionComponent.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnEnemyStimulus, const FEnemyStimulus&);

/** 지각: 시야/청각 "감지"만 함. 의심도 계산은 Awareness 가 담당 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyPerceptionComponent : public UActorComponent, public INoiseListener
{
	GENERATED_BODY()

public:
	UEnemyPerceptionComponent();

	// ---------- 시야 ----------
	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float SightRange = 1500.f;

	/** 시야 반각 (60 = 총 120도) */
	UPROPERTY(EditAnywhere, Category = "Perception|Sight", meta = (ClampMin = "1", ClampMax = "180"))
	float SightHalfAngle = 60.f;

	/** 정면 집중 시야. 이 안이면 가장 빨리 발견 */
	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float FocusHalfAngle = 20.f;

	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float CombatSightHalfAngle = 90.f;

	/** 교전 중엔 더 멀리까지 추적 */
	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float CombatSightRange = 2500.f;

	/** 이 거리 안이면 등 뒤여도 기척으로 감지. 0 = 끔 (암살 게임이면 0) */
	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float ProximityRadius = 120.f;

	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float CrouchVisibilityMultiplier = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	float SightCheckInterval = 0.1f;

	UPROPERTY(EditAnywhere, Category = "Perception|Sight")
	TEnumAsByte<ECollisionChannel> SightTraceChannel = ECC_Visibility;

	// ---------- 청각 ----------
	UPROPERTY(EditAnywhere, Category = "Perception|Hearing")
	float HearingRange = 1500.f;

	/** 벽 너머 소리 청취 거리 배율 */
	UPROPERTY(EditAnywhere, Category = "Perception|Hearing", meta = (ClampMin = "0", ClampMax = "1"))
	float WallOcclusionFactor = 0.5f;

	/** HearingRange 거리에서 들었을 때 위치 오차 */
	UPROPERTY(EditAnywhere, Category = "Perception|Hearing")
	float NoiseLocationError = 200.f;

	FOnEnemyStimulus OnHeard;

	void SetModifiers(float InRangeMultiplier, bool bInCombat);
	void SetPerceptionEnabled(bool bInEnabled);
	void SetTarget(AActor* NewTarget) { Target = NewTarget; }

	AActor* GetTarget() const { return Target.Get(); }
	const FSightResult& GetSight() const { return Sight; }
	FVector GetEyeLocation() const;

	// INoiseListener
	virtual void OnNoiseHeard(const FNoiseEvent& Noise) override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	FSightResult EvaluateSight() const;
	void DrawDebug() const;

	TWeakObjectPtr<AActor> Target;
	FSightResult Sight;
	float SightTimer = 0.f;
	float RangeMultiplier = 1.f;
	bool bCombat = false;
	bool bEnabled = true;
};