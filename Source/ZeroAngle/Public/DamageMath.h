#pragma once

#include "CoreMinimal.h"

// 부위 배율 피해 계산 (월드 없이 테스트 가능한 순수 로직)
struct FDamageMath
{
	// 본 이름이 head로 시작하면 헤드샷 배율을 적용한다.
	static float Compute(float Base, FName BoneName, float HeadMultiplier)
	{
		return BoneName.ToString().StartsWith(TEXT("head"), ESearchCase::IgnoreCase) ? Base * HeadMultiplier : Base;
	}
};
