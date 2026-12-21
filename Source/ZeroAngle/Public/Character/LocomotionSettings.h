#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Character/LocomotionTypes.h"
#include "LocomotionSettings.generated.h"

/**
 * 보행 상태별 이동 수치를 한 곳에서 관리하는 데이터 에셋.
 * 상태가 늘어나도(조준 이동 등) 여기에 항목을 더하면 된다.
 */
UCLASS(BlueprintType)
class ZEROANGLE_API ULocomotionSettings : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	ULocomotionSettings();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Gait)
	FGaitSettings Walk;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Gait)
	FGaitSettings Run;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Gait)
	FGaitSettings Sprint;
	// 웅크린 동안에는 Gait와 상관없이 이 값을 쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Gait)
	FGaitSettings Crouch;

	// 조준(견착·정조준) 중 이동 수치. 몸이 카메라 방향을 보고 스트레이프한다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	FGaitSettings AimWalk;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	FGaitSettings AimRun;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	FGaitSettings AimCrouch;

	// 조준 이동 클립의 실제 루트 속도는 방향마다 다르다 (정면 대비 비율, 클립 루트 모션 측정값).
	// 캡슐이 클립보다 빠르면 메시와 캡슐이 벌어지므로 방향에 따라 최대 속도를 줄인다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	float AimSideSpeedRatio = 0.9f;		// 서서: 180/200
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	float AimBackSpeedRatio = 0.75f;	// 서서: 150/200
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	float AimCrouchSideSpeedRatio = 0.889f;	// 웅크려: 200/225
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Aim)
	float AimCrouchBackSpeedRatio = 0.8f;	// 웅크려: 180/225

	UFUNCTION(BlueprintPure, Category = Gait)
	const FGaitSettings& GetGaitSettings(EGait Gait, bool bIsCrouched, bool bIsAiming = false) const;
};
