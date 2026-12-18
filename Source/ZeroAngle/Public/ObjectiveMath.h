#pragma once

#include "CoreMinimal.h"

// 미션 목표 계산 (월드 없이 단위 테스트한다)
struct FObjectiveMath
{
	// 상호작용 가능: 2D 거리 Range 안이고, 대략 그쪽을 보고 있다(아주 가까우면 각도 무시)
	static bool CanInteract(const FVector& PlayerLoc, const FVector& Facing, const FVector& TargetLoc, float Range, float MaxAngleDeg)
	{
		if (FMath::Abs(TargetLoc.Z - PlayerLoc.Z) > MaxHeightDiff)	// 천장·바닥 너머(다른 층)는 안 된다
			return false;
		const FVector To = FVector(TargetLoc.X - PlayerLoc.X, TargetLoc.Y - PlayerLoc.Y, 0.f);
		const float Dist = To.Size();
		if (Dist > Range)
			return false;
		if (Dist < CloseIgnoreAngle)
			return true;
		const FVector F = Facing.GetSafeNormal2D();
		if (F.IsNearlyZero())
			return true;
		const float Cos = FVector::DotProduct(F, To / Dist);
		return Cos >= FMath::Cos(FMath::DegreesToRadians(MaxAngleDeg));
	}
	static constexpr float CloseIgnoreAngle = 60.f;
	static constexpr float MaxHeightDiff = 150.f;

	// 화면 테두리 화살표: 화면 밖(또는 카메라 뒤)이면 true. 화면 중심에서 대상 쪽 반직선이
	// Margin만큼 안쪽 사각형과 만나는 점(OutPos)과 그 방향 각(OutAngle, atan2(y,x) 라디안, 화면 좌표: y 아래 +).
	// 카메라 뒤면 투영점이 뒤집혀 나오므로 중심 기준으로 방향을 반전한다.
	static bool EdgeArrow(FVector2D ScreenPos, bool bBehind, FVector2D Size, float Margin, FVector2D& OutPos, float& OutAngle)
	{
		const FVector2D Center = Size * 0.5f;
		const bool bInside = !bBehind && ScreenPos.X >= Margin && ScreenPos.X <= Size.X - Margin
			&& ScreenPos.Y >= Margin && ScreenPos.Y <= Size.Y - Margin;
		OutPos = ScreenPos;
		OutAngle = 0.f;
		if (bInside)
			return false;
		FVector2D Dir = ScreenPos - Center;
		if (bBehind)
			Dir = -Dir;
		if (Dir.IsNearlyZero())
			Dir = FVector2D(0.f, -1.f);	// 정확히 중심(바로 뒤 등): 위 테두리에 붙인다
		const FVector2D Half = Center - FVector2D(Margin, Margin);
		const float Sx = FMath::Abs(Dir.X) > KINDA_SMALL_NUMBER ? Half.X / FMath::Abs(Dir.X) : TNumericLimits<float>::Max();
		const float Sy = FMath::Abs(Dir.Y) > KINDA_SMALL_NUMBER ? Half.Y / FMath::Abs(Dir.Y) : TNumericLimits<float>::Max();
		OutPos = Center + Dir * FMath::Min(Sx, Sy);
		OutAngle = FMath::Atan2(Dir.Y, Dir.X);
		return true;
	}

	// 찾기 반짝임 세기: Duration 동안 0.55~1 맥박, 마지막 25%는 페이드 아웃. 범위 밖 0
	static float PingAlpha(float Elapsed, float Duration, float PulseHz)
	{
		if (Elapsed < 0.f || Elapsed >= Duration || Duration <= 0.f)
			return 0.f;
		const float Pulse = 0.775f + 0.225f * FMath::Cos(Elapsed * PulseHz * 2.f * PI);
		const float FadeStart = Duration * 0.75f;
		const float Fade = Elapsed <= FadeStart ? 1.f : 1.f - (Elapsed - FadeStart) / (Duration - FadeStart);
		return Pulse * FMath::Clamp(Fade, 0.f, 1.f);
	}

	// 첫 미완료 미션 인덱스, 없으면 INDEX_NONE
	static int32 FirstUndone(const TArray<bool>& Done)
	{
		for (int32 i = 0; i < Done.Num(); ++i)
			if (!Done[i])
				return i;
		return INDEX_NONE;
	}
};
