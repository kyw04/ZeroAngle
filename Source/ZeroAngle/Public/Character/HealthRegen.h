#pragma once

#include "CoreMinimal.h"

// 체력 회복 계산 (월드 없이 테스트 가능한 순수 로직)
struct FHealthRegen
{
	// 마지막으로 맞은 뒤 Delay초가 지났으면 RatePerSec * DeltaTime만큼 회복한 체력. MaxHealth를 넘지 않는다.
	// RatePerSec <= 0이면 회복하지 않는다 (회복 끔).
	static float Step(float Health, float MaxHealth, float TimeSinceHit, float Delay, float RatePerSec, float DeltaTime)
	{
		if (RatePerSec <= 0.f || TimeSinceHit < Delay || Health >= MaxHealth)
		{
			return Health;
		}
		return FMath::Min(MaxHealth, Health + RatePerSec * DeltaTime);
	}
};
