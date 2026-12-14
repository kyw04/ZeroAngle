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

	// 낮은 엄폐는 어디서나, 높은 엄폐는 끝에서만 조준(내밀기)할 수 있다
	static bool CanAim(const FCoverInfo& Info);

	// 낮은 엄폐에서 일어서면 몸이 드러나므로 웅크리기 토글을 막는다
	static bool CanToggleCrouch(ECoverHeight Height);

	static bool ShouldTurnCorner(float PushAtEdgeSeconds, bool bHasCorner);
};
