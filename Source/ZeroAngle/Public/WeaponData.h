#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "WeaponTypes.h"
#include "WeaponData.generated.h"

// 무기 한 종류의 수치와 에셋 참조. 새 무기는 이 에셋만 추가하면 된다.
UCLASS(BlueprintType)
class ZEROANGLE_API UWeaponData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TSubclassOf<class AWeapon> WeaponClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EWeaponAnimSet AnimSet = EWeaponAnimSet::Rifle;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EFireMode FireMode = EFireMode::Auto;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "1"))
	float RoundsPerMinute = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Damage = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float HeadMultiplier = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float Range = 10000.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "1"))
	int32 MagazineSize = 30;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float ReloadTime = 2.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FRecoilSettings Recoil;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FSpreadSettings Spread;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float ShoulderFOV = 70.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float ADSFOV = 55.f;

	// 발사 연출 (비워 두면 해당 연출 없음)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Effects)
	TObjectPtr<class UNiagaraSystem> MuzzleFlash;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Effects)
	TObjectPtr<class USoundBase> FireSound;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Effects)
	TObjectPtr<class USoundBase> DryFireSound;

	// 발사 때 카메라가 흔들리는 세기(도). 견착·정조준에서는 반동 배율을 따라 줄어든다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Effects)
	float FireShake = 0.4f;

	// 장착하지 않았을 때 붙는 소켓
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName HolsterSocket = TEXT("back_weapon");
};
