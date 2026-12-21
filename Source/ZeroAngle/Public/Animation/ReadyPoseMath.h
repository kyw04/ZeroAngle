#pragma once

#include "CoreMinimal.h"

// 하이 레디 자세(총을 오른쪽 어깨 앞에 세운 자세)와 조준 시 팔 뻗기 계산 (월드 없이 테스트 가능한 순수 로직)
struct ZEROANGLE_API FReadyPoseMath
{
	// 벽 앞에서 허용되는 뻗기 정도(0~1). WallDist가 음수면 벽 없음.
	// ReadyMuzzleDist/AimMuzzleDist: 하이 레디/조준 자세일 때 조준 방향으로 잰 총구 거리. Margin: 총구와 벽 사이 여유.
	static float AllowedExtend(float WallDist, float ReadyMuzzleDist, float AimMuzzleDist, float Margin);

	// 벽 앞에서 하이 레디 총구를 둘 앞 거리(cm). WallDist는 가슴에서 정면 벽까지(음수면 벽 없음).
	// Clamp(WallDist - Margin, MinFwd, ReadyFwd). MinFwd가 ReadyFwd보다 크면 ReadyFwd.
	static float WallPullFwd(float WallDist, float ReadyFwd, float MinFwd, float Margin);

	// 뻗기 정도를 목표로 일정 속도(0→1에 ExtendTime초)로 옮긴다
	static float StepExtend(float Current, float Target, float DeltaTime, float ExtendTime);

	// 목표만큼 다 뻗었는지 (0.02 여유)
	static bool IsExtended(float Current, float Target);

	// 하이 레디 손(hand_r) 목표 변환 (컴포넌트 공간).
	// BodyFrame: 가슴 위치를 원점으로, X=몸 정면, Y=오른쪽, Z=위인 Yaw만 가진 프레임.
	// Offset: 그 프레임에서 총구 위치. MuzzleRot: 그 프레임에서 총구 방향(Pitch 90이면 수직 위).
	// MuzzleInHand: 손 기준 총구 변환 (총구 = MuzzleInHand * 손).
	static FTransform ReadyHandTarget(const FTransform& BodyFrame, const FVector& Offset, const FRotator& MuzzleRot, const FTransform& MuzzleInHand);
};
