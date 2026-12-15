#pragma once

#include "CoreMinimal.h"
#include "PlayerBaseComponent.h"
#include "CoverTypes.h"
#include "PlayerCoverComponent.generated.h"

// 자동 엄폐. 벽 쪽으로 잠깐 밀면 붙고, 벽 따라 이동·끝 멈춤·바깥 모서리 돌기·내밀어 쏘기를 맡는다.
// 이동은 기본 걷기 모드 그대로이고, 엄폐 중엔 입력을 벽 접선 방향으로 바꿔 넣는다.
// 판정 규칙은 FCoverMath, 벽 모양은 트레이스(ProbeWall)로 매번 알아낸다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPlayerCoverComponent : public UPlayerBaseComponent
{
	GENERATED_BODY()

public:
	UPlayerCoverComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure)
	bool IsInCover() const { return bInCover; }

	const FCoverInfo& GetCoverInfo() const { return Info; }

	// 벽을 바라볼 때 기준으로 몸이 향한 쪽 (마지막으로 이동한 쪽)
	UFUNCTION(BlueprintPure)
	ECoverSide GetFacingSide() const { return Facing; }

	// 엄폐 중 조준해서 내밀고 있는지
	UFUNCTION(BlueprintPure)
	bool IsPeeking() const { return bInCover && bPeeking; }

	// 높은 엄폐에서 옆으로 내민 양 (월드, 원래 자리 기준)
	FVector GetPeekOffset() const { return PeekOffset; }

	// Origin(캡슐 중심) 앞의 벽(법선 WallNormal 쪽에서 바라봄)의 높이·끝·모서리를 트레이스로 알아낸다.
	// 허리 높이에서 벽이 안 맞으면 false.
	bool ProbeWall(const FVector& Origin, const FVector& WallNormal, FCoverInfo& Out) const;

	// MoveComp가 이동 입력을 넘긴다. 엄폐 중이라 입력을 여기서 처리했으면 true (MoveComp는 그대로 반환).
	// Keys는 키 입력(X=W/S, Y=A/D), CamForward·CamRight는 카메라의 수평 앞·오른쪽. 엄폐 중엔 A/D로 벽을 따라 움직이고
	// W/S가 카메라 기준으로 벽에서 멀어지는 방향이면 엄폐를 푼다.
	bool HandleMoveInput(const FVector& WorldInput, const FVector2D& Keys, const FVector& CamForward, const FVector& CamRight);

	// MoveComp의 벽 밀기 검사가 참일 때 호출한다. 같은 벽을 AttachDelay 동안 밀면 붙는다.
	void NotifyPushingIntoWall(const FVector& MoveDir, const FVector& WallNormal);

	// 엄폐 중(내밀기 제외)엔 몸 회전을 엄폐가 정한다. MoveComp는 SetStrafe를 건너뛴다.
	bool WantsRotationControl() const;
	// 엄폐 중(내밀지 않을 때) 최대 이동 속도
	float GetMoveSpeed() const;
	// 엄폐 이동 클립 원래 속도(cm/s, 배율 적용 전). 클립 재생 속도 = 실제 속도 / 이 값
	float GetClipSpeed() const;

	// 지금 조준을 시작해도 되는지. 엄폐 밖이면 항상 true.
	bool CanAimNow() const;

	// 엄폐 중 전력질주 입력. 엄폐를 풀었으면 true(그대로 달린다), 벽 쪽·무입력이라 무시하면 false.
	bool HandleSprintPressed();

	// 웅크리기 토글을 허용하는지 (낮은 엄폐에선 막는다)
	bool CanToggleCrouch() const;

	void LeaveCover();

	// 트레이스 높이는 발 기준(cm)
	UPROPERTY(EditAnywhere, Category = Cover)
	float WaistTraceHeight = 70.f;
	UPROPERTY(EditAnywhere, Category = Cover)
	float EyeTraceHeight = 150.f;
	// 캡슐 표면에서 벽 쪽으로 이만큼까지 트레이스한다
	UPROPERTY(EditAnywhere, Category = Cover)
	float TraceDistance = 60.f;
	// 캡슐 중심에서 좌우로 이만큼 떨어진 곳에 벽이 없으면 그쪽이 끝
	UPROPERTY(EditAnywhere, Category = Cover)
	float EdgeProbeOffset = 35.f;
	// 끝 너머로 이만큼 더 나가서 옆면(바깥 모서리)을 찾는다
	UPROPERTY(EditAnywhere, Category = Cover)
	float CornerProbeDepth = 40.f;
	// 바깥 모서리 트레이스를 벽 앞면에서 이만큼 안쪽으로 넣는다 (이보다 얇은 벽은 모서리를 돌지 않는다)
	UPROPERTY(EditAnywhere, Category = Cover)
	float CornerProbeInset = 10.f;
	// 높은 엄폐 끝에서 옆으로 내미는 거리
	UPROPERTY(EditAnywhere, Category = Cover)
	float PeekSideDistance = 50.f;
	// 붙을 때 캡슐 표면과 벽 사이 간격
	UPROPERTY(EditAnywhere, Category = Cover)
	float WallGap = 2.f;
	// 붙기·내밀기 위치 보간 시간
	UPROPERTY(EditAnywhere, Category = Cover)
	float AttachBlendTime = 0.15f;
	UPROPERTY(EditAnywhere, Category = Cover)
	float PeekBlendTime = 0.15f;
	UPROPERTY(EditAnywhere, Category = Cover)
	float CornerBlendTime = 0.4f;
	// 모서리를 돈 뒤 새 벽의 끝에서 이만큼 안쪽에 선다
	UPROPERTY(EditAnywhere, Category = Cover)
	float CornerExitMargin = 20.f;
	// 엄폐 중 몸 회전 속도 (도/초)
	UPROPERTY(EditAnywhere, Category = Cover)
	float CoverRotationRate = 540.f;
	// 벽 따라 이동할 때 벽 쪽으로 더하는 입력 비율 (떨어지지 않게)
	UPROPERTY(EditAnywhere, Category = Cover)
	float WallHugInput = 0.15f;

	// 벽 따라 이동 속도(cm/s). 이동 클립의 루트 이동 속도에 맞춰 발이 미끄러지지 않게 한다.
	// 낮은 엄폐: A_Cover_Crouch_Move_L/R (94/100 → 97), 높은 엄폐: A_Cover_Stand_Move_L/R (106)
	UPROPERTY(EditAnywhere, Category = Cover)
	float LowMoveSpeed = 97.f;
	UPROPERTY(EditAnywhere, Category = Cover)
	float HighMoveSpeed = 106.f;

	// 디버그·테스트용 상태
	float GetPushTime() const { return PushTime; }
	float GetEdgePushTime() const { return EdgePushTime; }
	bool IsBlending() const { return BlendKind != EBlend::None; }

protected:
	virtual void BeginPlay() override;

private:
	enum class EBlend : uint8 { None, Attach, Peek, Unpeek, Corner };

	void EnterCover(const FCoverInfo& NewInfo, const FVector& MoveDir);
	void UpdateCoverTick(float DeltaTime);
	void UpdateCrouchForHeight();
	void UpdatePeek();
	void UpdateRotation(float DeltaTime);
	void TickBlend(float DeltaTime);
	void StartBlend(EBlend Kind, const FVector& Target, float Duration);
	bool TryTurnCorner(ECoverSide Side);
	FVector WallStandPoint(const FCoverInfo& InInfo, const FVector& From) const;
	FVector FacingDirection() const;
	// 끝 너머에서 벽 안쪽으로 트레이스해 바깥 모서리의 옆면을 찾는다. Sign은 +1 오른쪽, -1 왼쪽.
	bool TraceCorner(const FVector& Origin, const FVector& WallNormal, const FVector& WallPoint, float Sign, FHitResult& OutHit) const;
	bool TraceWall(const FVector& Start, const FVector& Dir, float Length, FHitResult& OutHit) const;
	void DrawDebug(const FCoverInfo& Shown, bool bValid) const;

	bool bInCover = false;
	FCoverInfo Info;
	ECoverSide Facing = ECoverSide::Right;
	bool bCrouchedByCover = false;

	// 진입: 같은 벽을 계속 미는 시간
	float PushTime = 0.f;
	FVector PushNormal = FVector::ZeroVector;
	uint64 LastPushFrame = 0;

	// 끝에서 막힌 방향으로 계속 미는 시간 (모서리 돌기)
	float EdgePushTime = 0.f;
	uint64 LastEdgePushFrame = 0;
	ECoverSide EdgePushSide = ECoverSide::Right;

	// 내밀기
	bool bPeeking = false;
	ECoverHeight PeekHeight = ECoverHeight::None;
	FVector PeekBase = FVector::ZeroVector;
	FVector PeekOffset = FVector::ZeroVector;

	// 위치 보간 (수평만, 높이는 웅크리기가 정한다)
	EBlend BlendKind = EBlend::None;
	FVector BlendFrom = FVector::ZeroVector;
	FVector BlendTo = FVector::ZeroVector;
	float BlendTime = 0.f;
	float BlendDuration = 0.f;
	// 모서리 돌기: 모서리 점을 중심으로 호를 따라 옮긴다
	FVector CornerPivot = FVector::ZeroVector;
	FCoverInfo PendingInfo;
	float CornerYawFrom = 0.f;
	float CornerYawTo = 0.f;

	// 모서리를 돈 뒤 같은 키를 계속 누르고 있으면 입력을 돈 각도만큼 돌려 새 벽에서 같은 쪽으로 이어 간다
	bool bCornerRemap = false;
	// A/D를 누르고 있는 동안 고정하는 키→벽 방향 부호 (0 = 안 누름). 모서리를 돌아도 같은 키로 같은 방향으로 계속 간다.
	float HeldAlongSign = 0.f;
	FVector CornerRemapFrom = FVector::ZeroVector;
	float CornerRemapYaw = 0.f;

	FVector LastInputDir = FVector::ZeroVector;		// 모서리 보정을 거친 입력 방향
	FVector LastRawInputDir = FVector::ZeroVector;	// 키 입력 그대로의 방향
	uint64 LastInputFrame = 0;
};
