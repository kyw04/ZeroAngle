// 엄폐 벽 찾기: 벽·모서리 추적, 다가가기 판정, 들어갈 거리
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
