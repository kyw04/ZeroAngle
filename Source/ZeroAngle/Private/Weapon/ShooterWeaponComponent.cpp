#include "Weapon/ShooterWeaponComponent.h"
#include "ShooterWeaponShared.h"
#include "Cover/ShooterCoverComponent.h"

#include "EnhancedInputComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Player/PlayerCharacter.h"
#include "Character/ShooterMoveComponent.h"
#include "Animation/PlayerAnim.h"
#include "Camera/CameraComponent.h"
#include "DrawDebugHelpers.h"
#include "Game/ZeroAngleDebug.h"
#include "Weapon/ShellCasing.h"
#include "Engine/StaticMesh.h"
#include "Weapon/RecoilModel.h"
#include "Weapon/DamageMath.h"
#include "Character/HealthComponent.h"
#include "Training/ShootingTarget.h"
#include "GameFramework/DamageType.h"
#include "Weapon/ImpactEffectsData.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Sound/SoundBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"

UShooterWeaponComponent::UShooterWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UShooterWeaponComponent::SetupPlayerInputBinding(UEnhancedInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputBinding(PlayerInputComponent);

	if (AimAction)
	{
		PlayerInputComponent->BindAction(AimAction, ETriggerEvent::Started, this, &UShooterWeaponComponent::AimPressed);
		PlayerInputComponent->BindAction(AimAction, ETriggerEvent::Completed, this, &UShooterWeaponComponent::AimReleased);
	}
	if (EquipSlot1Action)
	{
		PlayerInputComponent->BindAction(EquipSlot1Action, ETriggerEvent::Started, this, &UShooterWeaponComponent::EquipSlot1);
	}
	if (FireAction)
	{
		PlayerInputComponent->BindAction(FireAction, ETriggerEvent::Started, this, &UShooterWeaponComponent::StartFire);
		PlayerInputComponent->BindAction(FireAction, ETriggerEvent::Completed, this, &UShooterWeaponComponent::StopFire);
	}
	if (ReloadAction)
	{
		PlayerInputComponent->BindAction(ReloadAction, ETriggerEvent::Started, this, &UShooterWeaponComponent::Reload);
	}
	if (EquipSlot2Action)
	{
		PlayerInputComponent->BindAction(EquipSlot2Action, ETriggerEvent::Started, this, &UShooterWeaponComponent::EquipSlot2);
	}
}

// 견착·정조준 중 카메라 위아래 한도. 이 범위를 넘으면 상체 보정이 한도에 걸려 총열이 조준선에서 벗어나고,
// 아래로 -83° 아래에서는 보정이 매 프레임 크게 바뀌어 애니메이션이 떨린다 (za.TestPitchSweep으로 측정: 정렬 유지 -75°~71°).
// AI가 조종하는 몸(적)의 탄선 그리기. 플레이어 탄선은 za.ShowDebug로 켠다.
TAutoConsoleVariable<float> CVarCoverPeekSpreadScale(TEXT("za.CoverPeekSpreadScale"), 0.6f,
	TEXT("엄폐에서 내밀어 쏠 때 퍼짐 배율 (엄폐 보너스)"));
static TAutoConsoleVariable<float> CVarAimPitchMin(
	TEXT("za.AimPitchMin"),
	-74.0f,
	TEXT("조준 중 카메라가 내려갈 수 있는 최저 Pitch(도)."));
static TAutoConsoleVariable<float> CVarAimPitchMax(
	TEXT("za.AimPitchMax"),
	70.0f,
	TEXT("조준 중 카메라가 올라갈 수 있는 최고 Pitch(도)."));
static TAutoConsoleVariable<float> CVarAimPitchLimitSpeed(
	TEXT("za.AimPitchLimitSpeed"),
	120.0f,
	TEXT("조준을 시작할 때 한도 밖에 있던 카메라를 한도 안으로 끌어오는 속도(도/초). 한 번에 바꾸면 화면이 튄다."));

// 조준 중이면 카메라 매니저의 Pitch 한도를 조준 범위로 서서히 좁히고, 아니면 기본값으로 되돌린다.
static void UpdateAimPitchLimit(const ACharacter* Owner, bool bAiming, float DeltaTime)
{
	const APlayerController* PC = Owner ? Cast<APlayerController>(Owner->GetController()) : nullptr;
	APlayerCameraManager* PCM = PC ? PC->PlayerCameraManager.Get() : nullptr;
	if (!PCM)
		return;
	const APlayerCameraManager* DefaultPCM = GetDefault<APlayerCameraManager>();
	const float TargetMin = bAiming ? CVarAimPitchMin.GetValueOnGameThread() : DefaultPCM->ViewPitchMin;
	const float TargetMax = bAiming ? CVarAimPitchMax.GetValueOnGameThread() : DefaultPCM->ViewPitchMax;
	if (!bAiming)
	{
		PCM->ViewPitchMin = TargetMin;
		PCM->ViewPitchMax = TargetMax;
		return;
	}
	// 지금 카메라 각도보다 느슨한 한도에서 시작해 목표까지 좁힌다 (카메라가 한도 밖이면 그 속도로 끌려온다)
	const float Pitch = FRotator::NormalizeAxis(PC->GetControlRotation().Pitch);
	const float Speed = CVarAimPitchLimitSpeed.GetValueOnGameThread();
	const float StartMin = FMath::Min(PCM->ViewPitchMin, Pitch);
	const float StartMax = FMath::Max(PCM->ViewPitchMax, Pitch);
	PCM->ViewPitchMin = FMath::FInterpConstantTo(FMath::Max(StartMin, DefaultPCM->ViewPitchMin), TargetMin, DeltaTime, Speed);
	PCM->ViewPitchMax = FMath::FInterpConstantTo(FMath::Min(StartMax, DefaultPCM->ViewPitchMax), TargetMax, DeltaTime, Speed);
}

void UShooterWeaponComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                           FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bDebugForceAim)
	{
		bDebugAimApplied = true;
		if (AimState != EAimState::Shoulder)
			SetAimState(EAimState::Shoulder);
	}
	else if (bDebugAimApplied)
	{
		bDebugAimApplied = false;
		SetAimState(EAimState::None);
	}

	if (GEngine && ZeroAngleDebug::IsShown())
	{
		GEngine->AddOnScreenDebugMessage(6, 0.1f, FColor::Cyan,
			FString::Printf(TEXT("Aim: %s"), *UEnum::GetValueAsString(AimState)));
	}

	if (bFireHeld)
	{
		TryFire();
	}
	// 달리기 시작하면 지향 사격 자세를 푼다
	if (IsHipAiming() && !CanHipAim())
	{
		HipAimUntil = -1.0;
		bHipFireQueued = false;
	}
	// 몸이 돌아오길 기다리던 첫 발 (Auto는 bFireHeld가 아래에서 이어 쏜다)
	if (bHipFireQueued && !bFireHeld)
	{
		TryFire();
	}
	UpdateAimPitchLimit(Cast<ACharacter>(GetOwner()), AimState != EAimState::None || IsHipAiming(), DeltaTime);
	TickRecoil(DeltaTime);
	TickShake(DeltaTime);
}

void UShooterWeaponComponent::SetAimState(EAimState NewState)
{
	if (AimState == NewState)
	{
		return;
	}
	AimState = NewState;
	// 조준을 풀면 조준 연속 발 수를 다시 센다
	if (NewState == EAimState::None)
		AimedStreak = 0;
	OnAimStateChanged.Broadcast(AimState);
}

void UShooterWeaponComponent::AimPressed()
{
	// 높은 엄폐 가운데에선 내밀 곳이 없어 조준하지 않는다. 단 벽 반대쪽(뚫린 쪽)을 보고 있으면 엄폐에서 떨어져 조준한다.
	if (UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
	{
		if (!Cover->CanAimNow() && !Cover->IsTransitioning() && Cover->IsLookingAwayFromWall())
			Cover->LeaveCover();
		if (!Cover->CanAimNow())
		{
			// 전환 클립 중이면 눌린 걸 기억해 둔다. 조준할 수 있게 되면(좌우 전환 75%) 엄폐 컴포넌트가 다시 누른다.
			bAimPressPending = Cover->IsTransitioning();
			return;
		}
	}
	bAimPressPending = false;
	CancelSprint();
	AimPressTime = GetWorld()->GetTimeSeconds();
	SetAimState(AimResolver.OnPressed(AimState));
}

void UShooterWeaponComponent::AimReleased()
{
	bAimPressPending = false;
	const float Held = static_cast<float>(GetWorld()->GetTimeSeconds() - AimPressTime);
	SetAimState(AimResolver.OnReleased(AimState, Held));
}

void UShooterWeaponComponent::BeginPlay()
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

AWeapon* UShooterWeaponComponent::GetCurrentWeapon() const
{
	return Weapons.IsValidIndex(CurrentSlot) ? Weapons[CurrentSlot].Get() : nullptr;
}

bool UShooterWeaponComponent::IsMuzzleBlocked(float NearDist) const
{
	const AWeapon* W = GetCurrentWeapon();
	if (!Me || !W || !GetWorld())
		return false;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MuzzleBlock), true);
	Params.AddIgnoredActor(Me);
	for (const AWeapon* X : Weapons)
		Params.AddIgnoredActor(X);
	// 화면 가운데가 가리키는 곳 (쏠 때와 같은 방법)
	FVector CamLoc, CamDir;
	Me->GetAimView(CamLoc, CamDir);
	const FVector CamEnd = CamLoc + CamDir * 10000.f;
	FHitResult Hit;
	const FVector Target = GetWorld()->LineTraceSingleByChannel(Hit, CamLoc, CamEnd, ECC_Bullet, Params) ? FVector(Hit.ImpactPoint) : CamEnd;
	const FVector Muzzle = W->GetMuzzleTransform().GetLocation();
	// 총구가 벽 속에 들어가 있으면 총구에서 시작한 선은 벽을 못 맞힌다. 어깨에서 총구까지도 본다.
	const FVector Shoulder = Me->GetMesh()->GetSocketLocation(TEXT("upperarm_r"));
	if (GetWorld()->LineTraceSingleByChannel(Hit, Shoulder, Muzzle, ECC_Visibility, Params))
	{
		UE_LOG(LogTemp, Verbose, TEXT("[Weapon] 총 막힘: 어깨→총구 %s (어깨에서 %.0fcm)"), *GetNameSafe(Hit.GetActor()), Hit.Distance);
		return true;
	}
	// 겨눈 곳이 가까우면(벽 자체를 겨눔) 막힌 게 아니다
	if (FVector::Dist(Muzzle, Target) <= NearDist + 20.f)
		return false;
	const FVector End = Muzzle + (Target - Muzzle).GetSafeNormal() * NearDist;
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Muzzle, End, ECC_Visibility, Params))
		return false;
	UE_LOG(LogTemp, Verbose, TEXT("[Weapon] 총 막힘: 총구→조준점 %s (총구에서 %.0fcm, 조준점까지 %.0fcm) 총구=(%.0f,%.0f,%.0f)"), *GetNameSafe(Hit.GetActor()), Hit.Distance,
		FVector::Dist(Muzzle, Target), Muzzle.X, Muzzle.Y, Muzzle.Z);
	return true;
}

void UShooterWeaponComponent::EquipSlot(int32 Index)
{
	if (!Weapons.IsValidIndex(Index) || Index == CurrentSlot || bSwitching)
	{
		return;
	}
	// 엄폐 전환 클립 중엔 무기를 바꾸지 않는다 (꺼내기 몽타주가 같은 슬롯이라 전환 클립을 끊는다)
	if (const UShooterCoverComponent* Cover = Me->GetCoverComp())
		if (Cover->IsTransitioning())
			return;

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
	GetWorld()->GetTimerManager().SetTimer(SwitchTimer, this, &UShooterWeaponComponent::EndSwitch, SwitchLockTime, false);
	if (New->GetData())
	{
		PlayCharacterMontage(Me, New->GetData()->EquipMontage, SwitchLockTime);
	}

	OnWeaponChanged.Broadcast(New);
}

void UShooterWeaponComponent::AttachToSocket(AWeapon* Weapon, FName Socket)
{
	if (Weapon && Me)
	{
		Weapon->AttachToComponent(Me->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, Socket);
	}
}

void UShooterWeaponComponent::OnSprintStarted()
{
	SetAimState(EAimState::None);
	StopFire();
	HipAimUntil = -1.0;
	bHipFireQueued = false;
}

void UShooterWeaponComponent::CancelSprint()
{
	if (Me && Me->GetMoveComp())
	{
		Me->GetMoveComp()->bSprintHeld = false;
	}
}

float UShooterWeaponComponent::GetCurrentSpread() const
{
	const AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData() || !Me)
	{
		return 0.f;
	}
	const UCharacterMovementComponent* Move = Me->GetCharacterMovement();
	const float Speed01 = Move && Move->MaxWalkSpeed > 0.f ? Me->GetVelocity().Size2D() / Move->MaxWalkSpeed : 0.f;
	return FRecoilModel::Spread(Weapon->GetData()->Spread, AimState, Bloom, Speed01, Me->bIsCrouched) * CoverPeekScale(CVarCoverPeekSpreadScale.GetValueOnGameThread());
}

float UShooterWeaponComponent::CoverPeekScale(float Scale) const
{
	const UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr;
	return Cover && Cover->IsPeeking() ? FMath::Max(Scale, 0.f) : 1.f;
}
