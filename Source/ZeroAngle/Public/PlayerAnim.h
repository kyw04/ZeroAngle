// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "Animation/AnimInstance.h"
#include "Animation/TrajectoryTypes.h"
#include "Animation/AnimExecutionContext.h"
#include "Animation/AnimNodeReference.h"
#include "LocomotionTypes.h"
#include "WeaponTypes.h"
#include "PlayerAnim.generated.h"

/**
 * 
 */
UCLASS()
class ZEROANGLE_API UPlayerAnim : public UAnimInstance
{
	GENERATED_BODY()
	
public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;
	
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
	
	UPROPERTY()
	TObjectPtr<class ACharacter> Character;
	UPROPERTY()
	TObjectPtr<class UCharacterMovementComponent> CharMove;
	UPROPERTY() 
	TObjectPtr<class UPlayerMoveComponent> PlayerMove;
	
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
	// 조준 이동 DB를 쓰는 중인지. 입력을 놓아 감속하는 동안에도 달리기 정지 클립 대신 이 DB를 유지한다
	bool bInAimLocomotion = false;
	bool bWasAimLocomotion = false;
	bool bAimStopHold = false;
	bool bAimStopWait = false;
	float AimStopWaitTime = 0.0f;
	// 조준 이동에서 멈춘 뒤 발이 땅에 닿기를 기다리는 최대 시간(초)과 닿았다고 보는 발 높이(cm)
	UPROPERTY(EditAnywhere, Category = Locomotion)
	float AimStopMaxWait = 0.45f;
	UPROPERTY(EditAnywhere, Category = Locomotion)
	float AimStopPlantHeight = 13.0f;
	// 조준 이동 후 멈출 때 쓰는 대기 DB (달리기·걷기 정지 클립의 숙이는 동작을 피한다)
	UPROPERTY(Transient)
	TObjectPtr<class UPoseSearchDatabase> AimIdleStandDatabase;
	UPROPERTY(Transient)
	TObjectPtr<class UPoseSearchDatabase> AimIdleCrouchDatabase;

	UFUNCTION(BlueprintCallable, Category = MotionMatching, meta = (BlueprintThreadSafe))
	void UpdateMotionMatching(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);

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

private:
	void UpdateLocomotionDebug();
	const FStructProperty* MotionMatchingNodeProperty = nullptr;
};
