#pragma once

#include "CoreMinimal.h"

// HUD 알림 계산 (월드 없이 단위 테스트한다)

// 체력 호의 붉은 꼬리: 맞으면 흰 부분은 바로 줄고, 꼬리는 HoldTime 동안 머문 뒤 ShrinkTime에 걸쳐 따라 줄어든다.
// 회복할 때는 꼬리가 없다.
struct FHealthTrail
{
	float Trail = 1.f;
	float LastCurrent = 1.f;
	float HoldLeft = 0.f;
	float DrainRate = 0.f;

	void Update(float CurrentRatio, float DeltaTime, float HoldTime, float ShrinkTime)
	{
		if (CurrentRatio < LastCurrent)
		{
			// 새로 맞음: 다시 머물고, 줄어드는 속도는 머문 뒤 남은 길이로 정한다
			HoldLeft = HoldTime;
			DrainRate = 0.f;
		}
		LastCurrent = CurrentRatio;

		if (CurrentRatio >= Trail)
		{
			Trail = CurrentRatio;
			HoldLeft = 0.f;
			DrainRate = 0.f;
			return;
		}

		float Dt = DeltaTime;
		if (HoldLeft > 0.f)
		{
			HoldLeft -= Dt;
			if (HoldLeft > 0.f)
			{
				return;
			}
			Dt = -HoldLeft;	// 머무는 시간이 끝나고 남은 만큼만 줄인다
			HoldLeft = 0.f;
		}
		if (DrainRate <= 0.f)
		{
			if (ShrinkTime <= 0.f)
			{
				Trail = CurrentRatio;
				return;
			}
			DrainRate = (Trail - CurrentRatio) / ShrinkTime;
		}
		Trail = FMath::Max(CurrentRatio, Trail - DrainRate * Dt);
	}
};

struct FHitDirection
{
	// 쏜 쪽이 화면에서 어느 방향인가 (라디안). 0 = 위(정면), 시계 방향(오른쪽)이 +, -PI~PI. 수평만 본다.
	static float ScreenAngle(const FVector& ViewLoc, float ViewYawDeg, const FVector& SourceLoc)
	{
		const FVector2D D(SourceLoc.X - ViewLoc.X, SourceLoc.Y - ViewLoc.Y);
		if (D.IsNearlyZero())
		{
			return 0.f;
		}
		return FMath::UnwindRadians(FMath::Atan2(D.Y, D.X) - FMath::DegreesToRadians(ViewYawDeg));
	}
};
