#include "Character/LocomotionSettings.h"

ULocomotionSettings::ULocomotionSettings()
{
	// 속도는 데이터베이스 클립의 루트 속도에 맞춘 값이다.
	Walk.MaxSpeed = 200.0f;
	Run.MaxSpeed = 500.0f;
	Sprint.MaxSpeed = 700.0f;
	Crouch.MaxSpeed = 225.0f;

	AimWalk.MaxSpeed = 200.0f;
	AimRun.MaxSpeed = 200.0f; // 조준 이동은 걷기 클립 하나만 쓰므로 클립 속도에 맞춘다
	AimCrouch.MaxSpeed = 225.0f;
	// 조준 중엔 몸이 카메라를 바로 따라 돌아야 한다
	AimWalk.RotationRate = 720.0f;
	AimRun.RotationRate = 720.0f;
	AimCrouch.RotationRate = 720.0f;
	// 조준 정지 클립은 약 0.2초에 걸쳐 멈춘다(초속 180cm 기준). 마찰 없이 이 감속으로 멈추면 클립과 맞는다.
	AimWalk.BrakingDeceleration = 900.0f;
	AimRun.BrakingDeceleration = 900.0f;
	AimCrouch.BrakingDeceleration = 900.0f;
}

const FGaitSettings& ULocomotionSettings::GetGaitSettings(EGait Gait, bool bIsCrouched, bool bIsAiming) const
{
	if (bIsAiming)
	{
		// 조준 중엔 전력질주가 없다
		if (bIsCrouched)
			return AimCrouch;
		return Gait == EGait::Walk ? AimWalk : AimRun;
	}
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
