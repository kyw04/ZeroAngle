// Fill out your copyright notice in the Description page of Project Settings.
// 발 IK: 계단·턱에서 발을 바닥에 맞춘다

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

// ---------- 발 IK (계단·턱) ----------
// 캡슐은 계단을 한 번에 올라서지만 애니메이션 발은 평평한 바닥 기준이라 발이 계단을 뚫는다.
// 발마다 바로 아래 바닥을 재서 캡슐이 선 바닥과의 높이 차만큼 발을 올리거나 내리고, 낮은 발이 닿게 골반을 내린다.
static TAutoConsoleVariable<int32> CVarFootIK(TEXT("za.FootIK"), 1, TEXT("1이면 계단·턱에서 발을 바닥 높이에 맞춘다"));
static TAutoConsoleVariable<float> CVarFootIKMax(TEXT("za.FootIKMax"), 45.0f, TEXT("발 IK로 옮기는 최대 높이(cm)"));
static TAutoConsoleVariable<float> CVarFootIKSpeed(TEXT("za.FootIKSpeed"), 15.0f, TEXT("발 IK 높이를 따라가는 속도(보간)"));
static TAutoConsoleVariable<int32> CVarFootIKDebug(TEXT("za.FootIKDebug"), 0, TEXT("1이면 발 IK 바닥 검사를 그린다"));

void UPlayerAnim::UpdateFootIK(float DeltaSeconds)
{
	const ACharacter* Char = Cast<ACharacter>(TryGetPawnOwner());
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const UCharacterMovementComponent* Move = Char ? Char->GetCharacterMovement() : nullptr;
	float Target[2] = { 0.0f, 0.0f };
	if (CVarFootIK.GetValueOnGameThread() != 0 && Char && Mesh && Move && Move->IsMovingOnGround() && Move->CurrentFloor.bBlockingHit && GetWorld())
	{
		const float MaxOff = FMath::Max(CVarFootIKMax.GetValueOnGameThread(), 0.0f);
		const UCapsuleComponent* Capsule = Char->GetCapsuleComponent();
		// 캡슐이 실제로 딛고 있는 바닥 높이 (캡슐은 바닥에서 조금 떠 있다)
		const float GroundZ = Char->GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight() - Move->CurrentFloor.GetDistanceToFloor();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(FootIK), false, Char);
		TArray<AActor*> Attached;
		Char->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
		static const FName Feet[2] = { TEXT("foot_l"), TEXT("foot_r") };
		for (int32 S = 0; S < 2; ++S)
		{
			const FVector Foot = Mesh->GetSocketLocation(Feet[S]);
			const FVector Start(Foot.X, Foot.Y, GroundZ + MaxOff);
			const FVector End(Foot.X, Foot.Y, GroundZ - MaxOff);
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.6f)
				Target[S] = FMath::Clamp(Hit.ImpactPoint.Z - GroundZ, -MaxOff, MaxOff);
			if (CVarFootIKDebug.GetValueOnGameThread() != 0)
				DrawDebugLine(GetWorld(), Start, Hit.bBlockingHit ? Hit.ImpactPoint : End, Hit.bBlockingHit ? FColor::Green : FColor::Red, false, 0.0f, 0, 1.0f);
		}
	}
	const float IKSpeed = CVarFootIKSpeed.GetValueOnGameThread();
	for (int32 S = 0; S < 2; ++S)
		FootIKOffset[S] = FMath::FInterpTo(FootIKOffset[S], Target[S], DeltaSeconds, IKSpeed);
	FootIKPelvis = FMath::FInterpTo(FootIKPelvis, FMath::Min(0.0f, FMath::Min(Target[0], Target[1])), DeltaSeconds, IKSpeed);
}

void FPlayerAnimProxy::ApplyFootIK(FPoseContext& Output)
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
	FTransform ThighBefore[2], KneeBefore[2], FootBefore[2];
	float Offset[2];
	for (int32 S = 0; S < 2; ++S)
	{
		ThighBefore[S] = CS.GetComponentSpaceTransform(Legs[S][0]);
		KneeBefore[S] = CS.GetComponentSpaceTransform(Legs[S][1]);
		FootBefore[S] = CS.GetComponentSpaceTransform(Legs[S][2]);
		// 애니메이션이 이미 발을 든 만큼은 빼고 모자란 만큼만 올린다. 걸음 중 든 발에 계단 높이를 통째로 더하면
		// 발이 과하게 솟고 무릎이 이상하게 꺾였다. 내리는 쪽은 디딘 발(들리지 않은 발)에만 준다.
		const FTransform RestFoot = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkel, RefSkel.FindBoneIndex(S == 0 ? TEXT("foot_l") : TEXT("foot_r")));
		const float Lift = FMath::Max(0.0f, static_cast<float>(FootBefore[S].GetLocation().Z - RestFoot.GetLocation().Z));
		Offset[S] = FootIKOffset[S] > 0.0f ? FMath::Max(0.0f, FootIKOffset[S] - Lift)
			: FootIKOffset[S] * (1.0f - FMath::Clamp(Lift / 15.0f, 0.0f, 1.0f));
	}
	if (FootIKPelvis < -0.01f)
	{
		FTransform PelvisCS = CS.GetComponentSpaceTransform(Pelvis);
		PelvisCS.AddToTranslation(FVector(0.0, 0.0, FootIKPelvis));
		TArray<FBoneTransform> PelvisOut;
		PelvisOut.Emplace(Pelvis, PelvisCS);
		CS.SafeSetCSBoneTransforms(PelvisOut);
	}
	for (int32 S = 0; S < 2; ++S)
	{
		FTransform U = CS.GetComponentSpaceTransform(Legs[S][0]);
		FTransform L = CS.GetComponentSpaceTransform(Legs[S][1]);
		FTransform H = CS.GetComponentSpaceTransform(Legs[S][2]);
		// 골반을 내린 만큼 발도 같이 내려갔으므로, 원래 발 위치 + 발 높이 차가 목표다
		const FVector FootTarget = FootBefore[S].GetLocation() + FVector(0.0, 0.0, Offset[S]);
		// 무릎 굽는 방향: 원래 무릎이 엉덩이-발 선에서 벗어난 쪽(앞)으로 멀리 둔 점. 무릎 자리 자체를 힌트로 쓰면
		// 다리가 거의 펴졌을 때 방향이 흔들려 옆으로 꺾였다
		const FVector Hip = ThighBefore[S].GetLocation(), Knee = KneeBefore[S].GetLocation(), Ankle = FootBefore[S].GetLocation();
		const FVector Line = (Ankle - Hip).GetSafeNormal();
		FVector Bend = (Knee - Hip) - Line * FVector::DotProduct(Knee - Hip, Line);
		if (Bend.SizeSquared() < 1.0)
			Bend = FVector(0.0, 1.0, 0.0);	// 다리가 다 펴져 있으면 몸 앞쪽(마네킹 컴포넌트 공간 +Y)으로
		const FVector KneeHint = Knee + Bend.GetSafeNormal() * 50.0 + FVector(0.0, 0.0, FootIKPelvis);
		AnimationCore::SolveTwoBoneIK(U, L, H, KneeHint, FootTarget, false, 1.0, 1.0);
		H.SetRotation(FootBefore[S].GetRotation());
		TArray<FBoneTransform> LegOut;
		LegOut.Emplace(Legs[S][0], U);
		LegOut.Emplace(Legs[S][1], L);
		LegOut.Emplace(Legs[S][2], H);
		CS.SafeSetCSBoneTransforms(LegOut);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
}
