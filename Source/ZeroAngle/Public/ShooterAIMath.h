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

// 교전 중 엄폐 단계 (FCombatState가 돌린다)
enum class ECoverPhase : uint8
{
	None,			// 엄폐 없이 열린 사격 위치
	MoveToCover,	// 엄폐 자리로 가는 중
	Attach,			// 도착, 벽에 붙는 중
	Hide,			// 숨음 (조준 해제)
	Peek,			// 내밀고 목표 찾기 (조준)
	Fire,			// 내민 채 점사
	Relocate		// 이 엄폐를 버리고 다른 곳을 찾음
};

struct FCoverPhaseInput
{
	ECoverPhase Current = ECoverPhase::None;
	float PhaseTime = 0.f;		// 지금 단계에 머문 시간
	float HideTime = 1.5f;		// 이번 숨기 시간 (토큰 없으면 FSM이 늘려 넣는다)
	float PeekReaction = 0.3f;	// 내민 뒤 쏘기까지
	bool bArrived = false;		// 엄폐 자리까지 길 끝
	bool bMoveFailed = false;	// 엄폐 자리로 못 감
	bool bInCover = false;		// 몸이 엄폐 중
	bool bTookHit = false;		// 이번 틱에 맞음
	bool bMagEmpty = false;
	bool bReloading = false;
	bool bCoverStillHides = true;		// 숨은 자세가 여전히 목표에게서 가려짐
	bool bTargetVisibleFromPeek = true;	// 내민 자리에서 목표가 보임
	bool bBurstDone = false;	// 이번 Fire에서 점사가 한 번 끝남
	bool bHasToken = true;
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

	// 교전 엄폐 단계의 다음 단계. 맞음 → 숨기, 탄 0·장전 → 숨기 유지, 안 가림·밀려남 → 옮기기,
	// 숨기 시간 경과 → 내밀기, 내민 뒤 보이면 사격·안 보이면 옮기기, 점사 끝 → 숨기.
	// None·Relocate는 그대로 돌려준다 (엄폐 찾기는 FSM이 한다).
	static ECoverPhase NextCoverPhase(const FCoverPhaseInput& In);
	static constexpr float CoverAttachTimeout = 2.0f;	// 도착 뒤 이 시간 안에 못 붙으면 옮김
	static constexpr float CoverFireTimeout = 3.0f;		// 내민 채 이 시간 동안 점사를 못 끝내면 숨음
};
