#pragma once

#include "CoreMinimal.h"
#include "WeaponTypes.h"

// 반동 패턴 샘플링과 퍼짐 계산 (월드 없이 테스트 가능한 순수 로직)
struct ZEROANGLE_API FRecoilModel
{
	// ShotIndex번째(0부터) 발의 (Pitch, Yaw) 도. 패턴 길이를 넘으면 마지막 4발(패턴이 더 짧으면 전체)을 반복한다.
	static FVector2D Kick(const FRecoilSettings& Settings, int32 ShotIndex, EAimState Aim, FRandomStream& Random);

	// 현재 탄 퍼짐 원뿔 반각(도). Bloom은 0~Max로 제한한다.
	static float Spread(const FSpreadSettings& Settings, EAimState Aim, float Bloom, float Speed01, bool bCrouched);
};
