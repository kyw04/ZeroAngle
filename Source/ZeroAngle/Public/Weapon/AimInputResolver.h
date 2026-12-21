#pragma once

#include "CoreMinimal.h"
#include "Weapon/WeaponTypes.h"

// 우클릭 탭/홀드를 다음 조준 상태로 바꾸는 순수 계산. 월드 시간은 호출자가 잰다.
struct ZEROANGLE_API FAimInputResolver
{
	static constexpr float TapThreshold = 0.2f;

	// 누르는 즉시의 상태. 정조준 중이 아니면 바로 견착을 시작한다.
	EAimState OnPressed(EAimState Current);

	// 뗄 때의 상태. HeldSeconds가 TapThreshold 미만이면 탭, 이상이면 홀드.
	EAimState OnReleased(EAimState Current, float HeldSeconds);

private:
	bool bPressedWhileADS = false;
};
