#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "LocomotionTypes.h"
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

	UFUNCTION(BlueprintPure, Category = Gait)
	const FGaitSettings& GetGaitSettings(EGait Gait, bool bIsCrouched, bool bIsAiming = false) const;
};
