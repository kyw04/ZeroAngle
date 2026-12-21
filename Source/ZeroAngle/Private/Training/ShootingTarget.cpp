#include "Training/ShootingTarget.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

AShootingTarget::AShootingTarget()
{
	PrimaryActorTick.bCanEverTick = true;

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	SetRootComponent(Pivot);

	Board = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Board"));
	Board->SetupAttachment(Pivot);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Board->SetStaticMesh(Cube.Object);
	}
	// 높이 150, 폭 60, 두께 10. 발밑이 피벗이 되도록 위로 올린다.
	Board->SetRelativeScale3D(FVector(0.1f, 0.6f, 1.5f));
	Board->SetRelativeLocation(FVector(0.f, 0.f, 75.f));
	Board->SetCollisionProfileName(TEXT("BlockAll"));
}

float AShootingTarget::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
                                  AController* EventInstigator, AActor* DamageCauser)
{
	if (State != EState::Standing || DamageAmount <= 0.f)
	{
		return 0.f;
	}
	State = EState::Falling;
	StateTime = 0.f;
	return DamageAmount;
}

void AShootingTarget::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (State == EState::Standing)
	{
		return;
	}

	StateTime += DeltaTime;
	float Pitch = 0.f;
	switch (State)
	{
	case EState::Falling:
		Pitch = 90.f * FMath::Clamp(StateTime / FMath::Max(FallTime, KINDA_SMALL_NUMBER), 0.f, 1.f);
		if (StateTime >= FallTime)
		{
			State = EState::Down;
			StateTime = 0.f;
		}
		break;
	case EState::Down:
		Pitch = 90.f;
		if (StateTime >= DownTime)
		{
			State = EState::Rising;
			StateTime = 0.f;
		}
		break;
	case EState::Rising:
		Pitch = 90.f * (1.f - FMath::Clamp(StateTime / FMath::Max(RiseTime, KINDA_SMALL_NUMBER), 0.f, 1.f));
		if (StateTime >= RiseTime)
		{
			State = EState::Standing;
			StateTime = 0.f;
			Pitch = 0.f;
		}
		break;
	default:
		break;
	}
	// +Pitch는 윗면이 -X(뒤)로 넘어간다
	Pivot->SetRelativeRotation(FRotator(Pitch, 0.f, 0.f));
}
