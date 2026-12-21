#include "Training/EnemyDummy.h"
#include "Game/ZeroAngleDebug.h"
#include "Weapon/HitscanLibrary.h"

#include "Character/HealthComponent.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/DamageEvents.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UObject/ConstructorHelpers.h"
#include "Weapon/DamageMath.h"
#include "Components/SphereComponent.h"

AEnemyDummy::AEnemyDummy()
{
	PrimaryActorTick.bCanEverTick = false;

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Mannequin(TEXT("/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin"));
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> PhysAsset(TEXT("/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin_PhysicsAsset.SKM_UEFN_Mannequin_PhysicsAsset"));
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (Mannequin.Succeeded())
	{
		SkelMesh->SetSkeletalMesh(Mannequin.Object);
		SkelMesh->SetRelativeLocation(FVector(0.f, 0.f, -90.f));
		SkelMesh->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	}
	if (PhysAsset.Succeeded())
	{
		SkelMesh->SetPhysicsAsset(PhysAsset.Object);
	}

	HeadHitbox = CreateDefaultSubobject<USphereComponent>(TEXT("HeadHitbox"));
	HeadHitbox->SetupAttachment(SkelMesh, TEXT("head"));
	HeadHitbox->SetRelativeLocation(FVector(8.f, 0.f, 0.f));
	HeadHitbox->SetSphereRadius(11.f);
	HeadHitbox->ComponentTags.Add(TEXT("Head"));
	HeadHitbox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	HeadHitbox->SetCollisionResponseToAllChannels(ECR_Ignore);
	HeadHitbox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	HeadHitbox->SetCollisionResponseToChannel(ECC_Bullet, ECR_Block);

	// 탄 판정은 캡슐이 아니라 메시의 피직스 바디(부위별)로 받는다
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Bullet, ECR_Ignore);
	SkelMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SkelMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	SkelMesh->SetCollisionResponseToChannel(ECC_Bullet, ECR_Block);
}

void AEnemyDummy::BeginPlay()
{
	Super::BeginPlay();

	SpawnTransform = GetActorTransform();
	MeshRelLoc = GetMesh()->GetRelativeLocation();
	MeshRelRot = GetMesh()->GetRelativeRotation();
	Health->OnDeath.AddUObject(this, &AEnemyDummy::OnDeath);
	Health->ResetHealth();
}

float AEnemyDummy::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
                              AController* EventInstigator, AActor* DamageCauser)
{
	if (Health->IsDead() || DamageAmount <= 0.f)
	{
		return 0.f;
	}

	FName Bone = NAME_None;
	FVector Location = GetActorLocation();
	FVector ShotDir = FVector::ForwardVector;
	if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
	{
		const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
		Bone = Point.HitInfo.BoneName;
		if (Point.HitInfo.GetComponent() == HeadHitbox)
		{
			Bone = TEXT("head");
		}
		Location = Point.HitInfo.ImpactPoint;
		ShotDir = Point.ShotDirection;
	}

	EHitKind Kind = Health->ApplyDamage(DamageAmount);
	if (Kind == EHitKind::Body && FDamageMath::Compute(1.f, Bone, 2.f) > 1.f)
	{
		Kind = EHitKind::Head;
	}

	if (GEngine && ZeroAngleDebug::IsShown())
	{
		GEngine->AddOnScreenDebugMessage(8, 1.5f, Kind == EHitKind::Kill ? FColor::Red : (Kind == EHitKind::Head ? FColor::Yellow : FColor::White),
			FString::Printf(TEXT("%s  -%.0f  HP %.0f  (%s)"), *UEnum::GetValueAsString(Kind), DamageAmount, Health->GetHealth(), *Bone.ToString()));
	}

	// 사망 중이 아니면 맞은 본만 잠깐 물리로 움찔
	if (!Health->IsDead() && Bone != NAME_None)
	{
		USkeletalMeshComponent* SkelMesh = GetMesh();
		SkelMesh->SetAllBodiesBelowSimulatePhysics(Bone, true, true);
		SkelMesh->SetAllBodiesBelowPhysicsBlendWeight(Bone, 0.6f, false, true);
		SkelMesh->AddImpulseAtLocation(ShotDir * HitImpulse, Location, Bone);
		GetWorldTimerManager().SetTimer(FlinchTimerHandle, this, &AEnemyDummy::EndFlinch, FlinchTime, false);
	}
	return DamageAmount;
}

void AEnemyDummy::EndFlinch()
{
	if (Health->IsDead())
	{
		return;
	}
	USkeletalMeshComponent* SkelMesh = GetMesh();
	SkelMesh->SetAllBodiesSimulatePhysics(false);
	SkelMesh->SetAllBodiesPhysicsBlendWeight(0.f);
}

void AEnemyDummy::OnDeath(AActor* Killer)
{
	GetWorldTimerManager().ClearTimer(FlinchTimerHandle);
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetCharacterMovement()->DisableMovement();

	USkeletalMeshComponent* SkelMesh = GetMesh();
	SkelMesh->SetAllBodiesBelowPhysicsBlendWeight(NAME_None, 1.f);
	SkelMesh->SetCollisionProfileName(TEXT("Ragdoll"));
	SkelMesh->SetSimulatePhysics(true);
	SkelMesh->WakeAllRigidBodies();

	GetWorldTimerManager().SetTimer(RespawnTimer, this, &AEnemyDummy::Respawn, RespawnDelay, false);
}

void AEnemyDummy::Respawn()
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	SkelMesh->SetSimulatePhysics(false);
	SkelMesh->SetAllBodiesSimulatePhysics(false);
	SkelMesh->SetAllBodiesPhysicsBlendWeight(0.f);
	SkelMesh->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	SkelMesh->SetRelativeLocationAndRotation(MeshRelLoc, MeshRelRot);
	SkelMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SkelMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	SkelMesh->SetCollisionResponseToChannel(ECC_Bullet, ECR_Block);

	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	SetActorTransform(SpawnTransform, false, nullptr, ETeleportType::TeleportPhysics);
	GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Health->ResetHealth();
}
