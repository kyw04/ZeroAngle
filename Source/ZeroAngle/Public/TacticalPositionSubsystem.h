#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TacticalPositionSubsystem.generated.h"

/** 사격 위치 예약. 적끼리 같은 자리로 몰리지 않게 함 */
UCLASS()
class ZEROANGLE_API UTacticalPositionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Reserve(UObject* ReservedBy, const FVector& Location);
	void Release(UObject* ReservedBy);
	bool IsFree(const FVector& Location, float Radius, const UObject* IgnoreOwner = nullptr) const;

private:
	TMap<TWeakObjectPtr<UObject>, FVector> Reserved;
};