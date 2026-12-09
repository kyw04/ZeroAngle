#include "PlayerWeaponComponent.h"

#include "EnhancedInputComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "TPSPlayer.h"
#include "PlayerMoveComponent.h"
#include "Camera/CameraComponent.h"
#include "DrawDebugHelpers.h"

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
	if (FireAction)
	{
		PlayerInputComponent->BindAction(FireAction, ETriggerEvent::Started, this, &UPlayerWeaponComponent::StartFire);
		PlayerInputComponent->BindAction(FireAction, ETriggerEvent::Completed, this, &UPlayerWeaponComponent::StopFire);
	}
	if (ReloadAction)
	{
		PlayerInputComponent->BindAction(ReloadAction, ETriggerEvent::Started, this, &UPlayerWeaponComponent::Reload);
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

	if (bFireHeld)
	{
		TryFire();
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
	CancelSprint();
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
		Weapon->RefreshAmmoVisuals();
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

	StopFire();
	CancelReload();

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

void UPlayerWeaponComponent::Reload()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || bReloading || bSwitching || !Weapon->GetData())
	{
		return;
	}
	const UWeaponData* Data = Weapon->GetData();
	if (Weapon->AmmoInMag >= Data->MagazineSize)
	{
		return;
	}
	StopFire();
	bReloading = true;
	Weapon->PlayReloadAnimation(Data->ReloadTime);
	GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &UPlayerWeaponComponent::FinishReload, Data->ReloadTime, false);
}

void UPlayerWeaponComponent::FinishReload()
{
	bReloading = false;
	if (AWeapon* Weapon = GetCurrentWeapon())
	{
		if (Weapon->GetData())
		{
			Weapon->AmmoInMag = Weapon->GetData()->MagazineSize;
			// 연출이 아직 남아 있어도 정리하고, 새 탄창 상태(총알 있음, 슬라이드 앞)로 맞춘다.
			Weapon->StopReloadAnimation();
		}
	}
}

void UPlayerWeaponComponent::CancelReload()
{
	if (!bReloading)
	{
		return;
	}
	bReloading = false;
	GetWorld()->GetTimerManager().ClearTimer(ReloadTimer);
	if (AWeapon* Weapon = GetCurrentWeapon())
	{
		Weapon->StopReloadAnimation();
	}
}

void UPlayerWeaponComponent::StartFire()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData())
	{
		return;
	}
	CancelSprint();
	if (Weapon->GetData()->FireMode == EFireMode::Auto)
	{
		bFireHeld = true; // 다음 Tick부터 TryFire 반복
	}
	TryFire();
}

void UPlayerWeaponComponent::StopFire()
{
	bFireHeld = false;
	ShotIndex = 0;
}

void UPlayerWeaponComponent::OnSprintStarted()
{
	SetAimState(EAimState::None);
	StopFire();
}

void UPlayerWeaponComponent::CancelSprint()
{
	if (Me && Me->GetMoveComp())
	{
		Me->GetMoveComp()->bSprintHeld = false;
	}
}

void UPlayerWeaponComponent::TryFire()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData() || !Me)
	{
		return;
	}
	const UWeaponData* Data = Weapon->GetData();

	if (Weapon->AmmoInMag <= 0)
	{
		// 빈 소리만. 자동 재장전은 하지 않는다.
		bFireHeld = false;
		if (!bReloading && !bSwitching && GEngine)
		{
			GEngine->AddOnScreenDebugMessage(7, 0.5f, FColor::Yellow, TEXT("*딸깍* 탄 없음"));
		}
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (!FireGate.CanFire(Now, Weapon->AmmoInMag, bReloading, bSwitching))
	{
		return;
	}

	FireGate.OnFired(Now, Data->RoundsPerMinute);
	Weapon->AmmoInMag--;
	++ShotIndex;

	TArray<AActor*> Ignore;
	Ignore.Add(Me);
	for (AWeapon* W : Weapons)
	{
		Ignore.Add(W);
	}

	const FVector CameraLoc = Me->GetCamera()->GetComponentLocation();
	const FVector AimDir = Me->GetCamera()->GetForwardVector();
	const FVector MuzzleLoc = Weapon->GetMuzzleTransform().GetLocation();
	const FHitscanResult Result = UHitscanLibrary::Trace(GetWorld(), CameraLoc, AimDir, MuzzleLoc, Data->Range, Ignore);

	DrawDebugLine(GetWorld(), MuzzleLoc, Result.TraceEnd, Result.bHit ? FColor::Red : FColor::Yellow, false, 1.0f, 0, 0.5f);

	Weapon->PlayFireEffects();
	OnShotFired.Broadcast(Result);
}
