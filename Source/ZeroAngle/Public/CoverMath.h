#pragma once

#include "CoreMinimal.h"
#include "CoverTypes.h"

// 월드 없이 계산하는 엄폐 판정. 트레이스 결과와 입력만 받는다.
struct ZEROANGLE_API FCoverMath
{
	// 벽 쪽으로 이만큼 계속 밀어야 붙는다 (지나가기만 해서는 붙지 않게)
	static constexpr float AttachDelay = 0.15f;
	// 끝에서 같은 방향으로 이만큼 계속 밀면 바깥 모서리를 돈다
	static constexpr float CornerDelay = 0.3f;
	// 접선 성분이 이보다 작으면 좌우 이동으로 보지 않는다
	static constexpr float SideDeadZone = 0.3f;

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
};
