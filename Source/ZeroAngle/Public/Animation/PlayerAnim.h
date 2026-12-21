// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/TrajectoryTypes.h"
#include "Animation/AnimExecutionContext.h"
#include "Animation/AnimNodeReference.h"
#include "Character/LocomotionTypes.h"
#include "Weapon/WeaponTypes.h"
#include "Cover/CoverTypes.h"
#include "PlayerAnim.generated.h"

// 그래프 평가 직후, 같은 프레임 자세에서 척추를 돌려 총열을 조준점에 맞춘다.
// 지난 프레임 자세로 보정하면 클립이 바뀌거나 블렌드로 자세가 튈 때 한 프레임 늦어 총이 멈칫한다.
struct FPlayerAnimProxy : public FAnimInstanceProxy
{
	FPlayerAnimProxy() = default;
	explicit FPlayerAnimProxy(UAnimInstance* InAnimInstance) : FAnimInstanceProxy(InAnimInstance) {}

	// 게임 스레드에서 UPlayerAnim이 채운다 (PreEvaluateAnimation)
	bool bAimActive = false;
	float AimAlpha = 0.0f;
	FVector AimPointWorld = FVector::ZeroVector;
	FTransform MuzzleInHand = FTransform::Identity;	// 총구의 hand_r 기준 상대 변환
	FVector LateralAxis = FVector::YAxisVector;		// 척추 본 로컬: 숙이기/젖히기 축
	FVector TwistAxis = FVector::ZAxisVector;		// 척추 본 로컬: 비틀기 축
	float MaxYaw = 45.0f;
	float MaxPitch = 75.0f;
	int32 NumBones = 4;
	// 견착 중 상체(spine_02부터 위)를 하체 클립 대신 이 조준 대기 자세로 둔다. 하체 돌기 스텝이 상체를 흔들지 않게 한다.
	const class UAnimSequenceBase* UpperPoseAnim = nullptr;
	float UpperPoseTime = 0.0f;
	float UpperAlpha = 0.0f;
	bool bCrouching = false;	// 앉은 자세면 척추 좌우 보정을 상체 축으로 건다
	// 엄폐 중 장전: 하체는 엄폐 클립 그대로 두고 상체(spine_01부터 위)만 평소 권총 대기 자세 + 장전 가산으로 바꾼다
	float CoverReloadAlpha = 0.0f;
	const class UAnimSequenceBase* ReloadAdditiveAnim = nullptr;
	float ReloadAdditiveTime = 0.0f;
	float ReloadAdditiveWeight = 0.0f;
	float CoverReloadFollow = 1.0f;	// 상체가 골반 흔들림을 따라가는 정도 (앉으면 za.CoverReloadUpperFollow, 서면 1)
	// 하이 레디: 조준하지 않을 때 총을 오른쪽 어깨 앞에 세운다. ExtendAlpha 1이면 조준 자세(팔 뻗음).
	float ReadyAlpha = 0.0f;
	float ExtendAlpha = 1.0f;
	FVector ReadyOffset = FVector::ZeroVector;
	FRotator ReadyMuzzleRot = FRotator::ZeroRotator;
	float ReadyPoleOut = 30.0f;
	float ReadyPoleDown = 40.0f;
	bool bReadyMuzzleValid = false;
	bool bReadyInCover = false;	// 엄폐 중 하이 레디면 쇄골을 기본 자세 쪽으로 돌린다 (za.ReadyClavicleRef)
	// 줌(정조준): 총을 화면 기준 고정 자리(조준점 바로 아래)에 두도록 두 팔을 IK로 맞춘다. 0이면 끔.
	float ADSLockAlpha = 0.0f;
	FTransform ADSHandTargetCS = FTransform::Identity;	// 오른손(hand_r) 목표, 컴포넌트 공간
	FVector ADSForwardCS = FVector::YAxisVector;	// 카메라 정면(수평), 컴포넌트 공간. 팔꿈치 방향 기준
	float ADSPoleOut = 40.0f;
	float ADSPoleDown = 20.0f;
	float ADSSwaySpeedScale = 0.0f;	// 이동 속도에 따른 흔들림 비율 (멈추면 0이 되어 총이 가운데로 돌아온다)
	// 줌 흔들림: 클립의 손 움직임 중 빠른 부분(걸음 흔들림)만 목표에 더한다
	float ADSSwayWeight = 0.5f;
	float ADSSwaySmoothTime = 0.25f;
	float ADSSwayMax = 4.0f;
	FVector ADSSwaySmoothed = FVector::ZeroVector;
	bool bADSSwayValid = false;
	// 낮은 엄폐: 골반이 이 높이(컴포넌트 공간 cm)보다 높으면 내리고, 다리 IK로 발은 제자리에 둔다
	float CoverPelvisAlpha = 0.0f;
	// 발 IK (계단·턱): 발을 바닥 높이에 맞춘다. 컴포넌트 공간 Z 이동량
	float FootIKOffset[2] = { 0.0f, 0.0f };	// 0 = 왼발, 1 = 오른발
	float FootIKPelvis = 0.0f;
	float CoverPelvisTarget = 55.0f;
	float CoverPelvisStrength = 1.0f;
	// 전환 클립이 끝나며 캡슐 방향이 바뀌는 순간, 마지막 자세를 붙잡아 두었다가 새 자세로 서서히 넘긴다 (UPlayerAnim::StartPoseFreeze)
	bool bCaptureTransitionPose = false;
	int32 FreezeSerial = 0;
	float FreezeYaw = 0.0f;
	float FreezeAlpha = 0.0f;
	// 성능: 먼 몸(메시 LOD ≥ UPlayerAnim::CheapPostProcessLOD, 허용된 몸만)은 조준 상체 풀이·상체 자세·엄폐 장전 상체·준비 자세를 건너뛴다
	bool bCheapPost = false;
	// 디버그: 이번 프레임 보정 전 오차와 보정 후 남은 오차 (도)
	FVector2D SolvedError = FVector2D::ZeroVector;
	FVector2D SolvedTotal = FVector2D::ZeroVector;

protected:
	virtual void PreEvaluateAnimation(UAnimInstance* InAnimInstance) override;
	virtual bool Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode) override;

private:
	void SolveAimSpine(FPoseContext& Output);
	void ApplyUpperBodyPose(FPoseContext& Output);
	void ApplyCoverReloadUpperBody(FPoseContext& Output);
	void ApplyReadyPose(FPoseContext& Output);
	void ApplyADSLock(FPoseContext& Output);
	void ApplyCoverPelvisDrop(FPoseContext& Output);
	void ApplyFootIK(FPoseContext& Output);
	void ApplyPoseFreeze(FPoseContext& Output);
	TArray<FTransform> CapturedPose;
	TArray<FTransform> FrozenPose;
	int32 FreezeSerialSeen = 0;
};

UCLASS()
class ZEROANGLE_API UPlayerAnim : public UAnimInstance
{
	GENERATED_BODY()
	friend struct FPlayerAnimProxy;
	
public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

	// 지난 프레임에 보인 자세를 붙잡아 BlendTime 동안 새 자세로 넘긴다. 캡슐 Yaw를 YawDelta만큼 막 돌렸으면
	// 붙잡은 자세를 그만큼 되돌려 월드에서 같은 자세로 보이게 한다 (엄폐 전환이 끝나며 몸 방향이 바뀔 때).
	void StartPoseFreeze(float YawDelta, float BlendTime);

	// 성능: 이 몸은 멀거나 화면 밖이면 자세 계산을 줄여도 된다 (적만 켠다. 플레이어는 늘 꺼져 있어 영향 없음)
	bool bAllowCheapPostProcess = false;
	// 메시 LOD가 이 값 이상이면 무거운 후처리를 건너뛴다 (bAllowCheapPostProcess일 때만)
	UPROPERTY(EditAnywhere, Category = Performance)
	int32 CheapPostProcessLOD = 2;
	// 보이는 자세가 대충인지 (멀어서 조준 후처리를 건너뜀).
	// 이때는 총열 정렬 같은 자세 검사가 지난 자세라 믿을 수 없다
	bool IsPoseApproximate() const;

	UPROPERTY(BlueprintReadOnly, Category = MotionMatching)
	FTransformTrajectory Trajectory;
	UPROPERTY(BlueprintReadOnly, Category = MotionMatching)
	float Speed;
	UPROPERTY(BlueprintReadOnly, Category = MotionMatching)
	bool bHasAcceleration;
	UPROPERTY(BlueprintReadOnly, Category = MotionMatching)
	bool bIsFalling;
	UPROPERTY(BlueprintReadOnly, Category = MotionMatching)
	bool bIsStopped = true;
	UPROPERTY(EditDefaultsOnly, Category = MotionMatching)
	float StoppedSpeedThreshold = 10.0f;

	UPROPERTY(BlueprintReadOnly, Category = Blocking)
	bool bIsBlocked = false;
	UPROPERTY(EditDefaultsOnly, Category = Blocking)
	float BlockedMaxSpeedRatio = 0.9f;
	UPROPERTY(EditDefaultsOnly, Category = Blocking)
	float BlockedSpeedGainTolerance = 20.0f;
	UPROPERTY(EditDefaultsOnly, Category = Blocking)
	float BlockedTimeThreshold = 0.1f;
	
	UPROPERTY(BlueprintReadOnly, Category = Warping)
	FVector LocalVelocity2D = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly, Category = Warping)
	float LocalVelocityDirectionAngle = 0.0f;

	float BlockedTime = 0.0f;
	float BlockedStartSpeed = 0.0f;
	FVector Velocity2D = FVector::ZeroVector;
	
	
	UPROPERTY(EditDefaultsOnly, Category = MotionMatching)
	FPoseSearchTrajectoryData TrajectoryData;
	UPROPERTY(EditAnywhere, Category="Debug")
	bool bDrawTrajectory = false;
	
	FTransformTrajectory TrajectoryState;
	float DesiredControllerYawLastUpdate = 0.0f;
	// Offset Root Bone이 남긴 루트 본 Yaw 지연(캡슐 대비, 지난 프레임). 음수면 몸이 캡슐보다 덜 돌았다.
	float RootBoneYawOffset = 0.0f;
	// 조준 중 제자리(입력 없음)인지. 이때 경로의 과거·현재 방향을 보이는 몸 방향으로 바꿔 제자리 회전을 고르게 한다.
	bool bAimTurnInPlace = false;
	// 제자리 회전 클립을 쓰는 중인지. 몸이 AimTurnStartYaw 이상 뒤처지면 켜고, 거의 따라오면(3° 미만) 끈다.
	// 꺼져 있으면 경로 방향을 지금 몸 방향으로 고정해 대기 클립을 유지한다 (천천히 돌릴 때 돌기 클립이 계속 다시 시작하는 것 방지).
	bool bAimTurnActive = false;
	UPROPERTY(EditDefaultsOnly, Category = Aim)
	float AimTurnStartYaw = 25.0f;
	
	UPROPERTY()
	TObjectPtr<class ACharacter> Character;
	UPROPERTY()
	TObjectPtr<class UCharacterMovementComponent> CharMove;
	UPROPERTY() 
	TObjectPtr<class UShooterMoveComponent> PlayerMove;
	
	UPROPERTY(BlueprintReadOnly, Category = Gait)
	EGait Gait = EGait::Run;
	UPROPERTY(BlueprintReadOnly, Category = Gait)
	bool bIsCrouching = false;
	// 견착 또는 정조준 중 (Chooser 열)
	UPROPERTY(BlueprintReadOnly, Category = Aim)
	bool bIsAiming = false;
	// 들고 있는 무기의 애니메이션 세트 (Chooser 열)
	UPROPERTY(BlueprintReadOnly, Category = Aim)
	EWeaponAnimSet WeaponAnimSet = EWeaponAnimSet::Pistol;

	UPROPERTY(BlueprintReadOnly, Category = Gait)
	bool bIsChangingStance = false;
	UPROPERTY(EditDefaultsOnly, Category = Gait)
	float StanceTransitionTime = 2.0f;

	float TimeSinceStanceChange = 100.0f;
	bool bWasCrouching = false;

	UPROPERTY(EditDefaultsOnly, Category = MotionMatching)
	TObjectPtr<class UChooserTable> LocomotionChooser;
	UPROPERTY(BlueprintReadOnly, Category = MotionMatching)
	TObjectPtr<class UPoseSearchDatabase> CurrentDatabase;
	// za.LogLoco: 이동 DB·클립이 바뀔 때 로그 (달리다 말다 진단)
	TWeakObjectPtr<const UObject> LastLoggedDb;
	TWeakObjectPtr<const UObject> LastLoggedClip;
	void LogLocomotionChange(const struct FPoseSearchBlueprintResult& MMResult);

	// 조준(견착·정조준) 중 이동할 때 쓰는 스트레이프 데이터베이스. 정지 중엔 Chooser 결과(Idle)를 그대로 쓴다.
	// 라이플용은 라이플 장착을 넣을 때 추가한다.
	// 방향 순서: F, FR, R, BR, B, BL, L, FL (정면부터 시계 방향 45도 간격)
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> AimStandDatabases;
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> AimCrouchDatabases;
	// 조준 이동 방향 구간(0~7). 경계에서 흔들리지 않게 히스테리시스를 둔다.
	UPROPERTY(BlueprintReadOnly, Category = Aim)
	int32 AimDirectionIndex = 0;
	UPROPERTY(EditDefaultsOnly, Category = Aim)
	float AimDirectionHysteresis = 12.0f;
	// 입력 방향이 이 시간(초) 넘게 다른 구간에 머물러야 방향 구간을 바꾼다.
	// 대각선 이동을 멈출 때 두 키를 동시에 떼지 못해 잠깐 한 방향만 눌린 경우를 무시하기 위함.
	UPROPERTY(EditDefaultsOnly, Category = Aim)
	float AimDirectionChangeDelay = 0.12f;
	float AimDirectionPendingTime = 0.0f;

	// 조준 중 입력을 놓은 뒤 지난 시간. AimStopHoldTime 동안은 정지 클립을 바꾸지 않는다(발을 디딜 때까지).
	float AimStopElapsed = 0.0f;
	UPROPERTY(EditDefaultsOnly, Category = Aim)
	float AimStopHoldTime = 0.35f;
	// 정지 클립을 다 디딘 뒤 카메라가 돌면 돌기 전용 DB로 바꾸고, 다시 움직일 때까지 그 DB(대기 루프 포함)를 쓴다.
	// 정지 DB에는 정지 클립과 돌기 클립이 섞여 있어 이동하며 돌다 멈추면 둘 사이를 오가며 튄다.
	bool bAimTurnDbLatched = false;
	// 돌기 DB는 방향별로 나뉜다([0]=왼쪽, [1]=오른쪽). 한 DB에 섞여 있으면 오른쪽으로 돌아야 할 때도
	// 자세가 비슷한 왼쪽 돌기 클립이 골라져 다리가 이리저리 딛는다.
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> AimTurnStandDatabases;
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> AimTurnCrouchDatabases;
	int32 AimTurnSide = 1;
	// 조준 이동(방향별 스트레이프) DB를 쓰는 중인지. 입력이 있을 때만 true
	bool bInAimLocomotion = false;
	// 조준 중 입력이 없을 때 쓰는 방향별 정지 DB (대기 루프 + 그 방향 정지 클립). 순서는 위와 같다.
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> AimStopStandDatabases;
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> AimStopCrouchDatabases;
	// 정지 DB를 못 찾았을 때 쓰는 조준 대기 DB
	UPROPERTY(Transient)
	TObjectPtr<class UPoseSearchDatabase> AimIdleStandDatabase;
	UPROPERTY(Transient)
	TObjectPtr<class UPoseSearchDatabase> AimIdleCrouchDatabase;

	// 엄폐 (내밀지 않을 때). 내미는 중엔 위의 조준 경로를 그대로 탄다.
	UPROPERTY(BlueprintReadOnly, Category = Cover)
	bool bInCover = false;
	UPROPERTY(BlueprintReadOnly, Category = Cover)
	bool bCoverPeeking = false;
	// 엄폐 전환 클립 재생 중 (골반 내리기 등 엄폐 보정을 끈다)
	bool bCoverTransitioning = false;
	int32 PoseFreezeSerial = 0;
	float PoseFreezeYaw = 0.0f;
	float PoseFreezeTime = 0.0f;
	float PoseFreezeDuration = 0.0f;
	float PoseFreezeAlpha = 0.0f;
	UPROPERTY(BlueprintReadOnly, Category = Cover)
	ECoverHeight CoverHeight = ECoverHeight::None;
	// 엄폐 이동 클립 원래 속도(cm/s). 클립을 실제 속도에 맞춰 재생한다
	float CoverClipSpeed = 100.0f;
	UPROPERTY(BlueprintReadOnly, Category = Cover)
	ECoverSide CoverFacing = ECoverSide::Right;
	// 엄폐 DB 8개 (za.BuildCoverDatabases로 만든다). 순서: 높이(Low, High) × 상태(Idle, Move) × 몸 기준 방향(L, R)
	// 인덱스 = 높이*4 + 이동*2 + 방향
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseSearchDatabase>> CoverDatabases;
	// 엄폐 DB를 고르는 중인지 (엄폐 중이고 내밀지 않음)
	bool bUsingCoverDatabase = false;
	// 낮은 엄폐 골반 내리기 정도(0~1, 0.2초에 걸쳐 켜고 끈다)
	float LowCoverPelvisAlpha = 0.0f;
	// 발 IK: 발 아래 바닥 높이 - 캡슐이 선 바닥 높이 (월드 cm), 골반을 내릴 양
	float FootIKOffset[2] = { 0.0f, 0.0f };
	float FootIKPelvis = 0.0f;
	void UpdateFootIK(float DeltaSeconds);

	UFUNCTION(BlueprintCallable, Category = MotionMatching, meta = (BlueprintThreadSafe))
	void UpdateMotionMatching(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);

	// 상체 조준: 총구가 조준점을 가리키도록 척추 본들을 돌린다. 애님 그래프의 Transform(Modify) Bone 노드들이
	// 척추 본마다 이 회전(컴포넌트 공간, 기존 회전에 더함)을 AimSpineAlpha만큼 적용한다.
	// 매 프레임 지난 포즈의 총구 방향과 조준점 방향의 차이를 재서 보정량을 조금씩 고치므로,
	// 몸 지연(Offset Root Bone)·워핑·클립 흔들림이 있어도 총구가 조준점에 맞는다.
	UPROPERTY(BlueprintReadOnly, Category = AimSpine)
	FRotator AimSpineRotation = FRotator::ZeroRotator;
	UPROPERTY(BlueprintReadOnly, Category = AimSpine)
	float AimSpineAlpha = 0.0f;
	// 보정을 나눠 받는 척추 본 수 (그래프의 Modify Bone 노드 수와 같아야 한다)
	UPROPERTY(EditDefaultsOnly, Category = AimSpine)
	int32 AimSpineBoneCount = 4;
	// 오차를 줄이는 속도(1/초). 클수록 빨리 맞지만 클립의 흔들림까지 따라가 떨릴 수 있다.
	UPROPERTY(EditDefaultsOnly, Category = AimSpine)
	float AimCorrectionSpeed = 20.0f;
	UPROPERTY(EditDefaultsOnly, Category = AimSpine)
	// 좌우 보정 한도(도). 척추를 길이 방향 축으로 비틀어 총열을 조준선에 맞춘다 (옆으로 꺾지는 않는다).
	float AimSpineMaxYaw = 30.0f;
	UPROPERTY(EditDefaultsOnly, Category = AimSpine)
	float AimSpineMaxPitch = 75.0f;
	// 조준 시작·해제 때 상체 보정이 켜지고 꺼지는 속도(1/초)
	UPROPERTY(EditDefaultsOnly, Category = AimSpine)
	float AimSpineBlendSpeed = 10.0f;
	// 조준점이 총구에서 이보다 가까우면(벽에 붙음) 이 거리로 밀어 두어 상체가 심하게 꺾이지 않게 한다(cm)
	UPROPERTY(EditDefaultsOnly, Category = AimSpine)
	float AimMinDistance = 200.0f;
	// 지난 프레임 총구 방향과 조준점 방향의 차이 (Yaw, Pitch, 도)
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	FVector2D DebugAimError = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category = Debug)
	bool bLogLocomotion = false;

	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	TObjectPtr<const UObject> DebugSelectedAnim;
	// 모션 매칭이 고른 클립의 재생 시간 (시간이 뒤로 가거나 튀면 떨림)
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	float DebugSelectedTime = 0.0f;
	// 루트 본이 캡슐에서 벗어난 거리 (컴포넌트 공간, cm). 커지면 메시와 캡슐이 벌어진 것
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	FVector DebugRootOffset = FVector::ZeroVector;
	// 발 본의 월드 위치. 발 떨림을 수치로 볼 때 쓴다
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	FVector DebugFootL = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	FVector DebugFootR = FVector::ZeroVector;
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	TObjectPtr<const UPoseSearchDatabase> DebugSelectedDatabase;

	// 줌(정조준) 총 고정 (FPlayerAnimProxy::ApplyADSLock): 총을 카메라 기준 고정 자리에 두는 손 목표를 정한다
	void UpdateADSLock(float DeltaSeconds);
	float ADSLockAlpha = 0.0f;
	bool bADSLockValid = false;
	FTransform ADSHandTargetCS = FTransform::Identity;
	FVector ADSForwardCS = FVector::YAxisVector;
	FVector ADSMuzzleUpLocal = FVector::ZAxisVector;	// 총구 로컬에서 총 위쪽 축 (켜질 때 정함)

	// 하이 레디와 팔 뻗기 (FPlayerAnimProxy::ApplyReadyPose)
	void UpdateReadyPose(float DeltaSeconds);
	// 목표만큼 팔을 다 뻗었는지. 발사는 이것이 참일 때만 나간다.
	bool IsArmExtended() const;
	// 0=하이 레디, 1=조준 자세
	float ExtendAlpha = 0.0f;
	float ExtendTarget = 0.0f;
	// 벽 앞에서 허용되는 뻗기 (1=제한 없음)
	float AllowedExtend = 1.0f;
	// 벽 앞에서 당긴 하이 레디 총구 앞 거리(cm). 벽이 없으면 za.ReadyFwd. 프록시가 총구 위치·세움 각도에 쓴다.
	float ReadyFwdNow = 30.0f;
	// 하이 레디 덮기 강도 (몽타주 중엔 줄어든다)
	float ReadyAlpha = 0.0f;
	// 이번 프레임 총구의 손 기준 변환(MuzzleInHand)이 유효한지 (총을 들고 있음)
	bool bReadyMuzzleValid = false;
	// 조준 방향으로 잰 총구 거리(쇄골 기준). 하이 레디일 때와 조준 자세일 때 값을 따로 기억한다.
	float ReadyMuzzleDist = 20.0f;
	float AimMuzzleDist = 60.0f;
	// 디버그 (za.TestHighReady)
	FVector DebugReadyHandInShoulder = FVector::ZeroVector;
	float DebugMuzzlePitch = 0.0f;
	float DebugHandHeadDist = 0.0f;
	float DebugMuzzleWallDist = -1.0f;

private:
	// 발이 땅에 닿은 횟수(들려 있던 발이 내려와 두 발 높이가 같아질 때마다 1씩 는다). [Loco] 로그용.
	int32 FootPlantCount = 0;
	bool bFeetApart = false;
	float FootHeightGap = 0.0f;
	// NativeUpdateAnimation 단계 (PlayerAnim.cpp)
	void UpdatePoseFreezeBlend(float DeltaSeconds);
	void UpdateMovementState(float DeltaSeconds);
	void ChooseLocomotionDatabase(float DeltaSeconds);
	void UpdateCoverState(float DeltaSeconds);
	void UpdateFootPlant();
	void UpdateWarping(float DeltaSeconds);
	void UpdateBlocked(float DeltaSeconds);
	void UpdateLocomotionDebug();
	void UpdateAimSpine(float DeltaSeconds);
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FPlayerAnimProxy(this); }
	// 프록시로 넘기는 이번 프레임 조준 값 (UpdateAimSpine이 채운다)
	bool bAimSolveActive = false;
	FVector AimPointWorld = FVector::ZeroVector;
	FTransform MuzzleInHand = FTransform::Identity;
	FVector AimLateralAxis = FVector::YAxisVector;
	FVector AimTwistAxis = FVector::ZAxisVector;
	// 지향 사격: 상체가 카메라 쪽으로 도는 중인 방향(월드 Yaw). 한 번에 휙 돌지 않게 일정 속도로 따라간다.
	bool bHipAimAligning = false;
	bool bHipAimYawValid = false;
	float HipAimYaw = 0.0f;
	// 견착 상체 고정 (FPlayerAnimProxy::ApplyUpperBodyPose)
	void UpdateUpperBodyLock(float DeltaSeconds);
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> UpperPoseStand;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequenceBase> UpperPoseCrouch;
	float UpperPoseTime = 0.0f;
	float UpperBodyAlpha = 0.0f;
	// 엄폐 중 장전 상체 나누기 (FPlayerAnimProxy::ApplyCoverReloadUpperBody)
	float CoverReloadUpperAlpha = 0.0f;
	UPROPERTY(Transient)
	TObjectPtr<const UAnimSequenceBase> ReloadAdditiveSeq;
	float ReloadAdditiveTime = 0.0f;
	float ReloadAdditiveWeight = 0.0f;
	const FStructProperty* MotionMatchingNodeProperty = nullptr;
};
