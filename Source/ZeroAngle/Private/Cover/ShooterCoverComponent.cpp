#include "Cover/ShooterCoverComponent.h"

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

// 엄폐 이동 속도 배율. 클립 재생 속도도 같은 배율로 올려(UPlayerAnim) 발이 미끄러지지 않는다.
static TAutoConsoleVariable<int32> CVarCoverAimReturnClip(TEXT("za.CoverAimReturnClip"), 1,
	TEXT("1이면 조준을 풀 때 제자리 180도 돌기 클립으로 벽을 다시 등진다. 0이면 예전처럼 캡슐만 돌린다(비교용)."));

static TAutoConsoleVariable<float> CVarCoverMoveSpeedScale(
	TEXT("za.CoverMoveSpeedScale"), 1.5f,
	TEXT("엄폐 중 벽 따라 이동 속도 배율. 1이면 클립에 녹화된 걸음 속도(낮은 97, 높은 106cm/s). 이동 클립 재생 속도도 같이 바뀐다."));

static TAutoConsoleVariable<int32> CVarCoverCornerTurn(TEXT("za.CoverCornerTurn"), 0,
	TEXT("1이면 엄폐 끝에서 계속 밀 때 바깥 모서리를 돈다. 0이면 돌지 않고 옆 벽으로 건너간다(옆 벽이 있으면)"));
static TAutoConsoleVariable<float> CVarCoverTurnPlayRate(TEXT("za.CoverTurnPlayRate"), 2.0f,
	TEXT("엄폐 중 좌우 전환 클립 재생 속도. 0이면 클립 없이 바로 돌아본다"));

static TAutoConsoleVariable<float> CVarCoverOpenAimAngle(TEXT("za.CoverOpenAimAngle"), 110.f,
	TEXT("엄폐 중 카메라가 벽 반대쪽에서 이 각도 안을 보면 뚫린 쪽으로 보고 조준·사격 때 엄폐에서 떨어진다"));

static TAutoConsoleVariable<int32> CVarCoverDebug(
	TEXT("za.CoverDebug"),
	0,
	TEXT("1이면 엄폐 트레이스와 판정(높이, 끝, 모서리)을 화면에 그린다."));

UShooterCoverComponent::UShooterCoverComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	// 엄폐 키 기본값. BP나 맵에 놓인 플레이어가 값을 비워 둬도 E가 동작하게 한다.
	static ConstructorHelpers::FObjectFinder<UInputAction> CoverActionFinder(TEXT("/Game/Input/IA_Cover.IA_Cover"));
	if (CoverActionFinder.Succeeded())
		CoverAction = CoverActionFinder.Object;
}

void UShooterCoverComponent::BeginPlay()
{
	Super::BeginPlay();
	// 이동 컴포넌트가 이번 프레임 속도를 정한 뒤 엄폐 위치·회전을 고친다
	if (Me && Me->GetCharacterMovement())
		AddTickPrerequisiteComponent(Me->GetCharacterMovement());
	// 메시는 엄폐가 캡슐을 옮기고 돌린 뒤에 포즈를 만든다. 전환이 끝나는 프레임에 캡슐 방향을 바꾸는데,
	// 메시가 먼저 돌면 그 프레임에 전환 클립 끝 자세가 새 방향으로 한 번 보여 몸이 뒤집혀 보인다.
	if (Me && Me->GetMesh())
		Me->GetMesh()->AddTickPrerequisiteComponent(this);
}

bool UShooterCoverComponent::TraceWall(const FVector& Start, const FVector& Dir, float Length, FHitResult& OutHit) const
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CoverProbe), false, Me);
	TArray<AActor*> Attached;
	Me->GetAttachedActors(Attached, true, true);
	Params.AddIgnoredActors(Attached);
	const FVector End = Start + Dir * Length;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(OutHit, Start, End, ECC_Visibility, Params);
	if (CVarCoverDebug.GetValueOnGameThread() != 0)
		DrawDebugLine(GetWorld(), Start, bHit ? OutHit.ImpactPoint : End, bHit ? FColor::Green : FColor::Red, false, 0.f, 0, 1.f);
	return bHit;
}

bool UShooterCoverComponent::TraceCorner(const FVector& Origin, const FVector& WallNormal, const FVector& WallPoint, float Sign, FHitResult& OutHit) const
{
	const FVector N = WallNormal.GetSafeNormal2D();
	const FVector R = FCoverMath::WallRight(N);
	const float DistToWall = FVector::DotProduct(Origin - WallPoint, N);
	const float Reach = EdgeProbeOffset + CornerProbeDepth;
	// 앞면보다 CornerProbeInset만큼 벽 안쪽, 끝 너머에서 몸 쪽(벽 안쪽)으로 쏜다
	const FVector Start = FVector(Origin.X, Origin.Y, WallPoint.Z) + R * Sign * Reach - N * (DistToWall + CornerProbeInset);
	if (!TraceWall(Start, -R * Sign, Reach, OutHit))
		return false;
	// 옆면은 끝 바깥쪽을 향해야 한다
	return FVector::DotProduct(OutHit.ImpactNormal.GetSafeNormal2D(), R * Sign) > 0.7f;
}

bool UShooterCoverComponent::ProbeWall(const FVector& Origin, const FVector& WallNormal, FCoverInfo& Out) const
{
	if (!Me || WallNormal.IsNearlyZero())
		return false;
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const float FootZ = Origin.Z - Capsule->GetScaledCapsuleHalfHeight();
	const float Length = Radius + TraceDistance;

	FVector N = WallNormal.GetSafeNormal2D();
	const FVector Waist(Origin.X, Origin.Y, FootZ + WaistTraceHeight);

	FHitResult Hit;
	if (!TraceWall(Waist, -N, Length, Hit) || FMath::Abs(Hit.ImpactNormal.Z) > 0.3f)
		return false;
	N = Hit.ImpactNormal.GetSafeNormal2D();

	Out = FCoverInfo();
	Out.WallNormal = N;
	Out.WallPoint = Hit.ImpactPoint;

	FHitResult EyeHit;
	const FVector Eye(Origin.X, Origin.Y, FootZ + EyeTraceHeight);
	Out.Height = FCoverMath::ClassifyHeight(TraceWall(Eye, -N, Length, EyeHit), true);

	const FVector R = FCoverMath::WallRight(N);
	for (const float Sign : { 1.f, -1.f })
	{
		FHitResult EdgeHit;
		const bool bWall = TraceWall(Waist + R * Sign * EdgeProbeOffset, -N, Length, EdgeHit);
		if (bWall)
			continue;
		FHitResult CornerHit;
		const bool bCorner = TraceCorner(Origin, N, Out.WallPoint, Sign, CornerHit);
		if (Sign > 0.f)
		{
			Out.bAtRightEdge = true;
			Out.bRightCorner = bCorner;
			Out.RightCornerNormal = bCorner ? CornerHit.ImpactNormal.GetSafeNormal2D() : FVector::ZeroVector;
		}
		else
		{
			Out.bAtLeftEdge = true;
			Out.bLeftCorner = bCorner;
			Out.LeftCornerNormal = bCorner ? CornerHit.ImpactNormal.GetSafeNormal2D() : FVector::ZeroVector;
		}
	}
	return true;
}

void UShooterCoverComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Me)
		return;

	// 이번 프레임이나 지난 프레임에 벽을 밀지 않았으면 진입 타이머를 비운다
	if (LastPushFrame + 1 < GFrameCounter)
		PushTime = 0.f;
	if (LastEdgePushFrame + 1 < GFrameCounter)
		EdgePushTime = 0.f;
	if (LastInputFrame + 1 < GFrameCounter)
	{
		bCornerRemap = false;
		LastInputDir = FVector::ZeroVector;
		// 입력이 없으면 이동 입력 처리가 아예 불리지 않으므로 여기서 A/D를 뗀 것으로 친다 (다음 누름이 새 누름이 되게)
		HeldAlongSign = 0.f;
	}

	if (bInCover)
		UpdateCoverTick(DeltaTime);
	else
		UpdateApproach();

	if (CVarCoverDebug.GetValueOnGameThread() != 0)
	{
		if (bInCover)
		{
			DrawDebug(Info, true);
		}
		else
		{
			// 엄폐 전: 이동 방향의 벽을 미리 판정해 보여 준다
			const FVector Dir = !LastInputDir.IsNearlyZero() ? LastInputDir : Me->GetActorForwardVector().GetSafeNormal2D();
			FCoverInfo Preview;
			const bool bValid = ProbeWall(Me->GetActorLocation(), -Dir, Preview);
			DrawDebug(Preview, bValid);
		}
	}
}

void UShooterCoverComponent::DrawDebug(const FCoverInfo& Shown, bool bValid) const
{
	const FVector Head = Me->GetActorLocation() + FVector(0.f, 0.f, 110.f);
	const FString Text = bValid
		? FString::Printf(TEXT("%s %s\nEdge L%d R%d  Corner L%d R%d\nFacing %s Peek %d Push %.2f Edge %.2f"),
			bInCover ? TEXT("[InCover]") : TEXT("[Preview]"),
			*UEnum::GetDisplayValueAsText(Shown.Height).ToString(),
			Shown.bAtLeftEdge, Shown.bAtRightEdge, Shown.bLeftCorner, Shown.bRightCorner,
			Facing == ECoverSide::Left ? TEXT("L") : TEXT("R"), IsPeeking() ? 1 : 0, PushTime, EdgePushTime)
		: FString(TEXT("[Preview] 벽 없음"));
	DrawDebugString(GetWorld(), Head, Text, nullptr, bInCover ? FColor::Yellow : FColor::White, 0.f, true, 1.1f);
	if (bValid)
		DrawDebugDirectionalArrow(GetWorld(), Shown.WallPoint, Shown.WallPoint + Shown.WallNormal * 40.f, 10.f, FColor::Cyan, false, 0.f, 0, 1.5f);
}

void UShooterCoverComponent::NotifyPushingIntoWall(const FVector& MoveDir, const FVector& WallNormal)
{
	if (bInCover || !Me || (!bAutoAttach && !bKeyApproach))
		return;
	if (bKeyApproach)
	{
		// 키로 다가가다 벽에 닿았으면 기다리지 않고 붙는다
		FCoverInfo KeyInfo;
		if (ProbeWall(Me->GetActorLocation(), WallNormal.GetSafeNormal2D(), KeyInfo) && KeyInfo.Height != ECoverHeight::None)
			EnterCover(KeyInfo, MoveDir);
		return;
	}
	const uint64 Frame = GFrameCounter;
	if (LastPushFrame == Frame)
		return;
	const FVector N = WallNormal.GetSafeNormal2D();
	if (LastPushFrame + 1 < Frame || FVector::DotProduct(N, PushNormal) < 0.9f)
		PushTime = 0.f;
	PushNormal = N;
	LastPushFrame = Frame;
	PushTime += GetWorld()->GetDeltaSeconds();

	const UShooterMoveComponent* Move = Me->GetMoveComp();
	const bool bAiming = Move && Move->IsAiming();
	const bool bSprinting = Move && Move->bSprintHeld;
	if (!FCoverMath::ShouldAttach(PushTime, bAiming, bSprinting))
		return;

	FCoverInfo NewInfo;
	if (!ProbeWall(Me->GetActorLocation(), N, NewInfo) || NewInfo.Height == ECoverHeight::None)
		return;
	EnterCover(NewInfo, MoveDir);
}

FVector UShooterCoverComponent::WallStandPoint(const FCoverInfo& InInfo, const FVector& From) const
{
	const float Radius = Me->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const FVector N = InInfo.WallNormal;
	FVector P = From - N * FVector::DotProduct(From - InInfo.WallPoint, N) + N * (Radius + WallGap);
	P.Z = From.Z;
	return P;
}

void UShooterCoverComponent::EnterCover(const FCoverInfo& NewInfo, const FVector& MoveDir)
{
	bInCover = true;
	bKeyApproach = false;
	Info = NewInfo;
	PushTime = 0.f;
	EdgePushTime = 0.f;
	bPeeking = false;
	PeekOffset = FVector::ZeroVector;

	const FVector R = FCoverMath::WallRight(Info.WallNormal);
	const float Side = FVector::DotProduct(MoveDir.GetSafeNormal2D(), R);
	if (FMath::Abs(Side) > 0.1f)
	{
		Facing = Side > 0.f ? ECoverSide::Right : ECoverSide::Left;
	}
	else
	{
		// 벽으로 곧장 걸어왔으면 카메라 오른쪽이 가리키는 쪽을 본다
		const FVector CamRight = FRotationMatrix(FRotator(0.f, Me->GetControlRotation().Yaw, 0.f)).GetUnitAxis(EAxis::Y);
		Facing = FVector::DotProduct(CamRight, R) >= 0.f ? ECoverSide::Right : ECoverSide::Left;
	}

	bCrouchedByCover = false;
	UpdateCrouchForHeight();

	if (UShooterMoveComponent* Move = Me->GetMoveComp())
		Move->SetStrafe(false);
	Me->GetCharacterMovement()->bOrientRotationToMovement = false;
	Me->GetCharacterMovement()->bUseControllerDesiredRotation = false;

	// 붙기 클립은 벽을 보고 걸어와 돌아서는 동작이다. 전환 중엔 캡슐이 벽을 보고, 끝나는 프레임에 벽을 등진다.
	const FVector Stand = WallStandPoint(Info, Me->GetActorLocation());
	const float CoverYaw = Info.WallNormal.Rotation().Yaw;
	UAnimSequence* Clip = CanPlayTransition(true) ? FindTransitionClip(ECoverTransition::Enter, Info.Height, Facing == ECoverSide::Left) : nullptr;
	if (!StartTransition(ECoverTransition::Enter, Clip, Stand, (-Info.WallNormal).Rotation().Yaw, true, CoverYaw, Facing))
		StartBlend(EBlend::Attach, Stand, AttachBlendTime);
}

void UShooterCoverComponent::LeaveCover()
{
	if (!bInCover)
		return;
	CancelTransition();
	bInCover = false;
	bKeyApproach = false;
	// 내미는 중이었으면 자리를 되돌리지 않고 조준을 그대로 이어 간다
	bPeeking = false;
	PeekOffset = FVector::ZeroVector;
	BlendKind = EBlend::None;
	bCornerRemap = false;
	EdgePushTime = 0.f;
	PushTime = 0.f;
	if (bCrouchedByCover && Me->bIsCrouched)
		Me->UnCrouch();
	bCrouchedByCover = false;
	if (UShooterMoveComponent* Move = Me->GetMoveComp())
		Move->SetStrafe(Move->IsAiming());
}

void UShooterCoverComponent::UpdateCrouchForHeight()
{
	if (bPeeking)
		return;
	if (Info.Height == ECoverHeight::Low && !Me->bIsCrouched)
	{
		Me->Crouch();
		bCrouchedByCover = true;
	}
	else if (Info.Height == ECoverHeight::High && bCrouchedByCover)
	{
		Me->UnCrouch();
		bCrouchedByCover = false;
	}
}

void UShooterCoverComponent::UpdateCoverTick(float DeltaTime)
{
	if (Me->GetCharacterMovement()->IsFalling())
	{
		UE_LOG(LogTemp, Display, TEXT("[Cover] 떨어지는 중이라 엄폐를 푼다 (전환=%s)"), *UEnum::GetValueAsString(TransKind));
		LeaveCover();
		return;
	}

	// 전환 중엔 벽 정보·내밀기·회전을 그대로 두고 클립을 따라 옮기기만 한다
	if (IsTransitioning())
	{
		UShooterWeaponComponent* Weapon = Me->GetWeaponComp();
		if (IsTurnLateEnough())
		{
			// 좌우 전환이 거의 끝났으면 카메라 어깨(조준점)를 먼저 새 쪽으로 옮기고, 눌러 둔 우클릭이 있으면 조준한다
			Facing = TransEndFacing;
			if (Weapon)
				Weapon->RetryPendingAim();
		}
		if (IsTurnLateEnough() && Weapon && Weapon->GetAimState() != EAimState::None)
		{
			// 남은 부분은 자세 붙잡기로 섞으며 끝내고, 이번 프레임에 바로 내민다
			FinishTransition();
		}
		else if (TransKind == ECoverTransition::AimReturn && Weapon && Weapon->GetAimState() != EAimState::None)
		{
			// 돌아오던 도중이라 아직 벽 옆으로 덜 돌아왔다. 다시 내밀 때 기준 위치는 원래 자리(돌아가던 목표)를 그대로 쓴다.
			// 지금 자리를 기준으로 잡으면 다음에 풀 때 벽 밖 어중간한 곳으로 돌아가 엄폐가 풀린다.
			bKeepPeekBase = true;
			CancelTransition();
		}
		else
		{
			TickTransition(DeltaTime);
			return;
		}
	}

	if (BlendKind != EBlend::None)
		TickBlend(DeltaTime);

	UpdatePeek();
	bKeepPeekBase = false;
	UpdatePeekClearance(DeltaTime);
	// 조준을 풀며 돌아오기 클립을 틀었으면 이번 프레임은 벽을 다시 재지 않는다 (높은 엄폐 끝에선 아직 벽 밖이라 엄폐가 풀린다)
	if (!bInCover || IsTransitioning())
		return;

	// 높은 엄폐에서 옆으로 내민 동안은 벽 밖에 있으므로 벽 정보를 고정한다. 붙기·모서리 보간 중에도 그대로 둔다.
	const bool bFrozen = (bPeeking && PeekHeight == ECoverHeight::High)
		|| BlendKind == EBlend::Attach || BlendKind == EBlend::Corner || BlendKind == EBlend::Unpeek;
	if (!bFrozen)
	{
		FCoverInfo NewInfo;
		if (!ProbeWall(Me->GetActorLocation(), Info.WallNormal, NewInfo) || NewInfo.Height == ECoverHeight::None)
		{
			LeaveCover();
			return;
		}
		Info = NewInfo;
		UpdateCrouchForHeight();
	}

	UpdateRotation(DeltaTime);
}

void UShooterCoverComponent::UpdatePeek()
{
	UShooterWeaponComponent* Weapon = Me->GetWeaponComp();
	const bool bWantPeek = Weapon && Weapon->GetAimState() != EAimState::None;

	if (bWantPeek && !bPeeking)
	{
		if (!FCoverMath::CanAim(Info))
		{
			// 키 입력 말고 다른 경로(디버그 등)로 조준이 켜졌어도 높은 엄폐 가운데선 내밀지 않는다
			Weapon->SetAimState(EAimState::None);
			return;
		}
		bPeeking = true;
		PeekHeight = Info.Height;
		if (PeekHeight == ECoverHeight::Low)
		{
			if (Me->bIsCrouched)
				Me->UnCrouch();
		}
		else
		{
			const bool bRight = Info.bAtRightEdge && (!Info.bAtLeftEdge || Facing == ECoverSide::Right);
			Facing = bRight ? ECoverSide::Right : ECoverSide::Left;
			if (!bKeepPeekBase)
				PeekBase = Me->GetActorLocation();
			PeekExtra = 0.f;
			PeekOffset = FCoverMath::WallRight(Info.WallNormal) * (bRight ? 1.f : -1.f) * PeekSideDistance;
			StartBlend(EBlend::Peek, PeekBase + PeekOffset, PeekBlendTime);
		}
		if (UShooterMoveComponent* Move = Me->GetMoveComp())
			Move->SetStrafe(true);
	}
	else if (!bWantPeek && bPeeking)
	{
		bPeeking = false;
		PeekOffset = FVector::ZeroVector;
		if (UShooterMoveComponent* Move = Me->GetMoveComp())
			Move->SetStrafe(false);
		FVector Back = PeekHeight == ECoverHeight::Low ? Me->GetActorLocation() : PeekBase;
		if (PeekHeight == ECoverHeight::Low)
			Me->Crouch();
		Back.Z = Me->GetActorLocation().Z;
		// 벽 쪽을 보던 몸을 제자리 돌기 클립으로 돌려 다시 벽을 등진다. 캡슐만 돌리면 발이 미끄러진다.
		if (!StartAimReturn(Back) && PeekHeight != ECoverHeight::Low)
			StartBlend(EBlend::Unpeek, Back, PeekBlendTime);
	}
}

FVector UShooterCoverComponent::FacingDirection() const
{
	const FVector R = FCoverMath::WallRight(Info.WallNormal);
	return Facing == ECoverSide::Right ? R : -R;
}

float UShooterCoverComponent::GetClipSpeed() const
{
	return Info.Height == ECoverHeight::High ? HighMoveSpeed : LowMoveSpeed;
}

float UShooterCoverComponent::GetMoveSpeed() const
{
	return (Info.Height == ECoverHeight::High ? HighMoveSpeed : LowMoveSpeed) * FMath::Max(CVarCoverMoveSpeedScale.GetValueOnGameThread(), 0.1f);
}

bool UShooterCoverComponent::WantsRotationControl() const
{
	return bInCover && !bPeeking;
}

void UShooterCoverComponent::UpdateRotation(float DeltaTime)
{
	if (!WantsRotationControl() || BlendKind == EBlend::Corner)
		return;
	UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();
	CharMove->bOrientRotationToMovement = false;
	CharMove->bUseControllerDesiredRotation = false;

	// 엄폐 클립(anim_CoverDown_*, A_CoverHi_*)은 루트 정면이 벽 반대쪽이다. 몸은 벽을 등지고, 바라보는 쪽은 클립이 정한다.
	const float TargetYaw = FVector(Info.WallNormal.X, Info.WallNormal.Y, 0.f).Rotation().Yaw;
	FRotator Rot = Me->GetActorRotation();
	Rot.Yaw = FMath::FixedTurn(Rot.Yaw, TargetYaw, CoverRotationRate * DeltaTime);
	Me->SetActorRotation(Rot);
}

void UShooterCoverComponent::StartBlend(EBlend Kind, const FVector& Target, float Duration)
{
	BlendKind = Kind;
	BlendFrom = Me->GetActorLocation();
	BlendTo = Target;
	BlendTime = 0.f;
	BlendDuration = FMath::Max(Duration, KINDA_SMALL_NUMBER);
}

void UShooterCoverComponent::TickBlend(float DeltaTime)
{
	BlendTime += DeltaTime;
	const float Linear = FMath::Clamp(BlendTime / BlendDuration, 0.f, 1.f);
	const float A = FMath::SmoothStep(0.f, 1.f, Linear);
	FVector P;
	if (BlendKind == EBlend::Corner)
	{
		// 모서리 점을 중심으로 각도와 반지름을 함께 보간해 호를 따라 돈다
		const FVector From = BlendFrom - CornerPivot;
		const FVector To = BlendTo - CornerPivot;
		const float A0 = FMath::Atan2(From.Y, From.X);
		const float A1 = FMath::Atan2(To.Y, To.X);
		const float Delta = FMath::FindDeltaAngleRadians(A0, A1);
		const float Ang = A0 + Delta * A;
		const float MinRad = Me->GetCapsuleComponent()->GetScaledCapsuleRadius() + WallGap;
		const float Rad = FMath::Max(FMath::Lerp(From.Size2D(), To.Size2D(), A), MinRad);
		P = CornerPivot + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * Rad;

		FRotator Rot = Me->GetActorRotation();
		Rot.Yaw = CornerYawFrom + FMath::FindDeltaAngleDegrees(CornerYawFrom, CornerYawTo) * A;
		Me->SetActorRotation(Rot);
	}
	else
	{
		P = FMath::Lerp(BlendFrom, BlendTo, A);
	}
	P.Z = Me->GetActorLocation().Z;
	// 모서리 호는 모서리에서 캡슐 반지름보다 멀리 떨어지도록 계산한 경로다. 벽에 붙은 캡슐로 쓸면 시작부터
	// 모서리에 닿아 막히므로 쓸지 않고 옮긴다. 붙기·내밀기는 쓸어서 다른 물체를 뚫지 않게 한다.
	Me->SetActorLocation(P, BlendKind != EBlend::Corner);

	if (Linear >= 1.f)
	{
		if (BlendKind == EBlend::Corner)
			Info = PendingInfo;
		BlendKind = EBlend::None;
	}
}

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

bool UShooterCoverComponent::CanAimNow() const
{
	// 조준 후 돌아오는 중엔 다시 조준하면 돌기를 끊고 바로 조준한다
	// 좌우 전환은 거의 다 돈 뒤(TurnAimAllowAt)부터 조준할 수 있다. 누르면 남은 부분을 끊고 조준한다.
	if (IsTransitioning())
		return TransKind == ECoverTransition::AimReturn || (IsTurnLateEnough() && FCoverMath::CanAim(Info));
	return !bInCover || bPeeking || FCoverMath::CanAim(Info);
}

bool UShooterCoverComponent::IsLookingAwayFromWall() const
{
	if (!bInCover || !Me || !Me->IsPlayerControlled())
		return false;
	const FVector Look = FRotator(0.f, Me->GetControlRotation().Yaw, 0.f).Vector();
	const FVector Out = FVector(Info.WallNormal.X, Info.WallNormal.Y, 0.f).GetSafeNormal();
	return FVector::DotProduct(Look, Out) >= FMath::Cos(FMath::DegreesToRadians(CVarCoverOpenAimAngle.GetValueOnGameThread()));
}

void UShooterCoverComponent::UpdatePeekClearance(float DeltaTime)
{
	bPeekClearing = false;
	if (!bInCover || !bPeeking || PeekHeight != ECoverHeight::High || BlendKind != EBlend::None || IsTransitioning())
		return;
	const UShooterWeaponComponent* Weapon = Me->GetWeaponComp();
	if (!Weapon || PeekExtra >= PeekMaxExtraDistance)
		return;
	// 몸이 조준 방향으로 다 돌기 전엔 총이 돌면서 벽을 스치므로 보지 않는다 (다 돈 뒤 걸리는 것만 본다)
	const AController* Ctl = Me->GetController();
	if (!Ctl || FMath::Abs(FMath::FindDeltaAngleDegrees(Me->GetActorRotation().Yaw, Ctl->GetControlRotation().Yaw)) > 15.f)
		return;
	if (!Weapon->IsMuzzleBlocked(PeekBlockCheckDistance))
		return;
	// 총이 벽 모서리에 걸린다: 내민 쪽으로 조금씩 더 나간다 (막히는 게 없어질 때까지, 최대 PeekMaxExtraDistance)
	const FVector Dir = FVector(PeekOffset.X, PeekOffset.Y, 0.f).GetSafeNormal();
	if (Dir.IsNearlyZero())
		return;
	const float Step = FMath::Min(PeekExtraSpeed * DeltaTime, PeekMaxExtraDistance - PeekExtra);
	FHitResult Hit;
	Me->SetActorLocation(Me->GetActorLocation() + Dir * Step, true, &Hit);
	if (Hit.bBlockingHit)
	{
		// 옆에 다른 게 있어 더 못 나간다
		PeekExtra = PeekMaxExtraDistance;
		return;
	}
	PeekExtra += Step;
	bPeekClearing = true;
	UE_LOG(LogTemp, Verbose, TEXT("[Cover] 총이 벽에 걸려 더 나간다 (더 나간 거리 %.0fcm)"), PeekExtra);
}

bool UShooterCoverComponent::IsTurnLateEnough() const
{
	return TransKind == ECoverTransition::Turn && TransTime >= TransCurve.Duration * TurnAimAllowAt;
}

bool UShooterCoverComponent::CanToggleCrouch() const
{
	if (IsTransitioning())
		return false;
	return !bInCover || FCoverMath::CanToggleCrouch(Info.Height);
}

bool UShooterCoverComponent::HandleSprintPressed()
{
	if (!bInCover)
		return true;
	if (IsTransitioning())
		return false;
	const FVector Input = LastInputFrame + 1 >= GFrameCounter ? LastInputDir : FVector::ZeroVector;
	if (FCoverMath::DecideMove(Input, Info) == ECoverMove::Stay)
		return false;
	if (!StartExit())
		LeaveCover();
	return true;
}

bool UShooterCoverComponent::CanPlayTransition(bool bAllowDuringReload) const
{
	const UShooterWeaponComponent* Weapon = Me ? Me->GetWeaponComp() : nullptr;
	if (bAllowDuringReload)
		Weapon = nullptr;
	// 엿보기에서 돌아오는 중엔 아직 엄폐 끝 바깥에 있다. 거기서 클립을 틀면 돌아오기가 끊겨 밖에 남는다.
	return Me && Me->GetMesh() && Me->GetMesh()->GetAnimInstance() && !(Weapon && Weapon->IsReloading()) && BlendKind != EBlend::Unpeek;
}

UAnimSequence* UShooterCoverComponent::FindTransitionClip(ECoverTransition Kind, ECoverHeight Height, bool bMirror)
{
	const TCHAR* KindName = Kind == ECoverTransition::Enter ? TEXT("Enter") : Kind == ECoverTransition::Exit ? TEXT("Exit")
		: Kind == ECoverTransition::Turn ? TEXT("Turn") : Kind == ECoverTransition::ToCover ? TEXT("ToCover") : nullptr;
	if (!KindName || Height == ECoverHeight::None)
		return nullptr;
	const FString Name = FString::Printf(TEXT("A_Cover_%s_%s%s"), Height == ECoverHeight::Low ? TEXT("Crouch") : TEXT("Stand"), KindName, bMirror ? TEXT("_Mirror") : TEXT(""));
	if (const TObjectPtr<UAnimSequence>* Found = TransitionClips.Find(*Name))
		return *Found;
	UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *(TransitionClipFolder + Name + TEXT(".") + Name));
	if (!Clip)
		UE_LOG(LogTemp, Warning, TEXT("[Cover] 전환 클립 없음: %s%s"), *TransitionClipFolder, *Name);
	TransitionClips.Add(*Name, Clip);
	return Clip;
}

bool UShooterCoverComponent::StartTransition(ECoverTransition Kind, UAnimSequence* Clip, const FVector& Target, float DuringYaw, bool bSetEndYaw, float EndYaw, ECoverSide EndFacing,
	float ClipEnd, float PlayRate, bool bYawFromClip)
{
	UAnimInstance* Anim = Me && Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr;
	if (!Clip || !Anim || Kind == ECoverTransition::None)
		return false;
	const float Duration = ClipEnd > 0.f ? FMath::Min(ClipEnd, Clip->GetPlayLength()) : Clip->GetPlayLength();
	// 클립 루트가 지나간 거리를 시간별로 누적해 진행 곡선을 만든다. 캡슐은 실제 거리를 이 곡선대로 간다.
	TArray<float> Dist;
	const int32 Samples = FMath::Max(2, FMath::CeilToInt32(Duration * 30.f) + 1);
	FVector Prev = FVector::ZeroVector;
	float Acc = 0.f;
	// 루트 회전도 같이 누적한다 (±180 넘김을 풀어 이어 붙인다)
	TArray<float> YawAcc;
	float PrevYaw = 0.f;
	float YawSum = 0.f;
	for (int32 i = 0; i < Samples; ++i)
	{
		const double T = Duration * i / (Samples - 1);
		const FTransform Root = Clip->ExtractRootMotionFromRange(0.0, T, FAnimExtractContext(0.0, true));
		const FVector P = Root.GetTranslation();
		Acc += FVector::Dist2D(P, Prev);
		Prev = P;
		Dist.Add(Acc);
		const float Yaw = Root.Rotator().Yaw;
		YawSum += FMath::FindDeltaAngleDegrees(PrevYaw, Yaw);
		PrevYaw = Yaw;
		YawAcc.Add(FMath::Abs(YawSum));
	}
	// 장전 몽타주가 같은 슬롯이라 전환 클립과 같이 못 튼다. 장전은 멈췄다가 전환이 끝나면 멈춘 곳부터 이어서 한다.
	bReloadAfterTransition = false;
	if (UShooterWeaponComponent* Weapon = Me->GetWeaponComp())
	{
		if (Weapon->IsReloading())
		{
			ReloadResumeProgress = Weapon->GetReloadProgress();
			Weapon->CancelReload(0.f);
			bReloadAfterTransition = true;
		}
	}
	// 몽타주는 한 번만 틀고 저절로 빠지지 않게 해 끝 프레임에 머물게 한다. 끝은 직접 멈춘다.
	// (반복으로 걸면 끝 프레임에서 첫 프레임으로 넘어가 선 자세가 한 프레임 보이고, 그 자세가 붙잡혀 머리가 40cm 튄다.
	//  저절로 빠지게 두면 몽타주가 먼저 끝나 한 프레임 엄폐 자세가 옛 방향으로 보인다.)
	UAnimMontage* Montage = Anim->PlaySlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), TransitionBlendIn, 0.f, PlayRate, 1);
	if (!Montage)
		return false;
	Montage->bEnableAutoBlendOut = false;
	TransMontage = Montage;
	TransCurve = FCoverMath::MakeMoveCurve(Dist, Duration);
	TransKind = Kind;
	TransFrom = Me->GetActorLocation();
	TransTo = FVector(Target.X, Target.Y, TransFrom.Z);
	TransTime = 0.f;
	TransDuringYaw = DuringYaw;
	TransRate = FMath::Max(PlayRate, 0.1f);
	bTransYawFromClip = bYawFromClip && FMath::Abs(YawSum) > 10.f;
	if (bTransYawFromClip)
	{
		// 클립이 도는 쪽으로 EndYaw까지 돈다 (반대쪽이 더 가까워도 클립 방향을 따른다)
		TransYawCurve = FCoverMath::MakeMoveCurve(YawAcc, Duration);
		// 제자리 돌기 클립은 루트가 움직이지 않는다. 옮길 거리(높은 엄폐에서 내밀었던 만큼)는 전환 내내 고르게 옮긴다
		// (MakeMoveCurve가 거리 0이면 일정한 속도로 만든다). 루트가 빨리 도는 구간에 몰아 옮기면 디딘 발이 미끄러진다.
		TransYawFrom = Me->GetActorRotation().Yaw;
		TransYawDelta = FMath::FindDeltaAngleDegrees(TransYawFrom, EndYaw);
		if (TransYawDelta * YawSum < 0.f)
			TransYawDelta += YawSum > 0.f ? 360.f : -360.f;
	}
	bTransSetEndYaw = bSetEndYaw;
	TransEndYaw = EndYaw;
	TransEndFacing = EndFacing;
	BlendKind = EBlend::None;
	Me->GetCharacterMovement()->StopMovementImmediately();
	UE_LOG(LogTemp, Verbose, TEXT("[Cover] 전환 시작 %s 클립=%s 거리=%.0f(클립 %.0f)"), *UEnum::GetValueAsString(Kind), *Clip->GetName(), FVector::Dist2D(TransFrom, TransTo), Acc);
	return true;
}

void UShooterCoverComponent::TickTransition(float DeltaTime)
{
	// 진행 시간은 클립 시간으로 센다 (재생 속도만큼 빨리 간다)
	const float ClipDelta = DeltaTime * TransRate;
	TransTime += ClipDelta;
	FVector P = FMath::Lerp(TransFrom, TransTo, TransCurve.Evaluate(TransTime));
	P.Z = Me->GetActorLocation().Z;
	// 건너가기는 시작할 때 길을 미리 쓸어 봤다. 벽 가까이 붙어 가는 길이라 쓸면 벽 모서리에 걸린다.
	if (TransKind == ECoverTransition::ToCover)
	{
		// 건너가는 동안 사람·물체가 길에 들어오면 뚫고 지나가지 않게 멈춘다 (벽 같은 고정물은 시작할 때 쓸어 봤다)
		FCollisionObjectQueryParams Objects;
		Objects.AddObjectTypesToQuery(ECC_Pawn);
		Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
		Objects.AddObjectTypesToQuery(ECC_Vehicle);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CoverCross), false, Me);
		const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
		TArray<FOverlapResult> Blockers;
		GetWorld()->OverlapMultiByObjectType(Blockers, P, FQuat::Identity, Objects, FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius() - 1.f, Capsule->GetScaledCapsuleHalfHeight() - 1.f), Params);
		if (Blockers.Num() > 0)
		{
			UE_LOG(LogTemp, Display, TEXT("[Cover] 건너가는 길이 막혀 멈춘다 (%s / %s)"), *GetNameSafe(Blockers[0].GetActor()), *GetNameSafe(Blockers[0].GetComponent()));
			CancelTransition();
			return;
		}
	}
	Me->SetActorLocation(P, TransKind != ECoverTransition::ToCover);
	// 몽타주 재생 위치를 진행 시간에 맞춘다. 메시가 이 뒤에 이번 프레임만큼 몽타주를 더 진행하므로 그만큼 빼 둔다.
	// 맞추지 않으면 엄폐 틱 안에서 시작한 전환(다가가 붙기)은 몽타주가 한 프레임 앞서, 끝 프레임에 몽타주가 먼저 끝나 머리가 36cm 튄다.
	if (UAnimInstance* Anim = Me->GetMesh()->GetAnimInstance())
		if (TransMontage)
			Anim->Montage_SetPosition(TransMontage, FMath::Clamp(TransTime - ClipDelta, 0.f, TransCurve.Duration - 0.01f));
	FRotator Rot = Me->GetActorRotation();
	if (bTransYawFromClip)
		Rot.Yaw = FRotator::NormalizeAxis(TransYawFrom + TransYawDelta * TransYawCurve.Evaluate(TransTime));
	else
		Rot.Yaw = FMath::FixedTurn(Rot.Yaw, TransDuringYaw, TransitionTurnRate * DeltaTime);
	Me->SetActorRotation(Rot);
	if (TransTime >= TransCurve.Duration)
		FinishTransition();
}

void UShooterCoverComponent::FinishTransition()
{
	const ECoverTransition Kind = TransKind;
	TransKind = ECoverTransition::None;
	// 몽타주는 바로 끊고, 클립 끝 자세에서 다음 자세(엄폐 대기·이동)로 넘어가는 건 자세 붙잡기로 섞는다.
	// 몸 방향이 바뀌는 전환(붙기·떼기)은 붙잡은 자세를 돈 만큼 되돌려 월드에서 이어지게 한다.
	UAnimInstance* Anim = Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim && TransMontage)
		Anim->Montage_Stop(0.f, TransMontage);
	TransMontage = nullptr;
	float YawDelta = 0.f;
	if (bTransSetEndYaw)
	{
		FRotator Rot = Me->GetActorRotation();
		YawDelta = FMath::FindDeltaAngleDegrees(Rot.Yaw, TransEndYaw);
		Rot.Yaw = TransEndYaw;
		Me->SetActorRotation(Rot);
	}
	if (UPlayerAnim* PlayerAnim = Cast<UPlayerAnim>(Anim))
		PlayerAnim->StartPoseFreeze(YawDelta, TransitionFreezeBlend);
	Facing = TransEndFacing;
	ResumeReloadAfterTransition();
	if (Kind == ECoverTransition::ToCover)
	{
		Info = PendingInfo;
		UpdateCrouchForHeight();
	}
	else if (Kind == ECoverTransition::Exit)
	{
		LeaveCover();
	}
}

void UShooterCoverComponent::CancelTransition()
{
	if (!IsTransitioning())
		return;
	TransKind = ECoverTransition::None;
	UAnimInstance* Anim = Me && Me->GetMesh() ? Me->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim && TransMontage)
		Anim->Montage_Stop(TransitionBlendOut, TransMontage);
	TransMontage = nullptr;
	ResumeReloadAfterTransition();
}

void UShooterCoverComponent::ResumeReloadAfterTransition()
{
	if (!bReloadAfterTransition)
		return;
	bReloadAfterTransition = false;
	if (UShooterWeaponComponent* Weapon = Me->GetWeaponComp())
		Weapon->ResumeReload(ReloadResumeProgress);
	ReloadResumeProgress = 0.f;
}

void UShooterCoverComponent::UpdateApproach()
{
	ApproachAlphaNow = 1.f;
	const bool bHasInput = LastInputFrame + 1 >= GFrameCounter && !LastInputDir.IsNearlyZero();
	const UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();
	const UShooterMoveComponent* Move = Me->GetMoveComp();
	const bool bAiming = Move && Move->IsAiming();
	const bool bSprinting = Move && Move->bSprintHeld;

	FVector Dir;
	float Range = ApproachSlowDistance + 150.f;
	if (bKeyApproach)
	{
		// 엄폐 키로 고른 벽으로 간다. 다른 쪽으로 움직이거나 조준·추락·시간 초과면 그만둔다.
		KeyApproachTime += GetWorld()->GetDeltaSeconds();
		Dir = -KeyApproachNormal;
		const float InputDot = bHasInput ? FVector::DotProduct(LastInputDir.GetSafeNormal2D(), Dir) : 0.f;
		if (!FCoverMath::ShouldKeepKeyApproach(KeyApproachTime, bHasInput, InputDot, bAiming, CharMove->IsFalling()))
		{
			bKeyApproach = false;
			return;
		}
		Range = FCoverMath::KeyCoverRange;
	}
	else
	{
		if (!bHasInput || CharMove->IsFalling() || !bAutoAttach || bAiming || bSprinting)
			return;
		Dir = LastInputDir.GetSafeNormal2D();
	}

	FCoverInfo NewInfo;
	FVector Stand;
	float MoveDot = 0.f;
	if (!FindApproachWall(Dir, Range, NewInfo, Stand, MoveDot))
	{
		bKeyApproach = false;
		return;
	}
	const FVector N = NewInfo.WallNormal;
	const float EnterDistance = GetEnterDistance(NewInfo.Height);
	const float Travel = FVector::DotProduct(Me->GetActorLocation() - Stand, N);
	ApproachAlphaNow = FCoverMath::ApproachAlpha(Travel, EnterDistance, ApproachSlowDistance);
	// 키로 다가갈 땐 달리는 중이어도 붙는다 (달려가 감속하며 붙기)
	if (CanPlayTransition(true) && FCoverMath::ShouldApproachAttach(Travel, EnterDistance, MoveDot, bAiming, bSprinting && !bKeyApproach))
	{
		ApproachAlphaNow = 1.f;
		EnterCover(NewInfo, Dir);
		return;
	}
	// 키로 다가가는 중 이동 입력이 없으면 벽 쪽으로 걷는다
	if (bKeyApproach && !bHasInput)
	{
		KeyApproachNormal = N;
		Me->AddMovementInput(-N, 1.f);
	}
}

bool UShooterCoverComponent::FindApproachWall(const FVector& Dir, float Range, FCoverInfo& OutInfo, FVector& OutStand, float& OutMoveDot) const
{
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	const float Radius = Capsule->GetScaledCapsuleRadius();
	const FVector Loc = Me->GetActorLocation();
	const FVector Waist(Loc.X, Loc.Y, Loc.Z - Capsule->GetScaledCapsuleHalfHeight() + WaistTraceHeight);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CoverApproach), false, Me);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, Waist, Waist + Dir * (Radius + Range), ECC_Visibility, Params) || FMath::Abs(Hit.ImpactNormal.Z) > 0.3f)
		return false;
	const FVector N = Hit.ImpactNormal.GetSafeNormal2D();
	OutMoveDot = FVector::DotProduct(-N, Dir);
	if (OutMoveDot < 0.7f)
		return false;
	// 엄폐로 쓸 수 있는 벽인지: 붙을 자리에서 벽을 판정해 본다
	OutStand = Hit.ImpactPoint + N * (Radius + WallGap);
	OutStand.Z = Loc.Z;
	return ProbeWall(OutStand, N, OutInfo) && OutInfo.Height != ECoverHeight::None;
}

float UShooterCoverComponent::GetEnterDistance(ECoverHeight Height)
{
	UAnimSequence* Clip = FindTransitionClip(ECoverTransition::Enter, Height, false);
	return Clip ? Clip->ExtractRootMotionFromRange(0.0, Clip->GetPlayLength(), FAnimExtractContext(0.0, true)).GetTranslation().Size2D() : 0.f;
}

void UShooterCoverComponent::SetupPlayerInputBinding(UEnhancedInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputBinding(PlayerInputComponent);
	if (CoverAction)
		PlayerInputComponent->BindAction(CoverAction, ETriggerEvent::Started, this, &UShooterCoverComponent::HandleCoverKey);
	else
		UE_LOG(LogTemp, Warning, TEXT("[Cover] CoverAction이 비어 있어 엄폐 키가 동작하지 않음 (BP에서 IA_Cover 지정 필요)"));
}

void UShooterCoverComponent::HandleCoverKey()
{
	if (!Me)
		return;
	const UShooterMoveComponent* Move = Me->GetMoveComp();
	const bool bAiming = Move && Move->IsAiming();
	const bool bAtFacingEdge = bInCover && (Facing == ECoverSide::Right ? Info.bAtRightEdge : Info.bAtLeftEdge);
	switch (FCoverMath::DecideCoverKey(bInCover, IsTransitioning(), bAiming, bAtFacingEdge))
	{
	case ECoverKeyAction::Approach:
	{
		if (Me->GetCharacterMovement()->IsFalling())
			return;
		const bool bHasInput = LastInputFrame + 1 >= GFrameCounter && !LastInputDir.IsNearlyZero();
		const FVector Dir = bHasInput ? LastInputDir.GetSafeNormal2D()
			: FRotationMatrix(FRotator(0.f, Me->GetControlRotation().Yaw, 0.f)).GetUnitAxis(EAxis::X);
		FCoverInfo NewInfo;
		FVector Stand;
		float MoveDot = 0.f;
		if (!FindApproachWall(Dir, FCoverMath::KeyCoverRange, NewInfo, Stand, MoveDot))
		{
			UE_LOG(LogTemp, Verbose, TEXT("[CoverKey] 붙을 벽 없음"));
			return;
		}
		bKeyApproach = true;
		KeyApproachNormal = NewInfo.WallNormal;
		KeyApproachTime = 0.f;
		// 이미 붙기 클립 거리 안이면 바로 붙는다
		const float Travel = FVector::DotProduct(Me->GetActorLocation() - Stand, NewInfo.WallNormal);
		if (Travel <= GetEnterDistance(NewInfo.Height) && CanPlayTransition(true))
			EnterCover(NewInfo, Dir);
		return;
	}
	case ECoverKeyAction::CrossOrExit:
		if (CanPlayTransition() && TryCrossToCover(Facing))
			return;
		[[fallthrough]];
	case ECoverKeyAction::Exit:
		if (!StartExit())
			LeaveCover();
		return;
	default:
		return;
	}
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

bool UShooterCoverComponent::StartAimReturn(const FVector& Target)
{
	if (CVarCoverAimReturnClip.GetValueOnGameThread() == 0 || !CanPlayTransition(true))
		return false;
	const float CoverYaw = FVector(Info.WallNormal.X, Info.WallNormal.Y, 0.f).Rotation().Yaw;
	const float Delta = FMath::FindDeltaAngleDegrees(Me->GetActorRotation().Yaw, CoverYaw);
	// 조금만 돌면 되면 클립 없이 예전처럼 돌린다
	if (FMath::Abs(Delta) < 90.f)
		return false;
	const bool bLow = PeekHeight == ECoverHeight::Low;
	// 음수 Yaw = 왼쪽으로 돌기 (L 클립의 루트 회전이 -179)
	const TCHAR* Side = Delta < 0.f ? TEXT("L") : TEXT("R");
	const FString Name = bLow ? FString::Printf(TEXT("M_Neutral_Crouch_Idle_Turn_180_%s_Pistol"), Side) : FString::Printf(TEXT("M_Neutral_Stand_Turn_180_%s_Pistol"), Side);
	UAnimSequence* Clip = nullptr;
	if (const TObjectPtr<UAnimSequence>* Found = TransitionClips.Find(*Name))
		Clip = *Found;
	else
	{
		Clip = LoadObject<UAnimSequence>(nullptr, *(AimReturnClipFolder + (bLow ? TEXT("Crouch/") : TEXT("Idle/")) + Name + TEXT(".") + Name));
		if (!Clip)
			UE_LOG(LogTemp, Warning, TEXT("[Cover] 돌아오기 클립 없음: %s"), *Name);
		TransitionClips.Add(*Name, Clip);
	}
	if (!Clip)
		return false;
	// 몸(양 허벅지를 잇는 선)이 끝 방향에 거의 다 온 시각까지만 쓴다. 뒤는 서서 쉬는 부분이다.
	// 루트 회전으로 자르면 안 된다: 서기 클립은 루트가 0.44초에 다 돌고 몸은 1초 가까이 따라 돈다.
	const float Len = Clip->GetPlayLength();
	const FReferenceSkeleton& Ref = Clip->GetSkeleton()->GetReferenceSkeleton();
	const int32 ThighL = Ref.FindBoneIndex(TEXT("thigh_l"));
	const int32 ThighR = Ref.FindBoneIndex(TEXT("thigh_r"));
	float TurnEnd = Len;
	if (ThighL != INDEX_NONE && ThighR != INDEX_NONE)
	{
		auto BoneLoc = [&](int32 Idx, float T)
		{
			FTransform Acc = FTransform::Identity;
			for (; Idx != INDEX_NONE; Idx = Ref.GetParentIndex(Idx))
			{
				FTransform Local;
				Clip->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Idx), FAnimExtractContext(double(T)), true);
				Acc = Acc * Local;
			}
			return Acc.GetLocation();
		};
		auto BodyYaw = [&](float T)
		{
			const FVector Side = (BoneLoc(ThighR, T) - BoneLoc(ThighL, T)).GetSafeNormal2D();
			return FMath::RadiansToDegrees(FMath::Atan2(Side.Y, Side.X));
		};
		const float StartYaw = BodyYaw(0.f);
		const float EndYaw = BodyYaw(Len);
		// 돈 양을 이어 붙여 센다 (±180 넘김)
		float Prev = StartYaw, Sum = 0.f;
		TArray<TPair<float, float>> Turned;
		for (float T = 0.f; T <= Len; T += 1.f / 30.f)
		{
			const float Y = BodyYaw(T);
			Sum += FMath::FindDeltaAngleDegrees(Prev, Y);
			Prev = Y;
			Turned.Add({ T, Sum });
		}
		const float Total = Sum + FMath::FindDeltaAngleDegrees(Prev, EndYaw);
		for (const TPair<float, float>& S : Turned)
		{
			if (FMath::Abs(S.Value) >= FMath::Abs(Total) * AimReturnTurnDone)
			{
				TurnEnd = FMath::Max(S.Key, 0.1f);
				break;
			}
		}
	}
	return StartTransition(ECoverTransition::AimReturn, Clip, Target, CoverYaw, true, CoverYaw, Facing, TurnEnd, AimReturnPlayRate, true);
}

bool UShooterCoverComponent::StartExit()
{
	if (!bInCover || bPeeking || IsTransitioning() || !CanPlayTransition(true))
		return false;
	UAnimSequence* Clip = FindTransitionClip(ECoverTransition::Exit, Info.Height, Facing == ECoverSide::Left);
	if (!Clip)
		return false;
	// 벽에서 법선 쪽으로 클립이 가는 만큼 물러난다. 뒤가 막혀 있으면 막힌 곳까지만.
	const float Dist = Clip->ExtractRootMotionFromRange(0.0, Clip->GetPlayLength(), FAnimExtractContext(0.0, true)).GetTranslation().Size2D();
	const FVector From = Me->GetActorLocation();
	FVector Target = From + Info.WallNormal * Dist;
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CoverExit), false, Me);
	FHitResult Hit;
	if (GetWorld()->SweepSingleByChannel(Hit, From, Target, Me->GetActorQuat(), Capsule->GetCollisionObjectType(),
		FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params))
		Target = Hit.Location;
	// 떼기 클립은 일어서며 끝나므로 낮은 엄폐에서도 처음부터 캡슐을 세운다 (끝나고 한 프레임 웅크린 자세가 끼지 않게)
	if (bCrouchedByCover && Me->bIsCrouched)
		Me->UnCrouch();
	bCrouchedByCover = false;
	// 떼기 클립은 벽에서 물러나며 벽 쪽으로 돌아선다. 끝나는 프레임에 캡슐도 벽을 본다.
	const float CoverYaw = Info.WallNormal.Rotation().Yaw;
	return StartTransition(ECoverTransition::Exit, Clip, Target, CoverYaw, true, CoverYaw + 180.f, Facing);
}
