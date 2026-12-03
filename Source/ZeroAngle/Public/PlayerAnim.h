// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "Animation/AnimInstance.h"
#include "Animation/TrajectoryTypes.h"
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
};
