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

	// 발사 연출. 호출 전에 AmmoInMag를 이미 줄여 둔다: 슬라이드가 뒤로 갔다 돌아오고,
	// 탄이 0이면 뒤에서 멈춘다(슬라이드 락). 그 밖의 연출은 Task 5에서 채운다.
	UFUNCTION(BlueprintCallable)
	void PlayFireEffects();

	// 재장전 연출: 탄창이 아래로 빠졌다가 새(총알이 든) 탄창이 올라와 꽂히고, 락 걸린 슬라이드는 앞으로 돌아온다.
	// Duration은 재장전 시간(초). 연출은 이 시간에 맞춰 끝난다. Magazine 메시가 없으면 아무 일도 없다.
	UFUNCTION(BlueprintCallable)
	// StartFraction: 이어서 할 때 이미 진행한 비율 (0~1)
	void PlayReloadAnimation(float Duration, float StartFraction = 0.f);

	UFUNCTION(BlueprintCallable)
	void StopReloadAnimation();

	// AmmoInMag가 바뀐 뒤 탄창 위의 총알과 슬라이드 락 상태를 맞춘다.
	UFUNCTION(BlueprintCallable)
	void RefreshAmmoVisuals();

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly)
	int32 AmmoInMag = 0;

protected:
	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class UStaticMeshComponent> Mesh;

	// 앞뒤로 움직이는 슬라이드. 메시가 없으면 연출하지 않는다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class UStaticMeshComponent> Slide;

	// 스켈레탈 총 메시(몸체·슬라이드·탄창 본). 메시를 지정하면 재장전 애니메이션을 이것으로 재생한다.
	// 쓸 때는 위의 스태틱 메시(Mesh·Slide·Magazine·TopRound)를 비운다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USkeletalMeshComponent> SkelMesh;

	// 분리되는 탄창. 메시와 꽂힌 위치는 블루프린트에서 지정한다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class UStaticMeshComponent> Magazine;

	// 탄창 맨 위에 보이는 총알. 탄창에 탄이 남아 있을 때만 보인다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class UStaticMeshComponent> TopRound;

	// 임시 총의 총구·조준점. 실제 총 메시가 들어오면 메시 소켓으로 대체한다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USceneComponent> Muzzle;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USceneComponent> Sight;

	UPROPERTY()
	TObjectPtr<UWeaponData> Data;

	// 슬라이드가 후퇴하는 방향과 거리(메시 로컬 좌표, cm)
	UPROPERTY(EditAnywhere, Category = Slide)
	FVector SlideBackOffset = FVector(-2.5f, 0.f, 0.f);

	// 슬라이드 후퇴·복귀 시간(초)
	UPROPERTY(EditAnywhere, Category = Slide)
	float SlideBackTime = 0.04f;

	UPROPERTY(EditAnywhere, Category = Slide)
	float SlideForwardTime = 0.08f;

	// 탄창이 빠질 때 이동하는 거리(메시 로컬 좌표, cm)
	UPROPERTY(EditAnywhere, Category = Reload)
	FVector MagazineDropOffset = FVector(2.f, 0.f, -16.f);

	// 연출 구간 비율(0~1): 빠지는 중 / 새 탄창이 올라오기 시작 / 꽂힘
	UPROPERTY(EditAnywhere, Category = Reload)
	float EjectEnd = 0.25f;

	UPROPERTY(EditAnywhere, Category = Reload)
	float InsertStart = 0.45f;

	UPROPERTY(EditAnywhere, Category = Reload)
	float InsertEnd = 0.8f;

private:
	void UpdateTickEnabled();
	bool UsesSkelReload(float Duration) const;
	void ResetSkelPose();
	// 탄 수에 맞는 기본 자세(Idle/Empty). 없으면 재장전 애니메이션 첫 프레임.
	class UAnimSequence* GetRestAnim() const;
	// 한 번 재생하고 끝나면 기본 자세로 돌아가는 클립 (발사, 슬라이드 릴리스)
	void PlaySkelOneShot(class UAnimSequence* Anim);
	void EndSkelOneShot();
	bool bSkelReloading = false;
	bool bSkelOneShot = false;
	bool bReloadStartedEmpty = false;
	FTimerHandle SkelOneShotTimer;
	void SetSlideTarget(float NewTarget, float TravelTime);

	FVector MagazineSeatLocation = FVector::ZeroVector;
	FVector SlideForwardLocation = FVector::ZeroVector;

	// 슬라이드 위치: 0 = 앞, 1 = 완전히 뒤
	float SlideAlpha = 0.f;
	float SlideTarget = 0.f;
	float SlideSpeed = 0.f; // 초당 알파 변화량
	bool bSlideReturnAfterBack = false;

	float ReloadAnimElapsed = 0.f;
	float ReloadAnimDuration = 0.f;
	bool bReloadAnimating = false;
	bool bReleasedThisReload = false;
};
