#pragma once

#include "CoreMinimal.h"
#include "EnemyAITypes.h"
#include "EnemyCoverFinderComponent.h"
#include "ShooterAIMath.h"

class UEnemyFSM;
class AActor;

/**
 * 상태 베이스 (상태 패턴).
 * 새 상태 추가 = 이 클래스 상속 + UEnemyFSM::CreateStates() 에 한 줄 등록 (OCP)
 */
class ZEROANGLE_API FEnemyState
{
public:
	virtual ~FEnemyState() = default;

	virtual EEnemyStateId GetId() const = 0;
	virtual bool IsCombat() const { return false; }

	virtual void Enter(UEnemyFSM& FSM) {}
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) {}
	virtual void Exit(UEnemyFSM& FSM) {}
};

/** 비전투 상태 공통 반응 */
class ZEROANGLE_API FNonCombatState : public FEnemyState
{
protected:
	bool TryEnterCombat(UEnemyFSM& FSM) const;
	bool TryBecomeSuspicious(UEnemyFSM& FSM) const;
	/** 조사/수색 중 다른 곳에서 새 자극 → 재조사 */
	bool TryReinvestigate(UEnemyFSM& FSM, const FVector& CurrentFocus) const;
};

class FIdleState final : public FNonCombatState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Idle; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
};

class FPatrolState final : public FNonCombatState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Patrol; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
	virtual void Exit(UEnemyFSM& FSM) override;

private:
	bool bWaiting = false;
	float WaitTimer = 0.f;
};

class FSuspiciousState final : public FNonCombatState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Suspicious; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
	virtual void Exit(UEnemyFSM& FSM) override;
};

class FInvestigateState final : public FNonCombatState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Investigate; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
};

class FSearchState final : public FNonCombatState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Search; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
	virtual void Exit(UEnemyFSM& FSM) override;

private:
	void BeginWait(UEnemyFSM& FSM);
	void MoveToNextPoint(UEnemyFSM& FSM) const;

	bool bWaiting = false;
	float WaitTimer = 0.f;
};

class FReturnState final : public FNonCombatState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Return; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
};

/** 교전: 토큰 관리 + 사격 위치 + 사격 */
class FCombatState final : public FEnemyState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Combat; }
	virtual bool IsCombat() const override { return true; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
	virtual void Exit(UEnemyFSM& FSM) override;

private:
	bool IsSuppressed(const UEnemyFSM& FSM) const;
	void UpdateToken(UEnemyFSM& FSM, AActor* Target, float DeltaTime);
	void UpdatePosition(UEnemyFSM& FSM, AActor* Target, const FVector& TargetLocation, float DeltaTime);
	void UpdateFiring(UEnemyFSM& FSM, const FVector& TargetLocation);

	// 엄폐 단계를 돌린다. 엄폐를 쓰는 중이면 true (그러면 열린 사격 위치·사격은 건너뜀)
	bool UpdateCover(UEnemyFSM& FSM, AActor* Target, float DeltaTime);
	bool TryTakeCover(UEnemyFSM& FSM, AActor* Target);
	void SetPhase(UEnemyFSM& FSM, ECoverPhase Phase);
	void DropCover(UEnemyFSM& FSM);
	static constexpr float PeekSightGrace = 0.5f;
	// 내밀기를 시작하고 이 시간 안에 몸이 조준 자세에 못 들어가면 이 엄폐를 버린다
	static constexpr float PeekStartTimeout = 1.5f;
	// 내밀지 못할 때 서는 곳에서 끝 쪽으로 이만큼까지는 벽을 따라 간다
	static constexpr float PeekSlideMax = 20.f;
	float PeekedTime = 0.f;
	// 엄폐를 버리고 열린 사격 위치로 바꾼 직후, 목표를 다시 볼 때까지 교전을 이어 가는 시간
	static constexpr float OpenFallbackGrace = 2.0f;
	float OpenFallbackTimer = 0.f;
	// 목표를 마지막으로 본 뒤 이 시간까지는 숨어 있어도 교전을 이어 간다 (마지막 위치를 겨누며 기다림·엄폐 유지)
	static constexpr float LostTargetHold = 8.0f;

	FEnemyCoverSpot Spot;
	bool bHasSpot = false;
	float PhaseTime = 0.f;
	float HideTime = 1.5f;
	float PeekReaction = 0.3f;
	float RecheckTimer = 0.f;
	float CoverSearchTimer = 0.f;
	bool bSpotHides = true;
	bool bSpotPeekOpen = true;
	int32 SeenDamageCount = 0;
	int32 BurstsAtFire = 0;

	bool bHasToken = false;
	float TokenRetryTimer = 0.f;
	float TokenHeldTime = 0.f;
	float RepositionTimer = 0.f;
};

class FStaggerState final : public FEnemyState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Stagger; }
	virtual bool IsCombat() const override { return true; }
	virtual void Enter(UEnemyFSM& FSM) override;
	virtual void Tick(UEnemyFSM& FSM, float DeltaTime) override;
};

class FDeadState final : public FEnemyState
{
public:
	virtual EEnemyStateId GetId() const override { return EEnemyStateId::Dead; }
	virtual void Enter(UEnemyFSM& FSM) override;
};