#include "Cover/CoverMath.h"

FVector FCoverMath::WallRight(const FVector& WallNormal)
{
	// 법선은 벽에서 바깥(캐릭터) 쪽. 벽을 바라보는 방향은 -N이고, 그 오른쪽은 N x Up.
	return FVector::CrossProduct(WallNormal, FVector::UpVector).GetSafeNormal2D();
}

ECoverHeight FCoverMath::ClassifyHeight(bool bBlockedAtEye, bool bBlockedAtWaist)
{
	if (bBlockedAtEye)
		return ECoverHeight::High;
	if (bBlockedAtWaist)
		return ECoverHeight::Low;
	return ECoverHeight::None;
}

bool FCoverMath::ShouldAttach(float PushSeconds, bool bAiming, bool bSprinting)
{
	// 조준 중엔 견착 이동이 벽 앞에서 갑자기 엄폐로 바뀌지 않게, 전력질주 중엔 벽 옆을 달리다 붙지 않게 막는다
	if (bAiming || bSprinting)
		return false;
	return PushSeconds >= AttachDelay - KINDA_SMALL_NUMBER;
}

ECoverMove FCoverMath::DecideMove(const FVector& WorldInput, const FCoverInfo& Info, float LeaveDot)
{
	const FVector Input = FVector(WorldInput.X, WorldInput.Y, 0.0f);
	if (Input.Size() < 0.1f)
		return ECoverMove::Stay;

	const FVector Dir = Input.GetSafeNormal();
	const FVector N = Info.WallNormal.GetSafeNormal2D();
	const float Away = FVector::DotProduct(Dir, N);
	const float Side = FVector::DotProduct(Dir, WallRight(N));

	if (Away > LeaveDot)
		return ECoverMove::Leave;
	if (FMath::Abs(Side) < SideDeadZone)
		return ECoverMove::Stay;

	if (Side > 0.0f)
		return Info.bAtRightEdge ? ECoverMove::BlockedRight : ECoverMove::MoveRight;
	return Info.bAtLeftEdge ? ECoverMove::BlockedLeft : ECoverMove::MoveLeft;
}

float FCoverMath::KeyAlongSign(const FVector& CamRight, const FVector& WallNormal)
{
	const FVector R = WallRight(WallNormal.GetSafeNormal2D());
	return FVector::DotProduct(FVector(CamRight.X, CamRight.Y, 0.0f), R) < -KINDA_SMALL_NUMBER ? -1.0f : 1.0f;
}

ECoverMove FCoverMath::DecideKeyMove(const FVector2D& Keys, const FVector& CamForward, float AlongSign, const FCoverInfo& Info, float LeaveDot)
{
	// W/S: 카메라 앞 방향으로 바꿔 벽에서 멀어지면 떠난다. 벽 쪽이나 벽을 따라가는 방향이면 무시한다.
	if (FMath::Abs(Keys.X) >= 0.1f)
	{
		const FVector Fwd = FVector(CamForward.X, CamForward.Y, 0.0f).GetSafeNormal() * FMath::Sign(Keys.X);
		if (FVector::DotProduct(Fwd, Info.WallNormal.GetSafeNormal2D()) > LeaveDot)
			return ECoverMove::Leave;
	}
	// A/D: 벽을 따라 오른쪽(+)/왼쪽(-)
	if (FMath::Abs(Keys.Y) < 0.1f)
		return ECoverMove::Stay;
	const float Side = Keys.Y * AlongSign;
	if (Side > 0.0f)
		return Info.bAtRightEdge ? ECoverMove::BlockedRight : ECoverMove::MoveRight;
	return Info.bAtLeftEdge ? ECoverMove::BlockedLeft : ECoverMove::MoveLeft;
}

bool FCoverMath::CanAim(const FCoverInfo& Info)
{
	switch (Info.Height)
	{
	case ECoverHeight::Low:
		return true;
	case ECoverHeight::High:
		return Info.bAtLeftEdge || Info.bAtRightEdge;
	default:
		return false;
	}
}

bool FCoverMath::CanToggleCrouch(ECoverHeight Height)
{
	return Height != ECoverHeight::Low;
}

bool FCoverMath::ShouldTurnCorner(float PushAtEdgeSeconds, bool bHasCorner)
{
	return bHasCorner && PushAtEdgeSeconds >= CornerDelay - KINDA_SMALL_NUMBER;
}

float FCoverMath::LowCoverPelvisDrop(float PelvisZ, float TargetZ, float Strength)
{
	return FMath::Max(PelvisZ - TargetZ, 0.0f) * FMath::Clamp(Strength, 0.0f, 1.0f);
}

float FCoverMoveCurve::Evaluate(float Time) const
{
	if (Alpha.Num() < 2 || Duration <= 0.f)
		return 1.f;
	const float X = FMath::Clamp(Time / Duration, 0.f, 1.f) * (Alpha.Num() - 1);
	const int32 I = FMath::Min(FMath::FloorToInt32(X), Alpha.Num() - 2);
	return FMath::Lerp(Alpha[I], Alpha[I + 1], X - I);
}

FCoverMoveCurve FCoverMath::MakeMoveCurve(const TArray<float>& CumulativeDistance, float Duration)
{
	FCoverMoveCurve Curve;
	Curve.Duration = Duration;
	const int32 N = CumulativeDistance.Num();
	if (N < 2)
		return Curve;
	const float Total = CumulativeDistance.Last();
	Curve.Alpha.SetNum(N);
	for (int32 i = 0; i < N; ++i)
		Curve.Alpha[i] = Total < 0.1f ? float(i) / (N - 1) : FMath::Clamp(CumulativeDistance[i] / Total, 0.f, 1.f);
	return Curve;
}

bool FCoverMath::ShouldStartTurn(bool bLowCover, bool bPeeking, float AlongSpeed, float StartSpeed, ECoverSide Facing, ECoverSide Pressed, bool bNewPress)
{
	return bLowCover && !bPeeking && bNewPress && AlongSpeed <= StartSpeed && Facing != Pressed;
}

bool FCoverMath::ShouldCrossToCover(float PushAtEdgeSeconds, bool bHasCorner, bool bLowCover)
{
	return !bHasCorner && bLowCover && PushAtEdgeSeconds >= CornerDelay;
}

ECoverKeyAction FCoverMath::DecideCoverKey(bool bInCover, bool bTransitioning, bool bAiming, bool bAtFacingEdge)
{
	// 전환 클립 중엔 조작을 막는다. 조준 중(엄폐 밖은 견착 이동, 엄폐 중은 내밀기)엔 붙거나 떼지 않는다.
	if (bTransitioning || bAiming)
		return ECoverKeyAction::None;
	if (!bInCover)
		return ECoverKeyAction::Approach;
	return bAtFacingEdge ? ECoverKeyAction::CrossOrExit : ECoverKeyAction::Exit;
}

bool FCoverMath::ShouldKeepKeyApproach(float Elapsed, bool bHasInput, float InputDot, bool bAiming, bool bFalling)
{
	if (bAiming || bFalling || Elapsed >= KeyApproachTimeout - KINDA_SMALL_NUMBER)
		return false;
	// 벽 쪽이 아닌 방향으로 움직이면 마음을 바꾼 것으로 본다 (ShouldApproachAttach와 같은 기준)
	return !bHasInput || InputDot >= 0.7f;
}

bool FCoverMath::IsGapCoverCandidate(const FVector& CurNormal, const FVector& CandNormal, float Gap, float MaxGap, float MaxAngleDeg)
{
	const FVector A = CurNormal.GetSafeNormal2D();
	const FVector B = CandNormal.GetSafeNormal2D();
	return Gap > 0.f && Gap <= MaxGap && FVector::DotProduct(A, B) >= FMath::Cos(FMath::DegreesToRadians(MaxAngleDeg));
}

float FCoverMath::ApproachAlpha(float Travel, float EnterDistance, float SlowDistance)
{
	if (SlowDistance <= 0.f)
		return Travel <= EnterDistance ? 0.f : 1.f;
	return FMath::SmoothStep(0.f, 1.f, FMath::Clamp((Travel - EnterDistance) / SlowDistance, 0.f, 1.f));
}

bool FCoverMath::ShouldApproachAttach(float Travel, float EnterDistance, float MoveDot, bool bAiming, bool bSprinting)
{
	return !bAiming && !bSprinting && MoveDot >= 0.7f && Travel <= EnterDistance;
}
