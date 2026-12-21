// 엄폐 중 이동 입력: 벽 따라 걷기, 모서리 돌기, 다른 엄폐로 건너가기
#include "Cover/ShooterCoverComponent.h"
#include "ShooterCoverShared.h"

#include "Cover/CoverMath.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterMoveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Animation/PlayerAnim.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "UObject/ConstructorHelpers.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"

static TAutoConsoleVariable<int32> CVarCoverCornerTurn(TEXT("za.CoverCornerTurn"), 0,
	TEXT("1이면 엄폐 끝에서 계속 밀 때 바깥 모서리를 돈다. 0이면 돌지 않고 옆 벽으로 건너간다(옆 벽이 있으면)"));
static TAutoConsoleVariable<float> CVarCoverTurnPlayRate(TEXT("za.CoverTurnPlayRate"), 2.0f,
	TEXT("엄폐 중 좌우 전환 클립 재생 속도. 0이면 클립 없이 바로 돌아본다"));

bool UShooterCoverComponent::HandleMoveInput(const FVector& WorldInput, const FVector2D& Keys, const FVector& CamForward, const FVector& CamRight)
{
	const uint64 Frame = GFrameCounter;
	const bool bNewInputFrame = LastInputFrame != Frame;
	LastInputFrame = Frame;

	FVector Input = FVector(WorldInput.X, WorldInput.Y, 0.f);
	const FVector Dir = Input.GetSafeNormal();
	LastRawInputDir = Dir;
	if (bCornerRemap)
	{
		if (FVector::DotProduct(Dir, CornerRemapFrom) > 0.7f)
			Input = Input.RotateAngleAxis(CornerRemapYaw, FVector::UpVector);
		else
			bCornerRemap = false;
	}
	LastInputDir = Input.GetSafeNormal();

	if (!bInCover)
	{
		HeldAlongSign = 0.f;
		return false;
	}
	// A/D를 새로 누를 때만 카메라 기준으로 벽 방향을 정하고, 떼기 전까지 그대로 둔다.
	// 전환 중에도 세어 두어, 전환 내내 누르고 있던 키는 끝난 뒤 새로 누른 키로 치지 않는다.
	const bool bNewAlongPress = HeldAlongSign == 0.f && FMath::Abs(Keys.Y) >= 0.1f;
	if (FMath::Abs(Keys.Y) < 0.1f)
		HeldAlongSign = 0.f;
	else if (HeldAlongSign == 0.f)
		HeldAlongSign = FCoverMath::KeyAlongSign(CamRight, Info.WallNormal);

	// 전환 클립 중엔 입력을 넣지 않는다 (끝나면 누르고 있던 키로 바로 움직인다)
	if (IsTransitioning())
		return true;
	if (BlendKind == EBlend::Attach || BlendKind == EBlend::Corner)
		return true;
	const ECoverMove MoveKind = FCoverMath::DecideKeyMove(Keys, CamForward, HeldAlongSign != 0.f ? HeldAlongSign : 1.f, Info);
	const UShooterMoveComponent* Move = Me->GetMoveComp();
	// 벽에서 멀어지거나, 전력질주 키를 누른 채 벽 쪽이 아닌 방향으로 움직이면 엄폐를 풀고 평소처럼 이동한다
	if (MoveKind == ECoverMove::Leave || (Move && Move->bSprintHeld && MoveKind != ECoverMove::Stay))
	{
		if (StartExit())
			return true;
		LeaveCover();
		return false;
	}
	// 높은 엄폐 끝에서 옆으로 내민 동안은 제자리에서 쏜다
	if (bPeeking && PeekHeight == ECoverHeight::High)
		return true;

	const FVector R = FCoverMath::WallRight(Info.WallNormal);
	switch (MoveKind)
	{
	case ECoverMove::MoveLeft:
	case ECoverMove::MoveRight:
	{
		const float Sign = MoveKind == ECoverMove::MoveRight ? 1.f : -1.f;
		// 멈춰 있다가 보던 쪽 반대 키를 새로 누르면 좌우 전환 클립을 튼다. 끝나고도 누르고 있으면 그쪽으로 걷는다.
		if (bNewAlongPress && TryStartTurn(Sign > 0.f ? ECoverSide::Right : ECoverSide::Left))
			return true;
		if (!bPeeking)
			Facing = Sign > 0.f ? ECoverSide::Right : ECoverSide::Left;
		const float Scale = FMath::Min(FMath::Abs(Keys.Y), 1.f);
		Me->AddMovementInput((R * Sign - Info.WallNormal * WallHugInput).GetSafeNormal(), Scale);
		return true;
	}
	case ECoverMove::BlockedLeft:
	case ECoverMove::BlockedRight:
	{
		const ECoverSide Side = MoveKind == ECoverMove::BlockedRight ? ECoverSide::Right : ECoverSide::Left;
		if (bNewAlongPress && TryStartTurn(Side))
			return true;
		if (!bPeeking)
			Facing = Side;
		if (bNewInputFrame && LastEdgePushFrame != Frame)
		{
			if (EdgePushSide != Side || LastEdgePushFrame + 1 < Frame)
				EdgePushTime = 0.f;
			EdgePushSide = Side;
			LastEdgePushFrame = Frame;
			EdgePushTime += GetWorld()->GetDeltaSeconds();
		}
		const bool bHasCorner = Side == ECoverSide::Right ? Info.bRightCorner : Info.bLeftCorner;
		// 끝에서 밀어 모서리 돌기·옆 벽 건너가기는 플레이어만. AI는 내밀 자리로 끝 쪽을 미는데(SlideInCover), 그게 모서리 돌기가 되면
		// 쓸지 않고 옮기는 모서리 호가 벽 끝을 돌아 반대편(플랫폼 아래 등)으로 떨어진다. AI는 엄폐 찾기로 자리를 옮긴다.
		const bool bEdgeActions = Me->IsPlayerControlled();
		const bool bTurnedCorner = bEdgeActions && !bPeeking && CVarCoverCornerTurn.GetValueOnGameThread() != 0
			&& FCoverMath::ShouldTurnCorner(EdgePushTime, bHasCorner) && TryTurnCorner(Side);
		// 모서리를 돌지 않는 끝(모서리 없음, 또는 벽이 얇아 못 도는 모서리)에서 계속 밀면 옆에 떨어진 벽으로 건너간다.
		// 높은 엄폐도 건너가기 클립이 있어 같은 규칙이다.
		if (bEdgeActions && bAutoAttach && !bTurnedCorner && !bPeeking && FCoverMath::ShouldCrossToCover(EdgePushTime, false, true) && TryCrossToCover(Side))
			EdgePushTime = 0.f;
		return true;
	}
	default:
		return true;
	}
}

bool UShooterCoverComponent::TryTurnCorner(ECoverSide Side)
{
	const float Sign = Side == ECoverSide::Right ? 1.f : -1.f;
	const FVector Origin = Me->GetActorLocation();
	FHitResult SideHit;
	if (!TraceCorner(Origin, Info.WallNormal, Info.WallPoint, Sign, SideHit))
		return false;

	const FVector N = Info.WallNormal;
	const FVector R = FCoverMath::WallRight(N);
	const FVector N2 = SideHit.ImpactNormal.GetSafeNormal2D();
	// 앞면과 옆면이 만나는 모서리 점 (수평면에서)
	const float Denom = FVector::DotProduct(R, N2);
	if (FMath::Abs(Denom) < 0.2f)
		return false;
	const FVector W(Info.WallPoint.X, Info.WallPoint.Y, Origin.Z);
	const FVector S(SideHit.ImpactPoint.X, SideHit.ImpactPoint.Y, Origin.Z);
	const float T = FVector::DotProduct(S - W, N2) / Denom;
	const FVector Corner = W + R * T;

	const float Radius = Me->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FVector Target = Corner + N2 * (Radius + WallGap) - N * CornerExitMargin;

	FCoverInfo NewInfo;
	if (!ProbeWall(Target, N2, NewInfo) || NewInfo.Height == ECoverHeight::None)
		return false;
	// 옆면이 몸보다 좁으면(얇은 벽의 끝면) 돌지 않는다. 돌면 끝면을 지나 벽 뒤편까지 넘어가 버린다.
	if (NewInfo.bAtLeftEdge && NewInfo.bAtRightEdge)
		return false;

	PendingInfo = NewInfo;
	CornerPivot = Corner;
	CornerYawFrom = Me->GetActorRotation().Yaw;
	const FVector NewR = FCoverMath::WallRight(N2);
	CornerYawTo = FVector(N2.X, N2.Y, 0.f).Rotation().Yaw;
	StartBlend(EBlend::Corner, Target, CornerBlendTime);

	// 같은 키를 계속 누르면 새 벽에서도 같은 쪽으로 이어 가도록 입력을 돈 각도만큼 돌린다
	const float OldTangentYaw = (R * Sign).Rotation().Yaw;
	const float NewTangentYaw = (NewR * Sign).Rotation().Yaw;
	const float TurnYaw = FMath::FindDeltaAngleDegrees(OldTangentYaw, NewTangentYaw);
	if (bCornerRemap)
	{
		CornerRemapYaw = FRotator::NormalizeAxis(CornerRemapYaw + TurnYaw);
	}
	else
	{
		bCornerRemap = true;
		CornerRemapFrom = LastRawInputDir;
		CornerRemapYaw = TurnYaw;
	}
	EdgePushTime = 0.f;
	return true;
}

bool UShooterCoverComponent::TryCrossToCover(ECoverSide Side)
{
	// 진단: 플레이어 건너가기가 왜 안 되는지 (같은 이유는 1초에 한 번만)
	auto Fail = [this](const FString& Why)
	{
		static double LastLog = 0.0;
		static FString LastWhy;
		const double Now = FPlatformTime::Seconds();
		if (Me && Me->IsPlayerControlled() && (Why != LastWhy || Now - LastLog > 1.0))
		{
			UE_LOG(LogTemp, Verbose, TEXT("[CoverCross] 건너가기 안 됨: %s"), *Why);
			LastLog = Now;
			LastWhy = Why;
		}
		return false;
	};
	if (!CanPlayTransition())
		return Fail(TEXT("전환 중이라 못 함"));
	const float Sign = Side == ECoverSide::Right ? 1.f : -1.f;
	const FVector N = Info.WallNormal;
	const FVector Dir = FCoverMath::WallRight(N) * Sign;
	const FVector From = Me->GetActorLocation();
	// 끝 너머로 벽을 따라 가며 벽 쪽(-N)으로 찔러 본다. 처음 맞은 벽이 건너갈 후보다.
	FCoverInfo NewInfo;
	float Gap = -1.f;
	for (float D = EdgeProbeOffset + 25.f; D <= EdgeProbeOffset + MaxCoverGap; D += 25.f)
	{
		FCoverInfo Probe;
		if (ProbeWall(From + Dir * D, N, Probe) && Probe.Height != ECoverHeight::None)
		{
			Gap = D - EdgeProbeOffset;
			// 새 벽의 가까운 끝에서 GapArriveMargin만큼 안쪽에 선다
			if (!ProbeWall(From + Dir * (D + GapArriveMargin), N, NewInfo) || NewInfo.Height == ECoverHeight::None)
				return Fail(FString::Printf(TEXT("옆 벽을 찾았지만(틈 %.0fcm) 설 자리(끝에서 %.0fcm 안쪽)에 벽이 없음 - 옆 벽이 너무 짧음"), D - EdgeProbeOffset, GapArriveMargin));
			break;
		}
	}
	if (Gap < 0.f)
		return Fail(FString::Printf(TEXT("끝에서 %.0fcm 안에 같은 방향을 보는 옆 벽이 없음"), MaxCoverGap));
	if (!FCoverMath::IsGapCoverCandidate(N, NewInfo.WallNormal, Gap, MaxCoverGap, GapNormalMaxAngle))
		return Fail(FString::Printf(TEXT("옆 벽 방향이 %.0f도 넘게 틀어짐 (틈 %.0fcm)"), GapNormalMaxAngle, Gap));
	const FVector Target = WallStandPoint(NewInfo, From + Dir * (Gap + EdgeProbeOffset + GapArriveMargin));
	// 가는 길이 막혀 있으면 건너가지 않는다 (전환 중엔 쓸지 않고 옮기므로 여기서 미리 본다)
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CoverCross), false, Me);
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, From, FVector(Target.X, Target.Y, From.Z), Me->GetActorQuat(), Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius() - 1.f, Capsule->GetScaledCapsuleHalfHeight() - 1.f), Params))
		return Fail(FString::Printf(TEXT("가는 길이 막힘: %s/%s (틈 %.0fcm)"), *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Gap));
	// 원본 클립은 몸 기준 왼쪽(벽 오른쪽)으로 달려가 뒤돌아보며(반대쪽을 보며) 끝난다
	UAnimSequence* Clip = FindTransitionClip(ECoverTransition::ToCover, Info.Height, Side == ECoverSide::Left);
	if (!Clip)
		return Fail(TEXT("건너가기 클립 없음"));
	UE_LOG(LogTemp, Verbose, TEXT("[CoverCross] 건너감: 틈 %.0fcm"), Gap);
	PendingInfo = NewInfo;
	const ECoverSide EndFacing = Side == ECoverSide::Right ? ECoverSide::Left : ECoverSide::Right;
	return StartTransition(ECoverTransition::ToCover, Clip, Target, N.Rotation().Yaw, false, 0.f, EndFacing);
}

bool UShooterCoverComponent::TryStartTurn(ECoverSide Pressed)
{
	// 걷기 클립이 시작되는 속도보다 느리면 멈춰 있는 것으로 본다 (UPlayerAnim과 같은 za.CoverMoveStartSpeed)
	static const IConsoleVariable* StartSpeedVar = IConsoleManager::Get().FindConsoleVariable(TEXT("za.CoverMoveStartSpeed"));
	const float StartSpeed = FMath::Min(StartSpeedVar ? StartSpeedVar->GetFloat() : 145.f, GetMoveSpeed() * 0.95f);
	const FVector R = FCoverMath::WallRight(Info.WallNormal);
	const float AlongSpeed = FMath::Abs(FVector::DotProduct(Me->GetVelocity(), R));
	// 높은 엄폐도 좌우 전환 클립(A_Cover_Stand_Turn)이 있어 같은 규칙을 쓴다
	const float TurnRate = CVarCoverTurnPlayRate.GetValueOnGameThread();
	if (TurnRate <= 0.f || !FCoverMath::ShouldStartTurn(true, bPeeking, AlongSpeed, StartSpeed, Facing, Pressed, true) || !CanPlayTransition())
		return false;
	// 원본은 몸 기준 왼쪽(Facing Right)을 보다가 반대쪽으로 돈다
	UAnimSequence* Clip = FindTransitionClip(ECoverTransition::Turn, Info.Height, Facing == ECoverSide::Left);
	if (!Clip)
		return false;
	// 높은 엄폐 클립은 새로 볼 쪽으로 26cm 옮긴다. 그 자리에 벽이 없으면(끝) 제자리에서 돈다.
	const float Dist = Clip->ExtractRootMotionFromRange(0.0, Clip->GetPlayLength(), FAnimExtractContext(0.0, true)).GetTranslation().Size2D();
	const FVector From = Me->GetActorLocation();
	FVector Target = From + (Pressed == ECoverSide::Right ? R : -R) * Dist;
	FCoverInfo There;
	if (Dist < 1.f || !ProbeWall(Target, Info.WallNormal, There) || There.Height == ECoverHeight::None)
		Target = From;
	const float CoverYaw = Info.WallNormal.Rotation().Yaw;
	return StartTransition(ECoverTransition::Turn, Clip, Target, CoverYaw, false, CoverYaw, Pressed, -1.f, TurnRate);
}
