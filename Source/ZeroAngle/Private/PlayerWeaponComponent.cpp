#include "PlayerWeaponComponent.h"

#include "EnhancedInputComponent.h"

UPlayerWeaponComponent::UPlayerWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UPlayerWeaponComponent::SetupPlayerInputBinding(UEnhancedInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputBinding(PlayerInputComponent);

	if (AimAction)
	{
		PlayerInputComponent->BindAction(AimAction, ETriggerEvent::Started, this, &UPlayerWeaponComponent::AimPressed);
		PlayerInputComponent->BindAction(AimAction, ETriggerEvent::Completed, this, &UPlayerWeaponComponent::AimReleased);
	}
}

void UPlayerWeaponComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                           FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(6, 0.1f, FColor::Cyan,
			FString::Printf(TEXT("Aim: %s"), *UEnum::GetValueAsString(AimState)));
	}
}

void UPlayerWeaponComponent::SetAimState(EAimState NewState)
{
	if (AimState == NewState)
	{
		return;
	}
	AimState = NewState;
	OnAimStateChanged.Broadcast(AimState);
}

void UPlayerWeaponComponent::AimPressed()
{
	AimPressTime = GetWorld()->GetTimeSeconds();
	SetAimState(AimResolver.OnPressed(AimState));
}

void UPlayerWeaponComponent::AimReleased()
{
	const float Held = static_cast<float>(GetWorld()->GetTimeSeconds() - AimPressTime);
	SetAimState(AimResolver.OnReleased(AimState, Held));
}
