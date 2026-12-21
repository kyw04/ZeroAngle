#include "Player/PlayerHealthComponent.h"

#include "Character/HealthRegen.h"

UPlayerHealthComponent::UPlayerHealthComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UPlayerHealthComponent::BeginPlay()
{
	Super::BeginPlay();
	OnDamaged.AddUObject(this, &UPlayerHealthComponent::HandleDamaged);
}

void UPlayerHealthComponent::HandleDamaged(float NewHealth, float Delta, AActor* Instigator)
{
	if (Delta < 0.f)
	{
		NotifyHit();
	}
}

void UPlayerHealthComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (IsDead())
	{
		return;
	}
	TimeSinceHit += DeltaTime;
	const float Current = GetHealth();
	const float Next = FHealthRegen::Step(Current, MaxHealth, TimeSinceHit, RegenDelay, RegenPerSecond, DeltaTime);
	if (Next > Current)
	{
		Heal(Next - Current);
	}
}
