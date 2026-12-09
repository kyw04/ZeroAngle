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
