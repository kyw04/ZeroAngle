#include "Animation/ReadyPoseMath.h"

float FReadyPoseMath::AllowedExtend(float WallDist, float ReadyMuzzleDist, float AimMuzzleDist, float Margin)
{
	if (WallDist < 0.f)
		return 1.f;
	const float Range = FMath::Max(AimMuzzleDist - ReadyMuzzleDist, 1.f);
	return FMath::Clamp((WallDist - Margin - ReadyMuzzleDist) / Range, 0.f, 1.f);
}

float FReadyPoseMath::WallPullFwd(float WallDist, float ReadyFwd, float MinFwd, float Margin)
{
	if (WallDist < 0.f || MinFwd >= ReadyFwd)
		return ReadyFwd;
	return FMath::Clamp(WallDist - Margin, MinFwd, ReadyFwd);
}

float FReadyPoseMath::StepExtend(float Current, float Target, float DeltaTime, float ExtendTime)
{
	const float Speed = 1.f / FMath::Max(ExtendTime, 0.01f);
	return FMath::FInterpConstantTo(Current, Target, DeltaTime, Speed);
}

bool FReadyPoseMath::IsExtended(float Current, float Target)
{
	return Current >= Target - 0.02f;
}

FTransform FReadyPoseMath::ReadyHandTarget(const FTransform& BodyFrame, const FVector& Offset, const FRotator& MuzzleRot, const FTransform& MuzzleInHand)
{
	// 총구 = MuzzleInHand * 손 이므로 손 = MuzzleInHand^-1 * 총구
	const FTransform MuzzleLocal(MuzzleRot, Offset);
	const FTransform Muzzle = MuzzleLocal * FTransform(BodyFrame.GetRotation(), BodyFrame.GetLocation());
	return MuzzleInHand.Inverse() * Muzzle;
}
