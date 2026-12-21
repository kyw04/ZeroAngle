#include "Weapon/AimInputResolver.h"

EAimState FAimInputResolver::OnPressed(EAimState Current)
{
	bPressedWhileADS = (Current == EAimState::ADS);
	return bPressedWhileADS ? EAimState::ADS : EAimState::Shoulder;
}

EAimState FAimInputResolver::OnReleased(EAimState Current, float HeldSeconds)
{
	const bool bTap = HeldSeconds < TapThreshold;
	if (bPressedWhileADS)
	{
		// 정조준 중 탭 = 해제, 홀드는 무시
		return bTap ? EAimState::None : EAimState::ADS;
	}
	// 탭 = 정조준 토글, 홀드 해제 = 견착 종료
	return bTap ? EAimState::ADS : EAimState::None;
}
