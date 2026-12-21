// Fill out your copyright notice in the Description page of Project Settings.
// 정조준 잠금: 총을 화면 고정 자리에 두는 두 팔 IK와 걸음 흔들림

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

// 하이 레디 자세 (총을 오른쪽 어깨 앞에 세움). 몸 기준 프레임: X=정면, Y=오른쪽, Z=위, 원점=가슴(spine_05)
// 줌(정조준) 상체·흔들림 (FPlayerAnimProxy::ApplyADSLock)
TAutoConsoleVariable<float> CVarADSSpineMaxPitch(TEXT("za.ADSSpineMaxPitch"), 20.0f, TEXT("줌 중 상체를 숙이거나 젖히는 최대 각도(도). 나머지는 팔이 맞춘다"));
TAutoConsoleVariable<float> CVarADSSway(TEXT("za.ADSSway"), 0.5f, TEXT("줌 중 걸음 흔들림을 총에 남기는 비율. 0이면 총이 화면에 완전히 고정"));
TAutoConsoleVariable<float> CVarADSSwaySmooth(TEXT("za.ADSSwaySmooth"), 0.25f, TEXT("줌 흔들림: 이보다 느린 손 움직임(초)은 빼고 빠른 흔들림만 남긴다"));
TAutoConsoleVariable<float> CVarADSSwayMax(TEXT("za.ADSSwayMax"), 4.0f, TEXT("줌 흔들림 최대 크기(cm)"));
TAutoConsoleVariable<float> CVarADSSwayFullSpeed(TEXT("za.ADSSwayFullSpeed"), 250.0f, TEXT("줌 흔들림이 다 걸리는 이동 속도(cm/s). 느릴수록 줄고 멈추면 0"));
TAutoConsoleVariable<float> CVarADSPoleOut(TEXT("za.ADSPoleOut"), 40.0f, TEXT("줌 팔꿈치 방향: 어깨에서 바깥(cm)"));
TAutoConsoleVariable<float> CVarADSPoleDown(TEXT("za.ADSPoleDown"), 20.0f, TEXT("줌 팔꿈치 방향: 어깨에서 아래(cm)"));

// 줌(정조준) 총 고정: 이동 클립이 손을 흔들어도 총이 화면에서 움직이지 않게, 총구를 카메라 기준 고정 자리
// (조준점 바로 아래)에 두고 두 팔을 IK로 맞춘다. 견착·지향 사격엔 걸지 않는다.
static TAutoConsoleVariable<int32> CVarADSLock(TEXT("za.ADSLock"), 1, TEXT("줌일 때 총을 조준점 아래 고정 자리에 둔다. 0이면 끈다"));
static TAutoConsoleVariable<float> CVarADSLockFwd(TEXT("za.ADSLockFwd"), 45.0f, TEXT("줌 총구 위치: 카메라에서 앞(cm)"));
static TAutoConsoleVariable<float> CVarADSLockDown(TEXT("za.ADSLockDown"), 7.0f, TEXT("줌 총구 위치: 조준선에서 아래(cm)"));
static TAutoConsoleVariable<float> CVarADSLockRight(TEXT("za.ADSLockRight"), 0.0f, TEXT("줌 총구 위치: 조준선에서 오른쪽(cm, 음수면 왼쪽)"));
static TAutoConsoleVariable<float> CVarADSLockReach(TEXT("za.ADSLockReach"), 0.95f, TEXT("줌 손 목표를 팔 길이의 이 비율 안으로 당긴다 (닿지 않으면 총이 위로 뜬다)"));
static TAutoConsoleVariable<float> CVarADSLockBlendTime(TEXT("za.ADSLockBlendTime"), 0.15f, TEXT("줌 총 고정을 켜고 끄는 시간(초)"));

void UPlayerAnim::UpdateADSLock(float DeltaSeconds)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(Character);
	const UShooterWeaponComponent* WeaponComp = Player ? Player->GetWeaponComp() : nullptr;
	const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const APlayerCharacter* CameraOwner = Cast<APlayerCharacter>(Character);
	const UCameraComponent* Camera = CameraOwner ? CameraOwner->GetCamera() : nullptr;
	const int32 HandIndex = Mesh ? Mesh->GetBoneIndex(TEXT("hand_r")) : INDEX_NONE;
	// 장전·무기 교체는 손이 따로 움직여야 하므로 풀어 둔다
	const bool bWant = CVarADSLock.GetValueOnGameThread() != 0 && Weapon && Camera && HandIndex != INDEX_NONE
		&& WeaponComp->GetAimState() == EAimState::ADS && !WeaponComp->IsSwitching() && !WeaponComp->IsReloading();
	ADSLockAlpha = FMath::FInterpConstantTo(ADSLockAlpha, bWant ? 1.0f : 0.0f, DeltaSeconds,
		1.0f / FMath::Max(0.01f, CVarADSLockBlendTime.GetValueOnGameThread()));
	if (!bWant)
	{
		if (ADSLockAlpha < 0.01f)
			ADSLockAlpha = 0.0f;
		// 풀리는 동안엔 마지막 목표를 그대로 쓴다 (컴포넌트 공간이라 몸을 따라간다)
		bADSLockValid = bADSLockValid && ADSLockAlpha > 0.0f;
		return;
	}

	// 카메라 프레임: 위치는 카메라, 방향은 조종 회전(스프링 암이 이번 프레임 회전을 아직 못 받았어도 화면과 같은 방향)
	const FQuat ViewQuat = Player->GetControlRotation().Quaternion();
	const FVector ViewDir = ViewQuat.GetForwardVector();
	const FVector ViewUp = ViewQuat.GetUpVector();
	const FVector ViewRight = ViewQuat.GetRightVector();
	const FVector MuzzleLoc = Camera->GetComponentLocation() + ViewDir * CVarADSLockFwd.GetValueOnGameThread()
		- ViewUp * CVarADSLockDown.GetValueOnGameThread() + ViewRight * CVarADSLockRight.GetValueOnGameThread();

	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	const FTransform HandWorld = Mesh->GetBoneTransform(HandIndex);
	FTransform MuzzleInHandNow = Muzzle.GetRelativeTransform(HandWorld);
	MuzzleInHandNow.SetScale3D(FVector::OneVector);
	// 총의 어느 축이 '위'인지는 켜질 때 한 번 정한다 (총구 X축이 총열, 세계 위에 가장 가까운 축이 총 위)
	if (!bADSLockValid)
	{
		const FVector UpLocal = Muzzle.GetRotation().UnrotateVector(FVector::UpVector);
		const FVector A(0.0, FMath::Abs(UpLocal.Y), FMath::Abs(UpLocal.Z));
		ADSMuzzleUpLocal = A.Y > A.Z ? FVector(0.0, FMath::Sign(UpLocal.Y), 0.0) : FVector(0.0, 0.0, FMath::Sign(UpLocal.Z));
	}
	// 총열 = 카메라 정면, 총 위 = 카메라 위
	const FQuat ViewFrame = FRotationMatrix::MakeFromXZ(ViewDir, ViewUp).ToQuat();
	const FQuat UpFix = FRotationMatrix::MakeFromXZ(FVector::XAxisVector, ADSMuzzleUpLocal).ToQuat();
	const FTransform MuzzleTarget((ViewFrame * UpFix.Inverse()).GetNormalized(), MuzzleLoc);
	FTransform HandTarget = MuzzleInHandNow.Inverse() * MuzzleTarget;
	// 팔이 닿지 않으면(하늘을 볼 때 손이 머리 위로 가야 함) 총을 시선 방향 그대로 카메라 쪽으로 당긴다.
	// 손이 못 미치면 총이 목표보다 아래·뒤에 남아 화면 위쪽으로 올라와 조준점을 가린다.
	const int32 ShoulderIndex = Mesh->GetBoneIndex(TEXT("upperarm_r"));
	const int32 LowerIndex = Mesh->GetBoneIndex(TEXT("lowerarm_r"));
	if (ShoulderIndex != INDEX_NONE && LowerIndex != INDEX_NONE && Mesh->GetSkinnedAsset())
	{
		const TArray<FTransform>& RefPose = Mesh->GetSkinnedAsset()->GetRefSkeleton().GetRefBonePose();
		const float Reach = (RefPose[LowerIndex].GetTranslation().Size() + RefPose[HandIndex].GetTranslation().Size())
			* CVarADSLockReach.GetValueOnGameThread();
		const FVector V = HandTarget.GetLocation() - Mesh->GetBoneLocation(TEXT("upperarm_r"));
		if (V.SizeSquared() > FMath::Square(Reach))
		{
			const float VD = FVector::DotProduct(V, ViewDir);
			const float Disc = VD * VD - V.SizeSquared() + Reach * Reach;
			const float Pull = FMath::Max(0.0f, Disc >= 0.0f ? VD - FMath::Sqrt(Disc) : VD);
			HandTarget.AddToTranslation(-ViewDir * Pull);
		}
	}
	ADSHandTargetCS = HandTarget.GetRelativeTransform(Mesh->GetComponentTransform());
	ADSForwardCS = Mesh->GetComponentQuat().UnrotateVector(FRotator(0.0f, Player->GetControlRotation().Yaw, 0.0f).Vector()).GetSafeNormal2D();
	ADSHandTargetCS.SetScale3D(FVector::OneVector);
	bADSLockValid = true;
}

void FPlayerAnimProxy::ApplyADSLock(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](const TCHAR* Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex UpperR = ToCompact(TEXT("upperarm_r")), LowerR = ToCompact(TEXT("lowerarm_r")), HandR = ToCompact(TEXT("hand_r"));
	const FCompactPoseBoneIndex UpperL = ToCompact(TEXT("upperarm_l")), LowerL = ToCompact(TEXT("lowerarm_l")), HandL = ToCompact(TEXT("hand_l"));
	for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL })
		if (I == INDEX_NONE)
			return;

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	// 걸음 흔들림: 클립의 손 위치에서 느린 움직임(평균)을 빼고 빠른 흔들림만 비율만큼 더한다.
	// 총이 화면에 완전히 붙어 있으면 몸만 움직이고 손은 미끄러지는 것처럼 보인다.
	// 몸(루트 본) 기준으로 잰다. 컴포넌트 기준이면 몸이 캡슐에서 밀려나는 움직임까지 흔들림으로 들어간다.
	const FVector HandAnim = CS.GetComponentSpaceTransform(HandR).GetLocation() - CS.GetComponentSpaceTransform(FCompactPoseBoneIndex(0)).GetLocation();
	if (!bADSSwayValid)
	{
		ADSSwaySmoothed = HandAnim;
		bADSSwayValid = true;
	}
	ADSSwaySmoothed = FMath::Lerp(ADSSwaySmoothed, HandAnim, 1.0f - FMath::Exp(-GetDeltaSeconds() / ADSSwaySmoothTime));
	const FVector Sway = (HandAnim - ADSSwaySmoothed).GetClampedToMaxSize(ADSSwayMax) * (ADSSwayWeight * ADSSwaySpeedScale);
	FTransform TargetR = ADSHandTargetCS;
	TargetR.AddToTranslation(Sway);
	const FTransform TargetL = GripLeftInRight() * TargetR;
	// 팔꿈치 방향: 카메라 정면 기준 바깥(주로)·아래. 어깨→손 방향으로 정면을 잡으면 아래를 볼 때 손이 어깨 바로 아래라
	// 정면이 매 프레임 뒤집혀 팔꿈치가 휙휙 돈다. 바깥을 크게 두면 팔이 아래로 뻗어도 방향이 정해진다.
	const FVector Right = FVector::CrossProduct(FVector::UpVector, ADSForwardCS.IsNearlyZero() ? FVector::YAxisVector : ADSForwardCS);
	const FCompactPose Original(Output.Pose);

	auto SolveArm = [&](FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Lower, FCompactPoseBoneIndex Hand, const FTransform& Target, float Side, TArray<FBoneTransform>& Out)
	{
		FTransform U = CS.GetComponentSpaceTransform(Upper);
		FTransform L = CS.GetComponentSpaceTransform(Lower);
		FTransform H = CS.GetComponentSpaceTransform(Hand);
		const FVector Pole = U.GetLocation() + Right * (Side * ADSPoleOut) - FVector::UpVector * ADSPoleDown;
		AnimationCore::SolveTwoBoneIK(U, L, H, Pole, Target.GetLocation(), false, 1.0, 1.0);
		H.SetRotation(Target.GetRotation());
		Out.Add(FBoneTransform(Upper, U));
		Out.Add(FBoneTransform(Lower, L));
		Out.Add(FBoneTransform(Hand, H));
	};
	TArray<FBoneTransform> Right3, Left3;
	SolveArm(UpperR, LowerR, HandR, TargetR, 1.0f, Right3);
	SolveArm(UpperL, LowerL, HandL, TargetL, -1.0f, Left3);
	CS.SafeSetCSBoneTransforms(Right3);
	CS.SafeSetCSBoneTransforms(Left3);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
	// 켜고 끌 때는 본 회전끼리 섞는다 (손 목표를 섞으면 팔꿈치 방향이 바뀌며 팔이 튄다)
	if (ADSLockAlpha < 1.0f)
		for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL })
		{
			FTransform& Bone = Output.Pose[I];
			Bone.SetRotation(FQuat::Slerp(Original[I].GetRotation(), Bone.GetRotation(), ADSLockAlpha).GetNormalized());
			Bone.SetTranslation(Original[I].GetTranslation());
		}
}
