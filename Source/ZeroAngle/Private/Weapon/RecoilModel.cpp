#include "Weapon/RecoilModel.h"

FVector2D FRecoilModel::Kick(const FRecoilSettings& Settings, int32 ShotIndex, EAimState Aim, FRandomStream& Random)
{
	FVector2D Base = FVector2D::ZeroVector;
	const int32 Num = Settings.Pattern.Num();
	if (Num > 0)
	{
		ShotIndex = FMath::Max(ShotIndex, 0);
		int32 Index = ShotIndex;
		if (ShotIndex >= Num)
		{
			const int32 Tail = FMath::Min(4, Num);
			Index = (Num - Tail) + (ShotIndex - (Num - Tail)) % Tail;
		}
		Base = Settings.Pattern[Index];
	}

	const float RandPitch = Random.FRandRange(-Settings.RandomPitch, Settings.RandomPitch);
	const float RandYaw = Random.FRandRange(-Settings.RandomYaw, Settings.RandomYaw);

	float Multiplier = 1.f;
	if (Aim == EAimState::Shoulder)
	{
		Multiplier = Settings.ShoulderMultiplier;
	}
	else if (Aim == EAimState::ADS)
	{
		Multiplier = Settings.ADSMultiplier;
	}

	return FVector2D(Base.X + RandPitch, Base.Y + RandYaw) * Multiplier;
}

float FRecoilModel::Spread(const FSpreadSettings& Settings, EAimState Aim, float Bloom, float Speed01, bool bCrouched)
{
	float Base = Settings.HipBase;
	if (Aim == EAimState::Shoulder)
	{
		Base = Settings.ShoulderBase;
	}
	else if (Aim == EAimState::ADS)
	{
		Base = Settings.ADSBase;
	}

	const float ClampedBloom = FMath::Clamp(Bloom, 0.f, Settings.Max);
	float Total = Base + ClampedBloom + Settings.MoveAdd * FMath::Clamp(Speed01, 0.f, 1.f);
	if (bCrouched)
	{
		Total *= Settings.CrouchMultiplier;
	}
	return Total;
}

int32 FRecoilModel::NextAimedStreak(const FSpreadSettings& Settings, EAimState Aim, int32 Streak, double SinceLastShot)
{
	if (Aim == EAimState::None)
		return 0;
	return SinceLastShot > Settings.AimedStreakReset ? 1 : Streak + 1;
}

bool FRecoilModel::IsPerfectAimedShot(const FSpreadSettings& Settings, EAimState Aim, int32 AimedStreak)
{
	return Aim != EAimState::None && AimedStreak >= 1 && AimedStreak <= Settings.AimedPerfectShots;
}
