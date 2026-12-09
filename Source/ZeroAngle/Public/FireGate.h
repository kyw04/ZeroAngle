#pragma once

#include "CoreMinimal.h"

// 발사 가능 여부와 연사 간격 판정 (월드 없이 테스트 가능한 순수 로직)
struct FFireGate
{
	bool CanFire(double Now, int32 Ammo, bool bReloading, bool bSwitching) const
	{
		return Ammo > 0 && !bReloading && !bSwitching && Now >= NextFireTime;
	}

	// RPM이 0 이하이면 간격 없이 바로 다음 발사 가능
	void OnFired(double Now, float RoundsPerMinute)
	{
		NextFireTime = RoundsPerMinute > 0.f ? Now + 60.0 / RoundsPerMinute : Now;
	}

	double NextFireTime = 0.0;
};
