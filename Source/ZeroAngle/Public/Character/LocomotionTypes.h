#pragma once

#include "CoreMinimal.h"
#include "LocomotionTypes.generated.h"

UENUM(BlueprintType)
enum class EGait : uint8
{
	Walk,
	Run, 
	Sprint,
};

// 한 보행 상태(걷기, 뛰기, 전력질주, 웅크리기)에서 CharacterMovement에 적용할 이동 수치
USTRUCT(BlueprintType)
struct FGaitSettings
{
	GENERATED_BODY()

	// 최대 속도(cm/s). 데이터베이스 클립의 루트 속도와 맞춰야 애니메이션이 원래 속도로 재생된다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0", Units = "CentimetersPerSecond"))
	float MaxSpeed = 500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0"))
	float MaxAcceleration = 800.0f;

	// 입력을 놓았을 때의 감속(cm/s^2)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0"))
	float BrakingDeceleration = 700.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0"))
	float GroundFriction = 5.0f;

	// 가는 방향으로 캡슐이 도는 속도(도/초). 보이는 몸은 Offset Root Bone이 애니메이션 회전에 맞춰 따로 돌린다.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "0", Units = "DegreesPerSecond"))
	float RotationRate = 500.0f;
};
