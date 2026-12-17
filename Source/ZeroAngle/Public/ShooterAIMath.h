#pragma once

#include "CoreMinimal.h"

// 엄폐 지점 하나의 점수 입력 (UEnemyCoverFinderComponent가 채운다)
struct FCoverScoreInput
{
	float TravelDist = 0.f;	// 적에서 서는 자리까지
	float TargetDist = 0.f;	// 서는 자리에서 목표까지
	float BandMin = 0.f;	// 원하는 교전 거리
	float BandMax = 0.f;
	bool bHasToken = true;	// 공격 토큰이 없으면 먼 쪽에서 기다린다
	bool bHigh = false;		// 높은 엄폐는 옆으로 나가야 내밀 수 있다
};

// 월드 없이 계산하는 AI 조종 규칙 (UShooterAIDriver가 쓴다)
struct ZEROANGLE_API FShooterAIMath
{
	// 월드 이동 방향을 플레이어 이동 입력(X 앞, Y 오른쪽, 컨트롤 Yaw 기준, 길이 1)으로 바꾼다. 방향이 없으면 0.
	static FVector2D WorldDirToInput(const FVector& WorldDir, float ControlYaw);

	// 조준 회전을 Desired 쪽으로 초당 MaxYawRate·MaxPitchRate(도)만큼만 돌린다 (짧은 쪽으로, 넘지 않게)
	static FRotator StepAim(const FRotator& Current, const FRotator& Desired, float MaxYawRate, float MaxPitchRate, float DeltaTime);

	// 경로 점 Index에 (수평으로) ReachRadius 안까지 왔으면 다음 점으로 넘긴다. 다 지나면 Points.Num().
	static int32 AdvancePathIndex(const TArray<FVector>& Points, int32 Index, const FVector& Location, float ReachRadius);

	// 엄폐 지점 점수. 낮을수록 좋다. 교전 거리 밴드 밖으로 벗어난 만큼 벌점, 이동 거리 가중,
	// 토큰이 없으면 밴드 안에서도 먼 쪽일수록 좋다. 높은 엄폐는 조금 덜 선호.
	static float ScoreCover(const FCoverScoreInput& In);
	static constexpr float CoverOutOfBandWeight = 1.0f;
	static constexpr float CoverTravelWeight = 0.5f;
	static constexpr float CoverNoTokenNearWeight = 0.3f;
	static constexpr float CoverHighPenalty = 30.f;
};
