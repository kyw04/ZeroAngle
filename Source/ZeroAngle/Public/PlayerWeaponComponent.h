#pragma once

#include "CoreMinimal.h"
#include "PlayerBaseComponent.h"
#include "AimInputResolver.h"
#include "WeaponTypes.h"
#include "FireGate.h"
#include "HitscanLibrary.h"
#include "PlayerWeaponComponent.generated.h"

class AWeapon;
class UWeaponData;
class UImpactEffectsData;
struct FHitscanResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAimStateChanged, EAimState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWeaponChanged, AWeapon*, NewWeapon);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnHitConfirmed, EHitKind, Kind);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnShotFired, const FHitscanResult&, Result);

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPlayerWeaponComponent : public UPlayerBaseComponent
{
	GENERATED_BODY()

public:
	UPlayerWeaponComponent();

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

	UFUNCTION(BlueprintCallable)
	void EquipSlot(int32 Index);

	bool IsSwitching() const { return bSwitching; }

	// 재장전 시작. 이미 재장전·교체 중이면 무시한다. 탄창 교체 연출은 AWeapon이 재생한다.
	UFUNCTION(BlueprintCallable)
	void Reload();

	UFUNCTION(BlueprintPure)
	bool IsReloading() const { return bReloading; }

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
	void CancelReload();
	void TryFire();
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
	FTimerHandle SwitchTimer;
	FTimerHandle ReloadTimer;

	FFireGate FireGate;
	bool bFireHeld = false;
	int32 ShotIndex = 0;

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
};
