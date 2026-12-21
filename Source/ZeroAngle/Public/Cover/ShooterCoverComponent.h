#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterComponentBase.h"
#include "Cover/CoverTypes.h"
#include "Cover/CoverMath.h"
#include "ShooterCoverComponent.generated.h"

// 자동 엄폐. 벽 쪽으로 잠깐 밀면 붙고, 벽 따라 이동·끝 멈춤·바깥 모서리 돌기·내밀어 쏘기를 맡는다.
// 이동은 기본 걷기 모드 그대로이고, 엄폐 중엔 입력을 벽 접선 방향으로 바꿔 넣는다.
// 판정 규칙은 FCoverMath, 벽 모양은 트레이스(ProbeWall)로 매번 알아낸다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UShooterCoverComponent : public UShooterComponentBase
{
	GENERATED_BODY()

public:
	UShooterCoverComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;
	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) override;

	// 엄폐 키 (IA_Cover, 기본 E)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> CoverAction;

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

	// 엄폐 키(E). 엄폐 밖이면 이동 방향(입력이 없으면 카메라 앞)으로 KeyCoverRange 안의 벽에 다가가 붙고,
	// 엄폐 중이면 떼거나, 보는 쪽 끝이면 옆 벽으로 건너간다(없으면 뗀다). 조준·전환 중엔 무시한다.
	void HandleCoverKey();
	// 엄폐 키로 벽에 다가가는 중인지 (테스트용)
	bool IsKeyApproaching() const { return bKeyApproach; }

	// MoveComp의 벽 밀기 검사가 참일 때 호출한다. 자동 붙기면 같은 벽을 AttachDelay 동안 밀면 붙고, 키로 다가가는 중이면 바로 붙는다.
	void NotifyPushingIntoWall(const FVector& MoveDir, const FVector& WallNormal);

	// 엄폐 중(내밀기 제외)엔 몸 회전을 엄폐가 정한다. MoveComp는 SetStrafe를 건너뛴다.
	bool WantsRotationControl() const;
	// 엄폐 중(내밀지 않을 때) 최대 이동 속도
	float GetMoveSpeed() const;
	// 엄폐 이동 클립 원래 속도(cm/s, 배율 적용 전). 클립 재생 속도 = 실제 속도 / 이 값
	float GetClipSpeed() const;

	// 지금 조준을 시작해도 되는지. 엄폐 밖이면 항상 true.
	bool CanAimNow() const;
	// 엄폐 중 카메라가 벽 반대쪽(뚫린 쪽)을 보고 있는지. 그쪽으로 조준·사격하면 엄폐에서 떨어져 쏜다 (플레이어만)
	bool IsLookingAwayFromWall() const;
	// 총이 벽에 걸려 몸을 더 내미는 중 (쏘기를 잠깐 미룬다)
	bool IsPeekClearing() const { return bPeekClearing; }

	// 엄폐 중 전력질주 입력. 엄폐를 풀었으면 true(그대로 달린다), 벽 쪽·무입력이라 무시하면 false.
	bool HandleSprintPressed();

	// 웅크리기 토글을 허용하는지 (낮은 엄폐에선 막는다)
	bool CanToggleCrouch() const;

	void LeaveCover();

	// 자동 엄폐: 벽 쪽으로 밀거나 걸어가면 저절로 붙고, 벽 끝에서 계속 밀면 옆 벽으로 건너간다.
	// 플레이어는 끄고 엄폐 키(E)로만 한다. AI 조종(UShooterAIDriver)은 엄폐하라는 명령(EnterCoverAt)을 받았을 때만 매 틱 켠다.
	// 엄폐 테스트 명령은 벽을 밀어 붙이는 방식이라 테스트 동안 켠다.
	bool bAutoAttach = false;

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
	// 내민 뒤에도 총구에서 화면 가운데 쪽으로 이 거리 안에 벽이 걸리면 더 나간다
	UPROPERTY(EditAnywhere, Category = "Cover")
	float PeekBlockCheckDistance = 100.f;
	// 총이 걸려 더 나갈 수 있는 최대 거리 (벽 쪽으로 30도면 약 40cm, 45도면 약 75cm 필요)
	UPROPERTY(EditAnywhere, Category = "Cover")
	float PeekMaxExtraDistance = 80.f;
	// 더 나가는 속도 (cm/s)
	UPROPERTY(EditAnywhere, Category = "Cover")
	float PeekExtraSpeed = 300.f;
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

	// 전환 클립(붙기·떼기·좌우 전환·건너가기)을 재생 중인지. 그동안 이동·조준·장전·웅크리기·달리기 입력을 무시한다.
	bool IsTransitioning() const { return TransKind != ECoverTransition::None; }
	ECoverTransition GetTransition() const { return TransKind; }
	// 지금 전환이 끝날 때 캡슐이 설 자리 (테스트용)
	FVector GetTransitionTarget() const { return TransTo; }

	// 벽으로 다가갈 때 속도 비율 (1 = 줄이지 않음). MoveComp가 최대 속도를 Lerp(ApproachMinSpeed, 원래 속도, 이 값)으로 둔다.
	float GetApproachAlpha() const { return ApproachAlphaNow; }
	// 벽 바로 앞(붙기 클립을 틀 때) 속도(cm/s)
	UPROPERTY(EditAnywhere, Category = "Cover|Approach")
	float ApproachMinSpeed = 150.f;
	// 붙기 클립 거리 바깥에서 이만큼(cm) 전부터 속도를 줄인다
	UPROPERTY(EditAnywhere, Category = "Cover|Approach")
	float ApproachSlowDistance = 200.f;

	// 전환 클립 폴더. 이름은 A_Cover_<Crouch|Stand>_<Enter|Exit|Turn|ToCover>[_Mirror]
	// 원본은 몸 기준 왼쪽(엄폐 오른쪽, Facing Right)을 보는 자세로 시작하거나 끝나고, _Mirror는 반대쪽이다(za.BuildCoverMirrorClips).
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	FString TransitionClipFolder = TEXT("/Game/Fab/UEFN_Mannequin/Animations/Cover/");
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float TransitionBlendIn = 0.15f;
	// 전환이 중간에 끊길 때(추락 등) 몽타주 블렌드 아웃
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float TransitionBlendOut = 0.2f;
	// 전환이 끝날 때 클립 끝 자세를 다음 자세로 섞는 시간
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float TransitionFreezeBlend = 0.3f;
	// 끝에서 이만큼(cm) 안에 떨어진 벽이 있으면 건너간다
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float MaxCoverGap = 400.f;
	// 건너갈 벽은 지금 벽과 방향이 이 각도(도) 안이어야 한다
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float GapNormalMaxAngle = 30.f;
	// 건너간 벽의 가까운 끝에서 이만큼 안쪽에 선다
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float GapArriveMargin = 40.f;
	// 전환 중 캡슐을 클립 방향으로 돌리는 속도(도/초)
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float TransitionTurnRate = 720.f;
	// 조준을 풀고 돌아올 때 쓰는 제자리 180도 돌기 클립 (L/R, 앉기/서기)
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	FString AimReturnClipFolder = TEXT("/Game/Fab/UEFN_Mannequin/Animations/_FixedPistol/");
	// 조준 후 돌아오는 클립 재생 속도 (1.5면 앉기 0.6초, 서기 0.8초에 돌아온다)
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float AimReturnPlayRate = 1.5f;
	// 좌우 전환 클립이 이 비율만큼 지나면 카메라 어깨를 새 쪽으로 옮기고 조준할 수 있게 한다
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float TurnAimAllowAt = 0.75f;
	// 클립의 몸 방향이 이 비율만큼 돌면 돌기가 끝난 것으로 보고 거기까지만 쓴다 (뒤는 서서 쉬는 부분)
	UPROPERTY(EditAnywhere, Category = "Cover|Transition")
	float AimReturnTurnDone = 0.95f;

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

	// 전환 클립을 찾는다. 없으면 nullptr (호출자는 클립 없이 예전처럼 바로 처리한다).
	UAnimSequence* FindTransitionClip(ECoverTransition Kind, ECoverHeight Height, bool bMirror);
	// 클립을 전신 슬롯에 재생하고, 클립 길이 동안 캡슐을 Target까지 옮긴다. 전환 중엔 캡슐 방향을 DuringYaw로 돌리고,
	// bSetEndYaw면 끝나는 프레임에 EndYaw로 바꾼다. 끝나면 Facing = EndFacing.
	// ClipEnd > 0이면 클립을 그 시각까지만 쓴다. PlayRate는 재생 속도. bYawFromClip이면 캡슐이 클립 루트의 회전을 그대로 따라
	// 끝에 EndYaw가 되도록 돈다(제자리 돌기 클립: 발이 미끄러지지 않는다). 이때 DuringYaw는 쓰지 않는다.
	bool StartTransition(ECoverTransition Kind, UAnimSequence* Clip, const FVector& Target, float DuringYaw, bool bSetEndYaw, float EndYaw, ECoverSide EndFacing,
		float ClipEnd = -1.f, float PlayRate = 1.f, bool bYawFromClip = false);
	// 조준을 풀 때 제자리 180도 돌기 클립으로 벽을 다시 등진다. 못 틀면 false (호출자가 예전처럼 처리)
	bool StartAimReturn(const FVector& Target);
	// 좌우 전환이 TurnAimAllowAt만큼 지났나 (조준·카메라 어깨 전환 허용)
	bool IsTurnLateEnough() const;
	// 높은 엄폐 끝에서 내민 동안 총이 벽에 걸리면 더 나간다
	void UpdatePeekClearance(float DeltaTime);
	void TickTransition(float DeltaTime);
	void FinishTransition();
	// 엄폐가 갑자기 풀릴 때(추락 등) 전환을 멈춘다
	void CancelTransition();
	// 엄폐 밖에서 이동 방향 앞의 벽을 보고 속도를 줄이고, 붙기 클립 거리에 들어오면 붙는다
	void UpdateApproach();
	// Dir 쪽 허리 높이에서 캡슐 표면부터 Range 안의 엄폐 가능한 벽을 찾는다. OutStand는 붙을 자리, OutMoveDot은 Dir와 벽 안쪽의 내적.
	bool FindApproachWall(const FVector& Dir, float Range, FCoverInfo& OutInfo, FVector& OutStand, float& OutMoveDot) const;
	// 붙기 클립이 가는 거리 (클립 없으면 0)
	float GetEnterDistance(ECoverHeight Height);
	// 끝에서 계속 밀 때 옆에 떨어진 벽이 있으면 건너가기 클립을 튼다. 틀었으면 true.
	bool TryCrossToCover(ECoverSide Side);
	// 멈춰 있을 때 보던 쪽 반대 키를 새로 누르면 좌우 전환 클립을 튼다. 틀었으면 true.
	bool TryStartTurn(ECoverSide Pressed);
	// 떼기 클립을 튼다. 못 틀면 false (호출자가 바로 LeaveCover)
	bool StartExit();
	// 장전 중엔 전환 클립이 장전 몽타주를 끊으므로 틀지 않는다
	// 붙기·떼기는 장전 중에도 튼다(장전을 멈췄다가 클립이 끝나면 다시 시작). 좌우 전환·건너가기는 장전 중엔 안 한다.
	bool CanPlayTransition(bool bAllowDuringReload = false) const;
	void ResumeReloadAfterTransition();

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
	// 조준 후 돌아오기를 다시 조준해 끊었으면 이번 내밀기는 PeekBase를 새로 잡지 않는다
	bool bKeepPeekBase = false;
	// 총이 벽에 걸려 PeekSideDistance보다 더 나간 거리
	float PeekExtra = 0.f;
	bool bPeekClearing = false;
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

	float ApproachAlphaNow = 1.f;

	// 엄폐 키로 벽에 다가가는 중
	bool bKeyApproach = false;
	FVector KeyApproachNormal = FVector::ZeroVector;
	float KeyApproachTime = 0.f;

	// 전환
	ECoverTransition TransKind = ECoverTransition::None;
	FVector TransFrom = FVector::ZeroVector;
	FVector TransTo = FVector::ZeroVector;
	float TransTime = 0.f;
	FCoverMoveCurve TransCurve;
	float TransDuringYaw = 0.f;
	float TransRate = 1.f;
	bool bTransYawFromClip = false;
	FCoverMoveCurve TransYawCurve;	// 클립 루트 회전 진행(0~1)
	float TransYawFrom = 0.f;
	float TransYawDelta = 0.f;
	bool bTransSetEndYaw = false;
	float TransEndYaw = 0.f;
	ECoverSide TransEndFacing = ECoverSide::Right;
	// 전환을 틀며 장전을 멈췄으면 전환이 끝난 뒤 장전을 다시 시작한다
	bool bReloadAfterTransition = false;
	float ReloadResumeProgress = 0.f;	// 전환 클립 때문에 멈춘 장전이 얼마나 진행됐었는지
	UPROPERTY(Transient)
	TObjectPtr<class UAnimMontage> TransMontage;
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<class UAnimSequence>> TransitionClips;
};
