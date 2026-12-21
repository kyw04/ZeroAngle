#include "AI/EnemyStates.h"

#include "AI/AttackTokenSubsystem.h"
#include "AI/Enemy.h"
#include "AI/CameraCorridorSubsystem.h"
#include "AI/EnemyAIUtils.h"
#include "AI/EnemyAwarenessComponent.h"
#include "AI/EnemyCombatPositionComponent.h"
#include "AI/EnemyFSM.h"
#include "AI/EnemyNavigatorComponent.h"
#include "AI/EnemyPerceptionComponent.h"
#include "AI/EnemyStaggerComponent.h"
#include "AI/EnemyWeaponComponent.h"
#include "AI/PatrolRouteComponent.h"
#include "AI/ShooterAIDriver.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"

// 보이는 목표를 쏘기 좋은 거리에 있으면 자리를 지키며 쏜다. 0이면 예전처럼 3~6초마다·토큰이 바뀔 때마다 자리를 옮긴다
// (예전: 토큰을 5초 들고 반납 -> 11~16m로 물러남 -> 1.5초 뒤 다시 받음 -> 5~11m로 다가감, 이걸 반복하며 가다 서다·왔다 갔다 하고 걷는 동안 잘 안 쐈다)
static TAutoConsoleVariable<int32> CVarHoldVisiblePosition(TEXT("ai.HoldVisiblePosition"), 1,
	TEXT("1이면 목표가 보이고 거리가 적당하면 자리를 옮기지 않고 쏜다"));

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
	FSM.GetNavigator()->StopMove(TEXT("FIdleState::Enter"));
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
	// 걷던 중이면 멈추지 않는다: 멈췄다가 조금 뒤 조사하러 다시 출발해 갈까 말까 하는 것처럼 보였다.
	// 걸으며 그쪽을 본다 (보는 방향은 아래 SetFocus)
	if (!FSM.GetNavigator()->IsMoving())
		FSM.GetNavigator()->StopMove(TEXT("FSuspiciousState::Enter"));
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
	UE_LOG(LogTemp, Log, TEXT("[%s] 조사하러 감: 거리=%.0f 속도=%.0f"), *FSM.GetOwner()->GetName(),
		FVector::Dist2D(FSM.GetOwner()->GetActorLocation(), FSM.GetInvestigateLocation()), GetCautiousSpeed(FSM));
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
	FSM.GetNavigator()->StopMove(TEXT("FSearchState::BeginWait"));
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

	// 경직에서 돌아왔는데 아직 엄폐 중이면 숨기부터, 아니면 엄폐를 바로 찾는다
	SeenDamageCount = FSM.GetDamageCount();
	CoverSearchTimer = 0.f;
	OpenFallbackTimer = 0.f;
	const UShooterAIDriver* Driver = FSM.GetDriver();
	if (bHasSpot && Driver && Driver->IsInCover())
		SetPhase(FSM, ECoverPhase::Hide);
	else
		DropCover(FSM);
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

	// 오래 못 봄 → 예측 위치 조사 (엄폐로 가는 중엔 도착해서 내밀어 볼 때까지 기다린다)
	OpenFallbackTimer = FMath::Max(0.f, OpenFallbackTimer - DeltaTime);
	// 목표가 숨어도 바로 풀지 않는다: 마지막으로 본 뒤 LostTargetHold 동안은 마지막 위치를 겨누며 교전을 잇는다.
	// 교전은 보거나 맞아야 들어오므로 TimeSinceSeen은 늘 교전 시작 무렵부터 센다.
	const ECoverPhase CoverPhase = FSM.GetCoverPhase();
	const bool bCoverInTransit = CoverPhase == ECoverPhase::MoveToCover || CoverPhase == ECoverPhase::Attach || CoverPhase == ECoverPhase::Relocate;
	const bool bLostTrack = !Aw->CanSeeTarget() && Aw->GetTimeSinceSeen() >= LostTargetHold;
	if (bLostTrack && !bCoverInTransit && !bFlanking && OpenFallbackTimer <= 0.f)
	{
		FSM.StartInvestigate(Aw->PredictTargetLocation());
		return;
	}

	const FVector TargetLocation = Aw->GetLastKnownLocation();
	FSM.GetNavigator()->SetFocus(TargetLocation);

	UpdateToken(FSM, Target, DeltaTime);
	if (UpdateFlank(FSM, Target, DeltaTime))
	{
		UpdateAlertWalk(FSM, true);
		return;
	}
	if (UpdateCover(FSM, Target, DeltaTime))
	{
		UpdateAlertWalk(FSM, false);
		return;
	}
	UpdateAlertWalk(FSM, true);
	UpdatePosition(FSM, Target, TargetLocation, DeltaTime);
	UpdateFiring(FSM, TargetLocation);
}

void FCombatState::Exit(UEnemyFSM& FSM)
{
	if (bFlanking)
		EndFlank(FSM, FSM.GetAwareness()->GetTarget(), TEXT("교전 끝"));
	UpdateAlertWalk(FSM, false);
	FSM.GetWeapon()->StopFiring();
	if (UAttackTokenSubsystem* Tokens = FSM.GetTokens())
		Tokens->ReleaseAll(&FSM);
	bHasToken = false;

	FSM.GetCombatPosition()->ReleaseReservation();
	FSM.GetNavigator()->ClearFocus();

	// 경직은 잠깐이니 엄폐 자리를 들고 있는다
	if (FSM.GetNextStateId() != EEnemyStateId::Stagger)
		DropCover(FSM);
}

void FCombatState::SetPhase(UEnemyFSM& FSM, ECoverPhase Phase)
{
	PhaseTime = 0.f;
	UEnemyWeaponComponent* Weapon = FSM.GetWeapon();
	switch (Phase)
	{
	case ECoverPhase::Hide:
		HideTime = FMath::FRandRange(FSM.HideTimeMin, FSM.HideTimeMax) * (bHasToken ? 1.f : FSM.NoTokenHideMultiplier);
		Weapon->StopAll();	// 조준(무기가 켠 것 포함)을 바로 푼다
		break;
	case ECoverPhase::Peek:
		PeekReaction = FMath::FRandRange(FSM.PeekReactionMin, FSM.PeekReactionMax);
		PeekedTime = 0.f;
		WatchTime = FMath::FRandRange(WatchTimeMin, WatchTimeMax);
		SuppressTimer = FMath::FRandRange(0.8f, 1.5f);	// 감시 시작하고 조금 뒤 첫 제압
		RecheckTimer = 0.f;
		break;
	case ECoverPhase::Fire:
		BurstsAtFire = Weapon->GetBurstsDone();
		break;
	default:
		break;
	}
	FSM.SetCoverPhase(Phase);
}

void FCombatState::DropCover(UEnemyFSM& FSM)
{
	if (UEnemyCoverFinderComponent* Finder = FSM.GetCoverFinder())
		Finder->Release();
	if (bHasSpot)
	{
		if (UShooterAIDriver* Driver = FSM.GetDriver())
			Driver->SetAiming(false);
	}
	bHasSpot = false;
	PhaseTime = 0.f;
	FSM.SetCoverPhase(ECoverPhase::None);
}

bool FCombatState::TryTakeCover(UEnemyFSM& FSM, AActor* Target)
{
	UEnemyCoverFinderComponent* Finder = FSM.GetCoverFinder();
	UShooterAIDriver* Driver = FSM.GetDriver();
	FEnemyCoverSpot NewSpot;
	if (!Finder->FindCover(Target, NewSpot, bHasToken))
		return false;

	FSM.GetNavigator()->StopMove(TEXT("FCombatState::TryTakeCover"));
	FSM.GetWeapon()->StopAll();
	if (!Driver->EnterCoverAt(NewSpot.Info))
	{
		Finder->Release();
		return false;
	}
	{
		const FCoverSearchStats& St = Finder->GetLastStats();
		UE_LOG(LogTemp, Log, TEXT("[%s] 엄폐 고름(목표 %s 눈 %s): 이동=%.0f 서는곳=%s 벽점=%s 법선=%s 높음=%d 점수=%.0f | 샘플=%d 벽=%d 끝없음=%d 끝가까움=%d 실패=%d 안숨김=%d 안보임=%d 목표벽=%d 후보=%d"),
			*FSM.GetOwner()->GetName(), *GetNameSafe(Target), *Target->GetActorLocation().ToCompactString(), FVector::Dist2D(FSM.GetOwner()->GetActorLocation(), NewSpot.StandPoint), *NewSpot.StandPoint.ToCompactString(), *NewSpot.Info.WallPoint.ToCompactString(), *NewSpot.Info.WallNormal.ToCompactString(),
			NewSpot.bHigh ? 1 : 0, NewSpot.Score, St.Samples, St.Walls, St.NoEdge, St.NearEnd, St.Failed, St.NotHidden, St.NoPeek, St.TargetWall, St.Candidates);
	}
	Spot = NewSpot;
	bHasSpot = true;
	bSpotHides = bSpotPeekOpen = true;
	RecheckTimer = FSM.CoverRecheckInterval;
	SetPhase(FSM, ECoverPhase::MoveToCover);
	return true;
}

bool FCombatState::UpdateCover(UEnemyFSM& FSM, AActor* Target, float DeltaTime)
{
	UShooterAIDriver* Driver = FSM.GetDriver();
	UEnemyCoverFinderComponent* Finder = FSM.GetCoverFinder();
	if (!FSM.bUseCover || !Driver || !Finder)
		return false;
	UEnemyWeaponComponent* Weapon = FSM.GetWeapon();

	const bool bHit = FSM.GetDamageCount() != SeenDamageCount;
	SeenDamageCount = FSM.GetDamageCount();
	PhaseTime += DeltaTime;

	ECoverPhase Phase = FSM.GetCoverPhase();
	if (Phase == ECoverPhase::None)
	{
		CoverSearchTimer -= DeltaTime;
		if (CoverSearchTimer > 0.f)
			return false;
		CoverSearchTimer = FSM.CoverSearchInterval;
		return TryTakeCover(FSM, Target);
	}
	if (Phase == ECoverPhase::Relocate)
	{
		if (TryTakeCover(FSM, Target))
			return true;
		// 갈 엄폐가 없다 → 열린 사격 위치로 (바로 자리 다시 잡기). 숨어 있느라 기억이 끝났어도 잠깐은 교전을 이어 간다
		DropCover(FSM);
		CoverSearchTimer = FSM.CoverSearchInterval;
		RepositionTimer = 0.f;
		OpenFallbackTimer = OpenFallbackGrace;
		return false;
	}

	RecheckTimer -= DeltaTime;
	if (RecheckTimer <= 0.f || bHit)
	{
		RecheckTimer = FSM.CoverRecheckInterval;
		Finder->EvaluateSpot(Target, Spot, bSpotHides, bSpotPeekOpen);
	}

	// 내밀기 반응 시간은 몸이 실제로 조준 자세(내민 자세)에 들어간 뒤부터 센다
	const UShooterWeaponComponent* BodyWeapon = FSM.GetOwner()->FindComponentByClass<UShooterWeaponComponent>();
	const bool bBodyAimed = BodyWeapon && BodyWeapon->GetAimState() != EAimState::None;
	if (Phase == ECoverPhase::Peek && bBodyAimed)
		PeekedTime += DeltaTime;

	FCoverPhaseInput In;
	In.Current = Phase;
	In.PhaseTime = Phase == ECoverPhase::Peek ? PeekedTime : PhaseTime;
	In.HideTime = HideTime;
	In.PeekReaction = PeekReaction;
	In.bArrived = !Driver->IsMoving();
	In.bInCover = Driver->IsInCover();
	In.bMoveFailed = Driver->MoveFailed() || (!Driver->IsEnteringCover() && !In.bInCover);
	In.bTookHit = bHit;
	In.bMagEmpty = Weapon->IsMagEmpty();
	In.bReloading = Weapon->IsReloading();
	In.bCoverStillHides = bSpotHides;
	In.bTargetVisibleFromPeek = bSpotPeekOpen;
	if (Phase == ECoverPhase::Peek)
	{
		// 내민 뒤엔 실제 시야로 판단한다 (자리 계산으로는 열려도 머리가 덜 나가 모서리에 걸릴 수 있다)
		const bool bSees = FSM.GetAwareness()->CanSeeTarget();
		In.bTargetVisibleFromPeek = bSees;
		if (!bSees && bSpotPeekOpen && PeekedTime < PeekReaction + PeekSightGrace)
			In.PhaseTime = 0.f;	// 시야가 갱신되길 조금 기다린다
	}
	In.bBurstDone = Weapon->GetBurstsDone() != BurstsAtFire;
	In.bHasToken = bHasToken;
	// 우리 엄폐는 괜찮은데 내민 곳에서 목표가 가려졌다 = 목표가 숨었다 (자리 탓 아님) → 감시
	In.bTargetHiding = bSpotHides && !bSpotPeekOpen;
	In.WatchTime = WatchTime;
	ECoverPhase Next = FShooterAIMath::NextCoverPhase(In);
	// 여기서는 내밀 수가 없다 (높은 엄폐 끝으로 인정 안 됨 등): 다른 곳으로
	if (Next == ECoverPhase::Peek && Phase == ECoverPhase::Peek && !bBodyAimed && PhaseTime > PeekStartTimeout)
	{
		Next = ECoverPhase::Relocate;
		In.bMoveFailed = true;	// 아래에서 실패 자리로 기억
	}
	if (Next != Phase)
	{
		UE_LOG(LogTemp, Log, TEXT("[%s] 엄폐 단계 %d->%d: 엄폐중=%d 가림=%d 내밀면보임=%d 길실패=%d 맞음=%d 탄0=%d 장전=%d 점사끝=%d 단계시간=%.2f"), *FSM.GetOwner()->GetName(),
			(int32)Phase, (int32)Next, In.bInCover ? 1 : 0, In.bCoverStillHides ? 1 : 0, In.bTargetVisibleFromPeek ? 1 : 0, In.bMoveFailed ? 1 : 0,
			In.bTookHit ? 1 : 0, In.bMagEmpty ? 1 : 0, In.bReloading ? 1 : 0, In.bBurstDone ? 1 : 0, PhaseTime);
		// 못 갔거나 붙었다 풀린 자리는 한동안 다시 고르지 않는다
		if (Next == ECoverPhase::Relocate && (In.bMoveFailed || !In.bInCover || Phase == ECoverPhase::Peek))
			Finder->MarkFailed(Spot.StandPoint);
		SetPhase(FSM, Next);
		Phase = Next;
	}

	switch (Phase)
	{
	case ECoverPhase::Peek:
	{
		Driver->SetAiming(true);
		// 감시 중(반응 시간 지나도 안 보임) 토큰 있는 적은 가끔 숨은 곳에 점사한다
		const bool bWatching = bBodyAimed && PeekedTime >= PeekReaction && !FSM.GetAwareness()->CanSeeTarget() && In.bTargetHiding;
		if (bWatching && bHasToken && !IsSuppressed(FSM))
		{
			if (Weapon->IsSuppressingAtPoint())
			{
				if (Weapon->GetBurstsDone() != BurstsAtSuppress)
				{
					Weapon->StopFiring();
					SuppressTimer = FMath::FRandRange(SuppressIntervalMin, SuppressIntervalMax);
				}
			}
			else if ((SuppressTimer -= DeltaTime) <= 0.f)
			{
				BurstsAtSuppress = Weapon->GetBurstsDone();
				const AActor* T = Target;
				Weapon->StartSuppressingAt(FSM.GetAwareness()->GetLastKnownLocation() + FVector(0.f, 0.f, T ? T->GetSimpleCollisionHalfHeight() * 0.3f : 0.f));
				UE_LOG(LogTemp, Log, TEXT("[%s] 제압 사격"), *FSM.GetOwner()->GetName());
			}
		}
		else
		{
			Weapon->StopFiring();
		}
		// 높은 엄폐에서 몸이 끝으로 인정되지 않아 내밀지 못하면 (붙으며 안쪽으로 밀렸을 때) 벽을 따라 끝 쪽으로 조금 간다
		if (!bBodyAimed)
		{
			const FVector ToPeek = (Spot.PeekPoint - Spot.StandPoint).GetSafeNormal2D();
			const float Gone = FVector::DotProduct(FSM.GetOwner()->GetActorLocation() - Spot.StandPoint, ToPeek);
			if (!ToPeek.IsNearlyZero() && Gone < PeekSlideMax)
				Driver->SlideInCover(ToPeek);
		}
		break;
	}
	case ECoverPhase::Fire:
		Driver->SetAiming(true);
		if (IsSuppressed(FSM))
			Weapon->StopFiring();
		else
			Weapon->StartFiring(!bHasToken);
		break;
	case ECoverPhase::Hide:
		Driver->SetAiming(false);
		Weapon->StopFiring();
		break;
	default:
		Weapon->StopFiring();
		break;
	}
	return true;
}

void FCombatState::UpdateAlertWalk(UEnemyFSM& FSM, bool bOpen)
{
	// 엄폐 밖(열린 자리·측면)에선 보이든 안 보이든 총을 든 채 목표 쪽을 겨누고 움직인다 (몸은 목표를 보며 옆·뒷걸음).
	// 조준을 켰다 껐다 하면 이동 DB가 스트레이프↔일반으로 바뀌어 돌아서 출발하는 클립이 나왔다 끊겼다 한다.
	// 엄폐로 가는 중·엄폐 단계에선 엄폐 쪽이 조준을 정한다.
	if (UShooterAIDriver* Driver = FSM.GetDriver())
		Driver->SetAimHold(bOpen);
	// 안 보이면 경계하며 걷는다
	const bool bAlert = bOpen && !FSM.GetAwareness()->CanSeeTarget();
	if (bAlert == bAlertAiming)
		return;
	bAlertAiming = bAlert;
	FSM.GetNavigator()->SetSpeed(bAlert ? AlertWalkSpeed : FSM.CombatSpeed);
}

bool FCombatState::UpdateFlank(UEnemyFSM& FSM, AActor* Target, float DeltaTime)
{
	UAttackTokenSubsystem* Tokens = FSM.GetTokens();
	UEnemyNavigatorComponent* Nav = FSM.GetNavigator();
	const UEnemyAwarenessComponent* Aw = FSM.GetAwareness();
	if (!Tokens || !Nav)
		return false;
	const bool bCanSee = Aw->CanSeeTarget();

	if (bFlanking)
	{
		FlankTime += DeltaTime;
		if (bCanSee)
			EndFlank(FSM, Target, TEXT("보임"));
		else if (Nav->HasArrived())
			EndFlank(FSM, Target, TEXT("도착"));
		else if (Nav->MoveFailed())
			EndFlank(FSM, Target, TEXT("길 실패"));
		else if (FlankTime > FlankMaxTime)
			EndFlank(FSM, Target, TEXT("시간 초과"));
		else
		{
			FSM.GetWeapon()->StopFiring();
			return true;
		}
		return false;
	}

	// 엄폐로 가는 중엔 시작하지 않는다
	const ECoverPhase Phase = FSM.GetCoverPhase();
	if (Phase == ECoverPhase::MoveToCover || Phase == ECoverPhase::Attach)
		return false;
	if (!FShooterAIMath::ShouldFlank(Aw->GetTimeSinceSeen(), FlankAfter, Tokens->IsFlankFree(Target), bCanSee))
		return false;
	if (!Tokens->TryClaimFlank(Target, &FSM))
		return false;

	// 목표가 보이는 사격 위치(목표 시야 필수) = 숨은 엄폐물의 옆이나 뒤
	FVector Dest;
	if (!FSM.GetCombatPosition()->FindPosition(Target, true, Dest))
	{
		Tokens->ReleaseFlank(Target, &FSM, FlankCooldown * 0.5f);
		return false;
	}
	FSM.GetWeapon()->StopAll();
	if (UShooterAIDriver* Driver = FSM.GetDriver())
		Driver->LeaveCover();
	DropCover(FSM);
	Nav->SetSpeed(FSM.CombatSpeed);
	Nav->MoveTo(Dest, 50.f);
	bFlanking = true;
	FlankTime = 0.f;
	UE_LOG(LogTemp, Log, TEXT("[%s] 측면 돌기 시작: 못 본 지 %.1f초 이동=%.0f 목표까지 %.0f"), *FSM.GetOwner()->GetName(), Aw->GetTimeSinceSeen(),
		FVector::Dist2D(FSM.GetOwner()->GetActorLocation(), Dest), FVector::Dist2D(Dest, Target->GetActorLocation()));
	return true;
}

void FCombatState::EndFlank(UEnemyFSM& FSM, AActor* Target, const TCHAR* Why)
{
	bFlanking = false;
	if (UAttackTokenSubsystem* Tokens = FSM.GetTokens())
		Tokens->ReleaseFlank(Target, &FSM, FlankCooldown);
	CoverSearchTimer = 0.f;	// 도착하면 거기서 엄폐를 바로 찾는다
	RepositionTimer = 0.5f;
	UE_LOG(LogTemp, Log, TEXT("[%s] 측면 돌기 끝(%s) %.1f초"), *FSM.GetOwner()->GetName(), Why, FlankTime);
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
			if (CVarHoldVisiblePosition.GetValueOnGameThread() == 0)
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
		if (CVarHoldVisiblePosition.GetValueOnGameThread() == 0)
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

	// 안 보여서 멈춰 있으면 잠깐 둘러보고 옮긴다 (카메라를 막고 있으면 바로)
	const float ForceDelay = bCanSee ? 0.5f : FMath::FRandRange(AlertPauseMin, AlertPauseMax);
	if (bForce && RepositionTimer > ForceDelay)
		RepositionTimer = ForceDelay;

	RepositionTimer -= DeltaTime;
	if (RepositionTimer > 0.f)
		return;

	RepositionTimer = FMath::FRandRange(FSM.RepositionIntervalMin, FSM.RepositionIntervalMax);

	FVector Destination;
	const FVector Me = FSM.GetOwner()->GetActorLocation();
	// 보이고, 거리가 쏘기 좋은 범위(공격 거리 최소의 0.8배 ~ 대기 거리 최대)면 그 자리에서 쏜다
	if (CVarHoldVisiblePosition.GetValueOnGameThread() != 0 && bCanSee && !bForce)
	{
		const UEnemyCombatPositionComponent* Pos = FSM.GetCombatPosition();
		const float D = FVector::Dist2D(Me, TargetLocation);
		if (D >= Pos->AttackRangeMin * 0.8f && D <= Pos->WaitRangeMax)
			return;
	}
	if (FSM.GetCombatPosition()->FindPosition(Target, bHasToken, Destination))
	{
		Nav->MoveTo(Destination, 50.f);
		UE_LOG(LogTemp, Log, TEXT("[%s] 자리 옮김: 목표까지 %.0f -> %.0f 이동=%.0f 토큰=%d 보임=%d 강제=%d"), *FSM.GetOwner()->GetName(),
			FVector::Dist2D(Me, TargetLocation), FVector::Dist2D(Destination, TargetLocation), FVector::Dist2D(Me, Destination), bHasToken ? 1 : 0, bCanSee ? 1 : 0, bForce ? 1 : 0);
	}
	else if (!bCanSee && FVector::Dist2D(Me, TargetLocation) > FSM.ChaseAcceptRadius)
	{
		// 사격 위치가 없으면 추격. 이미 추격 도착 거리 안이면 다시 걸지 않는다:
		// 걸어도 바로 도착 처리돼 멈추고, 1~2초마다 다시 걸면서 출발했다 멈췄다를 반복한다 (경계하며 제자리에서 기다림)
		Nav->MoveTo(TargetLocation, FSM.ChaseAcceptRadius);
		UE_LOG(LogTemp, Log, TEXT("[%s] 추격(사격 위치 없음): 목표까지 %.0f 토큰=%d"), *FSM.GetOwner()->GetName(), FVector::Dist2D(Me, TargetLocation), bHasToken ? 1 : 0);
	}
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
	FSM.GetNavigator()->StopMove(TEXT("FStaggerState::Enter"));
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

	FSM.GetNavigator()->StopMove(TEXT("FDeadState::Enter"));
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