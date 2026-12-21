// 엄폐 전환 클립: 들어가기·나가기·돌기·조준 복귀 재생과 마무리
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

// 엄폐 이동 속도 배율. 클립 재생 속도도 같은 배율로 올려(UPlayerAnim) 발이 미끄러지지 않는다.
static TAutoConsoleVariable<int32> CVarCoverAimReturnClip(TEXT("za.CoverAimReturnClip"), 1,
	TEXT("1이면 조준을 풀 때 제자리 180도 돌기 클립으로 벽을 다시 등진다. 0이면 예전처럼 캡슐만 돌린다(비교용)."));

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
