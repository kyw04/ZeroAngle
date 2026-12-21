#include "ShooterCharacter.h"

#include "ShooterMoveComponent.h"
#include "ShooterWeaponComponent.h"
#include "ShooterCoverComponent.h"
#include "HealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UObject/ConstructorHelpers.h"

AShooterCharacter::AShooterCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;

	ConstructorHelpers::FObjectFinder<USkeletalMesh> TempMesh(TEXT("/Script/Engine.SkeletalMesh'/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin'"));
	if (TempMesh.Succeeded())
	{
		GetMesh()->SetSkeletalMesh(TempMesh.Object);
		GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
		GetMesh()->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	}
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> HitPhysFinder(
		TEXT("/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin_PhysicsAsset.SKM_UEFN_Mannequin_PhysicsAsset"));
	if (HitPhysFinder.Succeeded())
		HitPhysicsAsset = HitPhysFinder.Object;
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> RagdollPhysFinder(TEXT("/Game/Physics/PA_Mannequin_Ragdoll.PA_Mannequin_Ragdoll"));
	if (RagdollPhysFinder.Succeeded())
		RagdollPhysicsAsset = RagdollPhysFinder.Object;

	MoveComp = CreateDefaultSubobject<UShooterMoveComponent>(TEXT("MoveComp"));
	WeaponComp = CreateDefaultSubobject<UShooterWeaponComponent>(TEXT("WeaponComp"));
	CoverComp = CreateDefaultSubobject<UShooterCoverComponent>(TEXT("CoverComp"));
	// 플레이어는 SetDefaultSubobjectClass로 회복 체력(UPlayerHealthComponent)을 넣는다
	HealthComp = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));

	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	// 속도, 가속, 감속, 마찰, 회전 속도는 ShooterMoveComponent가 ULocomotionSettings에서 상태별로 적용한다.
	Move->NavAgentProps.bCanCrouch = true;
	// 엔진 기본(44.77도)은 45도 경사를 근소하게 못 걷는다. 맵 턱의 단순 충돌이 45도로 깎여 있으면(Metro 철도 앞 턱)
	// 경사로도 계단으로도 못 올라가 막힌다.
	Move->SetWalkableFloorAngle(50.0f);
}

void AShooterCharacter::BeginPlay()
{
	Super::BeginPlay();

	// 탄(Bullet 채널)은 캡슐이 아니라 메시의 피직스 바디가 받는다: 바디가 없으면 아무도 이 몸을 못 맞힌다
	if (USkeletalMeshComponent* Body = GetMesh(); Body && !Body->GetPhysicsAsset() && HitPhysicsAsset)
		Body->SetPhysicsAsset(HitPhysicsAsset, true);
}

float AShooterCharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
                                    AController* EventInstigator, AActor* DamageCauser)
{
	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HealthComp || HealthComp->IsDead() || bBodyDead || Actual <= 0.f)
		return Actual;

	AActor* Source = (EventInstigator && EventInstigator->GetPawn()) ? EventInstigator->GetPawn() : DamageCauser;
	const EHitKind Kind = HealthComp->ApplyDamage(Actual, Source);
	if (Kind == EHitKind::None)
		return Actual;

	OnBodyHit.Broadcast(Actual, Source, Source ? Source->GetActorLocation() : FVector::ZeroVector);

	if (Kind == EHitKind::Kill)
		HandleBodyDeath();
	return Actual;
}

void AShooterCharacter::HandleBodyDeath()
{
	EnterDeadBody();
	OnBodyDied.Broadcast(this);
}

void AShooterCharacter::EnterDeadBody()
{
	if (bBodyDead)
		return;
	bBodyDead = true;

	if (CoverComp)
	{
		CoverComp->LeaveCover();
		CoverComp->SetComponentTickEnabled(false);
	}
	if (WeaponComp)
	{
		WeaponComp->StopFire();
		WeaponComp->CancelReload(0.f);	// 엄폐를 풀며 다시 시작된 장전도 여기서 멈춘다
		WeaponComp->SetAimState(EAimState::None);
		WeaponComp->SetComponentTickEnabled(false);
	}
	if (MoveComp)
		MoveComp->SetComponentTickEnabled(false);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
		DisableInput(PC);

	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		if (RagdollPhysicsAsset && Body->GetPhysicsAsset() != RagdollPhysicsAsset)
			Body->SetPhysicsAsset(RagdollPhysicsAsset, true);	// 살아 있을 때(탄 판정) 에셋 → 래그돌 전용 에셋
		else if (!Body->GetPhysicsAsset() && HitPhysicsAsset)
			Body->SetPhysicsAsset(HitPhysicsAsset, true);
		if (!Body->GetPhysicsAsset())
			UE_LOG(LogTemp, Warning, TEXT("[Body] %s: 물리 에셋이 없어 래그돌을 못 한다"), *GetName());
		Body->SetCollisionProfileName(TEXT("Ragdoll"));
		Body->SetAllBodiesSimulatePhysics(true);
		Body->SetSimulatePhysics(true);
		Body->WakeAllRigidBodies();
		Body->bBlendPhysics = true;
	}
}

void AShooterCharacter::GetAimView(FVector& OutLoc, FVector& OutDir) const
{
	OutLoc = GetPawnViewLocation();
	OutDir = GetControlRotation().Vector();
}
