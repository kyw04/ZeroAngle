// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "Animation/AnimInstance.h"
#include "Animation/TrajectoryTypes.h"
#include "Animation/AnimExecutionContext.h"
#include "Animation/AnimNodeReference.h"
#include "LocomotionTypes.h"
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
	// Chooser의 정지 판정: 가속 없음 AND 속도 < StoppedSpeedThreshold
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

	// 웅크림 상태가 바뀐 뒤 StanceTransitionTime 동안 true. Chooser가 이때만 전환 클립이 든 DB를 고른다.
	// (전환 클립을 대기 DB에 늘 넣어 두면, 서 있는데도 웅크린 시작 자세가 골라지는 일이 생긴다)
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

	// ABP Motion Matching 노드의 On Update에 연결한다.
	// CurrentDatabase를 검색 대상으로 넘기고, DB가 바뀌면 이전 DB의 애니메이션을 이어 가지 않게 끊는다.
	UFUNCTION(BlueprintCallable, Category = MotionMatching, meta = (BlueprintThreadSafe))
	void UpdateMotionMatching(const FAnimUpdateContext& Context, const FAnimNodeReference& Node);

	// 테스트용: 켜면 Chooser가 고른 DB나 모션 매칭이 고른 애니메이션이 바뀔 때마다 LogTemp에 기록한다.
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bLogLocomotion = false;
	// 디버그 표시용: 모션 매칭 노드가 지금 재생 중인 애니메이션과 그 애니메이션이 속한 DB
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	TObjectPtr<const UObject> DebugSelectedAnim;
	UPROPERTY(VisibleAnywhere, Transient, Category = Debug)
	TObjectPtr<const UPoseSearchDatabase> DebugSelectedDatabase;

private:
	void UpdateLocomotionDebug();
	const FStructProperty* MotionMatchingNodeProperty = nullptr;
};
