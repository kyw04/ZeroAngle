// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerAnim.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PlayerMoveComponent.h"

void UPlayerAnim::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	Character = Cast<ACharacter>(TryGetPawnOwner());
	PlayerMove = Character ? Character->FindComponentByClass<UPlayerMoveComponent>() : nullptr;
	CharMove = Character ? Character->GetCharacterMovement() : nullptr;
}

void UPlayerAnim::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (!CharMove)
		return;
	
	const FVector Acceleration = CharMove->GetCurrentAcceleration();
	Speed = CharMove->Velocity.Size2D();
	bHasAcceleration = Acceleration.SizeSquared() > 0.0f;
	bIsFalling = CharMove->IsFalling();
	bIsCrouching = Character->bIsCrouched;

	if (PlayerMove)
		Gait = PlayerMove->GetGait();
	
	Velocity2D = FVector(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f);

	const bool bBlockCandidate =
			bHasAcceleration
			&& Speed < CharMove->GetMaxSpeed() * BlockedMaxSpeedRatio
			&& FVector::DotProduct(Acceleration, Velocity2D) >= 0.0f;

	if (!bBlockCandidate)
	{
		BlockedTime = 0.0f;
	}
	else if (BlockedTime == 0.0f)
	{
		BlockedStartSpeed = Speed;
		BlockedTime += DeltaSeconds;
	}
	else if (Speed > BlockedStartSpeed + BlockedSpeedGainTolerance)
	{
		BlockedTime = 0.0f;
		BlockedStartSpeed = Speed;
	}
	else
	{
		BlockedTime += DeltaSeconds;
	}

	bIsBlocked = BlockedTime > BlockedTimeThreshold;
	
	if (bDrawTrajectory)
	{
		UPoseSearchTrajectoryLibrary::DrawTransformTrajectory(this, Trajectory, 2.f, 0.0f);
	}
}

void UPlayerAnim::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
	UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory(
		this,
		TrajectoryData,
		DeltaSeconds,
		TrajectoryState,
		DesiredControllerYawLastUpdate,
		Trajectory
	);
	
	if (bIsBlocked)
	{
		TArray<FTransformTrajectorySample>& Samples = Trajectory.Samples;
		const int32 CurrentIndex = Samples.IndexOfByPredicate([](const FTransformTrajectorySample& Sample)
		{
			return Sample.TimeInSeconds >= 0.0f;
		});
		
		if (CurrentIndex != INDEX_NONE)
		{
			const FVector CurrentPosition = Samples[CurrentIndex].Position;
			const float CurrentTime = Samples[CurrentIndex].TimeInSeconds;
			for (int32 i = CurrentIndex + 1; i < Samples.Num(); ++i)
			{
				Samples[i].Position = CurrentPosition + Velocity2D * (Samples[i].TimeInSeconds - CurrentTime);
			}
		}
	}
}
