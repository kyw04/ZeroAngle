#include "AI/ShooterAIMath.h"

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
	Score += In.ExposedDist * CoverExposedWeight;
	return Score;
}

float FShooterAIMath::ExposureSpreadMultiplier(float ExposedTime, float Start, float Full, float MinMultiplier)
{
	if (ExposedTime <= Start)
		return 1.f;
	const float Alpha = FMath::Clamp((ExposedTime - Start) / FMath::Max(Full - Start, KINDA_SMALL_NUMBER), 0.f, 1.f);
	return FMath::Lerp(1.f, MinMultiplier, Alpha);
}

bool FShooterAIMath::ShouldFlank(float TimeSinceSeen, float FlankAfter, bool bFlankSlotFree, bool bCanSee)
{
	return !bCanSee && bFlankSlotFree && TimeSinceSeen >= FlankAfter;
}

bool FShooterAIMath::IsReacquire(float SinceLast, float Grace)
{
	return SinceLast >= 0.f && SinceLast <= Grace;
}

float FShooterAIMath::ExposedLength(const TArray<FVector>& Path, float Step, TFunctionRef<bool(const FVector&)> IsVisible)
{
	Step = FMath::Max(Step, 1.f);
	float Exposed = 0.f;
	for (int32 i = 0; i + 1 < Path.Num(); ++i)
	{
		const FVector A = Path[i], B = Path[i + 1];
		const float Len = FVector::Dist(A, B);
		const int32 N = FMath::Max(1, FMath::CeilToInt(Len / Step));
		// 구간을 N조각으로 나눠 조각 가운데 점이 보이면 그 조각 길이를 더한다
		for (int32 k = 0; k < N; ++k)
			if (IsVisible(FMath::Lerp(A, B, (k + 0.5f) / N)))
				Exposed += Len / N;
	}
	return Exposed;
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
			if (In.bTargetVisibleFromPeek)
				return ECoverPhase::Fire;
			// 목표가 숨었다: 내민 채 마지막 위치를 겨누고 기다린다. 끝나면 숨었다가 다시 내민다.
			if (In.bTargetHiding)
				return In.PhaseTime < In.WatchTime ? ECoverPhase::Peek : ECoverPhase::Hide;
			return ECoverPhase::Relocate;
		}
		return (In.bBurstDone || In.PhaseTime > CoverFireTimeout) ? ECoverPhase::Hide : ECoverPhase::Fire;

	default:
		return In.Current;
	}
}

int32 FShooterAIMath::AdvancePathIndex(const TArray<FVector>& Points, int32 Index, const FVector& Location, float ReachRadius)
{
	while (Points.IsValidIndex(Index))
	{
		const FVector P = Points[Index];
		bool bReached = FVector::Dist2D(P, Location) <= ReachRadius;
		// 지나쳤다: 들어오는 구간 방향으로 점보다 앞에 있고, 점에서 크게 벗어나지 않았다
		if (!bReached && Index > 0 && FVector::Dist2D(P, Location) <= ReachRadius * PassedReachScale)
		{
			const FVector In = FVector(P - Points[Index - 1]).GetSafeNormal2D();
			bReached = !In.IsNearlyZero() && FVector::DotProduct(FVector(Location - P) * FVector(1, 1, 0), In) > 0.f;
		}
		if (!bReached)
			break;
		++Index;
	}
	return FMath::Min(Index, Points.Num());
}

FVector FShooterAIMath::PathLookAhead(const TArray<FVector>& Points, int32 Index, const FVector& Location, float Distance)
{
	if (!Points.IsValidIndex(Index))
		return Points.Num() > 0 ? Points.Last() : Location;
	FVector From = Location;
	float Left = Distance;
	for (int32 i = Index; i < Points.Num(); ++i)
	{
		const FVector To = Points[i];
		const float Seg = FVector::Dist2D(From, To);
		if (Seg >= Left && Seg > KINDA_SMALL_NUMBER)
			return From + (To - From) * (Left / Seg);
		Left -= Seg;
		From = To;
	}
	return Points.Last();
}

FVector FShooterAIMath::SteerDir(const FVector& Current, const FVector& Desired, float MaxDegPerSec, float DeltaTime)
{
	const FVector Want = Desired.GetSafeNormal2D();
	const FVector Cur = Current.GetSafeNormal2D();
	if (Cur.IsNearlyZero() || Want.IsNearlyZero())
		return Want;
	const float CurYaw = FMath::RadiansToDegrees(FMath::Atan2(Cur.Y, Cur.X));
	const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(Want.Y, Want.X));
	const float Delta = FMath::FindDeltaAngleDegrees(CurYaw, WantYaw);
	const float MaxStep = MaxDegPerSec * DeltaTime;
	const float NewYaw = CurYaw + FMath::Clamp(Delta, -MaxStep, MaxStep);
	const float Rad = FMath::DegreesToRadians(NewYaw);
	return FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.f);
}

FVector FShooterAIMath::AvoidDir(const FVector& Want, const FVector& HitNormal, const FVector& Hint)
{
	const FVector W = Want.GetSafeNormal2D();
	const FVector N = HitNormal.GetSafeNormal2D();
	if (W.IsNearlyZero() || N.IsNearlyZero() || FVector::DotProduct(W, N) >= 0.f)
		return W;
	FVector T = W - N * FVector::DotProduct(W, N);
	if (T.SizeSquared() < 0.05f)	// 거의 정면: 옆(면 접선) 중 Hint 쪽
	{
		const FVector Side = FVector::CrossProduct(FVector::UpVector, N).GetSafeNormal2D();
		return FVector::DotProduct(Side, Hint) >= 0.f ? Side : -Side;
	}
	return T.GetSafeNormal2D();
}
