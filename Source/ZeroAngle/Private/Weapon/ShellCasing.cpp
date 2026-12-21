#include "Weapon/ShellCasing.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

AShellCasing::AShellCasing()
{
	PrimaryActorTick.bCanEverTick = false;
	InitialLifeSpan = 6.f;

	// 물리는 작은 구로 돌린다 (탄피 메시에 단순 충돌이 없어도 되게)
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(0.6f);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Collision->SetCollisionObjectType(ECC_PhysicsBody);
	Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Collision->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Collision->SetSimulatePhysics(true);
	Collision->SetNotifyRigidBodyCollision(true);
	Collision->BodyInstance.bUseCCD = true; // 작고 빨라서 바닥을 뚫지 않게
	Collision->SetMassOverrideInKg(NAME_None, 0.01f, true);
	Collision->SetLinearDamping(0.2f);
	Collision->SetAngularDamping(1.5f);
	Collision->SetCanEverAffectNavigation(false);
	RootComponent = Collision;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetupAttachment(Collision);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetCanEverAffectNavigation(false);
}

void AShellCasing::Launch(UStaticMesh* InMesh, const TArray<TObjectPtr<USoundBase>>& InSounds, const FVector& Velocity, const FVector& Spin)
{
	Mesh->SetStaticMesh(InMesh);
	Sounds = InSounds;
	Collision->OnComponentHit.AddDynamic(this, &AShellCasing::OnHit);
	Collision->SetPhysicsLinearVelocity(Velocity);
	Collision->SetPhysicsAngularVelocityInDegrees(Spin);
}

void AShellCasing::OnHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	// 처음 닿을 때 한 번, 그 뒤엔 세게 튈 때만 한 번 더 (소리가 겹쳐 지저분해지지 않게)
	const float Now = GetWorld()->GetTimeSeconds();
	const float Speed = Collision->GetPhysicsLinearVelocity().Size();
	if (Sounds.Num() == 0 || SoundsPlayed >= 2 || (SoundsPlayed > 0 && (Speed < 60.f || Now - LastSoundTime < 0.25f)))
		return;
	if (USoundBase* Sound = Sounds[FMath::RandHelper(Sounds.Num())])
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Hit.ImpactPoint, SoundsPlayed == 0 ? 1.f : 0.5f, FMath::FRandRange(0.95f, 1.05f));
	++SoundsPlayed;
	LastSoundTime = Now;
}
