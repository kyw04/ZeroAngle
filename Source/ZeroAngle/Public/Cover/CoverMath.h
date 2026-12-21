#pragma once

#include "CoreMinimal.h"
#include "Cover/CoverTypes.h"

// 전환 클립(붙기·떼기·건너가기) 동안 캡슐이 목표까지 가는 진행 곡선. Alpha는 0~Duration을 균등 샘플한 누적 진행(0→1).
struct ZEROANGLE_API FCoverMoveCurve
{
	TArray<float> Alpha;
	float Duration = 0.f;
	// 시간(초)에서의 진행(0~1). 샘플이 2개 미만이거나 Duration이 0 이하면 1.
	float Evaluate(float Time) const;
};

// 월드 없이 계산하는 엄폐 판정. 트레이스 결과와 입력만 받는다.
struct ZEROANGLE_API FCoverMath
{
	// 벽 쪽으로 이만큼 계속 밀어야 붙는다 (지나가기만 해서는 붙지 않게)
	static constexpr float AttachDelay = 0.15f;
	// 끝에서 같은 방향으로 이만큼 계속 밀면 바깥 모서리를 돈다
	static constexpr float CornerDelay = 0.3f;
	// 접선 성분이 이보다 작으면 좌우 이동으로 보지 않는다
	static constexpr float SideDeadZone = 0.3f;
	// 엄폐 키로 붙을 벽을 찾는 거리 (캡슐 표면부터, cm)
	static constexpr float KeyCoverRange = 250.f;
	// 엄폐 키로 벽에 다가가다 이 시간(초)이 지나도 못 붙으면 그만둔다
	static constexpr float KeyApproachTimeout = 2.0f;

	// 벽을 바라볼 때의 오른쪽 방향 (수평 단위 벡터)
	static FVector WallRight(const FVector& WallNormal);

	static ECoverHeight ClassifyHeight(bool bBlockedAtEye, bool bBlockedAtWaist);

	static bool ShouldAttach(float PushSeconds, bool bAiming, bool bSprinting);

	// 월드 입력을 벽 기준으로 나눠 엄폐 중 할 일을 정한다. 벽에서 멀어지는 성분이 LeaveDot을 넘으면 Leave.
	static ECoverMove DecideMove(const FVector& WorldInput, const FCoverInfo& Info, float LeaveDot = 0.5f);

	// 키 입력(A/D)을 벽 방향으로 바꾸는 부호. 카메라 오른쪽이 벽 오른쪽(WallRight)과 같은 쪽이면 +1, 반대면 -1 (수직이면 +1).
	// 엄폐 컴포넌트는 A/D를 누르고 있는 동안 이 값을 고정해 모서리를 돌아도 방향이 뒤집히지 않게 한다.
	static float KeyAlongSign(const FVector& CamRight, const FVector& WallNormal);

	// 키 입력으로 엄폐 중 할 일을 정한다. Keys.X=W/S(앞+), Keys.Y=A/D(오른쪽+).
	// W/S는 카메라 앞 방향으로 바꿨을 때 벽에서 멀어지는 성분이 LeaveDot을 넘으면 Leave, 아니면 무시한다.
	// A/D는 AlongSign을 곱해 벽을 따라 오른쪽(+)/왼쪽(-)으로 움직인다. 끝에 닿았으면 Blocked.
	static ECoverMove DecideKeyMove(const FVector2D& Keys, const FVector& CamForward, float AlongSign, const FCoverInfo& Info, float LeaveDot = 0.5f);

	// 낮은 엄폐는 어디서나, 높은 엄폐는 끝에서만 조준(내밀기)할 수 있다
	static bool CanAim(const FCoverInfo& Info);

	// 낮은 엄폐에서 일어서면 몸이 드러나므로 웅크리기 토글을 막는다
	static bool CanToggleCrouch(ECoverHeight Height);

	static bool ShouldTurnCorner(float PushAtEdgeSeconds, bool bHasCorner);

	// 낮은 엄폐에서 골반을 내릴 거리(cm). 이동 클립은 대기 클립보다 골반이 13cm 높아 걷기 시작하면 몸이 올라온다.
	// PelvisZ가 TargetZ보다 높은 만큼에 Strength(0~1)를 곱한다. 낮으면 0.
	static float LowCoverPelvisDrop(float PelvisZ, float TargetZ, float Strength);

	// 클립 루트 이동의 누적 거리(첫 값 0, 균등 시간 샘플)로 진행 곡선을 만든다. 전체 이동이 0.1cm 미만이면 시간 비례 직선.
	static FCoverMoveCurve MakeMoveCurve(const TArray<float>& CumulativeDistance, float Duration);

	// 낮은 엄폐에서 거의 멈춰 있을 때 보던 쪽과 반대 키를 새로 누르면 좌우 전환(Turn) 클립을 튼다
	static bool ShouldStartTurn(bool bLowCover, bool bPeeking, float AlongSpeed, float StartSpeed, ECoverSide Facing, ECoverSide Pressed, bool bNewPress);

	// 낮은 엄폐 끝에서 모서리가 없을 때 CornerDelay 동안 밀면 옆 벽으로 건너간다
	static bool ShouldCrossToCover(float PushAtEdgeSeconds, bool bHasCorner, bool bLowCover);

	// 달려서 벽으로 다가갈 때 속도 비율(0 = 최저 속도, 1 = 원래 속도). Travel은 붙을 자리까지 남은 거리, EnterDistance는 붙기 클립이
	// 가는 거리, SlowDistance는 그 앞에서 속도를 줄이기 시작하는 구간 길이. 붙기 클립 거리에 들어오면 0, 그 바깥 SlowDistance부터 1.
	static float ApproachAlpha(float Travel, float EnterDistance, float SlowDistance);

	// 벽으로 계속 가고 있으면, 붙을 자리까지 남은 거리가 붙기 클립 거리 안에 들어오는 순간 붙기 클립을 튼다 (클립 걸음과 실제 거리가 맞는다).
	// MoveDot은 이동 방향과 벽 안쪽(-법선)의 내적.
	static bool ShouldApproachAttach(float Travel, float EnterDistance, float MoveDot, bool bAiming, bool bSprinting);

	// 엄폐 키를 눌렀을 때 할 일. bAtFacingEdge는 보는 쪽 끝에 서 있는지.
	static ECoverKeyAction DecideCoverKey(bool bInCover, bool bTransitioning, bool bAiming, bool bAtFacingEdge);

	// 엄폐 키로 벽에 다가가는 중 계속할지. InputDot은 이동 입력 방향과 벽 안쪽(-법선)의 내적 (bHasInput일 때만 본다).
	static bool ShouldKeepKeyApproach(float Elapsed, bool bHasInput, float InputDot, bool bAiming, bool bFalling);

	// 건너갈 후보 벽: 지금 벽과 수평 법선 각이 MaxAngleDeg 안이고 0 < Gap <= MaxGap
	static bool IsGapCoverCandidate(const FVector& CurNormal, const FVector& CandNormal, float Gap, float MaxGap, float MaxAngleDeg);
};
