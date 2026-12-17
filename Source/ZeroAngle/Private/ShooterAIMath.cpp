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

float FShooterAIMath::ScoreCover(const FCoverScoreInput& In)
{
	float Score = In.TravelDist * CoverTravelWeight;
	if (In.TargetDist < In.BandMin)
		Score += (In.BandMin - In.TargetDist) * CoverOutOfBandWeight;
	else if (In.TargetDist > In.BandMax)
		Score += (In.TargetDist - In.BandMax) * CoverOutOfBandWeight;
	if (!In.bHasToken)
		Score += (In.BandMax - FMath::Clamp(In.TargetDist, In.BandMin, In.BandMax)) * CoverNoTokenNearWeight;
	if (In.bHigh)
		Score += CoverHighPenalty;
	return Score;
}

ECoverPhase FShooterAIMath::NextCoverPhase(const FCoverPhaseInput& In)
{
	switch (In.Current)
	{
	case ECoverPhase::MoveToCover:
	case ECoverPhase::Attach:
		if (In.bInCover)
			return ECoverPhase::Hide;
		if (In.bMoveFailed)
			return ECoverPhase::Relocate;
		if (In.Current == ECoverPhase::Attach)
			return In.PhaseTime > CoverAttachTimeout ? ECoverPhase::Relocate : ECoverPhase::Attach;
		return In.bArrived ? ECoverPhase::Attach : ECoverPhase::MoveToCover;

	case ECoverPhase::Hide:
	case ECoverPhase::Peek:
	case ECoverPhase::Fire:
		if (!In.bInCover || !In.bCoverStillHides)
			return ECoverPhase::Relocate;
		if (In.Current == ECoverPhase::Hide)
		{
			if (In.bMagEmpty || In.bReloading)
				return ECoverPhase::Hide;
			return In.PhaseTime >= In.HideTime ? ECoverPhase::Peek : ECoverPhase::Hide;
		}
		if (In.bTookHit || In.bMagEmpty || In.bReloading)
			return ECoverPhase::Hide;
		if (In.Current == ECoverPhase::Peek)
		{
			if (In.PhaseTime < In.PeekReaction)
				return ECoverPhase::Peek;
			return In.bTargetVisibleFromPeek ? ECoverPhase::Fire : ECoverPhase::Relocate;
		}
		return (In.bBurstDone || In.PhaseTime > CoverFireTimeout) ? ECoverPhase::Hide : ECoverPhase::Fire;

	default:
		return In.Current;
	}
}

int32 FShooterAIMath::AdvancePathIndex(const TArray<FVector>& Points, int32 Index, const FVector& Location, float ReachRadius)
{
	while (Points.IsValidIndex(Index) && FVector::Dist2D(Points[Index], Location) <= ReachRadius)
		++Index;
	return FMath::Min(Index, Points.Num());
}
