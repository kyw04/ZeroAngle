#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterComponentBase.h"
#include "Weapon/AimInputResolver.h"
#include "Weapon/WeaponTypes.h"
#include "Weapon/FireGate.h"
#include "Weapon/HitscanLibrary.h"
#include "ShooterWeaponComponent.generated.h"

class AWeapon;
class UWeaponData;
class UImpactEffectsData;
struct FHitscanResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAimStateChanged, EAimState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWeaponChanged, AWeapon*, NewWeapon);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHitConfirmed, EHitKind, Kind);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnShotFired, const FHitscanResult&, Result);

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UShooterWeaponComponent : public UShooterComponentBase
{
	GENERATED_BODY()

public:
	UShooterWeaponComponent();

	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure)
	EAimState GetAimState() const { return AimState; }

	UFUNCTION(BlueprintCallable)
	void SetAimState(EAimState NewState);

	UPROPERTY(BlueprintAssignable)
	FOnAimStateChanged OnAimStateChanged;

	UPROPERTY(BlueprintAssignable)
	FOnWeaponChanged OnWeaponChanged;

	UPROPERTY(BlueprintAssignable)
	FOnShotFired OnShotFired;

	// 맞춘 결과(몸/머리/처치). 히트마커가 쓴다.
	UPROPERTY(BlueprintAssignable)
	FOnHitConfirmed OnHitConfirmed;

	// 현재 탄 퍼짐 원뿔 반각(도). 크로스헤어가 쓴다.
	UFUNCTION(BlueprintPure)
	float GetCurrentSpread() const;

	// 시작 때 스폰되는 무기. 0번이 처음 손에 든다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Weapon)
	TArray<TObjectPtr<UWeaponData>> StartingWeapons;

	UFUNCTION(BlueprintPure)
	AWeapon* GetCurrentWeapon() const;
	// 화면 가운데를 향해 총구에서 쏘면 NearDist 안에서 벽 같은 데 막히나 (엄폐 끝에서 총이 벽에 걸렸는지)
	bool IsMuzzleBlocked(float NearDist) const;

	UFUNCTION(BlueprintCallable)
	void EquipSlot(int32 Index);

	bool IsSwitching() const { return bSwitching; }

	// 지향 사격 자세: 조준 버튼 없이 쏠 때(전력질주·달리기 중이 아니면) 잠깐 카메라 방향으로 몸을 돌려 조준 자세로 쏜다.
	// 카메라(줌·시점)는 바뀌지 않는다. 마지막 발사 뒤 HipAimHoldTime 동안 유지된다.
	bool IsHipAiming() const;

	// 지금 움직임으로 쏠 수 있는지: 멈춰 있거나, 걷기(걷기 토글·견착/정조준)거나, 앉아 있을 때만 쏜다.
	// 달리기·전력질주로 움직이는 중엔 쏘지 않고 크로스헤어도 숨긴다.
	bool CanFireWhileMoving() const;

	UPROPERTY(EditAnywhere, Category = Weapon)
	float HipAimHoldTime = 1.0f;

	// 몸이 카메라 방향에서 이 각도(도) 안으로 들어와야 첫 발이 나간다. 최대 za.HipAimMaxWait초까지만 기다린다.
	UPROPERTY(EditAnywhere, Category = Weapon)
	float HipAimFireYaw = 10.0f;

	// 재장전 시작. 이미 재장전·교체 중이면 무시한다. 탄창 교체 연출은 AWeapon이 재생한다.
	UFUNCTION(BlueprintCallable)
	void Reload();
	// 멈췄던 장전을 이어서 한다 (Progress = 장전 시간 중 이미 지난 비율). 엄폐 전환 클립 동안 멈췄다가 이어 할 때 쓴다
	void ResumeReload(float Progress);
	// 지금 장전이 장전 시간 중 얼마나 지났는지 (0~1). 장전 중이 아니면 0
	float GetReloadProgress() const;

	UFUNCTION(BlueprintPure)
	bool IsReloading() const { return bReloading; }
	// 장전을 멈춘다 (탄은 그대로). BlendOut은 장전 몽타주를 빼는 시간: 엄폐 전환 클립은 같은 슬롯이라 0으로 바로 뺀다
	// (가산 장전이 빠지는 동안 전환 클립이 섞이면 몸이 40cm 꺼졌다 올라온다).
	void CancelReload(float BlendOut = 0.2f);

	// 사격 시작. Semi는 한 발, Auto는 StopFire까지 연사한다. 사격 시 전력질주를 해제한다.
	UFUNCTION(BlueprintCallable)
	void StartFire();

	// 사격 중지. 반동용 연속 발사 번호(ShotIndex)를 0으로 되돌린다.
	UFUNCTION(BlueprintCallable)
	void StopFire();

	UFUNCTION(BlueprintPure)
	int32 GetShotIndex() const { return ShotIndex; }

	// 전력질주 입력이 들어왔을 때: 조준 해제 + 사격 중지
	void OnSprintStarted();

	// 테스트용: 우클릭 누름/뗌과 같은 경로 (엄폐 조준 제한 포함)
	void PressAim() { AimPressed(); }
	void ReleaseAim() { AimReleased(); }
	// 전환 중이라 막혔던 우클릭을 아직 누르고 있으면 다시 눌러 조준한다
	void RetryPendingAim() { if (bAimPressPending) AimPressed(); }
	// 몸(팔)이 준비되길 기다리던 한 발을 버린다 (AI가 숨을 때. 플레이어 입력 경로는 쓰지 않는다)
	void CancelQueuedShot() { bHipFireQueued = false; }

protected:
	// 표면별 탄착 효과
	UPROPERTY(EditAnywhere, Category = Effects)
	TObjectPtr<UImpactEffectsData> ImpactEffects;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> AimAction;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> EquipSlot1Action;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> EquipSlot2Action;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> ReloadAction;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> FireAction;

	// 교체 중 사격 불가 시간. 교체 애니메이션이 들어오면 몽타주 노티파이로 대체한다(Task 10).
	UPROPERTY(EditAnywhere, Category = Weapon)
	float SwitchLockTime = 0.4f;

	virtual void BeginPlay() override;

private:
	void AimPressed();
	void AimReleased();
	void EquipSlot1() { EquipSlot(0); }
	void EquipSlot2() { EquipSlot(1); }
	void AttachToSocket(AWeapon* Weapon, FName Socket);
	void EndSwitch() { bSwitching = false; }
	void FinishReload();
	void TryFire();
	// 지금 상태(정지·걷기)에서 지향 사격 자세를 쓸 수 있는지. 전력질주나 달려서 이동 중이면 false.
	bool CanHipAim() const;
	// 지향 사격 자세를 켜고 몸이 돌아올 때까지 첫 발을 미룰지 정한다. 쏴도 되면 true.
	bool PrepareHipShot();
	double HipAimUntil = -1.0;
	double HipFireDeadline = -1.0;
	bool bHipFireQueued = false;
	void CancelSprint();
	void TickRecoil(float DeltaTime);
	void TickShake(float DeltaTime);
	void PlayFireFeedback(AWeapon* Weapon, const UWeaponData* Data);
	void SpawnImpact(const FHitscanResult& Result);

	UPROPERTY()
	TArray<TObjectPtr<AWeapon>> Weapons;

	int32 CurrentSlot = INDEX_NONE;
	bool bSwitching = false;
	bool bReloading = false;
	float ReloadStartProgress = 0.f;	// 이번 장전을 이어서 시작한 비율
	FTimerHandle SwitchTimer;
	FTimerHandle ReloadTimer;
	// 재장전 소리 예약 (재장전이 끊기면 지운다)
	TArray<FTimerHandle> ReloadSoundTimers;
	void ClearReloadSounds();
	// 엄폐에서 내밀어 쏘는 중이면 Scale, 아니면 1 (엄폐 보너스)
	float CoverPeekScale(float Scale) const;
	// 배출구에서 탄피를 튕겨 낸다 (WeaponData의 CasingMeshes가 비어 있으면 아무것도 안 함)
	void EjectCasing(const FTransform& Muzzle, const class UWeaponData* Data);

	FFireGate FireGate;
	bool bFireHeld = false;
	int32 ShotIndex = 0;
	// 조준하고 쏜 연속 발 수와 마지막 발사 시각 (FRecoilModel::NextAimedStreak)
	int32 AimedStreak = 0;
	double LastShotTime = -100.0;

	// 반동·퍼짐 상태
	FRandomStream RecoilRandom;
	FVector2D RecoilAccum = FVector2D::ZeroVector;       // 이번 연사에서 누적된 반동 (Pitch, Yaw)
	FVector2D RecoveryRemaining = FVector2D::ZeroVector; // 아직 되돌려야 할 양
	float Bloom = 0.f;
	FRotator LastControlRot = FRotator::ZeroRotator;
	bool bHasLastRot = false;

	float ShakeAmount = 0.f;
	FRotator CameraBaseRot = FRotator::ZeroRotator;
	bool bHasCameraBase = false;

	EAimState AimState = EAimState::None;

public:
	// 테스트용: 켜면 키 입력 없이 견착 상태를 강제한다 (PIE 중 MCP로 조작)
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDebugForceAim = false;
private:
	bool bDebugAimApplied = false;
	FAimInputResolver AimResolver;
	double AimPressTime = 0.0;
	// 전환 중 우클릭이 막혔고 아직 떼지 않았다
	bool bAimPressPending = false;
};
