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
#include "Engine/DamageEvents.h"
#include "GameFramework/CharacterMovementComponent.h"

AEnemy::AEnemy()
{
	PrimaryActorTick.bCanEverTick = false;

	Tags.Add(EnemyAI::EnemyTag);

	AIControllerClass = AAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.f, 540.f, 0.f);
	Movement->bUseRVOAvoidance = true;	// 적끼리 겹침 방지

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