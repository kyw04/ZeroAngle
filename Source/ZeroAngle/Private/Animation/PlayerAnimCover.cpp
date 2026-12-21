// Fill out your copyright notice in the Description page of Project Settings.
// 엄폐 전용 후처리: 엄폐 중 장전 상체, 낮은 엄폐 골반 내리기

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

TAutoConsoleVariable<float> CVarCoverLowPelvisHeight(TEXT("za.CoverLowPelvisHeight"), 55.0f,
	TEXT("낮은 엄폐에서 골반을 이 높이(cm)까지 내린다. 대기 클립 53, 이동 클립 65~68"));
TAutoConsoleVariable<float> CVarCoverLowPelvisDrop(TEXT("za.CoverLowPelvisDrop"), 1.0f,
	TEXT("낮은 엄폐에서 골반이 목표보다 높은 만큼 내리는 정도(0~1). 0이면 끈다"));

TAutoConsoleVariable<float> CVarCoverReloadUpperFollow(TEXT("za.CoverReloadUpperFollow"), 0.0f,
	TEXT("낮은 엄폐(앉은 자세)에서 걸으며 장전할 때 상체가 골반(엄폐 걸음)의 흔들림을 따라가는 정도. 0=캐릭터 기준으로 고정, 1=골반을 그대로 따라감. 서 있을 땐 1."));

void FPlayerAnimProxy::ApplyCoverReloadUpperBody(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 MeshIndex = Bones.GetReferenceSkeleton().FindBoneIndex(TEXT("spine_01"));
	if (MeshIndex == INDEX_NONE)
		return;
	const FCompactPoseBoneIndex UpperRoot = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	if (UpperRoot == INDEX_NONE)
		return;

	// 상체 바탕: 평소 권총 대기 자세(서기/앉기)
	FCompactPose UpperPose;
	UpperPose.SetBoneContainer(&Bones);
	FBlendedCurve Curve;
	Curve.InitFrom(Output.Curve);
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(UpperPose, Curve, Attributes);
	UpperPoseAnim->GetAnimationPose(PoseData, FAnimExtractContext(double(UpperPoseTime), false));

	// 그 위에 장전 가산을 몽타주와 같은 위치·무게로 얹는다 (몽타주는 엄폐 클립 위에 얹혀 있어 상체가 낮게 나온다)
	if (ReloadAdditiveAnim && ReloadAdditiveWeight > 0.0f)
	{
		FCompactPose AddPose;
		AddPose.SetBoneContainer(&Bones);
		AddPose.ResetToAdditiveIdentity();
		FBlendedCurve AddCurve;
		AddCurve.InitFrom(Output.Curve);
		UE::Anim::FStackAttributeContainer AddAttributes;
		FAnimationPoseData AddData(AddPose, AddCurve, AddAttributes);
		ReloadAdditiveAnim->GetAnimationPose(AddData, FAnimExtractContext(double(ReloadAdditiveTime), false));
		FAnimationRuntime::AccumulateAdditivePose(PoseData, AddData, ReloadAdditiveWeight, AAT_LocalSpaceBase);
		UpperPose.NormalizeRotations();
	}

	// 앉은 엄폐 걸음은 골반이 크게 흔들려, 로컬 회전만 바꾸면 상체가 골반을 따라 같이 흔들린다.
	// spine_01의 캐릭터 기준 회전을 대기 자세의 것으로 맞춰(골반 흔들림 상쇄) CoverReloadFollow만큼만 따라가게 한다.
	FQuat SpineLocal = UpperPose[UpperRoot].GetRotation();
	{
		const FCompactPoseBoneIndex Pelvis = Bones.GetParentBoneIndex(UpperRoot);
		if (Pelvis != INDEX_NONE)
		{
			// 골반까지의 캐릭터 기준 회전 (루트부터 차례로 곱한다)
			FQuat OutParent = FQuat::Identity;
			FQuat IdleParent = FQuat::Identity;
			TArray<FCompactPoseBoneIndex, TInlineAllocator<8>> Chain;
			for (FCompactPoseBoneIndex I = Pelvis; I != INDEX_NONE; I = Bones.GetParentBoneIndex(I))
				Chain.Add(I);
			for (int32 i = Chain.Num() - 1; i >= 0; --i)
			{
				OutParent = OutParent * Output.Pose[Chain[i]].GetRotation();
				IdleParent = IdleParent * UpperPose[Chain[i]].GetRotation();
			}
			const FQuat Fixed = (OutParent.Inverse() * IdleParent * SpineLocal).GetNormalized();
			SpineLocal = FQuat::Slerp(Fixed, SpineLocal, CoverReloadFollow).GetNormalized();
		}
	}

	// spine_01과 그 자식(허리 위·팔·머리) 로컬 회전만 바꾼다. 하체(골반·다리)는 엄폐 클립 그대로.
	TArray<bool, TInlineAllocator<128>> bUpper;
	bUpper.SetNumZeroed(Output.Pose.GetNumBones());
	for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index);
		bUpper[Index.GetInt()] = Index == UpperRoot || (Parent != INDEX_NONE && bUpper[Parent.GetInt()]);
		if (!bUpper[Index.GetInt()])
			continue;
		FTransform& Bone = Output.Pose[Index];
		const FQuat Want = Index == UpperRoot ? SpineLocal : UpperPose[Index].GetRotation();
		Bone.SetRotation(FQuat::Slerp(Bone.GetRotation(), Want, CoverReloadAlpha).GetNormalized());
	}
}

// 낮은 엄폐: 골반이 목표 높이보다 높으면 내리고, 두 다리를 IK로 풀어 발은 원래 자리에 둔다.
// 엄폐 이동 클립은 대기 클립보다 골반이 13cm 높아(53 → 65~68cm) 걷기 시작하면 몸이 올라온다.
void FPlayerAnimProxy::ApplyCoverPelvisDrop(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](const TCHAR* Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex Pelvis = ToCompact(TEXT("pelvis"));
	const FCompactPoseBoneIndex Legs[2][3] = {
		{ ToCompact(TEXT("thigh_l")), ToCompact(TEXT("calf_l")), ToCompact(TEXT("foot_l")) },
		{ ToCompact(TEXT("thigh_r")), ToCompact(TEXT("calf_r")), ToCompact(TEXT("foot_r")) } };
	if (Pelvis == INDEX_NONE)
		return;
	for (const auto& Leg : Legs)
		for (const FCompactPoseBoneIndex I : Leg)
			if (I == INDEX_NONE)
				return;

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	FTransform PelvisCS = CS.GetComponentSpaceTransform(Pelvis);
	const float Drop = FCoverMath::LowCoverPelvisDrop(PelvisCS.GetLocation().Z, CoverPelvisTarget, CoverPelvisStrength) * CoverPelvisAlpha;
	if (Drop < 0.01f)
		return;

	// 내리기 전 무릎·발 위치를 기억한다
	FTransform KneeBefore[2], FootBefore[2];
	for (int32 S = 0; S < 2; ++S)
	{
		KneeBefore[S] = CS.GetComponentSpaceTransform(Legs[S][1]);
		FootBefore[S] = CS.GetComponentSpaceTransform(Legs[S][2]);
	}

	PelvisCS.AddToTranslation(FVector(0.0, 0.0, -Drop));
	TArray<FBoneTransform> PelvisOut;
	PelvisOut.Emplace(Pelvis, PelvisCS);
	CS.SafeSetCSBoneTransforms(PelvisOut);

	for (int32 S = 0; S < 2; ++S)
	{
		FTransform U = CS.GetComponentSpaceTransform(Legs[S][0]);
		FTransform L = CS.GetComponentSpaceTransform(Legs[S][1]);
		FTransform H = CS.GetComponentSpaceTransform(Legs[S][2]);
		// 무릎은 원래 무릎이 있던 쪽(앞)으로 더 굽힌다
		AnimationCore::SolveTwoBoneIK(U, L, H, KneeBefore[S].GetLocation(), FootBefore[S].GetLocation(), false, 1.0, 1.0);
		H.SetRotation(FootBefore[S].GetRotation());
		TArray<FBoneTransform> LegOut;
		LegOut.Emplace(Legs[S][0], U);
		LegOut.Emplace(Legs[S][1], L);
		LegOut.Emplace(Legs[S][2], H);
		CS.SafeSetCSBoneTransforms(LegOut);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
}
