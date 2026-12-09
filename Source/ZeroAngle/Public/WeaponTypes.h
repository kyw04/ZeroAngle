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

// 반동·퍼짐 설정. 필드는 Task 4에서 채운다.
USTRUCT(BlueprintType)
struct FRecoilSettings
{
	GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct FSpreadSettings
{
	GENERATED_BODY()
};
