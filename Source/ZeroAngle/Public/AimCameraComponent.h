#pragma once

#include "CoreMinimal.h"
#include "PlayerBaseComponent.h"
#include "WeaponTypes.h"
#include "AimCameraComponent.generated.h"

// 조준 상태(지향/견착/정조준)에 따라 스프링암 길이·위치와 FOV를 부드럽게 바꾼다.
// 정조준 카메라는 애니메이션되는 총이 아니라 캐릭터 기준의 고정 지점으로 보간해, 총 모션에 화면이 끌려 흔들리지 않는다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UAimCameraComponent : public UPlayerBaseComponent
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

	// 정조준 중 숨길 머리 본 (카메라가 머리 안에 들어가므로)
	UPROPERTY(EditAnywhere, Category = Aim)
	FName HeadBoneName = TEXT("head");

	// 웅크리기·일어서기로 캡슐 높이가 한 번에 바뀔 때 카메라 높이를 따라가는 속도 (클수록 빨리, 8이면 약 0.3초)
	UPROPERTY(EditAnywhere, Category = Aim)
	float CrouchCameraSpeed = 8.f;

protected:
	virtual void BeginPlay() override;

private:
	void ApplyHeadVisibility(bool bHideHead);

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
	float LastHalfHeight = 0.f;
};
