#include "PlayerWeaponComponent.h"

#include "EnhancedInputComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Weapon.h"
#include "WeaponData.h"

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
	if (EquipSlot1Action)
	{
		PlayerInputComponent->BindAction(EquipSlot1Action, ETriggerEvent::Started, this, &UPlayerWeaponComponent::EquipSlot1);
	}
	if (EquipSlot2Action)
	{
		PlayerInputComponent->BindAction(EquipSlot2Action, ETriggerEvent::Started, this, &UPlayerWeaponComponent::EquipSlot2);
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

void UPlayerWeaponComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!Me)
	{
		return;
	}

	for (UWeaponData* Data : StartingWeapons)
	{
		if (!Data)
		{
			continue;
		}
		UClass* WeaponClass = Data->WeaponClass ? Data->WeaponClass.Get() : AWeapon::StaticClass();
		FActorSpawnParameters Params;
		Params.Owner = Me;
		AWeapon* Weapon = GetWorld()->SpawnActor<AWeapon>(WeaponClass, FTransform::Identity, Params);
		if (!Weapon)
		{
			continue;
		}
		Weapon->SetData(Data);
		Weapon->AmmoInMag = Data->MagazineSize;
		AttachToSocket(Weapon, Data->HolsterSocket);
		Weapons.Add(Weapon);
	}

	if (Weapons.Num() > 0)
	{
		EquipSlot(0);
		// 시작 장착은 교체 잠금 없이
		GetWorld()->GetTimerManager().ClearTimer(SwitchTimer);
		bSwitching = false;
	}
}

AWeapon* UPlayerWeaponComponent::GetCurrentWeapon() const
{
	return Weapons.IsValidIndex(CurrentSlot) ? Weapons[CurrentSlot].Get() : nullptr;
}

void UPlayerWeaponComponent::EquipSlot(int32 Index)
{
	if (!Weapons.IsValidIndex(Index) || Index == CurrentSlot || bSwitching)
	{
		return;
	}

	if (AWeapon* Old = GetCurrentWeapon())
	{
		AttachToSocket(Old, Old->GetData()->HolsterSocket);
	}

	CurrentSlot = Index;
	AWeapon* New = Weapons[Index];
	AttachToSocket(New, TEXT("hand_r_weapon"));

	bSwitching = true;
	GetWorld()->GetTimerManager().SetTimer(SwitchTimer, this, &UPlayerWeaponComponent::EndSwitch, SwitchLockTime, false);

	OnWeaponChanged.Broadcast(New);
}

void UPlayerWeaponComponent::AttachToSocket(AWeapon* Weapon, FName Socket)
{
	if (Weapon && Me)
	{
		Weapon->AttachToComponent(Me->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, Socket);
	}
}
