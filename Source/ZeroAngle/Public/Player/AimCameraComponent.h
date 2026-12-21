#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterComponentBase.h"
#include "Weapon/WeaponTypes.h"
#include "AimCameraComponent.generated.h"

// 조준 상태(지향/견착/정조준)에 따라 스프링암 길이·위치와 FOV를 부드럽게 바꾼다.
// 정조준 카메라는 애니메이션되는 총이 아니라 캐릭터 기준의 고정 지점으로 보간해, 총 모션에 화면이 끌려 흔들리지 않는다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UAimCameraComponent : public UShooterComponentBase
{
	GENERATED_BODY()

public:
	UAimCameraComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	// 지수 보간 속도 (클수록 빠름)
	UPROPERTY(EditAnywhere, Category = Aim)
	float BlendSpeed = 12.f;

	// 견착: 어깨 너머 시점
	UPROPERTY(EditAnywhere, Category = Aim)
	float ShoulderArmLength = 120.f;

	UPROPERTY(EditAnywhere, Category = Aim)
	FVector ShoulderOffset = FVector(0.f, 55.f, 70.f);

	// 정조준: 머리 높이의 고정 지점(캐릭터 기준). 애니메이션이 들어오면 Task 10에서 기준 포즈의 Sight 위치로 다시 계산한다.
	UPROPERTY(EditAnywhere, Category = Aim)
	float ADSArmLength = 0.f;

	UPROPERTY(EditAnywhere, Category = Aim)
	FVector ADSOffset = FVector(10.f, 14.f, 68.f);

	// 정조준 중 아래를 볼 때 카메라를 옮기는 양(카메라 Yaw 기준, cm). 내려다본 정도(sin)만큼 건다.
	// 고개를 숙이면 눈이 앞·아래로 가듯 옮겨, 숙인 상체의 어깨·등이 화면에 들어오지 않게 한다.
	UPROPERTY(EditAnywhere, Category = Aim)
	FVector ADSLookDownOffset = FVector(14.f, 0.f, -4.f);

	// 정조준 중 몸(루트 본)이 캡슐보다 앞서거나 뒤처진 만큼(수평) 카메라를 따라 옮기는 비율.
	// 이동·정지 클립은 몸을 캡슐에서 30cm까지 밀어내, 카메라가 캡슐에 붙어 있으면 어깨가 총 자리까지 나와 팔이 접힌다.
	UPROPERTY(EditAnywhere, Category = Aim)
	float ADSFollowBody = 1.f;

	// 정조준 중 숨길 머리 본 (카메라가 머리 안에 들어가므로)
	UPROPERTY(EditAnywhere, Category = Aim)
	FName HeadBoneName = TEXT("head");

	// 웅크리기·일어서기로 캡슐 높이가 한 번에 바뀔 때 카메라 높이를 따라가는 속도 (클수록 빨리, 8이면 약 0.3초)
	UPROPERTY(EditAnywhere, Category = Aim)
	float CrouchCameraSpeed = 8.f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// 이 부품은 플레이어 전용: 카메라·스프링암은 APlayerCharacter에 있다
	class APlayerCharacter* PlayerOwner() const;
	void ApplyHeadVisibility(bool bHideHead);
	// 머리를 숨기면 그림자에서도 머리가 빠진다. 정조준 중엔 화면엔 안 그리고 그림자만 그리는 몸을 따로 두고
	// 본체 자세를 매 프레임 옮겨 받는다 (본체 그림자는 끈다).
	void CopyShadowPose();
	UPROPERTY(Transient)
	TObjectPtr<class UPoseableMeshComponent> ShadowMesh;
	FDelegateHandle ShadowPoseHandle;

	float HipArmLength = 250.f;
	FVector HipOffset = FVector::ZeroVector;
	float HipFOV = 90.f;
	// 스프링암 축 위치(카메라 Yaw 기준). 캡슐 기준으로 두면 몸이 돌 때 축이 원을 그리며 옮겨져 화면과 조준점이 흔들린다.
	FVector CurrentOffset = FVector::ZeroVector;
	bool bInitialized = false;
	bool bHeadHidden = false;
	// 어깨 방향(-1 왼쪽 ~ +1 오른쪽). 엄폐 중엔 바라보는 쪽 어깨로 부드럽게 넘어간다.
	float ShoulderSign = 1.f;
	// 캡슐 높이가 바뀌어 카메라가 한 번에 내려가거나 올라간 만큼을 되돌려 두었다가 서서히 0으로 줄인다
	float CrouchZOffset = 0.f;
	// 정조준 비율(0~1, 카메라 보간과 같은 속도). 몸 따라가기를 이만큼 건다.
	float ADSWeight = 0.f;
	// 어깨 오프셋이 벽에 막혀 줄어든 비율 (1 = 안 막힘)과, 풀릴 때 다시 펴는 속도
	float PivotFrac = 1.f;
	// 카메라 튐 진단용: 지난 프레임 카메라의 몸 기준 위치
	FVector LastCamRel = FVector::ZeroVector;
	bool bHasLastCamRel = false;
	static constexpr float PivotReturnSpeed = 6.f;
	// 카메라 충돌을 스프링암 대신 직접 잰다: 막히면 바로 당기고 풀리면 천천히 편다, 검사가 벽 안에서 시작하면(판정 불가) 지금 길이를 유지
	// (스프링암 기본 검사는 매 프레임 막힘/안 막힘을 오가며 카메라가 팔 끝과 어깨 사이를 튀었다)
	bool bArmCollision = false;	// 원래 스프링암에 충돌 검사가 켜져 있었나
	float DesiredArmLength = 0.f;	// 조준 상태에 따라 보간되는 원하는 팔 길이 (충돌 전)
	float ArmCollisionFrac = 1.f;
	static constexpr float ArmReturnSpeed = 4.f;
	float LastHalfHeight = 0.f;
};
