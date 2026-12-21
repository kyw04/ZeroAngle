// 장전: 시작·이어 하기·마무리·취소와 장전 소리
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

static TAutoConsoleVariable<float> CVarReloadBlendOutScale(
	TEXT("za.ReloadBlendOutScale"), 2.0f,
	TEXT("장전 몽타주가 끝나고 다음 동작으로 넘어가는 블렌드 시간 배율. 2면 2배 길게(50% 느리게)."));

void UShooterWeaponComponent::Reload()
{
	ResumeReload(0.f);
}

float UShooterWeaponComponent::GetReloadProgress() const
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

void UShooterWeaponComponent::ResumeReload(float Progress)
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || bReloading || bSwitching || !Weapon->GetData())
	{
		return;
	}
	// 엄폐 전환 클립(붙기·떼기 등) 중엔 장전하지 않는다. 같은 슬롯이라 장전 몽타주가 전환 클립을 끊는다.
	if (const UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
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
	GetWorld()->GetTimerManager().SetTimer(ReloadTimer, this, &UShooterWeaponComponent::FinishReload,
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

void UShooterWeaponComponent::ClearReloadSounds()
{
	if (UWorld* World = GetWorld())
		for (FTimerHandle& Handle : ReloadSoundTimers)
			World->GetTimerManager().ClearTimer(Handle);
	ReloadSoundTimers.Reset();
}

void UShooterWeaponComponent::FinishReload()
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

void UShooterWeaponComponent::CancelReload(float BlendOut)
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
