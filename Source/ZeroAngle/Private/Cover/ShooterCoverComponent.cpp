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

static TAutoConsoleVariable<float> CVarCoverMoveSpeedScale(
	TEXT("za.CoverMoveSpeedScale"), 1.5f,
	TEXT("엄폐 중 벽 따라 이동 속도 배율. 1이면 클립에 녹화된 걸음 속도(낮은 97, 높은 106cm/s). 이동 클립 재생 속도도 같이 바뀐다."));

static TAutoConsoleVariable<float> CVarCoverOpenAimAngle(TEXT("za.CoverOpenAimAngle"), 110.f,
	TEXT("엄폐 중 카메라가 벽 반대쪽에서 이 각도 안을 보면 뚫린 쪽으로 보고 조준·사격 때 엄폐에서 떨어진다"));

TAutoConsoleVariable<int32> CVarCoverDebug(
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
