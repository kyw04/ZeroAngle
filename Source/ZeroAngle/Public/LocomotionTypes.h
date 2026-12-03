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