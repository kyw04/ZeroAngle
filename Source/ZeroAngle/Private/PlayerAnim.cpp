// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerAnim.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PlayerMoveComponent.h"
#include "Chooser.h"
#include "ChooserFunctionLibrary.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/AnimNode_MotionMatching.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "Animation/AnimSequenceBase.h"

static TAutoConsoleVariable<float> CVarLocomotionLogInterval(
	TEXT("za.LocoLogInterval"),
	0.0f,
	TEXT("bLogLocomotion이 켜져 있을 때, 0보다 크면 클립이 바뀌지 않아도 이 간격(초)마다 [Loco] 로그를 남긴다."));

void UPlayerAnim::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	Character = Cast<ACharacter>(TryGetPawnOwner());
	PlayerMove = Character ? Character->FindComponentByClass<UPlayerMoveComponent>() : nullptr;
	CharMove = Character ? Character->GetCharacterMovement() : nullptr;

	// 디버그용: ABP 클래스에서 모션 매칭 노드를 담은 프로퍼티를 찾아 둔다.
	MotionMatchingNodeProperty = nullptr;
	for (TFieldIterator<FStructProperty> It(GetClass()); It; ++It)
	{
		// FAnimNode_MotionMatching::StaticStruct()는 PoseSearch 모듈 밖으로 export되지 않아 이름으로 찾는다.
		if (It->Struct && It->Struct->GetFName() == TEXT("AnimNode_MotionMatching"))
		{
			MotionMatchingNodeProperty = *It;
			break;
		}
	}
}

void UPlayerAnim::UpdateMotionMatching(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
	EAnimNodeReferenceConversionResult Result;
	const FMotionMatchingAnimNodeReference MotionMatchingNode =
		UMotionMatchingAnimNodeLibrary::ConvertToMotionMatchingNode(Node, Result);
	if (Result != EAnimNodeReferenceConversionResult::Succeeded || !CurrentDatabase)
		return;

	// 기본값(DoNotInterrupt)이면 DB가 바뀌어도 이전 DB의 클립(예: 끝난 Stop 클립)을 계속 이어 간다.
	UMotionMatchingAnimNodeLibrary::SetDatabaseToSearch(
		MotionMatchingNode, CurrentDatabase, EPoseSearchInterruptMode::InterruptOnDatabaseChange);
}

void UPlayerAnim::UpdateLocomotionDebug()
{
	if (!MotionMatchingNodeProperty)
		return;

	const FAnimNode_MotionMatching* Node = MotionMatchingNodeProperty->ContainerPtrToValuePtr<FAnimNode_MotionMatching>(this);
	const FPoseSearchBlueprintResult& Result = Node->GetMotionMatchingState().SearchResult;

	const bool bChanged = Result.SelectedAnim != DebugSelectedAnim || Result.SelectedDatabase != DebugSelectedDatabase;
	DebugSelectedAnim = Result.SelectedAnim;
	DebugSelectedDatabase = Result.SelectedDatabase;

	if (!bLogLocomotion)
		return;

	// 간격이 0보다 크면 클립이 바뀌지 않아도 그 간격마다 기록한다 (턴 도중 회전 추적용).
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const float Interval = CVarLocomotionLogInterval.GetValueOnGameThread();
	const bool bPeriodic = Interval > 0.0f
		&& FMath::FloorToInt(Now / Interval) != FMath::FloorToInt((Now - GetDeltaSeconds()) / Interval);
	if (!bChanged && !bPeriodic)
		return;

	// 컴포넌트 공간의 루트 본 회전 = Offset Root Bone이 캡슐 대비 남겨 둔 회전 오프셋
	float RootOffsetYaw = 0.0f;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (Mesh && Mesh->GetComponentSpaceTransforms().Num() > 0)
		RootOffsetYaw = Mesh->GetComponentSpaceTransforms()[0].Rotator().Yaw;

	const float ActorYaw = Character->GetActorRotation().Yaw;
	const float VelocityYaw = Velocity2D.IsNearlyZero() ? ActorYaw : Velocity2D.Rotation().Yaw;

	UE_LOG(LogTemp, Log, TEXT("[Loco] t=%.2f%s Speed=%.0f Accel=%d Stopped=%d Crouch=%d Gait=%s ActorYaw=%.0f VelYaw=%.0f RootOffsetYaw=%.0f Chooser=%s MM_DB=%s Anim=%s AnimTime=%.2f/%.2f Cost=%.3f"),
		Now,
		bChanged ? TEXT(" *") : TEXT(""),
		Speed, bHasAcceleration, bIsStopped, bIsCrouching,
		*UEnum::GetValueAsString(Gait),
		ActorYaw, VelocityYaw, RootOffsetYaw,
		*GetNameSafe(CurrentDatabase),
		*GetNameSafe(DebugSelectedDatabase),
		*GetNameSafe(DebugSelectedAnim),
		Result.SelectedTime,
		Cast<UAnimSequenceBase>(Result.SelectedAnim) ? Cast<UAnimSequenceBase>(Result.SelectedAnim)->GetPlayLength() : 0.0f,
		Result.SearchCost);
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
	bIsStopped = !bHasAcceleration && Speed < StoppedSpeedThreshold;
	bIsCrouching = Character->bIsCrouched;

	if (bIsCrouching != bWasCrouching)
		TimeSinceStanceChange = 0.0f;
	else
		TimeSinceStanceChange += DeltaSeconds;
	// 전환 클립은 제자리용이다. 움직이는 중에 자세를 바꾸거나 전환 도중 움직이면 전환 구간을 끝낸다.
	if (!bIsStopped)
		TimeSinceStanceChange = StanceTransitionTime;
	bWasCrouching = bIsCrouching;
	bIsChangingStance = TimeSinceStanceChange < StanceTransitionTime;

	if (PlayerMove)
		Gait = PlayerMove->GetGait();

	if (LocomotionChooser)
	{
		UObject* Chosen = UChooserFunctionLibrary::EvaluateChooser(this, LocomotionChooser, UPoseSearchDatabase::StaticClass());
		if (UPoseSearchDatabase* Database = Cast<UPoseSearchDatabase>(Chosen))
			CurrentDatabase = Database;
	}

	Velocity2D = FVector(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f);
	UpdateLocomotionDebug();

	// 메시는 Yaw -90 오프셋이 있으므로 메시 컴포넌트가 아니라 액터 회전 기준으로 계산한다.
	// Offset Root Bone 때문에 눈에 보이는 몸(루트 본)은 캡슐보다 늦게 돈다. 오리엔테이션 워핑이
	// 몸을 캡슐 쪽으로 끌어당기지 않도록, 지난 프레임의 루트 본 Yaw 오프셋을 더한 방향을 기준으로 삼는다.
	FRotator VisualRotation(0.0f, Character->GetActorRotation().Yaw, 0.0f);
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (Mesh && Mesh->GetComponentSpaceTransforms().Num() > 0)
		VisualRotation.Yaw += Mesh->GetComponentSpaceTransforms()[0].Rotator().Yaw;
	LocalVelocity2D = VisualRotation.UnrotateVector(Velocity2D);
	LocalVelocityDirectionAngle = bIsStopped
		? 0.0f
		: FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity2D.Y, LocalVelocity2D.X));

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
