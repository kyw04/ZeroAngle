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
	float ExposedDist = 0.f;	// 가는 길 중 목표에게 보이는 길이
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
	bool bTargetHiding = false;	// 우리 엄폐는 괜찮고 목표만 가려졌다 (목표가 숨음) → 내민 채 감시
	float WatchTime = 0.f;		// 이번 감시 시간
};

// 월드 없이 계산하는 AI 조종 규칙 (UShooterAIDriver가 쓴다)
struct ZEROANGLE_API FShooterAIMath
{
	// 월드 이동 방향을 플레이어 이동 입력(X 앞, Y 오른쪽, 컨트롤 Yaw 기준, 길이 1)으로 바꾼다. 방향이 없으면 0.
	static FVector2D WorldDirToInput(const FVector& WorldDir, float ControlYaw);

	// 조준 회전을 Desired 쪽으로 초당 MaxYawRate·MaxPitchRate(도)만큼만 돌린다 (짧은 쪽으로, 넘지 않게)
	static FRotator StepAim(const FRotator& Current, const FRotator& Desired, float MaxYawRate, float MaxPitchRate, float DeltaTime);

	// 경로 점 Index에 (수평으로) ReachRadius 안까지 왔으면 다음 점으로 넘긴다. 다 지나면 Points.Num().
	// 점을 지나쳤다고 볼 거리 = ReachRadius × 이 값 (그보다 멀리 벗어났으면 지나친 게 아니라 다른 길에 있다)
	static constexpr float PassedReachScale = 4.f;
	static int32 AdvancePathIndex(const TArray<FVector>& Points, int32 Index, const FVector& Location, float ReachRadius);
	// 지금 위치에서 Points[Index]부터 경로를 따라 Distance(2D)만큼 앞의 점. 경로 끝을 넘지 않는다
	static FVector PathLookAhead(const TArray<FVector>& Points, int32 Index, const FVector& Location, float Distance);
	// 이동 방향(2D 단위벡터)을 Desired 쪽으로 초당 MaxDegPerSec까지만 돌린다. Current가 0이면 Desired 그대로
	static FVector SteerDir(const FVector& Current, const FVector& Desired, float MaxDegPerSec, float DeltaTime);
	// 앞을 막은 면(법선 HitNormal)을 따라 미끄러지는 이동 방향 (2D 단위). 면과 멀어지는 방향이면 Want 그대로.
	// 거의 정면으로 막히면 Hint(가려는 다음 지점 쪽) 방향의 옆으로 간다
	static FVector AvoidDir(const FVector& Want, const FVector& HitNormal, const FVector& Hint);

	// 엄폐 지점 점수. 낮을수록 좋다. 교전 거리 밴드 밖으로 벗어난 만큼 벌점, 이동 거리 가중,
	// 토큰이 없으면 밴드 안에서도 먼 쪽일수록 좋다. 높은 엄폐는 조금 덜 선호.
	static float ScoreCover(const FCoverScoreInput& In);

	// 길(점 목록)을 Step 간격으로 훑어, IsVisible이 참인 구간의 길이를 더한다 (가는 길이 목표에게 얼마나 보이는지)
	// 목표를 계속 본(노출) 시간에 따른 적 퍼짐 배율: Start까지 1, Full에서 MinMultiplier, 그 사이 직선
	static float ExposureSpreadMultiplier(float ExposedTime, float Start, float Full, float MinMultiplier);

	// 마지막으로 쏘려던 뒤 Grace 안에 다시 쏘기 시작하면 재포착 (조준을 처음부터 하지 않는다). SinceLast < 0이면 처음
	static bool IsReacquire(float SinceLast, float Grace);

	// 목표를 FlankAfter 넘게 못 봤고, 그 목표를 도는 다른 적이 없고, 지금 안 보이면 측면으로 돈다
	static bool ShouldFlank(float TimeSinceSeen, float FlankAfter, bool bFlankSlotFree, bool bCanSee);

	static float ExposedLength(const TArray<FVector>& Path, float Step, TFunctionRef<bool(const FVector&)> IsVisible);
	static constexpr float CoverOutOfBandWeight = 1.0f;
	static constexpr float CoverTravelWeight = 1.5f;		// 가까운 엄폐를 먼저 (멀리 오래 뛰지 않게)
	static constexpr float CoverNoTokenNearWeight = 0.1f;
	static constexpr float CoverExposedWeight = 1.0f;	// 가는 길이 목표에게 보이는 길이 1cm당
	static constexpr float CoverHighPenalty = 30.f;

	// 교전 엄폐 단계의 다음 단계. 맞음 → 숨기, 탄 0·장전 → 숨기 유지, 안 가림·밀려남 → 옮기기,
	// 숨기 시간 경과 → 내밀기, 내민 뒤 보이면 사격·안 보이면 옮기기, 점사 끝 → 숨기.
	// None·Relocate는 그대로 돌려준다 (엄폐 찾기는 FSM이 한다).
	static ECoverPhase NextCoverPhase(const FCoverPhaseInput& In);
	static constexpr float CoverAttachTimeout = 2.0f;	// 도착 뒤 이 시간 안에 못 붙으면 옮김
	static constexpr float CoverFireTimeout = 3.0f;		// 내민 채 이 시간 동안 점사를 못 끝내면 숨음
};
