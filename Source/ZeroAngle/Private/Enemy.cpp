// Fill out your copyright notice in the Description page of Project Settings.

#include "Enemy.h"

#include "AIController.h"
#include "EnemyAIUtils.h"
#include "EnemyAwarenessComponent.h"
#include "EnemyCombatPositionComponent.h"
#include "EnemyHealthComponent.h"
#include "EnemyNavigatorComponent.h"
#include "EnemyPerceptionComponent.h"
#include "EnemyStaggerComponent.h"
#include "EnemyWeaponComponent.h"
#include "PatrolRouteComponent.h"
#include "ShooterAIDriver.h"
#include "Engine/DamageEvents.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"

AEnemy::AEnemy()
{
	PrimaryActorTick.bCanEverTick = false;

	Tags.Add(EnemyAI::EnemyTag);

	AutoPossessPlayer = EAutoReceiveInput::Disabled;
	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// 몸 회전·속도는 플레이어와 같은 이동 컴포넌트(PlayerMoveComponent)가 정한다
	GetCharacterMovement()->bUseRVOAvoidance = true;

	// 적은 카메라를 쓰지 않는다
	GetSpringArm()->PrimaryComponentTick.bStartWithTickEnabled = false;
	GetCamera()->PrimaryComponentTick.bStartWithTickEnabled = false;
	GetCamera()->SetAutoActivate(false);	// 적끼리 겹침 방지

	// 이름 "EnemyFSM" 유지 (기존 코드 호환)
	FSM = CreateDefaultSubobject<UEnemyFSM>(TEXT("EnemyFSM"));
	Perception = CreateDefaultSubobject<UEnemyPerceptionComponent>(TEXT("Perception"));
	Awareness = CreateDefaultSubobject<UEnemyAwarenessComponent>(TEXT("Awareness"));
	Navigator = CreateDefaultSubobject<UEnemyNavigatorComponent>(TEXT("Navigator"));
	PatrolRoute = CreateDefaultSubobject<UPatrolRouteComponent>(TEXT("PatrolRoute"));
	Health = CreateDefaultSubobject<UEnemyHealthComponent>(TEXT("Health"));
	Stagger = CreateDefaultSubobject<UEnemyStaggerComponent>(TEXT("Stagger"));
	Weapon = CreateDefaultSubobject<UEnemyWeaponComponent>(TEXT("Weapon"));
	CombatPosition = CreateDefaultSubobject<UEnemyCombatPositionComponent>(TEXT("CombatPosition"));
	Driver = CreateDefaultSubobject<UShooterAIDriver>(TEXT("Driver"));
}

void AEnemy::GetAimView(FVector& OutLoc, FVector& OutDir) const
{
	OutLoc = GetMesh() ? GetMesh()->GetSocketLocation(TEXT("head")) : GetPawnViewLocation();
	OutDir = GetControlRotation().Vector();
}

float AEnemy::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
                         AController* EventInstigator, AActor* DamageCauser)
{
	AActor* Attacker = (EventInstigator && EventInstigator->GetPawn()) ? EventInstigator->GetPawn() : DamageCauser;

	// 아군 오사 무시
	if (EnemyAI::IsEnemyAI(Attacker))
		return 0.f;

	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (Actual <= 0.f || !Health || Health->IsDead())
		return Actual;

	Health->ApplyDamage(Actual, Attacker);

	if (Stagger && !Health->IsDead())
		Stagger->ApplyHit(Stagger->ResolveStoppingPower(DamageEvent.DamageTypeClass));

	return Actual;
}