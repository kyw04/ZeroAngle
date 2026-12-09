#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Weapon.generated.h"

class UWeaponData;

UCLASS()
class ZEROANGLE_API AWeapon : public AActor
{
	GENERATED_BODY()

public:
	AWeapon();

	UWeaponData* GetData() const { return Data; }
	void SetData(UWeaponData* InData) { Data = InData; }

	FTransform GetMuzzleTransform() const;
	FTransform GetSightTransform() const;

	// 발사 연출은 Task 5에서 채운다.
	void PlayFireEffects() {}

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly)
	int32 AmmoInMag = 0;

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class UStaticMeshComponent> Mesh;

	// 임시 총의 총구·조준점. 실제 총 메시가 들어오면 메시 소켓으로 대체한다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USceneComponent> Muzzle;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USceneComponent> Sight;

	UPROPERTY()
	TObjectPtr<UWeaponData> Data;
};
