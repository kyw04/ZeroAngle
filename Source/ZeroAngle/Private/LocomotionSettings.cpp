#include "LocomotionSettings.h"

ULocomotionSettings::ULocomotionSettings()
{
	// 속도는 데이터베이스 클립의 루트 속도에 맞춘 값이다.
	Walk.MaxSpeed = 200.0f;
	Run.MaxSpeed = 500.0f;
	Sprint.MaxSpeed = 700.0f;
	Crouch.MaxSpeed = 225.0f;
}

const FGaitSettings& ULocomotionSettings::GetGaitSettings(EGait Gait, bool bIsCrouched) const
{
	if (bIsCrouched)
		return Crouch;

	switch (Gait)
	{
	case EGait::Walk:
		return Walk;
	case EGait::Sprint:
		return Sprint;
	case EGait::Run:
	default:
		return Run;
	}
}
