#include "CoverMath.h"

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
