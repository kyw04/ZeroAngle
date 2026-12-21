#include "AI/TacticalPositionSubsystem.h"

void UTacticalPositionSubsystem::Reserve(UObject* ReservedBy, const FVector& Location)
{
	if (ReservedBy)
		Reserved.Add(TWeakObjectPtr<UObject>(ReservedBy), Location);
}

void UTacticalPositionSubsystem::Release(UObject* ReservedBy)
{
	Reserved.Remove(TWeakObjectPtr<UObject>(ReservedBy));
}

bool UTacticalPositionSubsystem::IsFree(const FVector& Location, float Radius, const UObject* IgnoreOwner) const
{
	const float RadiusSq = FMath::Square(Radius);
	for (const TPair<TWeakObjectPtr<UObject>, FVector>& Pair : Reserved)
	{
		if (!Pair.Key.IsValid() || Pair.Key.Get() == IgnoreOwner)
			continue;
		if (FVector::DistSquared2D(Pair.Value, Location) < RadiusSq)
			return false;
	}
	return true;
}