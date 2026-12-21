#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Weapon/WeaponTypes.h"
#include "WeaponData.generated.h"

// 재장전 중 한 순간에 나는 소리 (탄창 빼기·넣기, 슬라이드 등)
USTRUCT(BlueprintType)
struct FReloadSoundCue
{
	GENERATED_BODY()

	// 재장전 시작부터 비율(0~1, ReloadTime 기준). ReloadTime을 바꿔도 애니메이션과 같이 늘고 준다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0", ClampMax = "1"))
	float Time = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<class USoundBase> Sound;

	// 탄이 다 떨어진 상태(슬라이드 열림)에서 시작한 재장전에서만 낸다 (슬라이드 닫는 소리)
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bOnlyWhenEmpty = false;
};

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

	// 재장전 시간 중 이 비율이 지나면 탄이 차고 다시 쏠 수 있다(0~1). 남은 애니메이션은 부드럽게 끊는다.
	// 1이면 애니메이션이 다 끝나야 장전된다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0.1", ClampMax = "1"))
	float ReloadReadyRatio = 1.f;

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

	// 재장전 소리. 정해진 순간마다 총 위치에서 난다. 재장전이 끊기면 남은 소리는 나지 않는다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Effects)
	TArray<FReloadSoundCue> ReloadSounds;

	// 탄피: 쏠 때마다 이 중 하나를 골라 배출구에서 튕겨 낸다. 비워 두면 탄피 없음.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects|Casing")
	TArray<TObjectPtr<class UStaticMesh>> CasingMeshes;

	// 탄피가 바닥에 떨어질 때 소리 (무작위 하나)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects|Casing")
	TArray<TObjectPtr<class USoundBase>> CasingDropSounds;

	// 배출구 위치: 총구 기준(cm). X 앞, Y 오른쪽, Z 위
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects|Casing")
	FVector CasingEjectOffset = FVector(-7.f, 0.f, 1.5f);

	// 튀어나가는 속도: 총구 기준(cm/s). X 앞, Y 오른쪽, Z 위. 매번 20% 안에서 흔든다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects|Casing")
	FVector CasingEjectVelocity = FVector(-40.f, 180.f, 150.f);

	// 발사 때 카메라가 흔들리는 세기(도). 견착·정조준에서는 반동 배율을 따라 줄어든다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Effects)
	float FireShake = 0.4f;

	// 캐릭터 애니메이션 (비워 두면 재생하지 않는다). 발사 몽타주는 가산(additive)으로 상체 반동만 얹는다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimMontage> FireMontage;

	// 앉아서 쏠 때의 발사 몽타주. 비어 있으면 FireMontage를 쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimMontage> CrouchFireMontage;

	// 총 자체(스켈레탈 메시)가 재생하는 재장전 애니메이션. 총 스켈레톤용이다.
	// 비워 두면 코드로 탄창을 움직이는 기존 연출을 쓴다. ReloadTime에 맞춰 재생 속도를 바꾼다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimSequence> WeaponReloadAnim;

	// 총 스켈레탈 메시의 기본 자세. 탄이 있으면 Idle, 탄이 0이면 Empty(슬라이드 락). 첫 프레임을 고정해서 쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimSequence> WeaponIdleAnim;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimSequence> WeaponEmptyAnim;

	// 발사할 때 총이 재생하는 슬라이드 후퇴. 마지막 탄을 쏘면 FireLast(뒤에서 멈춤)를 쓴다. 끝나면 기본 자세로 돌아간다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimSequence> WeaponFireAnim;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimSequence> WeaponFireLastAnim;

	// 탄이 0인 상태(슬라이드 락)에서 재장전을 마쳤을 때 슬라이드가 닫히는 연출. 비워 두면 생략한다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimSequence> WeaponSlideReleaseAnim;

	// 재장전 몽타주. ReloadTime에 맞춰 재생 속도를 바꾼다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimMontage> ReloadMontage;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Animation)
	TObjectPtr<class UAnimMontage> EquipMontage;

	// 장착하지 않았을 때 붙는 소켓
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName HolsterSocket = TEXT("back_weapon");
};
