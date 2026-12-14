#pragma once

#include "CoreMinimal.h"
#include "EnemyAITypes.h"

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