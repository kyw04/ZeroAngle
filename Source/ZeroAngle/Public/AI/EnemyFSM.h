#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AI/EnemyAITypes.h"
#include "AI/EnemyStates.h"
#include "AI/ShooterAIMath.h"
#include "EnemyFSM.generated.h"

class UEnemyNavigatorComponent;
class UEnemyPerceptionComponent;
class UEnemyAwarenessComponent;
class UHealthComponent;
class UEnemyStaggerComponent;
class UEnemyWeaponComponent;
class UEnemyCombatPositionComponent;
class UPatrolRouteComponent;
class UAttackTokenSubsystem;
class UCameraCorridorSubsystem;
class UShooterAIDriver;
class UEnemyCoverFinderComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnEnemyStateChanged, EEnemyStateId, OldState, EEnemyStateId, NewState);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnCoverPhaseChanged, ECoverPhase /*Old*/, ECoverPhase /*New*/);

/**
 * 상태 전환 + 컴포넌트 연결 (중재자).
 * 구체 클래스(AEnemy, AShooterCharacter)를 모르고 같은 액터의 컴포넌트만 찾아 씀 (DIP)
 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyFSM : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyFSM();

	// ---------- 타이밍 ----------
	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float IdleDelay = 1.f;

	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float SuspiciousReactionTime = 0.6f;

	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float InvestigateTimeout = 15.f;

	/** 조사 중 새 자극이 이 거리 이상 떨어져 있으면 목적지 변경 */
	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float ReinvestigateDistance = 300.f;

	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float SearchDuration = 12.f;

	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float SearchRadius = 700.f;

	UPROPERTY(EditAnywhere, Category = "AI|Timing")
	float SearchPointWaitTime = 2.f;

	// ---------- 속도 ----------
	UPROPERTY(EditAnywhere, Category = "AI|Speed")
	float PatrolSpeed = 200.f;

	UPROPERTY(EditAnywhere, Category = "AI|Speed")
	float InvestigateSpeed = 280.f;

	UPROPERTY(EditAnywhere, Category = "AI|Speed")
	float AlertedSpeed = 400.f;

	UPROPERTY(EditAnywhere, Category = "AI|Speed")
	float CombatSpeed = 450.f;

	// ---------- 전투 ----------
	/** 토큰을 이 시간 이상 들고 있으면 반납 → 다른 적에게 차례 */
	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float MaxTokenHoldTime = 5.f;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float TokenCooldown = 1.5f;

	/** 저지력 게이지 비율이 이 이상이면 사격 중단 + 토큰 반납 */
	UPROPERTY(EditAnywhere, Category = "AI|Combat", meta = (ClampMin = "0", ClampMax = "1"))
	float SuppressedThreshold = 0.6f;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float RepositionIntervalMin = 3.f;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float RepositionIntervalMax = 6.f;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float ChaseAcceptRadius = 300.f;

	/** 토큰이 없을 때 빗나가는 견제 사격 */
	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	bool bSuppressiveFireWithoutToken = true;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	bool bAlertAllies = true;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float AllyShoutLoudness = 1.f;

	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float DeadLifeSpan = 5.f;

	/** OnDamageProcess() (구버전 호출) 한 번당 데미지 */
	UPROPERTY(EditAnywhere, Category = "AI|Combat")
	float LegacyHitDamage = 34.f;

	// ---------- 엄폐 ----------
	/** 교전 중 엄폐 자리를 찾아 숨었다 내밀어 쏜다. 끄면 열린 사격 위치만 쓴다 */
	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	bool bUseCover = true;

	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float HideTimeMin = 1.0f;

	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float HideTimeMax = 2.5f;

	/** 토큰이 없으면 더 오래 숨는다 */
	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float NoTokenHideMultiplier = 1.6f;

	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float PeekReactionMin = 0.25f;

	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float PeekReactionMax = 0.5f;

	/** 엄폐가 아직 가리는지·내밀면 보이는지 다시 재는 간격 */
	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float CoverRecheckInterval = 0.5f;

	/** 엄폐가 없을 때 다시 찾는 간격 */
	UPROPERTY(EditAnywhere, Category = "AI|Cover")
	float CoverSearchInterval = 1.0f;

	UPROPERTY(BlueprintAssignable, Category = "AI")
	FOnEnemyStateChanged OnStateChanged;

	/** 엄폐 단계가 바뀔 때 (테스트·디버그용) */
	FOnCoverPhaseChanged OnCoverPhaseChanged;

	ECoverPhase GetCoverPhase() const { return CoverPhase; }
	void SetCoverPhase(ECoverPhase NewPhase);

	/** 맞은 횟수 (상태가 이번 틱에 맞았는지 비교용) */
	int32 GetDamageCount() const { return DamageCount; }

	/** ChangeState 중 Exit에서: 다음 상태 */
	EEnemyStateId GetNextStateId() const { return NextStateId; }

	UFUNCTION(BlueprintPure, Category = "AI")
	EEnemyStateId GetStateId() const { return CurrentStateId; }

	UFUNCTION(BlueprintPure, Category = "AI")
	float GetSuspicionRatio() const;

	void ChangeState(EEnemyStateId NewState);
	void StartInvestigate(const FVector& Location);

	/** 구버전 호환: 예전 플레이어 코드에서 호출하던 함수 */
	void OnDamageProcess(AActor* DamageCauser = nullptr);

	float GetStateTime() const { return StateTime; }
	FVector GetInvestigateLocation() const { return InvestigateLocation; }
	float GetPendingStaggerDuration() const { return PendingStaggerDuration; }

	// ---------- 상태 클래스용 접근자 ----------
	UEnemyNavigatorComponent* GetNavigator() const { return Navigator; }
	UEnemyPerceptionComponent* GetPerception() const { return Perception; }
	UEnemyAwarenessComponent* GetAwareness() const { return Awareness; }
	UEnemyStaggerComponent* GetStagger() const { return Stagger; }
	UEnemyWeaponComponent* GetWeapon() const { return Weapon; }
	UEnemyCombatPositionComponent* GetCombatPosition() const { return CombatPosition; }
	UPatrolRouteComponent* GetPatrolRoute() const { return PatrolRoute; }
	UAttackTokenSubsystem* GetTokens() const { return Tokens; }
	UCameraCorridorSubsystem* GetCorridor() const { return Corridor; }
	UShooterAIDriver* GetDriver() const { return Driver; }
	UEnemyCoverFinderComponent* GetCoverFinder() const { return CoverFinder; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void CreateStates();
	void AlertAllies();
	void DrawDebug() const;

	// 체력 알림(새 체력, 변화량, 쏜 쪽) → 피해일 때만 HandleDamaged
	void HandleHealthChanged(float NewHealth, float Delta, AActor* Instigator);
	void HandleDamaged(float Damage, AActor* Attacker);
	void HandleDied(AActor* Killer);
	void HandleFlinch(float Duration);
	void HandleStaggered(float Duration);

	TMap<EEnemyStateId, TUniquePtr<FEnemyState>> States;
	FEnemyState* CurrentState = nullptr;

	UPROPERTY(VisibleInstanceOnly, Category = "AI|Runtime")
	EEnemyStateId CurrentStateId = EEnemyStateId::Idle;

	float StateTime = 0.f;
	float PendingStaggerDuration = 0.f;
	FVector InvestigateLocation = FVector::ZeroVector;
	EEnemyStateId NextStateId = EEnemyStateId::Idle;
	ECoverPhase CoverPhase = ECoverPhase::None;
	int32 DamageCount = 0;

	UPROPERTY() TObjectPtr<UShooterAIDriver> Driver;
	UPROPERTY() TObjectPtr<UEnemyCoverFinderComponent> CoverFinder;

	UPROPERTY() TObjectPtr<UEnemyNavigatorComponent> Navigator;
	UPROPERTY() TObjectPtr<UEnemyPerceptionComponent> Perception;
	UPROPERTY() TObjectPtr<UEnemyAwarenessComponent> Awareness;
	UPROPERTY() TObjectPtr<UHealthComponent> Health;
	UPROPERTY() TObjectPtr<UEnemyStaggerComponent> Stagger;
	UPROPERTY() TObjectPtr<UEnemyWeaponComponent> Weapon;
	UPROPERTY() TObjectPtr<UEnemyCombatPositionComponent> CombatPosition;
	UPROPERTY() TObjectPtr<UPatrolRouteComponent> PatrolRoute;
	UPROPERTY() TObjectPtr<UAttackTokenSubsystem> Tokens;
	UPROPERTY() TObjectPtr<UCameraCorridorSubsystem> Corridor;
};