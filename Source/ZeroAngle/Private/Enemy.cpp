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
#include "EnemyCoverFinderComponent.h"
#include "PlayerCoverComponent.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UObject/ConstructorHelpers.h"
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
	CoverFinder = CreateDefaultSubobject<UEnemyCoverFinderComponent>(TEXT("CoverFinder"));

	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> RagdollFinder(
		TEXT("/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin_PhysicsAsset.SKM_UEFN_Mannequin_PhysicsAsset"));
	if (RagdollFinder.Succeeded())
		RagdollPhysicsAsset = RagdollFinder.Object;
}

void AEnemy::GetAimView(FVector& OutLoc, FVector& OutDir) const
{
	OutLoc = GetMesh() ? GetMesh()->GetSocketLocation(TEXT("head")) : GetPawnViewLocation();
	OutDir = GetControlRotation().Vector();
}

void AEnemy::OnDied()
{
	if (Driver)
	{
		Driver->StopMove();
		Driver->ClearAimLocation();
		Driver->LeaveCover();	// 전환 클립 중이면 멈춘다
		Driver->SetComponentTickEnabled(false);
	}
	if (CoverFinder)
		CoverFinder->Release();
	if (UPlayerCoverComponent* Cover = GetCoverComp())
	{
		Cover->LeaveCover();
		Cover->SetComponentTickEnabled(false);
	}
	if (UPlayerWeaponComponent* Gun = GetWeaponComp())
	{
		Gun->StopFire();
		Gun->CancelReload(0.f);	// 엄폐를 풀며 다시 시작된 장전도 여기서 멈춘다
		Gun->SetAimState(EAimState::None);
		Gun->SetComponentTickEnabled(false);
	}
	if (UPlayerMoveComponent* Move = GetMoveComp())
		Move->SetComponentTickEnabled(false);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();

	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		if (!Body->GetPhysicsAsset() && RagdollPhysicsAsset)
			Body->SetPhysicsAsset(RagdollPhysicsAsset, true);
		if (!Body->GetPhysicsAsset())
			UE_LOG(LogTemp, Warning, TEXT("[Enemy] %s: 물리 에셋이 없어 래그돌을 못 한다"), *GetName());
		Body->SetCollisionProfileName(TEXT("Ragdoll"));
		Body->SetAllBodiesSimulatePhysics(true);
		Body->SetSimulatePhysics(true);
		Body->WakeAllRigidBodies();
		Body->bBlendPhysics = true;
	}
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