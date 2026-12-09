#pragma once

#include "CoreMinimal.h"
#include "PlayerBaseComponent.h"
#include "AimInputResolver.h"
#include "WeaponTypes.h"
#include "PlayerWeaponComponent.generated.h"

class AWeapon;
class UWeaponData;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAimStateChanged, EAimState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWeaponChanged, AWeapon*, NewWeapon);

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

	// 한 발 발사(임시). Task 3에서 히트스캔·연사 루프로 대체한다.
	// 탄을 1발 줄이고 발사 연출(슬라이드)을 재생한다. 탄이 없거나 재장전·교체 중이면 발사하지 않는다.
	UFUNCTION(BlueprintCallable)
	void FireOnce();

protected:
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

	UPROPERTY()
	TArray<TObjectPtr<AWeapon>> Weapons;

	int32 CurrentSlot = INDEX_NONE;
	bool bSwitching = false;
	bool bReloading = false;
	FTimerHandle SwitchTimer;
	FTimerHandle ReloadTimer;

	EAimState AimState = EAimState::None;
	FAimInputResolver AimResolver;
	double AimPressTime = 0.0;
};
