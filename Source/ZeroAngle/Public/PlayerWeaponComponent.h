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

protected:
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> AimAction;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> EquipSlot1Action;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> EquipSlot2Action;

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

	UPROPERTY()
	TArray<TObjectPtr<AWeapon>> Weapons;

	int32 CurrentSlot = INDEX_NONE;
	bool bSwitching = false;
	FTimerHandle SwitchTimer;

	EAimState AimState = EAimState::None;
	FAimInputResolver AimResolver;
	double AimPressTime = 0.0;
};
