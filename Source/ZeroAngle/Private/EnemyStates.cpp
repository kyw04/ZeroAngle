#include "EnemyStates.h"

#include "AttackTokenSubsystem.h"
#include "Enemy.h"
#include "CameraCorridorSubsystem.h"
#include "EnemyAIUtils.h"
#include "EnemyAwarenessComponent.h"
#include "EnemyCombatPositionComponent.h"
#include "EnemyFSM.h"
#include "EnemyNavigatorComponent.h"
#include "EnemyPerceptionComponent.h"
#include "EnemyStaggerComponent.h"
#include "EnemyWeaponComponent.h"
#include "PatrolRouteComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/CharacterMovementComponent.h"

// =====================================================================
// 공통
// =====================================================================

bool FNonCombatState::TryEnterCombat(UEnemyFSM& FSM) const
{
	if (!FSM.GetAwareness()->IsTargetConfirmed())
		return false;

	FSM.ChangeState(EEnemyStateId::Combat);
	return true;
}

bool FNonCombatState::TryBecomeSuspicious(UEnemyFSM& FSM) const
{
	const UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	if (Aw->GetSuspicion() < Aw->SuspiciousThreshold)
		return false;

	FSM.ChangeState(EEnemyStateId::Suspicious);
	return true;
}

bool FNonCombatState::TryReinvestigate(UEnemyFSM& FSM, const FVector& CurrentFocus) const
{
	UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	if (!Aw->ConsumeNewStimulus())
		return false;
	if (Aw->GetSuspicion() < Aw->InvestigateThreshold)
		return false;
	if (FVector::Dist2D(Aw->GetStimulusLocation(), CurrentFocus) < FSM.ReinvestigateDistance)
		return false;

	FSM.StartInvestigate(Aw->GetStimulusLocation());
	return true;
}

static float GetCautiousSpeed(const UEnemyFSM& FSM)
{
	return FSM.GetAwareness()->IsAlerted() ? FSM.AlertedSpeed : FSM.InvestigateSpeed;
}

// =====================================================================
// Idle
// =====================================================================

void FIdleState::Enter(UEnemyFSM& FSM)
{
	FSM.GetNavigator()->StopMove();
	FSM.GetNavigator()->SetSpeed(FSM.PatrolSpeed);
}

void FIdleState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	if (TryEnterCombat(FSM) || TryBecomeSuspicious(FSM))
		return;

	if (FSM.GetStateTime() >= FSM.IdleDelay)
		FSM.ChangeState(EEnemyStateId::Patrol);
}

// =====================================================================
// Patrol
// =====================================================================

void FPatrolState::Enter(UEnemyFSM& FSM)
{
	bWaiting = false;
	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	UPatrolRouteComponent* Route = FSM.GetPatrolRoute();

	Nav->ClearFocus();
	Nav->SetSpeed(FSM.GetAwareness()->IsAlerted() ? FSM.InvestigateSpeed : FSM.PatrolSpeed);
	Nav->MoveTo(Route->GetCurrentDestination(), Route->AcceptRadius);
}

void FPatrolState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	if (TryEnterCombat(FSM) || TryBecomeSuspicious(FSM))
		return;

	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	UPatrolRouteComponent* Route = FSM.GetPatrolRoute();

	if (bWaiting)
	{
		WaitTimer -= DeltaTime;
		if (WaitTimer <= 0.f)
		{
			bWaiting = false;
			Nav->StopLookAround();
			Route->Advance();
			Nav->MoveTo(Route->GetCurrentDestination(), Route->AcceptRadius);
		}
		return;
	}

	// 도착(또는 길 없음) → 잠시 서서 둘러봄
	if (Nav->HasArrived() || Nav->MoveFailed())
	{
		bWaiting = true;
		WaitTimer = Route->GetRandomWaitTime();
		Nav->StartLookAround();
	}
}

void FPatrolState::Exit(UEnemyFSM& FSM)
{
	FSM.GetNavigator()->StopLookAround();
}

// =====================================================================
// Suspicious: "방금 뭐지?"
// =====================================================================

void FSuspiciousState::Enter(UEnemyFSM& FSM)
{
	FSM.GetNavigator()->StopMove();
	FSM.GetNavigator()->SetFocus(FSM.GetAwareness()->GetStimulusLocation());
}

void FSuspiciousState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	FSM.GetNavigator()->SetFocus(Aw->GetStimulusLocation());	// 정면으로 보면 발견 속도도 올라감

	if (TryEnterCombat(FSM))
		return;

	if (FSM.GetStateTime() >= FSM.SuspiciousReactionTime && Aw->GetSuspicion() >= Aw->InvestigateThreshold)
	{
		FSM.StartInvestigate(Aw->GetStimulusLocation());
		return;
	}

	// "기분 탓인가"
	if (Aw->GetSuspicion() < Aw->SuspiciousThreshold * 0.5f)
		FSM.ChangeState(EEnemyStateId::Return);
}

void FSuspiciousState::Exit(UEnemyFSM& FSM)
{
	FSM.GetNavigator()->ClearFocus();
}

// =====================================================================
// Investigate
// =====================================================================

void FInvestigateState::Enter(UEnemyFSM& FSM)
{
	FSM.GetAwareness()->ConsumeNewStimulus();	// 이전 자극 플래그 정리

	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	Nav->ClearFocus();
	Nav->SetSpeed(GetCautiousSpeed(FSM));
	Nav->MoveTo(FSM.GetInvestigateLocation(), 80.f);
}

void FInvestigateState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	if (TryEnterCombat(FSM) || TryReinvestigate(FSM, FSM.GetInvestigateLocation()))
		return;

	const UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	if (Nav->HasArrived() || Nav->MoveFailed() || FSM.GetStateTime() > FSM.InvestigateTimeout)
		FSM.ChangeState(EEnemyStateId::Search);
}

// =====================================================================
// Search
// =====================================================================

void FSearchState::Enter(UEnemyFSM& FSM)
{
	FSM.GetAwareness()->ConsumeNewStimulus();
	FSM.GetNavigator()->SetSpeed(GetCautiousSpeed(FSM));
	BeginWait(FSM);	// 도착하면 먼저 제자리에서 둘러봄
}

void FSearchState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	if (TryEnterCombat(FSM) || TryReinvestigate(FSM, FSM.GetInvestigateLocation()))
		return;

	UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	if (FSM.GetStateTime() >= FSM.SearchDuration)
	{
		Aw->ClampSuspicion(Aw->SuspiciousThreshold * 0.5f);
		FSM.ChangeState(EEnemyStateId::Return);
		return;
	}

	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	if (bWaiting)
	{
		WaitTimer -= DeltaTime;
		if (WaitTimer <= 0.f)
		{
			bWaiting = false;
			Nav->StopLookAround();
			MoveToNextPoint(FSM);
		}
		return;
	}

	if (Nav->HasArrived() || Nav->MoveFailed())
		BeginWait(FSM);
}

void FSearchState::Exit(UEnemyFSM& FSM)
{
	FSM.GetNavigator()->StopLookAround();
}

void FSearchState::BeginWait(UEnemyFSM& FSM)
{
	bWaiting = true;
	WaitTimer = FSM.SearchPointWaitTime;
	FSM.GetNavigator()->StopMove();
	FSM.GetNavigator()->StartLookAround();
}

void FSearchState::MoveToNextPoint(UEnemyFSM& FSM) const
{
	const UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	FVector Center = FSM.GetInvestigateLocation();

	// 경계 중이면 대상이 도망가던 방향 쪽을 더 수색
	if (Aw->IsAlerted())
	{
		const FVector Vel = Aw->GetLastKnownVelocity();
		const FVector Dir = FVector(Vel.X, Vel.Y, 0.f).GetSafeNormal();
		Center = EnemyAI::ProjectToNavOrSelf(&FSM, Center + Dir * FSM.SearchRadius * 0.5f);
	}

	FVector Point;
	if (!EnemyAI::RandomReachablePoint(&FSM, Center, FSM.SearchRadius, Point))
		Point = FSM.GetInvestigateLocation();

	FSM.GetNavigator()->MoveTo(FSM.GetPatrolRoute()->ClampToLeash(Point), 50.f);
}

// =====================================================================
// Return
// =====================================================================

void FReturnState::Enter(UEnemyFSM& FSM)
{
	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	UPatrolRouteComponent* Route = FSM.GetPatrolRoute();

	Nav->ClearFocus();
	Nav->SetSpeed(FSM.GetAwareness()->IsAlerted() ? FSM.InvestigateSpeed : FSM.PatrolSpeed);
	Route->SnapToNearest(FSM.GetOwner()->GetActorLocation());
	Nav->MoveTo(Route->GetCurrentDestination(), Route->AcceptRadius);
}

void FReturnState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	if (TryEnterCombat(FSM) || TryBecomeSuspicious(FSM))
		return;

	const UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	if (Nav->HasArrived() || Nav->MoveFailed())
		FSM.ChangeState(EEnemyStateId::Patrol);
}

// =====================================================================
// Combat
// =====================================================================

void FCombatState::Enter(UEnemyFSM& FSM)
{
	bHasToken = false;
	TokenRetryTimer = 0.f;
	TokenHeldTime = 0.f;
	RepositionTimer = 0.f;

	FSM.GetNavigator()->SetSpeed(FSM.CombatSpeed);
	FSM.GetWeapon()->SetTarget(FSM.GetAwareness()->GetTarget());
}

void FCombatState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	AActor* Target = Aw->GetTarget();
	if (!Target)
	{
		FSM.ChangeState(EEnemyStateId::Return);
		return;
	}

	// 시야도 잃고 단기 기억도 끝남 → 예측 위치 조사
	if (!Aw->HasFreshTargetInfo())
	{
		FSM.StartInvestigate(Aw->PredictTargetLocation());
		return;
	}

	const FVector TargetLocation = Aw->GetLastKnownLocation();
	FSM.GetNavigator()->SetFocus(TargetLocation);

	UpdateToken(FSM, Target, DeltaTime);
	UpdatePosition(FSM, Target, TargetLocation, DeltaTime);
	UpdateFiring(FSM, TargetLocation);
}

void FCombatState::Exit(UEnemyFSM& FSM)
{
	FSM.GetWeapon()->StopFiring();
	if (UAttackTokenSubsystem* Tokens = FSM.GetTokens())
		Tokens->ReleaseAll(&FSM);
	bHasToken = false;

	FSM.GetCombatPosition()->ReleaseReservation();
	FSM.GetNavigator()->ClearFocus();
}

bool FCombatState::IsSuppressed(const UEnemyFSM& FSM) const
{
	const UEnemyStaggerComponent* Stagger = FSM.GetStagger();
	return Stagger && Stagger->GetSuppression() >= FSM.SuppressedThreshold;
}

void FCombatState::UpdateToken(UEnemyFSM& FSM, AActor* Target, float DeltaTime)
{
	UAttackTokenSubsystem* Tokens = FSM.GetTokens();
	if (!Tokens)
	{
		bHasToken = true;	// 서브시스템 없으면 제한 없음
		return;
	}

	const bool bSuppressed = IsSuppressed(FSM);

	if (bHasToken)
	{
		TokenHeldTime += DeltaTime;

		// 오래 들고 있었거나 저지력에 눌림 → 반납하고 다른 적에게 차례
		if (TokenHeldTime >= FSM.MaxTokenHoldTime || bSuppressed || !Tokens->HasToken(Target, &FSM))
		{
			Tokens->Release(Target, &FSM, FSM.TokenCooldown);
			bHasToken = false;
			RepositionTimer = 0.f;	// 뒤로 빠짐
		}
		return;
	}

	TokenRetryTimer -= DeltaTime;
	if (TokenRetryTimer > 0.f || bSuppressed)
		return;

	TokenRetryTimer = 0.3f;
	if (Tokens->TryAcquire(Target, &FSM))
	{
		bHasToken = true;
		TokenHeldTime = 0.f;
		RepositionTimer = 0.f;	// 공격 거리로 전진
	}
}

void FCombatState::UpdatePosition(UEnemyFSM& FSM, AActor* Target, const FVector& TargetLocation, float DeltaTime)
{
	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	const bool bCanSee = FSM.GetAwareness()->CanSeeTarget();

	// 즉시 재배치가 필요한 상황: 카메라 앞을 막고 서 있음 / 안 보이는데 멈춰 있음
	bool bForce = !bCanSee && !Nav->IsMoving();
	if (const UCameraCorridorSubsystem* Corridor = FSM.GetCorridor())
		bForce |= !Nav->IsMoving() && Corridor->IsPointInCorridor(FSM.GetOwner()->GetActorLocation());

	if (bForce && RepositionTimer > 0.5f)
		RepositionTimer = 0.5f;

	RepositionTimer -= DeltaTime;
	if (RepositionTimer > 0.f)
		return;

	RepositionTimer = FMath::FRandRange(FSM.RepositionIntervalMin, FSM.RepositionIntervalMax);

	FVector Destination;
	if (FSM.GetCombatPosition()->FindPosition(Target, bHasToken, Destination))
		Nav->MoveTo(Destination, 50.f);
	else if (!bCanSee)
		Nav->MoveTo(TargetLocation, FSM.ChaseAcceptRadius);	// 사격 위치가 없으면 추격
}

void FCombatState::UpdateFiring(UEnemyFSM& FSM, const FVector& TargetLocation)
{
	UEnemyWeaponComponent* Weapon = FSM.GetWeapon();
	const UEnemyStaggerComponent* Stagger = FSM.GetStagger();

	const bool bAllowed = bHasToken || FSM.bSuppressiveFireWithoutToken;
	const bool bCanShoot = bAllowed
		&& !IsSuppressed(FSM)
		&& !(Stagger && Stagger->IsStaggered())
		&& FSM.GetAwareness()->CanSeeTarget()
		&& FSM.GetNavigator()->IsFacing(TargetLocation, 20.f)
		&& Weapon->HasClearShot();

	if (bCanShoot)
		Weapon->StartFiring(!bHasToken);	// 토큰 없으면 견제 사격(일부러 빗나감)
	else
		Weapon->StopFiring();
}

// =====================================================================
// Stagger
// =====================================================================

void FStaggerState::Enter(UEnemyFSM& FSM)
{
	FSM.GetNavigator()->StopMove();
	FSM.GetWeapon()->StopAll();	// 경직 중엔 조준(팔 뻗기)도 푼다
}

void FStaggerState::Tick(UEnemyFSM& FSM, float DeltaTime)
{
	if (FSM.GetStateTime() >= FSM.GetPendingStaggerDuration())
		FSM.ChangeState(EEnemyStateId::Combat);
}

// =====================================================================
// Dead
// =====================================================================

void FDeadState::Enter(UEnemyFSM& FSM)
{
	AActor* OwnerActor = FSM.GetOwner();

	FSM.GetNavigator()->StopMove();
	FSM.GetNavigator()->ClearFocus();
	FSM.GetWeapon()->StopAll();
	FSM.GetWeapon()->SetComponentTickEnabled(false);
	FSM.GetPerception()->SetPerceptionEnabled(false);
	FSM.GetCombatPosition()->ReleaseReservation();

	if (UAttackTokenSubsystem* Tokens = FSM.GetTokens())
		Tokens->ReleaseAll(&FSM);

	// 몸 정리(엄폐 해제·장전 취소·래그돌·캡슐 충돌 끔)는 몸 쪽이 한다
	if (AEnemy* Enemy = Cast<AEnemy>(OwnerActor))
		Enemy->OnDied();
	else if (UCharacterMovementComponent* Movement = OwnerActor->FindComponentByClass<UCharacterMovementComponent>())
		Movement->DisableMovement();
	OwnerActor->SetLifeSpan(FSM.DeadLifeSpan);
}