// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerAnim.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void UPlayerAnim::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	Character = Cast<ACharacter>(TryGetPawnOwner());
	MoveComp = Character ? Character->GetCharacterMovement() : nullptr;
}

void UPlayerAnim::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (!MoveComp)
		return;
	
	const FVector Acceleration = MoveComp->GetCurrentAcceleration();
	Speed = MoveComp->Velocity.Size2D();
	bHasAcceleration = Acceleration.SizeSquared() > 0.0f;
	bIsFalling = MoveComp->IsFalling();
	Velocity2D = FVector(MoveComp->Velocity.X, MoveComp->Velocity.Y, 0.0f);

	const bool bBlockCandidate =
			bHasAcceleration
			&& Speed < MoveComp->GetMaxSpeed() * BlockedMaxSpeedRatio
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
