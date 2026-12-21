// Fill out your copyright notice in the Description page of Project Settings.
// 애님 인스턴스 기본: 초기화, 매 프레임 이동 상태·DB 선택, 자세 붙잡기

#include "Animation/PlayerAnim.h"
#include "PlayerAnimShared.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Character/ShooterMoveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Player/PlayerCharacter.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Chooser.h"
#include "ChooserFunctionLibrary.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Cover/ShooterCoverComponent.h"
#include "Animation/ReadyPoseMath.h"
#include "Cover/CoverMath.h"
#include "TwoBoneIK.h"
#include "PoseSearch/AnimNode_MotionMatching.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "GameFramework/PlayerController.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimationPoseData.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "Components/CapsuleComponent.h"

static TAutoConsoleVariable<float> CVarCoverMoveStartSpeed(TEXT("za.CoverMoveStartSpeed"), 145.0f,
	TEXT("엄폐 중 벽을 따라 이 속도(cm/s)를 넘게 움직여야 걷기 클립을 튼다. 엄폐 최고 속도의 95%를 넘으면 95%로 낮춘다"));

// 엄폐 걷기 클립을 트는 속도. 낮은 엄폐 최고 속도는 146cm/s이고 벽 쪽으로 미는 입력 때문에 벽을 따라선 그보다 조금 느려,
// 145를 그대로 쓰면 낮은 엄폐에서 걷기 클립이 아예 안 나온다. 최고 속도의 95%를 넘지 않게 한다.
float CoverMoveStartSpeed(float ClipSpeed)
{
	static const IConsoleVariable* Scale = IConsoleManager::Get().FindConsoleVariable(TEXT("za.CoverMoveSpeedScale"));
	const float MaxSpeed = ClipSpeed * (Scale ? FMath::Max(Scale->GetFloat(), 0.1f) : 1.0f);
	return FMath::Min(CVarCoverMoveStartSpeed.GetValueOnAnyThread(), MaxSpeed * 0.95f);
}

void UPlayerAnim::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	// 지난 PIE가 돌기 도중 끝났으면 클래스 상수의 회전 모드가 Accumulate로 남아 있을 수 있어 기본값(Interpolate)으로 되돌린다.
	if (uint8* RotationMode = FindOffsetRootRotationMode(GetClass()))
		*RotationMode = 1;

	Character = Cast<ACharacter>(TryGetPawnOwner());
	PlayerMove = Character ? Character->FindComponentByClass<UShooterMoveComponent>() : nullptr;
	CharMove = Character ? Character->GetCharacterMovement() : nullptr;

	UpperPoseStand = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Fab/UEFN_Mannequin/Animations/_FixedPistol/Idle/M_Neutral_Stand_Idle_Loop_Pistol.M_Neutral_Stand_Idle_Loop_Pistol"));
	UpperPoseCrouch = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Fab/UEFN_Mannequin/Animations/_FixedPistol/Idle/M_Neutral_Crouch_Idle_Loop_Pistol.M_Neutral_Crouch_Idle_Loop_Pistol"));

	// 방향별 조준 이동 데이터베이스
	static const TCHAR* DirNames[8] = { TEXT("F"), TEXT("FR"), TEXT("R"), TEXT("BR"), TEXT("B"), TEXT("BL"), TEXT("L"), TEXT("FL") };
	AimIdleStandDatabase = LoadObject<UPoseSearchDatabase>(nullptr, TEXT("/Game/Animation/MotionMatching/PSD_Aim_Idle_Stand.PSD_Aim_Idle_Stand"));
	AimIdleCrouchDatabase = LoadObject<UPoseSearchDatabase>(nullptr, TEXT("/Game/Animation/MotionMatching/PSD_Aim_Idle_Crouch.PSD_Aim_Idle_Crouch"));
	AimTurnStandDatabases.Reset();
	AimTurnCrouchDatabases.Reset();
	for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
	{
		const FString Stand = FString::Printf(TEXT("PSD_Aim_Turn_Stand_%s"), Side);
		const FString Crouch = FString::Printf(TEXT("PSD_Aim_Turn_Crouch_%s"), Side);
		AimTurnStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/%s.%s"), *Stand, *Stand)));
		AimTurnCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/%s.%s"), *Crouch, *Crouch)));
	}
	AimStandDatabases.Reset();
	AimCrouchDatabases.Reset();
	AimStopStandDatabases.Reset();
	AimStopCrouchDatabases.Reset();
	for (const TCHAR* Dir : DirNames)
	{
		AimStopStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stop_Stand_%s.PSD_Aim_Stop_Stand_%s"), Dir, Dir)));
		AimStopCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stop_Crouch_%s.PSD_Aim_Stop_Crouch_%s"), Dir, Dir)));
		AimStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stand_%s.PSD_Aim_Stand_%s"), Dir, Dir)));
		AimCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Crouch_%s.PSD_Aim_Crouch_%s"), Dir, Dir)));
	}

	// 엄폐 대기·이동 데이터베이스 (za.BuildCoverDatabases)
	CoverDatabases.Reset();
	for (const TCHAR* Height : { TEXT("Low"), TEXT("High") })
		for (const TCHAR* State : { TEXT("Idle"), TEXT("Move") })
			for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
			{
				const FString Name = FString::Printf(TEXT("PSD_Cover_%s_%s_%s"), Height, State, Side);
				CoverDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/%s.%s"), *Name, *Name)));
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

void UPlayerAnim::StartPoseFreeze(float YawDelta, float BlendTime)
{
	++PoseFreezeSerial;
	PoseFreezeYaw = YawDelta;
	PoseFreezeTime = 0.0f;
	PoseFreezeDuration = FMath::Max(BlendTime, 0.01f);
}

void UPlayerAnim::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	UpdatePoseFreezeBlend(DeltaSeconds);
	if (!CharMove)
		return;

	// 순서가 중요하다: 이동 상태 → 조준·상체 목표 → 로코모션 DB → 엄폐(DB 덮어쓰기) → 발 → 워핑 각도 → 막힘
	UpdateMovementState(DeltaSeconds);
	UpdateAimSpine(DeltaSeconds);
	UpdateADSLock(DeltaSeconds);
	UpdateUpperBodyLock(DeltaSeconds);
	UpdateReadyPose(DeltaSeconds);
	ChooseLocomotionDatabase(DeltaSeconds);
	UpdateCoverState(DeltaSeconds);
	UpdateFootIK(DeltaSeconds);
	UpdateFootPlant();
	UpdateWarping(DeltaSeconds);
	UpdateBlocked(DeltaSeconds);

	if (bDrawTrajectory)
	{
		UPoseSearchTrajectoryLibrary::DrawTransformTrajectory(this, Trajectory, 2.f, 0.0f);
	}
}

// 붙잡은 자세 비율: 첫 프레임은 1(지난 프레임 그대로), BlendTime 동안 0으로
void UPlayerAnim::UpdatePoseFreezeBlend(float DeltaSeconds)
{
	if (PoseFreezeDuration > 0.0f)
	{
		PoseFreezeAlpha = 1.0f - FMath::SmoothStep(0.0f, 1.0f, PoseFreezeTime / PoseFreezeDuration);
		PoseFreezeTime += DeltaSeconds;
		if (PoseFreezeAlpha <= 0.0f)
			PoseFreezeDuration = 0.0f;
	}
}

// 속도·가속·자세(서기/앉기) 전환·걸음 종류·조준 여부·무기 애님 세트
void UPlayerAnim::UpdateMovementState(float DeltaSeconds)
{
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
	// 조준 중 전환 도중 카메라를 돌리면 캡슐만 돌고 전환 클립엔 회전 동작이 없어 몸이 미끄러진다.
	// 몸(루트 본)이 캡슐보다 충분히 뒤처지면 전환을 끝내고 정지 DB의 제자리 회전 클립을 쓰게 한다.
	// (RootBoneYawOffset은 지난 프레임 값)
	constexpr float StanceTurnBreakYaw = 15.0f;
	if (bIsAiming && FMath::Abs(RootBoneYawOffset) > StanceTurnBreakYaw)
		TimeSinceStanceChange = StanceTransitionTime;
	// 엄폐 중 앉기·일어서기는 엄폐 클립이 맡는다. 전환 구간을 남겨 두면 엄폐 중 장전·조준으로 평소 DB로 바뀔 때
	// 서기→앉기 전환 클립이 처음(서 있는 자세)부터 골라져 일어났다 다시 앉는다. (bInCover는 지난 프레임 값)
	if (bInCover)
		TimeSinceStanceChange = StanceTransitionTime;
	bWasCrouching = bIsCrouching;
	bIsChangingStance = TimeSinceStanceChange < StanceTransitionTime;

	if (PlayerMove)
		Gait = PlayerMove->GetGait();

	bIsAiming = PlayerMove && PlayerMove->IsAiming();
	// 조준하지 않는 동안엔 "조준 이동을 멈춘 직후"가 아니다. 이 값이 0으로 남아 있으면 제자리에서 조준을 시작할 때
	// 정지 걸음 처리(몸을 카메라 쪽으로 빠르게 당김)가 잘못 켜져 몸이 툭 돌고 총이 멈칫한다.
	if (!bIsAiming)
		AimStopElapsed = 100.0f;
	// 지향 사격 자세: 몸은 견착과 같이 돌기 스텝으로 돌되 스텝을 더 빠르게 재생한다(za.HipAimTurnRate). 첫 발은 총열이 맞을 때 나간다.
	const UShooterWeaponComponent* AimWeaponComp = Cast<AShooterCharacter>(Character) ? Cast<AShooterCharacter>(Character)->GetWeaponComp() : nullptr;
	bHipAimAligning = bIsAiming && AimWeaponComp && AimWeaponComp->IsHipAiming();
	if (const AShooterCharacter* Player = Cast<AShooterCharacter>(Character))
	{
		const UShooterWeaponComponent* WeaponComp = Player->GetWeaponComp();
		const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
		if (Weapon && Weapon->GetData())
			WeaponAnimSet = Weapon->GetData()->AnimSet;
	}
}

// 기본 Chooser 결과에 조준 이동·정지·제자리 돌기 DB를 덮어쓴다
void UPlayerAnim::ChooseLocomotionDatabase(float DeltaSeconds)
{
	const FVector Acceleration = CharMove->GetCurrentAcceleration();
	if (LocomotionChooser)
	{
		UObject* Chosen = UChooserFunctionLibrary::EvaluateChooser(this, LocomotionChooser, UPoseSearchDatabase::StaticClass());
		if (UPoseSearchDatabase* Database = Cast<UPoseSearchDatabase>(Chosen))
			CurrentDatabase = Database;
	}

	// 조준 중 이동은 입력(가속) 방향에 맞는 스트레이프 클립 데이터베이스로 바꾼다.
	// 입력을 놓으면 감속 중에도 바로 마지막 이동 방향의 정지 DB(대기 루프 + 그 방향 정지 클립)로 넘겨,
	// 걷기 루프가 감속 내내 발을 내딛다가 멈춘 뒤 대기 자세로 튀는 것을 막는다.
	// 정지 클립을 한 DB에 섞으면 다른 방향 정지(예: 오른쪽 이동 후 BR)가 골라져 발이 튀므로 방향별로 나눈다.
	// 공중·자세 전환은 기존 Chooser 결과를 쓴다.
	const bool bWasInAimLocomotion = bInAimLocomotion;
	bInAimLocomotion = bIsAiming && !bIsFalling && !bIsChangingStance && bHasAcceleration;
	if (bIsAiming && !bInAimLocomotion && !bIsFalling && !bIsChangingStance)
	{
		// 정지 방향은 보통 걷던 방향(걷기 DB 방향)을 그대로 쓴다. 재생 중이던 걷기 클립과 같은 방향의 정지 클립이어야
		// 다리 자세가 이어진다. 속도 방향으로 다시 재면 카메라를 돌리던 중엔 몸 기준 각도에 워핑이 섞여 대각선(옆인데 FL)이 된다.
		// 방향을 바꾸던 중(대각선 이동 중 한 키를 늦게 뗌 등)이었을 때만 실제 속도 방향으로 정한다.
		const FVector Velocity2DNow(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f);
		if (bWasInAimLocomotion && AimDirectionPendingTime > 0.0f && Velocity2DNow.SizeSquared() > FMath::Square(50.0f))
		{
			const FVector LocalVel = FRotator(0.0f, Character->GetActorRotation().Yaw, 0.0f).UnrotateVector(Velocity2DNow.GetSafeNormal());
			const float VelAngle = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(LocalVel.Y, LocalVel.X)) + 360.0f, 360.0f);
			AimDirectionIndex = FMath::RoundToInt(VelAngle / 45.0f) % 8;
		}
		AimDirectionPendingTime = 0.0f;
		AimStopElapsed = bWasInAimLocomotion ? 0.0f : AimStopElapsed + DeltaSeconds;
		if (bWasInAimLocomotion)
			bAimTurnDbLatched = false;

		const TArray<TObjectPtr<UPoseSearchDatabase>>& StopDbs = bIsCrouching ? AimStopCrouchDatabases : AimStopStandDatabases;
		UPoseSearchDatabase* StopDb = StopDbs.IsValidIndex(AimDirectionIndex) ? StopDbs[AimDirectionIndex].Get() : nullptr;
		if (!StopDb)
			StopDb = bIsCrouching ? AimIdleCrouchDatabase.Get() : AimIdleStandDatabase.Get();

		// 정지 클립을 다 디딘 뒤 카메라가 돌고 있으면 돌기 전용 DB로 바꾼다 (bAimTurnActive는 지난 프레임 값).
		// 몸이 캡슐보다 왼쪽으로 뒤처졌으면(지연 음수) 오른쪽으로 돈다. 작은 지연에선 방향을 바꾸지 않는다.
		if (RootBoneYawOffset < -10.0f)
			AimTurnSide = 1;
		else if (RootBoneYawOffset > 10.0f)
			AimTurnSide = 0;
		const TArray<TObjectPtr<UPoseSearchDatabase>>& TurnDbs = bIsCrouching ? AimTurnCrouchDatabases : AimTurnStandDatabases;
		UPoseSearchDatabase* TurnDb = TurnDbs.IsValidIndex(AimTurnSide) ? TurnDbs[AimTurnSide].Get() : nullptr;
		// 이동과 카메라를 함께 멈췄으면(카메라가 안 돌면) 남은 지연은 정지 클립 동안 Interpolate로 메운다.
		// 이때 돌기 클립으로 넘어가면 정지 걸음 뒤에 돌기 걸음이 또 나와 발이 투둑거린다.
		const float ControlYawRate = DeltaSeconds > 0.0f
			? FMath::Abs(FMath::FindDeltaAngleDegrees(DesiredControllerYawLastUpdate, Character->GetControlRotation().Yaw)) / DeltaSeconds
			: 0.0f;
		// 카메라가 멈췄어도 정지 걸음을 다 디딘 뒤(AimStopSettleTime) 지연이 크면 돌기 클립을 처음부터 재생해 한 번에 돈다.
		const bool bCameraTurningNow = ControlYawRate > CVarAimTurnLatchYawRate.GetValueOnGameThread();
		if (TurnDb && bAimTurnActive
			&& ((AimStopElapsed >= AimStopHoldTime && bCameraTurningNow) || AimStopElapsed >= CVarAimStopSettleTime.GetValueOnGameThread()))
			bAimTurnDbLatched = true;
		if (TurnDb && bAimTurnDbLatched)
			StopDb = TurnDb;

		if (StopDb)
			CurrentDatabase = StopDb;
	}
	else
	{
		bAimTurnDbLatched = false;
	}

	if (bInAimLocomotion)
	{
		const FRotator Facing(0.0f, Character->GetActorRotation().Yaw, 0.0f);
		const FVector Local = Facing.UnrotateVector(Acceleration.GetSafeNormal2D());
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));	// 0=정면, +90=오른쪽, 180=뒤
		const float Sector = FMath::Fmod(Angle + 360.0f, 360.0f) / 45.0f;
		const int32 Wanted = FMath::RoundToInt(Sector) % 8;
		// 현재 구간 중심에서 충분히 벗어난 상태가 AimDirectionChangeDelay 넘게 이어질 때만 구간을 바꾼다
		const float CurrentCenter = AimDirectionIndex * 45.0f;
		const float Away = FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentCenter, FMath::Fmod(Angle + 360.0f, 360.0f)));
		if (Wanted != AimDirectionIndex && Away > 22.5f + AimDirectionHysteresis)
		{
			// 출발 첫 프레임(정지 상태에서 입력)은 바로 바꾼다
			AimDirectionPendingTime += bWasInAimLocomotion ? DeltaSeconds : AimDirectionChangeDelay;
			if (AimDirectionPendingTime >= AimDirectionChangeDelay)
			{
				AimDirectionIndex = Wanted;
				AimDirectionPendingTime = 0.0f;
			}
		}
		else
		{
			AimDirectionPendingTime = 0.0f;
		}

		const TArray<TObjectPtr<UPoseSearchDatabase>>& Dbs = bIsCrouching ? AimCrouchDatabases : AimStandDatabases;
		if (Dbs.IsValidIndex(AimDirectionIndex) && Dbs[AimDirectionIndex])
			CurrentDatabase = Dbs[AimDirectionIndex];
	}
}

// 엄폐 상태를 읽고, 엄폐 중 장전 상체·낮은 엄폐 골반 비율과 엄폐 DB를 정한다
void UPlayerAnim::UpdateCoverState(float DeltaSeconds)
{
	// 엄폐 중(내밀지 않을 때)엔 엄폐 DB를 쓴다. 내밀면 bIsAiming이 참이 되어 위의 조준 경로가 그대로 쓰인다.
	// 몸은 벽을 등진다. 엄폐 오른쪽(벽을 마주 볼 때 오른쪽)은 몸 기준 왼쪽이라 클립 방향 L을 쓴다.
	bInCover = false;
	bCoverPeeking = false;
	bCoverTransitioning = false;
	ECoverSide CoverMoveSide = CoverFacing;	// 엄폐 이동 클립 방향: 실제 이동 방향(벽 기준). 거의 멈춰 있으면 CoverFacing
	float CoverAlongSpeed = 0.0f;			// 벽을 따라 실제로 움직이는 속도(cm/s)
	if (const AShooterCharacter* CoverPlayer = Cast<AShooterCharacter>(Character))
	{
		if (const UShooterCoverComponent* Cover = CoverPlayer->GetCoverComp())
		{
			bInCover = Cover->IsInCover();
			bCoverPeeking = Cover->IsPeeking();
			bCoverTransitioning = Cover->IsTransitioning();
			CoverHeight = Cover->GetCoverInfo().Height;
			CoverClipSpeed = FMath::Max(Cover->GetClipSpeed(), 1.0f);
			CoverFacing = Cover->GetFacingSide();
			// 이동 클립 방향은 입력이 아니라 실제로 움직이는 방향으로 정한다. 반대 키를 누르면 입력(Facing)은 바로 바뀌지만
			// 캡슐은 감속했다 다시 가속하므로, 그동안 반대쪽 걷기 클립을 틀면 다리는 걷는데 몸은 거꾸로 가거나 서 있다(문워크).
			CoverMoveSide = CoverFacing;
			if (const UCharacterMovementComponent* CoverMove = CoverPlayer->GetCharacterMovement())
			{
				const float Along = FVector::DotProduct(CoverMove->Velocity, FCoverMath::WallRight(Cover->GetCoverInfo().WallNormal));
				CoverAlongSpeed = FMath::Abs(Along);
				if (FMath::Abs(Along) > 10.0f)
					CoverMoveSide = Along > 0.0f ? ECoverSide::Right : ECoverSide::Left;
			}
		}
	}
	// 엄폐 중 장전(장전 몽타주가 빠져나가는 동안 포함): 하체는 엄폐 클립을 그대로 쓰고, 상체만 평소 권총 자세 위에 장전 동작을 얹는다.
	// 엄폐 클립은 한 손으로 총을 낮게 들어 그 위에 장전 동작을 얹으면 손이 허리 아래로 내려간다 (FPlayerAnimProxy::ApplyCoverReloadUpperBody).
	bool bCoverReloading = false;
	ReloadAdditiveSeq = nullptr;
	ReloadAdditiveWeight = 0.0f;
	if (bInCover)
	{
		const AShooterCharacter* ReloadPlayer = Cast<AShooterCharacter>(Character);
		const UShooterWeaponComponent* ReloadWeapons = ReloadPlayer ? ReloadPlayer->GetWeaponComp() : nullptr;
		const AWeapon* ReloadWeapon = ReloadWeapons ? ReloadWeapons->GetCurrentWeapon() : nullptr;
		const UWeaponData* ReloadData = ReloadWeapon ? ReloadWeapon->GetData() : nullptr;
		bCoverReloading = ReloadWeapons && ReloadWeapons->IsReloading();
		if (ReloadData && ReloadData->ReloadMontage)
			for (const FAnimMontageInstance* Instance : MontageInstances)
				if (Instance && Instance->Montage == ReloadData->ReloadMontage)
				{
					if (Instance->GetWeight() > 0.05f)
						bCoverReloading = true;
					// 몽타주의 가산 시퀀스와 재생 위치. 상체를 따로 만들 때 직접 얹는다.
					const FSlotAnimationTrack* Track = Instance->Montage->SlotAnimTracks.Num() > 0 ? &Instance->Montage->SlotAnimTracks[0] : nullptr;
					const FAnimSegment* Segment = Track && Track->AnimTrack.AnimSegments.Num() > 0 ? &Track->AnimTrack.AnimSegments[0] : nullptr;
					if (Segment && Segment->GetAnimReference())
					{
						ReloadAdditiveSeq = Segment->GetAnimReference();
						ReloadAdditiveTime = FMath::Clamp(Instance->GetPosition() - Segment->StartPos + Segment->AnimStartTime, 0.0f, ReloadAdditiveSeq->GetPlayLength());
						ReloadAdditiveWeight = Instance->GetWeight();
					}
				}
	}
	bUsingCoverDatabase = bInCover && !bCoverPeeking && !bIsAiming && !bIsFalling;
	{
		const bool bSplit = bUsingCoverDatabase && bCoverReloading && !bCoverTransitioning;
		CoverReloadUpperAlpha = FMath::FInterpConstantTo(CoverReloadUpperAlpha, bSplit ? 1.0f : 0.0f, DeltaSeconds, 1.0f / 0.2f);
	}
	// 낮은 엄폐에서 걸을 때 몸이 올라오지 않게 골반을 내린다 (FPlayerAnimProxy::ApplyCoverPelvisDrop). 내다보기·조준 중에는 끈다.
	{
		const bool bWantPelvisDrop = bInCover && CoverHeight == ECoverHeight::Low && !bCoverPeeking && !bIsAiming && !bIsFalling && !bCoverTransitioning;
		LowCoverPelvisAlpha = FMath::FInterpConstantTo(LowCoverPelvisAlpha, bWantPelvisDrop ? 1.0f : 0.0f, DeltaSeconds, 5.0f);
	}
	if (bUsingCoverDatabase)
	{
		const int32 HeightIndex = CoverHeight == ECoverHeight::High ? 1 : 0;
		// 걷기 클립은 키를 누른 순간이 아니라 캡슐이 실제로 움직이기 시작할 때 튼다. 키를 누르자마자 틀면 다리가 먼저
		// 한 걸음 딛고 몸이 뒤따라 움직인다. 반대 키로 바꿀 때도 멈출 때까지는 하던 걷기를 이어 가다가 반대로 움직이면 바꾼다.
		const bool bMovingAlong = bHasAcceleration && CoverAlongSpeed > CoverMoveStartSpeed(CoverClipSpeed);
		const int32 CurrentIndex = CoverDatabases.IndexOfByKey(CurrentDatabase);
		const bool bPlayingCoverMove = CurrentIndex != INDEX_NONE && (CurrentIndex / 2) % 2 == 1 && CurrentIndex / 4 == HeightIndex;
		if (!(bHasAcceleration && !bMovingAlong && bPlayingCoverMove))
		{
			const int32 SideIndex = (bMovingAlong ? CoverMoveSide : CoverFacing) == ECoverSide::Right ? 0 : 1;
			const int32 Index = HeightIndex * 4 + (bMovingAlong ? 2 : 0) + SideIndex;
			if (CoverDatabases.IsValidIndex(Index) && CoverDatabases[Index])
				CurrentDatabase = CoverDatabases[Index];
		}
	}
}

// 발 디딤 횟수(정지 클립 판단용)와 디버그 발 위치
void UPlayerAnim::UpdateFootPlant()
{
	if (const USkeletalMeshComponent* FootMesh = GetSkelMeshComponent())
	{
		DebugFootL = FootMesh->GetSocketLocation(TEXT("foot_l"));
		DebugFootR = FootMesh->GetSocketLocation(TEXT("foot_r"));

		// 발 디딤 감지: 걸을 땐 한 발이 들려 두 발 높이가 벌어졌다가, 그 발이 땅에 닿으면 다시 같아진다.
		// 컴포넌트 공간 높이를 써서 캡슐이 오르내려도 영향이 없게 한다.
		const float ZL = FootMesh->GetSocketTransform(TEXT("foot_l"), RTS_Component).GetLocation().Z;
		const float ZR = FootMesh->GetSocketTransform(TEXT("foot_r"), RTS_Component).GetLocation().Z;
		FootHeightGap = FMath::Abs(ZL - ZR);
		if (FootHeightGap > CVarFootPlantApart.GetValueOnGameThread())
		{
			bFeetApart = true;
		}
		else if (bFeetApart && FootHeightGap < CVarFootPlantTogether.GetValueOnGameThread())
		{
			bFeetApart = false;
			++FootPlantCount;
		}
	}
}

// 몸 기준 속도 방향(오리엔테이션 워핑 각도)과 조준 중 몸 지연 한도·제자리 돌기 여부
void UPlayerAnim::UpdateWarping(float DeltaSeconds)
{
	const FVector Acceleration = CharMove->GetCurrentAcceleration();
	Velocity2D = FVector(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f);
	UpdateLocomotionDebug();

	// 메시는 Yaw -90 오프셋이 있으므로 메시 컴포넌트가 아니라 액터 회전 기준으로 계산한다.
	// Offset Root Bone 때문에 눈에 보이는 몸(루트 본)은 캡슐보다 늦게 돈다. 오리엔테이션 워핑이
	// 몸을 캡슐 쪽으로 끌어당기지 않도록, 지난 프레임의 루트 본 Yaw 오프셋을 더한 방향을 기준으로 삼는다.
	FRotator VisualRotation(0.0f, Character->GetActorRotation().Yaw, 0.0f);
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	RootBoneYawOffset = (Mesh && Mesh->GetComponentSpaceTransforms().Num() > 0) ? Mesh->GetComponentSpaceTransforms()[0].Rotator().Yaw : 0.0f;
	VisualRotation.Yaw += RootBoneYawOffset;

	// 조준 중 움직이는 동안엔 몸 지연 한도를 줄인다(현재 지연에서 서서히). 멈추면 원래 한도로 돌려 제자리 돌기가 지연을 메우게 한다.
	if (float* MaxRotationError = FindOffsetRootMaxRotationError(GetClass(), CVarMaxRotationError.GetValueOnGameThread()))
	{
		const float From = FMath::Min(*MaxRotationError, FMath::Abs(RootBoneYawOffset));
		if (bIsAiming && bHasAcceleration)
		{
			*MaxRotationError = FMath::Max(CVarAimMoveMaxRotationError.GetValueOnGameThread(),
				From - CVarAimMoveRotationErrorRate.GetValueOnGameThread() * DeltaSeconds);
		}
		else if (bIsAiming && !bAimTurnDbLatched && AimStopElapsed < CVarAimStopSettleTime.GetValueOnGameThread())
		{
			// 멈추는 걸음을 딛는 동안 몸을 카메라 방향으로 마저 돌린다. 남은 지연을 멈춘 뒤 돌기 클립으로 메우면
			// 정지 걸음 뒤에 돌기 걸음이 또 나와 발이 투둑거린다. 이렇게 하면 정지 한 걸음에 방향까지 맞춰 "탁" 선다.
			// 지금 한도에서 줄인다. 루트 각도(RootBoneYawOffset)에는 워핑이 루트를 돌린 몫(이동하며 돌 때 7° 안팎)이 섞여 있어
			// 그 값에서 시작하면 실제 몸 지연(예: 21°)보다 한도가 작아져 첫 프레임에 몸이 7~8°씩 당겨져 몸 전체가 툭 돈다.
			*MaxRotationError = FMath::Max(0.0f, *MaxRotationError - CVarAimStopAlignRate.GetValueOnGameThread() * DeltaSeconds);
		}
		else
		{
			*MaxRotationError = CVarMaxRotationError.GetValueOnGameThread();
		}
	}
	bAimTurnInPlace = bIsAiming && !bHasAcceleration && !bIsFalling && !bIsChangingStance;
	if (!bAimTurnInPlace)
		bAimTurnActive = false;
	else if (FMath::Abs(RootBoneYawOffset) > AimTurnStartYaw)
		bAimTurnActive = true;
	else if (FMath::Abs(RootBoneYawOffset) < 3.0f)
		bAimTurnActive = false;
	LocalVelocity2D = VisualRotation.UnrotateVector(Velocity2D);
	// 조준 중 멈추면 마지막 이동 방향을 유지한다. 방향별 정지 클립(예: 오른쪽 정지)이 아직 루트 모션을
	// 내는 동안 각도를 0(앞)으로 바꾸면, Graph 모드 워핑이 그 차이(90°)만큼 하체를 한 번에 돌려 발이 튄다.
	if (!bIsStopped)
	{
		const float VelocityAngle = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity2D.Y, LocalVelocity2D.X));
		// 조준 이동 중엔 입력 방향으로 워핑하다(아래), 키를 떼면 속도 방향으로 바뀐다. 카메라를 돌리며 옆으로 가면
		// 둘이 30° 가까이 달라 한 프레임에 하체가 그만큼 꺾인다(키를 떼는 순간 툭). 멈추는 동안엔 서서히 따라가게 한다.
		if (bIsAiming && !bHasAcceleration)
		{
			const float Delta = FMath::FindDeltaAngleDegrees(LocalVelocityDirectionAngle, VelocityAngle);
			LocalVelocityDirectionAngle = FRotator::NormalizeAxis(LocalVelocityDirectionAngle + FMath::FInterpTo(0.0f, Delta, DeltaSeconds, 8.0f));
		}
		else
		{
			LocalVelocityDirectionAngle = VelocityAngle;
		}
	}
	else if (!bIsAiming)
		LocalVelocityDirectionAngle = 0.0f;
	else
	{
		// 다만 마지막 속도 방향에는 몸 지연·캡슐 회전 때문에 생긴 어긋남(이동하며 돌다 멈추면 13~17°)이 섞여 있다.
		// 그대로 두면 정지·돌기·대기 클립 내내 하체가 그만큼 비틀린 채 남으니, 고른 정지 클립 방향(45° 단위)으로 서서히 돌린다.
		// 돌기 DB로 넘어간 뒤엔 정지 클립이 끝났으니 정면(0)으로 돌린다 (돌기 클립에 45° 같은 워핑이 걸리면 다리가 비틀린다).
		const float ClipAngle = bAimTurnDbLatched ? 0.0f : FRotator::NormalizeAxis(AimDirectionIndex * 45.0f);
		const float Delta = FMath::FindDeltaAngleDegrees(LocalVelocityDirectionAngle, ClipAngle);
		LocalVelocityDirectionAngle = FRotator::NormalizeAxis(LocalVelocityDirectionAngle + FMath::FInterpTo(0.0f, Delta, DeltaSeconds, 6.0f));
	}

	// 조준 이동은 방향별 클립을 쓰므로, 방향을 바꾸는 동안 속도 방향이 서서히 휘는 것을
	// 워핑이 따라가면 하체가 떨린다. 입력(가속) 방향을 기준으로 삼아 바로 목표 각도로 둔다.
	// 단, 입력 방향이 바뀌었는데 아직 구간을 바꾸지 않은 동안(AimDirectionPendingTime > 0)은 클립이 이전 방향이므로
	// 실제 속도 방향(위에서 계산)을 그대로 쓴다.
	if (bIsAiming && bHasAcceleration && !bIsFalling && AimDirectionPendingTime <= 0.0f)
	{
		const FVector LocalAccel = VisualRotation.UnrotateVector(Acceleration.GetSafeNormal2D());
		LocalVelocityDirectionAngle = FMath::RadiansToDegrees(FMath::Atan2(LocalAccel.Y, LocalAccel.X));
	}
}

// 벽 등에 막혀 가속해도 속도가 안 붙는 상태
void UPlayerAnim::UpdateBlocked(float DeltaSeconds)
{
	const FVector Acceleration = CharMove->GetCurrentAcceleration();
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

	// 조준 중 제자리에서 카메라를 돌리면 캡슐은 곧바로 따라 돌고, 보이는 몸은 Offset Root Bone 때문에 뒤처진다.
	// 경로는 캡슐 기준이라 캡슐이 다 돌면 "더 돌 필요 없음"이 되어 제자리 회전 클립이 골라지지 않는다.
	// 과거·현재 방향을 보이는 몸 방향(캡슐 + 루트 본 지연)으로 바꿔, 몸이 캡슐 방향까지 돌아야 함을 경로에 담는다.
	if (bAimTurnInPlace)
	{
		const FQuat Lag(FVector::UpVector, FMath::DegreesToRadians(RootBoneYawOffset));
		const FTransformTrajectorySample* Current = Trajectory.Samples.FindByPredicate([](const FTransformTrajectorySample& Sample)
		{
			return Sample.TimeInSeconds >= 0.0f;
		});
		const FQuat VisualFacing = Lag * (Current ? Current->Facing : FQuat::Identity);
		for (FTransformTrajectorySample& Sample : Trajectory.Samples)
		{
			// 돌기 전(지연이 작을 때)엔 모든 방향을 지금 몸 방향으로 고정해 대기 클립을 유지한다.
			// 돌기 DB로 넘어가기 전(정지 DB에서 멈추는 중)도 마찬가지: 정지 DB 안의 돌기 클립이 골라지지 않게 한다.
			if (!bAimTurnActive || !bAimTurnDbLatched)
				Sample.Facing = VisualFacing;
			else if (Sample.TimeInSeconds <= 0.0f)
				Sample.Facing = Lag * Sample.Facing;
		}

		// 몸이 크게 뒤처진 채 카메라가 계속 돌면 먼 미래 방향이 몸 기준 180°를 넘어가 반대쪽 돌기가 더 가까워 보인다
		// (오른쪽으로 도는데 135_L·180_L이 골라진다). 미래 방향을 시간 순으로 이어 붙여 몸 기준 ±AimTurnMaxFutureYaw로 묶는다.
		if (bAimTurnActive && bAimTurnDbLatched)
		{
			const float VisualYaw = VisualFacing.Rotator().Yaw;
			const float MaxRel = CVarAimTurnMaxFutureYaw.GetValueOnAnyThread();
			float PrevYaw = VisualYaw;
			float Rel = 0.0f;
			for (FTransformTrajectorySample& Sample : Trajectory.Samples)
			{
				if (Sample.TimeInSeconds <= 0.0f)
					continue;
				const float Yaw = Sample.Facing.Rotator().Yaw;
				Rel += FMath::FindDeltaAngleDegrees(PrevYaw, Yaw);
				PrevYaw = Yaw;
				Sample.Facing = FRotator(0.0f, VisualYaw + FMath::Clamp(Rel, -MaxRel, MaxRel), 0.0f).Quaternion();
			}
		}
	}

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

bool UPlayerAnim::IsPoseApproximate() const
{
	if (!bAllowCheapPostProcess)
		return false;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	return !Mesh || Mesh->GetPredictedLODLevel() >= CheapPostProcessLOD;
}
