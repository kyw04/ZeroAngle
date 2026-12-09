#include "Weapon.h"

#include "Components/StaticMeshComponent.h"
#include "WeaponData.h"

AWeapon::AWeapon()
{
	PrimaryActorTick.bCanEverTick = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Mesh->SetStaticMesh(Cube.Object);
		Mesh->SetRelativeScale3D(FVector(0.5f, 0.08f, 0.18f));
	}

	Muzzle = CreateDefaultSubobject<USceneComponent>(TEXT("Muzzle"));
	Muzzle->SetupAttachment(Mesh);
	Muzzle->SetRelativeLocation(FVector(60.f, 0.f, 0.f));

	Sight = CreateDefaultSubobject<USceneComponent>(TEXT("Sight"));
	Sight->SetupAttachment(Mesh);
	Sight->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
}

FTransform AWeapon::GetMuzzleTransform() const
{
	return Muzzle->GetComponentTransform();
}

FTransform AWeapon::GetSightTransform() const
{
	return Sight->GetComponentTransform();
}
