#include "Character/HealthComponent.h"

void UHealthComponent::ResetHealth()
{
	Health = MaxHealth;
	bDead = false;
}

EHitKind UHealthComponent::ApplyDamage(float Amount, AActor* Instigator)
{
	if (bDead || Amount <= 0.f)
	{
		return EHitKind::None;
	}

	const float Old = GetHealth();
	Health = FMath::Max(0.f, Old - Amount);
	OnDamaged.Broadcast(Health, Health - Old, Instigator);

	if (Health <= 0.f)
	{
		bDead = true;
		OnDeath.Broadcast(Instigator);
		return EHitKind::Kill;
	}
	return EHitKind::Body;
}

float UHealthComponent::Heal(float Amount)
{
	if (bDead || Amount <= 0.f)
	{
		return 0.f;
	}
	const float Old = GetHealth();
	Health = FMath::Min(MaxHealth, Old + Amount);
	const float Gained = Health - Old;
	if (Gained > 0.f)
	{
		OnDamaged.Broadcast(Health, Gained, nullptr);
	}
	return Gained;
}
