// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerAnim.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "TPSPlayer.h"
#include "Weapon.h"
#include "WeaponData.h"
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

	// 방향별 조준 이동 데이터베이스
	static const TCHAR* DirNames[8] = { TEXT("F"), TEXT("FR"), TEXT("R"), TEXT("BR"), TEXT("B"), TEXT("BL"), TEXT("L"), TEXT("FL") };
	AimIdleStandDatabase = LoadObject<UPoseSearchDatabase>(nullptr, TEXT("/Game/Animation/MotionMatching/PSD_Aim_Idle_Stand.PSD_Aim_Idle_Stand"));
	AimIdleCrouchDatabase = LoadObject<UPoseSearchDatabase>(nullptr, TEXT("/Game/Animation/MotionMatching/PSD_Aim_Idle_Crouch.PSD_Aim_Idle_Crouch"));
	AimStandDatabases.Reset();
	AimCrouchDatabases.Reset();
	for (const TCHAR* Dir : DirNames)
	{
		AimStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stand_%s.PSD_Aim_Stand_%s"), Dir, Dir)));
		AimCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Crouch_%s.PSD_Aim_Crouch_%s"), Dir, Dir)));
	}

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
	DebugSelectedTime = Result.SelectedTime;
	if (const USkeletalMeshComponent* DebugMesh = GetSkelMeshComponent())
	{
		if (DebugMesh->GetComponentSpaceTransforms().Num() > 0)
			DebugRootOffset = DebugMesh->GetComponentSpaceTransforms()[0].GetLocation();
	}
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

	UE_LOG(LogTemp, Log, TEXT("[Loco] t=%.2f%s Speed=%.0f Accel=%d Stopped=%d Crouch=%d Gait=%s Aim=%d ActorYaw=%.0f VelYaw=%.0f RootOffsetYaw=%.0f Chooser=%s MM_DB=%s Anim=%s AnimTime=%.2f/%.2f Cost=%.3f"),
		Now,
		bChanged ? TEXT(" *") : TEXT(""),
		Speed, bHasAcceleration, bIsStopped, bIsCrouching,
		*UEnum::GetValueAsString(Gait), bIsAiming,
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

	bIsAiming = PlayerMove && PlayerMove->IsAiming();
	if (const ATPSPlayer* Player = Cast<ATPSPlayer>(Character))
	{
		const UPlayerWeaponComponent* WeaponComp = Player->GetWeaponComp();
		const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
		if (Weapon && Weapon->GetData())
			WeaponAnimSet = Weapon->GetData()->AnimSet;
	}

	if (LocomotionChooser)
	{
		UObject* Chosen = UChooserFunctionLibrary::EvaluateChooser(this, LocomotionChooser, UPoseSearchDatabase::StaticClass());
		if (UPoseSearchDatabase* Database = Cast<UPoseSearchDatabase>(Chosen))
			CurrentDatabase = Database;
	}

	// 조준 중 이동은 입력(가속) 방향에 맞는 스트레이프 클립 데이터베이스로 바꾼다.
	// 정지·전환·공중은 기존 Chooser 결과를 쓴다.
	const bool bAimMoveEnter = bHasAcceleration && !bIsStopped;
	const bool bAimMoveStay = bHasAcceleration || Speed > 5.0f;
	bInAimLocomotion = bIsAiming && !bIsFalling && !bIsChangingStance && (bInAimLocomotion ? bAimMoveStay : bAimMoveEnter);
	const bool bAimStopCtx = bIsAiming && !bIsFalling && !bIsChangingStance;
	if (bWasAimLocomotion && !bInAimLocomotion && bAimStopCtx)
	{
		// 조준 이동에서 멈추면 걷던 클립을 잠깐 이어 가며 발이 땅에 닿기를 기다린다
		bAimStopWait = true;
		AimStopWaitTime = 0.0f;
	}
	if (bInAimLocomotion || !bAimStopCtx || !bIsStopped)
	{
		if (!bInAimLocomotion)
			bAimStopWait = false;
		bAimStopHold = false;
	}
	if (bAimStopWait)
	{
		AimStopWaitTime += DeltaSeconds;
		bool bPlanted = false;
		if (const USkeletalMeshComponent* PlantMesh = GetSkelMeshComponent())
		{
			const float Ground = Character->GetActorLocation().Z - Character->GetSimpleCollisionHalfHeight();
			const float FootL = PlantMesh->GetSocketLocation(TEXT("foot_l")).Z - Ground;
			const float FootR = PlantMesh->GetSocketLocation(TEXT("foot_r")).Z - Ground;
			bPlanted = FootL < AimStopPlantHeight && FootR < AimStopPlantHeight;
		}
		if (bPlanted || AimStopWaitTime > AimStopMaxWait)
		{
			bAimStopWait = false;
			bAimStopHold = true;
		}
		else
		{
			const TArray<TObjectPtr<UPoseSearchDatabase>>& Dbs = bIsCrouching ? AimCrouchDatabases : AimStandDatabases;
			if (Dbs.IsValidIndex(AimDirectionIndex) && Dbs[AimDirectionIndex])
				CurrentDatabase = Dbs[AimDirectionIndex];
		}
	}
	if (bAimStopHold)
	{
		UPoseSearchDatabase* IdleDb = bIsCrouching ? AimIdleCrouchDatabase.Get() : AimIdleStandDatabase.Get();
		if (IdleDb)
			CurrentDatabase = IdleDb;
	}
	bWasAimLocomotion = bInAimLocomotion;

	if (bInAimLocomotion)
	{
		const FRotator Facing(0.0f, Character->GetActorRotation().Yaw, 0.0f);
		const FVector Dir = bHasAcceleration ? Acceleration.GetSafeNormal2D() : FVector(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f).GetSafeNormal();
		const FVector Local = Facing.UnrotateVector(Dir);
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));	// 0=정면, +90=오른쪽, 180=뒤
		const float Sector = FMath::Fmod(Angle + 360.0f, 360.0f) / 45.0f;
		const int32 Wanted = FMath::RoundToInt(Sector) % 8;
		// 현재 구간 중심에서 충분히 벗어났을 때만 구간을 바꾼다
		const float CurrentCenter = AimDirectionIndex * 45.0f;
		const float Away = FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentCenter, FMath::Fmod(Angle + 360.0f, 360.0f)));
		if (Wanted != AimDirectionIndex && Away > 22.5f + AimDirectionHysteresis)
			AimDirectionIndex = Wanted;

		const TArray<TObjectPtr<UPoseSearchDatabase>>& Dbs = bIsCrouching ? AimCrouchDatabases : AimStandDatabases;
		if (Dbs.IsValidIndex(AimDirectionIndex) && Dbs[AimDirectionIndex])
			CurrentDatabase = Dbs[AimDirectionIndex];
	}

	if (const USkeletalMeshComponent* FootMesh = GetSkelMeshComponent())
	{
		DebugFootL = FootMesh->GetSocketLocation(TEXT("foot_l"));
		DebugFootR = FootMesh->GetSocketLocation(TEXT("foot_r"));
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

	// 조준 이동은 방향별 클립을 쓰므로, 방향을 바꾸는 동안 속도 방향이 서서히 휘는 것을
	// 워핑이 따라가면 하체가 떨린다. 입력(가속) 방향을 기준으로 삼아 바로 목표 각도로 둔다.
	if (bIsAiming && bHasAcceleration && !bIsFalling)
	{
		const FVector LocalAccel = VisualRotation.UnrotateVector(Acceleration.GetSafeNormal2D());
		LocalVelocityDirectionAngle = FMath::RadiansToDegrees(FMath::Atan2(LocalAccel.Y, LocalAccel.X));
	}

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
