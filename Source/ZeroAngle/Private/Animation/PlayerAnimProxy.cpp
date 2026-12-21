// Fill out your copyright notice in the Description page of Project Settings.
// 프록시 평가 순서: 게임 스레드 값 복사, 후처리 단계 호출, 자세 붙잡기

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

void FPlayerAnimProxy::PreEvaluateAnimation(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::PreEvaluateAnimation(InAnimInstance);
	const UPlayerAnim* Anim = Cast<UPlayerAnim>(InAnimInstance);
	if (!Anim)
	{
		bAimActive = false;
		return;
	}
	bAimActive = Anim->bAimSolveActive && Anim->AimSpineAlpha > 0.0f;
	AimAlpha = FMath::SmoothStep(0.0f, 1.0f, Anim->AimSpineAlpha);
	AimPointWorld = Anim->AimPointWorld;
	MuzzleInHand = Anim->MuzzleInHand;
	LateralAxis = Anim->AimLateralAxis;
	TwistAxis = Anim->AimTwistAxis;
	MaxYaw = Anim->AimSpineMaxYaw;
	MaxPitch = Anim->AimSpineMaxPitch;
	NumBones = FMath::Clamp(Anim->AimSpineBoneCount, 1, 5);
	UpperPoseAnim = Anim->bIsCrouching ? Anim->UpperPoseCrouch.Get() : Anim->UpperPoseStand.Get();
	UpperPoseTime = Anim->UpperPoseTime;
	bCrouching = Anim->bIsCrouching;
	UpperAlpha = UpperPoseAnim ? FMath::SmoothStep(0.0f, 1.0f, Anim->UpperBodyAlpha) : 0.0f;
	ReadyAlpha = Anim->ReadyAlpha;
	ExtendAlpha = FMath::SmoothStep(0.0f, 1.0f, Anim->ExtendAlpha);
	ReadyOffset = FVector(Anim->ReadyFwdNow, CVarReadyRight.GetValueOnGameThread(), CVarReadyUp.GetValueOnGameThread());
	{
		// 벽 앞에서 총을 당긴 만큼 세운다 (세우면 총이 앞으로 덜 나온다)
		const float Fwd = CVarReadyFwd.GetValueOnGameThread();
		const float Pull = FMath::Clamp((Fwd - Anim->ReadyFwdNow) / FMath::Max(Fwd - CVarReadyWallMinFwd.GetValueOnGameThread(), 1.0f), 0.0f, 1.0f);
		ReadyMuzzleRot = FRotator(FMath::Lerp(CVarReadyPitch.GetValueOnGameThread(), 90.0f, Pull), CVarReadyYaw.GetValueOnGameThread(), CVarReadyRoll.GetValueOnGameThread());
	}
	ReadyPoleOut = CVarReadyPoleOut.GetValueOnGameThread();
	ReadyPoleDown = CVarReadyPoleDown.GetValueOnGameThread();
	bReadyMuzzleValid = Anim->bReadyMuzzleValid;
	bReadyInCover = Anim->bInCover;
	ADSLockAlpha = Anim->bADSLockValid ? FMath::SmoothStep(0.0f, 1.0f, Anim->ADSLockAlpha) : 0.0f;
	ADSHandTargetCS = Anim->ADSHandTargetCS;
	ADSForwardCS = Anim->ADSForwardCS;
	ADSPoleOut = CVarADSPoleOut.GetValueOnGameThread();
	ADSPoleDown = CVarADSPoleDown.GetValueOnGameThread();
	ADSSwaySpeedScale = FMath::Clamp(Anim->Speed / FMath::Max(1.0f, CVarADSSwayFullSpeed.GetValueOnGameThread()), 0.0f, 1.0f);
	// 줌에선 팔이 총을 맞추므로 상체는 덜 숙인다. 다 숙이면 어깨가 카메라 앞·아래로 나와 내려다볼 때 등이 보인다.
	MaxPitch = FMath::Lerp(MaxPitch, FMath::Min(MaxPitch, CVarADSSpineMaxPitch.GetValueOnGameThread()), ADSLockAlpha);
	ADSSwayWeight = FMath::Max(0.0f, CVarADSSway.GetValueOnGameThread());
	ADSSwaySmoothTime = FMath::Max(0.01f, CVarADSSwaySmooth.GetValueOnGameThread());
	ADSSwayMax = FMath::Max(0.0f, CVarADSSwayMax.GetValueOnGameThread());
	CoverPelvisAlpha = FMath::SmoothStep(0.0f, 1.0f, Anim->LowCoverPelvisAlpha);
	{
		const USkeletalMeshComponent* Mesh = Anim->GetSkelMeshComponent();
		const float ScaleZ = Mesh ? FMath::Max(Mesh->GetComponentScale().Z, 0.01f) : 1.0f;
		FootIKOffset[0] = Anim->FootIKOffset[0] / ScaleZ;
		FootIKOffset[1] = Anim->FootIKOffset[1] / ScaleZ;
		FootIKPelvis = Anim->FootIKPelvis / ScaleZ;
	}
	CoverPelvisTarget = CVarCoverLowPelvisHeight.GetValueOnGameThread();
	CoverPelvisStrength = CVarCoverLowPelvisDrop.GetValueOnGameThread();
	bCaptureTransitionPose = Anim->bCoverTransitioning;
	CoverReloadAlpha = UpperPoseAnim ? FMath::SmoothStep(0.0f, 1.0f, Anim->CoverReloadUpperAlpha) : 0.0f;
	ReloadAdditiveAnim = Anim->ReloadAdditiveSeq.Get();
	ReloadAdditiveTime = Anim->ReloadAdditiveTime;
	ReloadAdditiveWeight = Anim->ReloadAdditiveWeight;
	// 앉은 엄폐 걸음은 골반이 좌우로 크게 기울어 상체가 같이 흔들린다. 서서 걷는 건 따라가도 자연스럽다.
	CoverReloadFollow = Anim->bIsCrouching ? FMath::Clamp(CVarCoverReloadUpperFollow.GetValueOnGameThread(), 0.0f, 1.0f) : 1.0f;
	FreezeSerial = Anim->PoseFreezeSerial;
	FreezeYaw = Anim->PoseFreezeYaw;
	FreezeAlpha = Anim->PoseFreezeAlpha;
	const USkeletalMeshComponent* Comp = Anim->GetSkelMeshComponent();
	bCheapPost = Anim->bAllowCheapPostProcess && Comp && Comp->GetPredictedLODLevel() >= Anim->CheapPostProcessLOD;
}

bool FPlayerAnimProxy::Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode)
{
	if (!Evaluate(Output))
		EvaluateAnimationNode_WithRoot(Output, InRootNode);
	if (InRootNode == GetRootNode() && CoverPelvisAlpha > 0.0f && CoverPelvisStrength > 0.0f)
		ApplyCoverPelvisDrop(Output);
	if (InRootNode == GetRootNode() && (FMath::Abs(FootIKOffset[0]) > 0.1f || FMath::Abs(FootIKOffset[1]) > 0.1f || FootIKPelvis < -0.1f))
		ApplyFootIK(Output);
	// 먼 몸은 아래 무거운 후처리를 건너뛴다 (자세 붙잡기는 전환 끝 몸 돌기를 가리므로 그대로 둔다)
	const bool bFull = !bCheapPost;
	if (bFull && InRootNode == GetRootNode() && CoverReloadAlpha > 0.0f && UpperPoseAnim)
		ApplyCoverReloadUpperBody(Output);
	if (bFull && InRootNode == GetRootNode() && UpperAlpha > 0.0f && UpperPoseAnim)
		ApplyUpperBodyPose(Output);
	if (bFull && InRootNode == GetRootNode() && bAimActive)
	{
		SolveAimSpine(Output);
		AimHeadAtPoint(Output.Pose, GetComponentTransform().InverseTransformPosition(AimPointWorld), AimAlpha);
	}
	if (bFull && InRootNode == GetRootNode() && ReadyAlpha > 0.0f && ExtendAlpha < 1.0f && bReadyMuzzleValid)
		ApplyReadyPose(Output);
	if (bFull && InRootNode == GetRootNode() && ADSLockAlpha > 0.0f)
		ApplyADSLock(Output);
	else if (InRootNode == GetRootNode())
		bADSSwayValid = false;
	if (InRootNode == GetRootNode())
		ApplyPoseFreeze(Output);
	return true;
}

void FPlayerAnimProxy::ApplyPoseFreeze(FPoseContext& Output)
{
	FCompactPose& Pose = Output.Pose;
	const int32 Num = Pose.GetNumBones();
	if (FreezeSerial != FreezeSerialSeen)
	{
		FreezeSerialSeen = FreezeSerial;
		FrozenPose = CapturedPose;
		// 캡슐이 FreezeYaw만큼 돌았으니 붙잡은 자세를 루트 바로 아래 본에서 그만큼 되돌린다. 루트에서 돌리면
		// 새 자세와 섞을 때 루트가 180도를 돌며 몸이 한 바퀴 도는 것처럼 보인다.
		if (FrozenPose.Num() == Num && Num > 0)
		{
			const FTransform Root = FrozenPose[0];
			const FTransform Undo(FQuat(FVector::UpVector, FMath::DegreesToRadians(-FreezeYaw)));
			const FBoneContainer& Bones = Pose.GetBoneContainer();
			for (int32 I = 1; I < Num; ++I)
				if (Bones.GetParentBoneIndex(FCompactPoseBoneIndex(I)) == FCompactPoseBoneIndex(0))
					FrozenPose[I] = FrozenPose[I] * Root * Undo * Root.Inverse();
		}
	}
	if (FreezeAlpha > 0.0f && FrozenPose.Num() == Num)
	{
		for (int32 I = 0; I < Num; ++I)
		{
			FTransform& Bone = Pose[FCompactPoseBoneIndex(I)];
			FTransform Out;
			Out.Blend(Bone, FrozenPose[I], FreezeAlpha);
			Bone = Out;
		}
	}
	if (bCaptureTransitionPose)
	{
		CapturedPose.SetNum(Num, EAllowShrinking::No);
		for (int32 I = 0; I < Num; ++I)
			CapturedPose[I] = Pose[FCompactPoseBoneIndex(I)];
	}
}
