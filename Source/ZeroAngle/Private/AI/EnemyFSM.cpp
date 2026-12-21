#include "AI/EnemyFSM.h"

#include "AI/AttackTokenSubsystem.h"
#include "AI/CameraCorridorSubsystem.h"
#include "DrawDebugHelpers.h"
#include "AI/EnemyAIUtils.h"
#include "AI/EnemyAwarenessComponent.h"
#include "AI/EnemyCombatPositionComponent.h"
#include "Character/HealthComponent.h"
#include "AI/EnemyNavigatorComponent.h"
#include "AI/EnemyNoiseSubsystem.h"
#include "AI/EnemyPerceptionComponent.h"
#include "AI/EnemyStaggerComponent.h"
#include "AI/EnemyWeaponComponent.h"
#include "AI/EnemyCoverFinderComponent.h"
#include "AI/ShooterAIDriver.h"
#include "AI/PatrolRouteComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

UEnemyFSM::UEnemyFSM()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyFSM::BeginPlay()
{
	Super::BeginPlay();

	AActor* OwnerActor = GetOwner();
	Navigator = OwnerActor->FindComponentByClass<UEnemyNavigatorComponent>();
	Perception = OwnerActor->FindComponentByClass<UEnemyPerceptionComponent>();
	Awareness = OwnerActor->FindComponentByClass<UEnemyAwarenessComponent>();
	Health = OwnerActor->FindComponentByClass<UHealthComponent>();
	Stagger = OwnerActor->FindComponentByClass<UEnemyStaggerComponent>();
	Weapon = OwnerActor->FindComponentByClass<UEnemyWeaponComponent>();
	CombatPosition = OwnerActor->FindComponentByClass<UEnemyCombatPositionComponent>();
	PatrolRoute = OwnerActor->FindComponentByClass<UPatrolRouteComponent>();
	Driver = OwnerActor->FindComponentByClass<UShooterAIDriver>();
	CoverFinder = OwnerActor->FindComponentByClass<UEnemyCoverFinderComponent>();

	Tokens = GetWorld()->GetSubsystem<UAttackTokenSubsystem>();
	Corridor = GetWorld()->GetSubsystem<UCameraCorridorSubsystem>();

	if (!Navigator || !Perception || !Awareness || !Weapon || !CombatPosition || !PatrolRoute)
	{
		UE_LOG(LogTemp, Error, TEXT("[%s] EnemyFSM: required component missing"), *OwnerActor->GetName());
		SetComponentTickEnabled(false);
		return;
	}

	// 지각 → 인지 → 판단 순서로 틱
	Awareness->AddTickPrerequisiteComponent(Perception);
	AddTickPrerequisiteComponent(Awareness);

	if (Health)
	{
		Health->OnDamaged.AddUObject(this, &UEnemyFSM::HandleHealthChanged);
		Health->OnDeath.AddUObject(this, &UEnemyFSM::HandleDied);
	}
	if (Stagger)
	{
		Stagger->OnFlinch.AddUObject(this, &UEnemyFSM::HandleFlinch);
		Stagger->OnStaggered.AddUObject(this, &UEnemyFSM::HandleStaggered);
	}

	InvestigateLocation = OwnerActor->GetActorLocation();

	CreateStates();
	ChangeState(EEnemyStateId::Idle);
}

void UEnemyFSM::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Tokens)
		Tokens->ReleaseAll(this);
	Super::EndPlay(EndPlayReason);
}

void UEnemyFSM::CreateStates()
{
	auto Register = [this](TUniquePtr<FEnemyState> State)
	{
		const EEnemyStateId Id = State->GetId();
		States.Add(Id, MoveTemp(State));
	};

	Register(MakeUnique<FIdleState>());
	Register(MakeUnique<FPatrolState>());
	Register(MakeUnique<FSuspiciousState>());
	Register(MakeUnique<FInvestigateState>());
	Register(MakeUnique<FSearchState>());
	Register(MakeUnique<FReturnState>());
	Register(MakeUnique<FCombatState>());
	Register(MakeUnique<FStaggerState>());
	Register(MakeUnique<FDeadState>());
}

void UEnemyFSM::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!CurrentState)
		return;

	StateTime += DeltaTime;

	// 저지력 → 탄 퍼짐 (두 컴포넌트는 서로 모름, FSM 이 연결)
	if (Stagger)
		Weapon->SetExternalSpreadMultiplier(Stagger->GetSpreadMultiplier());

	CurrentState->Tick(*this, DeltaTime);

#if ENABLE_DRAW_DEBUG
	if (EnemyAI::IsDebugEnabled())
		DrawDebug();
#endif
}

void UEnemyFSM::ChangeState(EEnemyStateId NewState)
{
	if (CurrentState && CurrentStateId == EEnemyStateId::Dead)
		return;

	TUniquePtr<FEnemyState>* Found = States.Find(NewState);
	if (!Found)
		return;

	const EEnemyStateId OldState = CurrentStateId;
	const bool bWasCombat = CurrentState && CurrentState->IsCombat();

	NextStateId = NewState;
	if (CurrentState)
		CurrentState->Exit(*this);

	CurrentState = Found->Get();
	CurrentStateId = NewState;
	StateTime = 0.f;

	Awareness->SetEngaged(CurrentState->IsCombat());
	if (!bWasCombat && CurrentState->IsCombat())
		AlertAllies();

	CurrentState->Enter(*this);
	OnStateChanged.Broadcast(OldState, NewState);
}

void UEnemyFSM::SetCoverPhase(ECoverPhase NewPhase)
{
	if (CoverPhase == NewPhase)
		return;
	const ECoverPhase Old = CoverPhase;
	CoverPhase = NewPhase;
	OnCoverPhaseChanged.Broadcast(Old, NewPhase);
}

void UEnemyFSM::StartInvestigate(const FVector& Location)
{
	FVector Target = EnemyAI::ProjectToNavOrSelf(this, Location);
	if (PatrolRoute)
		Target = PatrolRoute->ClampToLeash(Target);

	InvestigateLocation = Target;
	ChangeState(EEnemyStateId::Investigate);
}

float UEnemyFSM::GetSuspicionRatio() const
{
	return Awareness ? Awareness->GetSuspicionRatio() : 0.f;
}

void UEnemyFSM::AlertAllies()
{
	if (!bAlertAllies)
		return;

	UEnemyNoiseSubsystem* Noise = GetWorld()->GetSubsystem<UEnemyNoiseSubsystem>();
	if (!Noise)
		return;

	FNoiseEvent Shout;
	Shout.Location = GetOwner()->GetActorLocation();
	Shout.InfoLocation = Awareness->GetLastKnownLocation();
	Shout.Loudness = AllyShoutLoudness;
	Shout.Type = ENoiseType::AllyShout;
	Shout.Instigator = GetOwner();
	Noise->ReportNoise(Shout);
}

void UEnemyFSM::OnDamageProcess(AActor* DamageCauser)
{
	// TakeDamage 경로로 통일 (체력/저지력/인지 모두 같은 흐름)
	APlayerController* PC = UGameplayStatics::GetPlayerController(this, 0);
	AActor* Causer = DamageCauser ? DamageCauser : (PC ? PC->GetPawn() : nullptr);
	UGameplayStatics::ApplyDamage(GetOwner(), LegacyHitDamage, PC, Causer, nullptr);
}

void UEnemyFSM::HandleHealthChanged(float NewHealth, float Delta, AActor* Instigator)
{
	if (Delta < 0.f)
		HandleDamaged(-Delta, Instigator);
}

void UEnemyFSM::HandleDamaged(float Damage, AActor* Attacker)
{
	if (CurrentStateId == EEnemyStateId::Dead)
		return;

	++DamageCount;
	Awareness->NotifyDamaged(Attacker);

	// 등 뒤에서 맞아도 즉시 교전
	if (!CurrentState || !CurrentState->IsCombat())
		ChangeState(EEnemyStateId::Combat);
}

void UEnemyFSM::HandleDied(AActor* Killer)
{
	ChangeState(EEnemyStateId::Dead);
}

void UEnemyFSM::HandleFlinch(float Duration)
{
	if (CurrentStateId != EEnemyStateId::Dead)
		Weapon->Interrupt(Duration);
}

void UEnemyFSM::HandleStaggered(float Duration)
{
	if (CurrentStateId == EEnemyStateId::Dead)
		return;

	PendingStaggerDuration = Duration;
	ChangeState(EEnemyStateId::Stagger);
}

void UEnemyFSM::DrawDebug() const
{
	FColor Color = FColor::Green;
	switch (CurrentStateId)
	{
	case EEnemyStateId::Suspicious:		Color = FColor::Yellow; break;
	case EEnemyStateId::Investigate:
	case EEnemyStateId::Search:			Color = FColor::Orange; break;
	case EEnemyStateId::Combat:
	case EEnemyStateId::Stagger:		Color = FColor::Red; break;
	default: break;
	}

	const FString Text = FString::Printf(TEXT("%s  %.0f%%"),
	                                     *UEnum::GetDisplayValueAsText(CurrentStateId).ToString(),
	                                     GetSuspicionRatio() * 100.f);

	DrawDebugString(GetWorld(), GetOwner()->GetActorLocation() + FVector(0.f, 0.f, 120.f),
	                Text, nullptr, Color, 0.f, true);
}