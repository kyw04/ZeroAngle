#pragma once

#include "CoreMinimal.h"
#include "WeaponTypes.generated.h"

UENUM(BlueprintType)
enum class EAimState : uint8
{
	None,		// 지향
	Shoulder,	// 견착
	ADS,		// 정조준
};

UENUM(BlueprintType)
enum class EFireMode : uint8
{
	Semi,
	Auto,
};

UENUM(BlueprintType)
enum class EWeaponAnimSet : uint8
{
	Pistol,
	Rifle,
};

UENUM(BlueprintType)
enum class EHitKind : uint8
{
	None,
	Body,
	Head,
	Kill,
};

// 반동 설정. 각도는 모두 도(degree).
USTRUCT(BlueprintType)
struct FRecoilSettings
{
	GENERATED_BODY()

	// 발당 (Pitch, Yaw) 도. 위로 튀는 것이 +Pitch
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<FVector2D> Pattern;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float RandomYaw = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float RandomPitch = 0.05f;

	// 사격을 멈춘 뒤 되돌아오는 속도 (도/초)
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float RecoveryRate = 8.f;

	// 누적된 반동 중 되돌아오는 비율
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float RecoveryFraction = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ShoulderMultiplier = 0.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ADSMultiplier = 0.5f;
};

// 탄 퍼짐 설정. 각도는 원뿔 반각(도).
USTRUCT(BlueprintType)
struct FSpreadSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float HipBase = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ShoulderBase = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ADSBase = 0.3f;

	// 한 발마다 쌓이는 퍼짐(Bloom)
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float PerShot = 0.3f;

	// Bloom 최대치
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float Max = 4.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float RecoverPerSecond = 3.0f;

	// 최고 속도로 이동할 때 더해지는 퍼짐
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float MoveAdd = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float CrouchMultiplier = 0.8f;

	// 조준(견착·정조준)하고 쏜 연속 첫 몇 발은 퍼짐 없이 화면 가운데 점으로 간다
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 AimedPerfectShots = 3;

	// 마지막 발사 후 이 시간(초)이 지나면 조준 연속 발 수를 다시 센다
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float AimedStreakReset = 0.5f;
};
