#include "EnemyHealthComponent.h"

UEnemyHealthComponent::UEnemyHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UEnemyHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	Health = MaxHealth;
}

float UEnemyHealthComponent::ApplyDamage(float Amount, AActor* Attacker)
{
	if (IsDead() || Amount <= 0.f)
		return 0.f;

	const float Applied = FMath::Min(Amount, Health);
	Health -= Applied;

	OnDamaged.Broadcast(Applied, Attacker);
	if (IsDead())
		OnDied.Broadcast(Attacker);

	return Applied;
}