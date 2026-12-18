#include "PlayerWeaponComponent.h"
#include "PlayerCoverComponent.h"

#include "EnhancedInputComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "TPSPlayer.h"
#include "PlayerMoveComponent.h"
#include "PlayerAnim.h"
#include "Camera/CameraComponent.h"
#include "DrawDebugHelpers.h"
#include "ZeroAngleDebug.h"
#include "ShellCasing.h"
#include "Engine/StaticMesh.h"
#include "RecoilModel.h"
#include "DamageMath.h"
#include "HealthComponent.h"
#include "EnemyHealthComponent.h"
#include "ShootingTarget.h"
#include "GameFramework/DamageType.h"
#include "ImpactEffectsData.h"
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

namespace
{
	// 캐릭터 메시에서 몽타주를 재생한다. Duration이 0보다 크면 그 시간에 끝나도록 재생 속도를 맞춘다.
	void PlayCharacterMontage(const ACharacter* Character, UAnimMontage* Montage, float Duration = 0.f)
	{
		UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
		if (!Anim || !Montage)
		{
			return;
		}
		const float Rate = Duration > 0.f ? Montage->GetPlayLength() / Duration : 1.f;
		Anim->Montage_Play(Montage, Rate);
	}

	void StopCharacterMontage(const ACharacter* Character, UAnimMontage* Montage, float BlendOut = 0.2f)
	{
		UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
		if (Anim && Montage)
		{
			Anim->Montage_Stop(BlendOut, Montage);
		}
	}
}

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

// 견착·정조준 중 카메라 위아래 한도. 이 범위를 넘으면 상체 보정이 한도에 걸려 총열이 조준선에서 벗어나고,
// 아래로 -83° 아래에서는 보정이 매 프레임 크게 바뀌어 애니메이션이 떨린다 (za.TestPitchSweep으로 측정: 정렬 유지 -75°~71°).
// AI가 조종하는 몸(적)의 탄선 그리기. 플레이어 탄선은 za.ShowDebug로 켠다.
static TAutoConsoleVariable<float> CVarCoverPeekSpreadScale(TEXT("za.CoverPeekSpreadScale"), 0.6f,
	TEXT("엄폐에서 내밀어 쏠 때 퍼짐 배율 (엄폐 보너스)"));
static TAutoConsoleVariable<float> CVarCoverPeekRecoilScale(TEXT("za.CoverPeekRecoilScale"), 0.7f,
	TEXT("엄폐에서 내밀어 쏠 때 반동 배율 (엄폐 보너스)"));

static TAutoConsoleVariable<int32> CVarDebugAIShotLines(
	TEXT("za.DebugAIShotLines"), 0, TEXT("적(AI 몸)이 쏜 탄선 그리기 (0 = 끔, 1 = 켬)"));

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

void UPlayerWeaponComponent::TickComponent(float DeltaTime, ELevelTick TickType,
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

void UPlayerWeaponComponent::SetAimState(EAimState NewState)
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

void UPlayerWeaponComponent::AimPressed()
{
	// 높은 엄폐 가운데에선 내밀 곳이 없어 조준하지 않는다. 단 벽 반대쪽(뚫린 쪽)을 보고 있으면 엄폐에서 떨어져 조준한다.
	if (UPlayerCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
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

void UPlayerWeaponComponent::AimReleased()
{
	bAimPressPending = false;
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

bool UPlayerWeaponComponent::IsMuzzleBlocked(float NearDist) const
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

void UPlayerWeaponComponent::EquipSlot(int32 Index)
{
	if (!Weapons.IsValidIndex(Index) || Index == CurrentSlot || bSwitching)
	{
		return;
	}
	// 엄폐 전환 클립 중엔 무기를 바꾸지 않는다 (꺼내기 몽타주가 같은 슬롯이라 전환 클립을 끊는다)
	if (const UPlayerCoverComponent* Cover = Me->GetCoverComp())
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
	GetWorld()->GetTimerManager().SetTimer(SwitchTimer, this, &UPlayerWeaponComponent::EndSwitch, SwitchLockTime, false);
	if (New->GetData())
	{
		PlayCharacterMontage(Me, New->GetData()->EquipMontage, SwitchLockTime);
	}

	OnWeaponChanged.Broadcast(New);
}

void UPlayerWeaponComponent::AttachToSocket(AWeapon* Weapon, FName Socket)
{
	if (Weapon && Me)
	{
		Weapon->AttachToComponent(Me->GetMesh(), FAttachmentTransformRules::SnapToTargetNotIncludingScale, Socket);
	}
}

static TAutoConsoleVariable<float> CVarReloadBlendOutScale(
	TEXT("za.ReloadBlendOutScale"), 2.0f,
	TEXT("장전 몽타주가 끝나고 다음 동작으로 넘어가는 블렌드 시간 배율. 2면 2배 길게(50% 느리게)."));

void UPlayerWeaponComponent::Reload()
{
	ResumeReload(0.f);
}

float UPlayerWeaponComponent::GetReloadProgress() const
{
	const AWeapon* Weapon = GetCurrentWeapon();
	const UWeaponData* Data = Weapon ? Weapon->GetData() : nullptr;
	if (!bReloading || !Data || Data->ReloadTime <= KINDA_SMALL_NUMBER)
		return 0.f;
	const FTimerManager& TM = GetWorld()->GetTimerManager();
	const float Total = Data->ReloadTime * FMath::Clamp(Data->ReloadReadyRatio, 0.1f, 1.f);
	const float Elapsed = TM.IsTimerActive(ReloadTimer) ? Total - TM.GetTimerRemaining(ReloadTimer) : 0.f;
	return FMath::Clamp((ReloadStartProgress * Data->ReloadTime + Elapsed) / Data->ReloadTime, 0.f, 1.f);
}

void UPlayerWeaponComponent::ResumeReload(float Progress)
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || bReloading || bSwitching || !Weapon->GetData())
	{
		return;
	}
	// 엄폐 전환 클립(붙기·떼기 등) 중엔 장전하지 않는다. 같은 슬롯이라 장전 몽타주가 전환 클립을 끊는다.
	if (const UPlayerCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
	{
		if (Cover->IsTransitioning())
			return;
	}
	const UWeaponData* Data = Weapon->GetData();
	if (Weapon->AmmoInMag >= Data->MagazineSize)
	{
		return;
	}
	StopFire();
	bReloading = true;
	const float ReadyRatio = FMath::Clamp(Data->ReloadReadyRatio, 0.1f, 1.f);
	// 탄이 차는 시점 직전까지만 이어 간다 (타이머가 0이 되지 않게)
	Progress = FMath::Clamp(Progress, 0.f, ReadyRatio - 0.02f);
	ReloadStartProgress = Progress;
	Weapon->PlayReloadAnimation(Data->ReloadTime, Progress);
	PlayCharacterMontage(Me, Data->ReloadMontage, Data->ReloadTime);
	if (Progress > 0.f && Data->ReloadMontage)
		if (UAnimInstance* A = Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr)
			A->Montage_SetPosition(Data->ReloadMontage, Progress * Data->ReloadMontage->GetPlayLength());
	// 장전이 끝나고 다음 동작으로 넘어가는 블렌드 아웃을 늘린다 (za.ReloadBlendOutScale, 2 = 2배 길게 = 50% 느리게)
	if (UAnimInstance* Anim = Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr)
		if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Data->ReloadMontage))
			Instance->DefaultBlendTimeMultiplier = FMath::Max(CVarReloadBlendOutScale.GetValueOnGameThread(), 0.1f);
	// 탄은 ReloadReadyRatio 시점에 찬다 (남은 애니메이션은 FinishReload에서 부드럽게 끊는다)
	GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &UPlayerWeaponComponent::FinishReload,
		Data->ReloadTime * (ReadyRatio - Progress), false);

	// 재장전 소리: 정해진 순간마다 총 위치에서 낸다
	ClearReloadSounds();
	const bool bStartedEmpty = Weapon->AmmoInMag <= 0;
	for (const FReloadSoundCue& Cue : Data->ReloadSounds)
	{
		if (!Cue.Sound || (Cue.bOnlyWhenEmpty && !bStartedEmpty))
			continue;
		// 이어서 할 때 이미 지난 소리는 다시 내지 않는다
		if (Progress > 0.f && Cue.Time < Progress)
			continue;
		USoundBase* Sound = Cue.Sound;
		TWeakObjectPtr<AWeapon> WeakWeapon(Weapon);
		auto Play = [this, Sound, WeakWeapon]()
		{
			if (AWeapon* W = WeakWeapon.Get())
				UGameplayStatics::PlaySoundAtLocation(this, Sound, W->GetActorLocation());
		};
		const float Delay = (FMath::Clamp(Cue.Time, 0.f, 1.f) - Progress) * Data->ReloadTime;
		if (Delay <= KINDA_SMALL_NUMBER)
		{
			Play();
			continue;
		}
		FTimerHandle& Handle = ReloadSoundTimers.AddDefaulted_GetRef();
		GetWorld()->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, Play), Delay, false);
	}
}

void UPlayerWeaponComponent::ClearReloadSounds()
{
	if (UWorld* World = GetWorld())
		for (FTimerHandle& Handle : ReloadSoundTimers)
			World->GetTimerManager().ClearTimer(Handle);
	ReloadSoundTimers.Reset();
}

void UPlayerWeaponComponent::FinishReload()
{
	bReloading = false;
	ClearReloadSounds();
	if (AWeapon* Weapon = GetCurrentWeapon())
	{
		if (const UWeaponData* Data = Weapon->GetData())
		{
			// 애니메이션이 아직 남았으면(ReloadReadyRatio < 1) 부드럽게 끊고 다음 동작으로 넘긴다
			if (Data->ReloadReadyRatio < 1.f && Data->ReloadMontage)
				StopCharacterMontage(Me, Data->ReloadMontage, Data->ReloadMontage->BlendOut.GetBlendTime() * FMath::Max(CVarReloadBlendOutScale.GetValueOnGameThread(), 0.1f));
			Weapon->AmmoInMag = Weapon->GetData()->MagazineSize;
			// 연출이 아직 남아 있어도 정리하고, 새 탄창 상태(총알 있음, 슬라이드 앞)로 맞춘다.
			Weapon->StopReloadAnimation();
		}
	}
}

void UPlayerWeaponComponent::CancelReload(float BlendOut)
{
	if (!bReloading)
	{
		return;
	}
	bReloading = false;
	GetWorld()->GetTimerManager().ClearTimer(ReloadTimer);
	ClearReloadSounds();
	if (AWeapon* Weapon = GetCurrentWeapon())
	{
		Weapon->StopReloadAnimation();
		if (Weapon->GetData())
		{
			StopCharacterMontage(Me, Weapon->GetData()->ReloadMontage, BlendOut);
		}
	}
}

void UPlayerWeaponComponent::StartFire()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData())
	{
		return;
	}
	// 전력질주 중 발사 버튼은 질주를 끊지 않는다(달리는 중엔 쏘지 않으므로). TryFire가 막는다.
	if (Weapon->GetData()->FireMode == EFireMode::Auto)
	{
		bFireHeld = true; // 다음 Tick부터 TryFire 반복
	}
	TryFire();
}

void UPlayerWeaponComponent::StopFire()
{
	// Auto는 버튼을 떼면 대기 중인 첫 발도 취소한다 (Semi는 누른 한 발을 쏜다)
	if (bFireHeld)
		bHipFireQueued = false;
	bFireHeld = false;
	ShotIndex = 0;

	// 누적된 반동 중 일부만 되돌린다
	const AWeapon* Weapon = GetCurrentWeapon();
	if (Weapon && Weapon->GetData())
	{
		RecoveryRemaining += RecoilAccum * Weapon->GetData()->Recoil.RecoveryFraction;
	}
	RecoilAccum = FVector2D::ZeroVector;
}

void UPlayerWeaponComponent::TickRecoil(float DeltaTime)
{
	const AWeapon* Weapon = GetCurrentWeapon();
	APlayerController* PC = Me ? Cast<APlayerController>(Me->GetController()) : nullptr;
	if (!Weapon || !Weapon->GetData() || !PC)
	{
		return;
	}
	const UWeaponData* Data = Weapon->GetData();

	if (!bFireHeld)
	{
		Bloom = FMath::Max(0.f, Bloom - Data->Spread.RecoverPerSecond * DeltaTime);
	}

	const FRotator Cur = PC->GetControlRotation();
	// 플레이어가 마우스로 직접 내린 만큼은 되돌릴 양에서 뺀다
	if (bHasLastRot && !RecoveryRemaining.IsNearlyZero())
	{
		const FRotator Delta = (Cur - LastControlRot).GetNormalized();
		if (RecoveryRemaining.X > 0.f && Delta.Pitch < 0.f)
		{
			RecoveryRemaining.X = FMath::Max(0.f, RecoveryRemaining.X + Delta.Pitch);
		}
		if (RecoveryRemaining.Y > 0.f && Delta.Yaw < 0.f)
		{
			RecoveryRemaining.Y = FMath::Max(0.f, RecoveryRemaining.Y + Delta.Yaw);
		}
		else if (RecoveryRemaining.Y < 0.f && Delta.Yaw > 0.f)
		{
			RecoveryRemaining.Y = FMath::Min(0.f, RecoveryRemaining.Y + Delta.Yaw);
		}
	}

	if (!bFireHeld && !RecoveryRemaining.IsNearlyZero())
	{
		const float Mag = RecoveryRemaining.Size();
		const float Take = FMath::Min(Data->Recoil.RecoveryRate * DeltaTime, Mag);
		const FVector2D Step = RecoveryRemaining / Mag * Take;
		FRotator Rot = Cur;
		Rot.Pitch = FRotator::NormalizeAxis(Rot.Pitch - Step.X);
		Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw - Step.Y);
		PC->SetControlRotation(Rot);
		RecoveryRemaining -= Step;
	}

	LastControlRot = PC->GetControlRotation();
	bHasLastRot = true;
}

void UPlayerWeaponComponent::OnSprintStarted()
{
	SetAimState(EAimState::None);
	StopFire();
	HipAimUntil = -1.0;
	bHipFireQueued = false;
}

void UPlayerWeaponComponent::CancelSprint()
{
	if (Me && Me->GetMoveComp())
	{
		Me->GetMoveComp()->bSprintHeld = false;
	}
}

// 지향 사격 첫 발: 총열 오차(도)가 이 안에 들어오거나 za.HipAimMaxWait초가 지나면 쏜다
static TAutoConsoleVariable<float> CVarHipAimFireBarrelError(
	TEXT("za.HipAimFireBarrelError"),
	1.5f,
	TEXT("지향 사격 첫 발이 나가는 총열-조준선 오차 한도(도)."));
static TAutoConsoleVariable<float> CVarHipAimMaxWait(
	TEXT("za.HipAimMaxWait"),
	0.5f,
	TEXT("지향 사격 첫 발을 몸이 돌아올 때까지 기다리는 최대 시간(초)."));

bool UPlayerWeaponComponent::IsHipAiming() const
{
	return AimState == EAimState::None && GetWorld() && GetWorld()->GetTimeSeconds() < HipAimUntil;
}

bool UPlayerWeaponComponent::CanFireWhileMoving() const
{
	const UPlayerMoveComponent* Move = Me ? Me->GetMoveComp() : nullptr;
	if (!Move)
		return false;
	const bool bMoving = Me->GetVelocity().Size2D() > 50.f;
	if (!bMoving || Me->bIsCrouched || AimState != EAimState::None)
		return true; // 멈춤·앉기·견착/정조준(조준 중엔 걷기 속도)
	return Move->bWalkToggled && !Move->bSprintHeld;
}

bool UPlayerWeaponComponent::CanHipAim() const
{
	const UPlayerMoveComponent* Move = Me ? Me->GetMoveComp() : nullptr;
	if (!Move || Move->bSprintHeld)
		return false;
	return CanFireWhileMoving();
}

bool UPlayerWeaponComponent::PrepareHipShot()
{
	if (AimState != EAimState::None || !CanHipAim())
	{
		bHipFireQueued = false;
		return true;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (!IsHipAiming())
		HipFireDeadline = Now + CVarHipAimMaxWait.GetValueOnGameThread(); // 새로 자세를 잡는다: 몸이 돌아올 때까지 첫 발을 기다린다
	HipAimUntil = Now + HipAimHoldTime;
	// 컨트롤러 종류와 상관없이(플레이어·AI) 컨트롤 회전과 몸 방향 차이를 본다
	const float YawGap = Me->GetController() ? FMath::Abs(FMath::FindDeltaAngleDegrees(Me->GetActorRotation().Yaw, Me->GetControlRotation().Yaw)) : 0.f;
	// 캡슐이 돌아와도 보이는 몸·총열은 조금 늦으므로 총열이 조준선에 들어올 때(지난 프레임 오차)까지 기다린다
	const UPlayerAnim* Anim = Me->GetMesh() ? Cast<UPlayerAnim>(Me->GetMesh()->GetAnimInstance()) : nullptr;
	// 자세가 대충인 몸(먼·화면 밖 적)은 지난 자세의 총열로 재면 안 맞으므로 이 검사를 건너뛴다 (플레이어는 해당 없음)
	const bool bBarrelOnTarget = !Anim || Anim->IsPoseApproximate() || (Anim->AimSpineAlpha > 0.9f && Anim->DebugAimError.GetAbsMax() <= CVarHipAimFireBarrelError.GetValueOnGameThread());
	if ((YawGap > HipAimFireYaw || !bBarrelOnTarget) && Now < HipFireDeadline)
	{
		bHipFireQueued = true;
		return false;
	}
	bHipFireQueued = false;
	return true;
}

void UPlayerWeaponComponent::TryFire()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData() || !Me)
	{
		return;
	}
	const UWeaponData* Data = Weapon->GetData();

	// 엄폐 중엔 조준(내밀기)해야만 쏜다. 숨은 채 쏘는 블라인드 파이어는 없다.
	// 단 벽 반대쪽(뚫린 쪽)을 보고 쏘면 엄폐에서 떨어져 그대로 쏜다.
	if (UPlayerCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsInCover() && AimState == EAimState::None && !Cover->IsTransitioning() && Cover->IsLookingAwayFromWall())
			Cover->LeaveCover();
		if (Cover->IsInCover() && AimState == EAimState::None)
		{
			bHipFireQueued = false;
			bFireHeld = false;
			return;
		}
	}

	// 달리기·전력질주로 움직이는 중엔 쏘지 않는다. 누르고 있으면(연사) 걷거나 멈추는 순간부터 쏜다.
	if (!CanFireWhileMoving())
	{
		bHipFireQueued = false;
		return;
	}

	if (Weapon->AmmoInMag <= 0)
	{
		// 빈 소리만. 자동 재장전은 하지 않는다.
		bFireHeld = false;
		if (!bReloading && !bSwitching)
		{
			if (GEngine && ZeroAngleDebug::IsShown())
			{
				GEngine->AddOnScreenDebugMessage(7, 0.5f, FColor::Yellow, TEXT("*딸깍* 탄 없음"));
			}
			if (Data->DryFireSound)
			{
				UGameplayStatics::PlaySound2D(this, Data->DryFireSound);
			}
		}
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (!FireGate.CanFire(Now, Weapon->AmmoInMag, bReloading, bSwitching))
	{
		return;
	}
	if (!PrepareHipShot())
	{
		return;
	}
	// 엄폐 끝에서 총이 벽에 걸려 몸을 더 내미는 중이면 다 나간 뒤에 쏜다
	if (const UPlayerCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsPeekClearing())
		{
			bHipFireQueued = true;
			return;
		}
	}
	// 하이 레디에서 팔을 다 뻗은 뒤에만 쏜다 (벽 앞이면 허용된 만큼 뻗은 것이 다 뻗은 것). 안 됐으면 기다렸다가 쏜다.
	if (const UPlayerAnim* ArmAnim = Me->GetMesh() ? Cast<UPlayerAnim>(Me->GetMesh()->GetAnimInstance()) : nullptr)
	{
		if (ArmAnim->ReadyAlpha > 0.0f && (!ArmAnim->bIsAiming || !ArmAnim->IsArmExtended()))
		{
			bHipFireQueued = true;
			return;
		}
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

	FVector CameraLoc, CameraDir;
	Me->GetAimView(CameraLoc, CameraDir);
	const float Speed01 = Me->GetCharacterMovement() && Me->GetCharacterMovement()->MaxWalkSpeed > 0.f
		? Me->GetVelocity().Size2D() / Me->GetCharacterMovement()->MaxWalkSpeed
		: 0.f;
	// 조준하고 쏜 연속 첫 몇 발(AimedPerfectShots)은 퍼짐 없이 화면 가운데 점으로 간다
	AimedStreak = FRecoilModel::NextAimedStreak(Data->Spread, AimState, AimedStreak, Now - LastShotTime);
	LastShotTime = Now;
	// 퍼짐 없는 첫 몇 발은 거의 멈춰 서서 쐈을 때만 (뛰면서 쏴도 정확하면 엄폐할 이유가 없다)
	const float SpreadDeg = FRecoilModel::IsPerfectAimedShot(Data->Spread, AimState, AimedStreak) && Speed01 < 0.2f
		? 0.f
		: FRecoilModel::Spread(Data->Spread, AimState, Bloom, Speed01, Me->bIsCrouched) * CoverPeekScale(CVarCoverPeekSpreadScale.GetValueOnGameThread());
	const FVector AimDir = RecoilRandom.VRandCone(CameraDir, FMath::DegreesToRadians(SpreadDeg));
	Bloom = FMath::Min(Bloom + Data->Spread.PerShot, Data->Spread.Max);
	const FVector MuzzleLoc = Weapon->GetMuzzleTransform().GetLocation();
	const FHitscanResult Result = UHitscanLibrary::Trace(GetWorld(), CameraLoc, AimDir, MuzzleLoc, Data->Range, Ignore);

	if (Me->IsBodyLogVerbose() ? CVarDebugAIShotLines.GetValueOnGameThread() != 0 : ZeroAngleDebug::IsShown())
		DrawDebugLine(GetWorld(), MuzzleLoc, Result.TraceEnd, Result.bHit ? FColor::Red : FColor::Yellow, false, 1.0f, 0, 0.5f);
	// 탄이 엉뚱한 방향(예: 하늘)으로 나가는지 추적용: 카메라 정면과 실제 탄 방향(총구→끝점)의 차이
	{
		const FVector CamFwd = CameraDir;
		const FVector ShotDirLog = (Result.TraceEnd - MuzzleLoc).GetSafeNormal();
		const FString ShotLog = FString::Printf(TEXT("[Shot] %s 조준=%s 지향자세=%d 카메라Pitch=%.1f 탄Pitch=%.1f 카메라-탄 각도=%.1f 퍼짐=%.1f 연속조준=%d 맞음=%s 거리=%.0f 총구-카메라=%.0fcm"),
			*Me->GetName(), *UEnum::GetValueAsString(AimState), IsHipAiming() ? 1 : 0, CamFwd.Rotation().Pitch, ShotDirLog.Rotation().Pitch,
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(CamFwd, ShotDirLog), -1.0, 1.0))), SpreadDeg, AimedStreak,
			Result.bHit ? *GetNameSafe(Result.Hit.GetActor()) : TEXT("없음"), FVector::Dist(MuzzleLoc, Result.TraceEnd), FVector::Dist(MuzzleLoc, CameraLoc));
		if (Me->IsBodyLogVerbose())
		{
			UE_LOG(LogTemp, Verbose, TEXT("%s"), *ShotLog);
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("%s"), *ShotLog);
		}
	}

	Weapon->PlayFireEffects();
	PlayFireFeedback(Weapon, Data);
	SpawnImpact(Result);
	if (Result.bHit && Result.Hit.GetActor())
	{
		// 머리 전용 판정 컴포넌트(태그 "Head")에 맞았으면 헤드샷
		FHitResult Hit = Result.Hit;
		if (Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("Head")))
		{
			Hit.BoneName = TEXT("head");
		}
		const float Damage = FDamageMath::Compute(Data->Damage, Hit.BoneName, Data->HeadMultiplier);
		const FVector ShotDir = (Result.TraceEnd - MuzzleLoc).GetSafeNormal();
		AActor* Victim = Result.Hit.GetActor();
		UHealthComponent* VictimHealth = Victim->FindComponentByClass<UHealthComponent>();
		const bool bHealthWasAlive = VictimHealth && !VictimHealth->IsDead();
		const AShootingTarget* Target = Cast<AShootingTarget>(Victim);
		const bool bTargetWasUp = Target && Target->IsStanding();
		// 적(AI) 체력: 실제로 깎였을 때만 명중 표시 (아군 오사는 무시돼 안 깎인다)
		const UEnemyHealthComponent* EnemyHealth = VictimHealth ? nullptr : Victim->FindComponentByClass<UEnemyHealthComponent>();
		const float EnemyRatioBefore = EnemyHealth && !EnemyHealth->IsDead() ? EnemyHealth->GetHealthRatio() : -1.f;

		UGameplayStatics::ApplyPointDamage(Victim, Damage, ShotDir, Hit,
			Me->GetController(), Me, UDamageType::StaticClass());

		EHitKind Kind = EHitKind::None;
		if (bHealthWasAlive)
		{
			Kind = VictimHealth->IsDead() ? EHitKind::Kill
				: (FDamageMath::Compute(1.f, Hit.BoneName, 2.f) > 1.f ? EHitKind::Head : EHitKind::Body);
		}
		else if (EnemyRatioBefore >= 0.f && EnemyHealth->GetHealthRatio() < EnemyRatioBefore)
		{
			Kind = EnemyHealth->IsDead() ? EHitKind::Kill
				: (FDamageMath::Compute(1.f, Hit.BoneName, 2.f) > 1.f ? EHitKind::Head : EHitKind::Body);
		}
		else if (bTargetWasUp)
		{
			Kind = EHitKind::Body;
		}
		if (Kind != EHitKind::None)
		{
			OnHitConfirmed.Broadcast(Kind);
		}
	}
	OnShotFired.Broadcast(Result);

	// 반동은 트레이스 뒤에 적용한다 (이번 발은 조준점 그대로 나가고, 다음 발부터 튄다)
	const FVector2D Kick = FRecoilModel::Kick(Data->Recoil, ShotIndex - 1, AimState, RecoilRandom) * CoverPeekScale(CVarCoverPeekRecoilScale.GetValueOnGameThread());
	if (APlayerController* PC = Cast<APlayerController>(Me->GetController()))
	{
		FRotator Rot = PC->GetControlRotation();
		Rot.Pitch = FRotator::NormalizeAxis(Rot.Pitch + Kick.X);
		Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw + Kick.Y);
		PC->SetControlRotation(Rot);
		LastControlRot = Rot;
		bHasLastRot = true;
	}
	RecoilAccum += Kick;
}

void UPlayerWeaponComponent::EjectCasing(const FTransform& Muzzle, const UWeaponData* Data)
{
	if (Data->CasingMeshes.Num() == 0)
		return;
	UStaticMesh* CaseMesh = Data->CasingMeshes[FMath::RandHelper(Data->CasingMeshes.Num())];
	if (!CaseMesh)
		return;
	const FVector Loc = Muzzle.TransformPosition(Data->CasingEjectOffset);
	const FRotator Rot(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AShellCasing* Casing = GetWorld()->SpawnActor<AShellCasing>(AShellCasing::StaticClass(), Loc, Rot, Params);
	if (!Casing)
		return;
	const FVector LocalVel = Data->CasingEjectVelocity * FVector(FMath::FRandRange(0.8f, 1.2f), FMath::FRandRange(0.8f, 1.2f), FMath::FRandRange(0.8f, 1.2f));
	const FVector Velocity = Muzzle.TransformVectorNoScale(LocalVel) + (Me ? Me->GetVelocity() : FVector::ZeroVector);
	const FVector Spin(FMath::FRandRange(-1500.f, 1500.f), FMath::FRandRange(-1500.f, 1500.f), FMath::FRandRange(-1500.f, 1500.f));
	Casing->Launch(CaseMesh, Data->CasingDropSounds, Velocity, Spin);
}

void UPlayerWeaponComponent::PlayFireFeedback(AWeapon* Weapon, const UWeaponData* Data)
{
	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	if (Data->MuzzleFlash)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Data->MuzzleFlash, Muzzle.GetLocation(), Muzzle.Rotator());
	}
	if (Data->FireSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Data->FireSound, Muzzle.GetLocation());
	}
	EjectCasing(Muzzle, Data);
	PlayCharacterMontage(Me, (Me->bIsCrouched && Data->CrouchFireMontage) ? Data->CrouchFireMontage.Get() : Data->FireMontage.Get());

	// 조준 단계별 셰이크 배율: 지향 1, 견착 0.7, 정조준 0.5 (반동 배율과 같은 값)
	float Scale = 1.f;
	if (AimState == EAimState::Shoulder)
	{
		Scale = Data->Recoil.ShoulderMultiplier;
	}
	else if (AimState == EAimState::ADS)
	{
		Scale = Data->Recoil.ADSMultiplier;
	}
	ShakeAmount = FMath::Min(ShakeAmount + Data->FireShake * Scale, 3.f);
}

void UPlayerWeaponComponent::TickShake(float DeltaTime)
{
	// 화면 흔들림은 플레이어 카메라에만
	UCameraComponent* Camera = Me && Me->IsPlayerControlled() ? Me->GetCamera() : nullptr;
	if (!Camera)
	{
		return;
	}
	if (!bHasCameraBase)
	{
		CameraBaseRot = Camera->GetRelativeRotation();
		bHasCameraBase = true;
	}
	if (ShakeAmount <= KINDA_SMALL_NUMBER)
	{
		if (ShakeAmount != 0.f)
		{
			ShakeAmount = 0.f;
			Camera->SetRelativeRotation(CameraBaseRot);
		}
		return;
	}
	ShakeAmount *= FMath::Exp(-18.f * DeltaTime);
	const FRotator Jitter(RecoilRandom.FRandRange(-1.f, 1.f) * ShakeAmount, 0.f, RecoilRandom.FRandRange(-1.f, 1.f) * ShakeAmount);
	Camera->SetRelativeRotation(CameraBaseRot + Jitter);
}

void UPlayerWeaponComponent::SpawnImpact(const FHitscanResult& Result)
{
	if (!Result.bHit || !ImpactEffects)
	{
		return;
	}
	// 사람(플레이어·적)에 맞으면 물리 재질과 상관없이 Flesh(SurfaceType4, DefaultEngine.ini) 효과 = 피
	const bool bHitPawn = Cast<APawn>(Result.Hit.GetActor()) != nullptr;
	const EPhysicalSurface Surface = bHitPawn ? SurfaceType4
		: Result.Hit.PhysMaterial.IsValid() ? Result.Hit.PhysMaterial->SurfaceType.GetValue()
		: SurfaceType_Default;
	const FImpactEffect& Effect = ImpactEffects->Find(Surface);
	const FVector Location = Result.Hit.ImpactPoint;
	const FVector Normal = Result.Hit.ImpactNormal;

	if (Effect.Decal)
	{
		FRotator Rot = FRotationMatrix::MakeFromX(-Normal).Rotator();
		Rot.Roll = RecoilRandom.FRandRange(0.f, 360.f);
		if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Effect.Decal, Effect.DecalSize, Location, Rot, 0.f))
		{
			Decal->SetFadeOut(8.f, 2.f, true); // 10초 뒤 사라짐
		}
	}
	if (Effect.Particles)
	{
		const FRotator PRot = Effect.bParticleUpAlongNormal ? FRotationMatrix::MakeFromZ(Normal).Rotator() : Normal.Rotation();
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Effect.Particles, Location + Normal * Effect.ParticleOffset,
			PRot, FVector(FMath::Max(Effect.ParticleScale, 0.01f)));
	}
	if (Effect.Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Effect.Sound, Location);
	}
}

float UPlayerWeaponComponent::GetCurrentSpread() const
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

float UPlayerWeaponComponent::CoverPeekScale(float Scale) const
{
	const UPlayerCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr;
	return Cover && Cover->IsPeeking() ? FMath::Max(Scale, 0.f) : 1.f;
}
