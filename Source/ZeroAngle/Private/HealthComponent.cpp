#include "HealthComponent.h"

void UHealthComponent::ResetHealth()
{
	Health = MaxHealth;
	bDead = false;
}

EHitKind UHealthComponent::ApplyDamage(float Amount)
{
	if (bDead || Amount <= 0.f)
	{
		return EHitKind::None;
	}

	const float Old = GetHealth();
	Health = FMath::Max(0.f, Old - Amount);
	OnDamaged.Broadcast(Health, Health - Old);

	if (Health <= 0.f)
	{
		bDead = true;
		OnDeath.Broadcast();
		return EHitKind::Kill;
	}
	return EHitKind::Body;
}
