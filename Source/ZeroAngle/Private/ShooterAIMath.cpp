#include "ShooterAIMath.h"

FVector2D FShooterAIMath::WorldDirToInput(const FVector& WorldDir, float ControlYaw)
{
	const FVector Dir = WorldDir.GetSafeNormal2D();
	if (Dir.IsNearlyZero())
		return FVector2D::ZeroVector;
	const FRotationMatrix M(FRotator(0.f, ControlYaw, 0.f));
	return FVector2D(FVector::DotProduct(Dir, M.GetUnitAxis(EAxis::X)), FVector::DotProduct(Dir, M.GetUnitAxis(EAxis::Y)));
}

FRotator FShooterAIMath::StepAim(const FRotator& Current, const FRotator& Desired, float MaxYawRate, float MaxPitchRate, float DeltaTime)
{
	const float YawDelta = FMath::FindDeltaAngleDegrees(Current.Yaw, Desired.Yaw);
	const float PitchDelta = FMath::FindDeltaAngleDegrees(Current.Pitch, Desired.Pitch);
	const float MaxYaw = MaxYawRate * DeltaTime;
	const float MaxPitch = MaxPitchRate * DeltaTime;
	FRotator Out = Current;
	Out.Yaw = FRotator::NormalizeAxis(Current.Yaw + FMath::Clamp(YawDelta, -MaxYaw, MaxYaw));
	Out.Pitch = FRotator::NormalizeAxis(Current.Pitch + FMath::Clamp(PitchDelta, -MaxPitch, MaxPitch));
	Out.Roll = 0.f;
	return Out;
}

int32 FShooterAIMath::AdvancePathIndex(const TArray<FVector>& Points, int32 Index, const FVector& Location, float ReachRadius)
{
	while (Points.IsValidIndex(Index) && FVector::Dist2D(Points[Index], Location) <= ReachRadius)
		++Index;
	return FMath::Min(Index, Points.Num());
}
