#include "AI/EnemyStaggerComponent.h"

#include "Weapon/StoppingPowerDamageType.h"

UEnemyStaggerComponent::UEnemyStaggerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

float UEnemyStaggerComponent::ResolveStoppingPower(TSubclassOf<UDamageType> DamageTypeClass) const
{
	if (DamageTypeClass)
	{
		if (const UStoppingPowerDamageType* Type = Cast<UStoppingPowerDamageType>(DamageTypeClass->GetDefaultObject()))
			return Type->StoppingPower;
	}
	return DefaultStoppingPower;
}

void UEnemyStaggerComponent::ApplyHit(float StoppingPower)
{
	if (StoppingPower <= 0.f || IsStaggered())
		return;

	Gauge = FMath::Min(MaxGauge, Gauge + StoppingPower);
	TimeSinceHit = 0.f;

	if (Gauge >= MaxGauge && ImmunityRemaining <= 0.f)
	{
		StaggerRemaining = StaggerDuration;
		ImmunityRemaining = StaggerDuration + StaggerImmunityTime;
		Gauge *= 0.5f;
		OnStaggered.Broadcast(StaggerDuration);
		return;
	}

	if (StoppingPower >= FlinchThreshold)
	{
		const float Scale = FMath::Clamp(StoppingPower / FlinchThreshold, 1.f, 2.f);
		OnFlinch.Broadcast(FlinchTime * Scale);
	}
}

void UEnemyStaggerComponent::TickComponent(float DeltaTime, ELevelTick TickType,
										   FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	TimeSinceHit += DeltaTime;
	if (TimeSinceHit > DecayDelay)
		Gauge = FMath::Max(0.f, Gauge - GaugeDecayRate * DeltaTime);

	StaggerRemaining = FMath::Max(0.f, StaggerRemaining - DeltaTime);
	ImmunityRemaining = FMath::Max(0.f, ImmunityRemaining - DeltaTime);
}