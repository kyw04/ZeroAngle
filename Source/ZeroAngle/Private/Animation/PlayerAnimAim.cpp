// Fill out your copyright notice in the Description page of Project Settings.
// 조준 척추·상체 잠금: 게임 스레드 목표 계산과 프록시의 척추·머리 풀이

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

static TAutoConsoleVariable<float> CVarAimDepthSmooth(
	TEXT("za.AimDepthSmooth"),
	10.0f,
	TEXT("총이 겨누는 조준점 거리 변화를 부드럽게 따라가는 속도(1/초). 클수록 빨리 바뀐다."));

void UPlayerAnim::UpdateAimSpine(float DeltaSeconds)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(Character);
	const UShooterWeaponComponent* WeaponComp = Player ? Player->GetWeaponComp() : nullptr;
	const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const bool bActive = bIsAiming && Weapon && Mesh && Player && !WeaponComp->IsSwitching();

	// 지향 사격으로 자세를 잡을 땐 상체가 한 번에 휙 돌지 않도록 일정한 속도로 올린다(za.HipAimBlendRate, 1/초)
	if (bActive && bHipAimAligning)
		AimSpineAlpha = FMath::FInterpConstantTo(AimSpineAlpha, 1.0f, DeltaSeconds, CVarHipAimBlendRate.GetValueOnGameThread());
	else
		// 일정 속도로 바꾸고 프록시에서 SmoothStep을 건다. 지수 보간(FInterpTo)은 첫 프레임에 가장 크게 움직여
		// 이동하다 견착하면 손·총이 한 프레임에 20cm 넘게 튄다.
		AimSpineAlpha = FMath::FInterpConstantTo(AimSpineAlpha, bActive ? 1.0f : 0.0f, DeltaSeconds,
			1.0f / FMath::Max(0.01f, CVarAimBlendTime.GetValueOnGameThread()));
	// 척추 보정은 프록시(FPlayerAnimProxy)가 같은 프레임 자세로 직접 건다. 그래프의 Modify Bone 노드엔 0을 넘긴다.
	AimSpineRotation = FRotator::ZeroRotator;
	if (!bActive || !bHipAimAligning)
		bHipAimYawValid = false;
	if (!bActive)
	{
		if (AimSpineAlpha < 0.01f)
			AimSpineAlpha = 0.0f;
		// 풀리는 동안엔 마지막 조준점을 그대로 쓴다 (Alpha만 줄어든다)
		bAimSolveActive = AimSpineAlpha > 0.0f;
		return;
	}

	// 조준점: 카메라에서 정면으로 쏜 트레이스가 닿는 곳 (사격 판정과 같은 기준)
	FVector CamLoc, CamDir;
	Player->GetAimView(CamLoc, CamDir);
	const float Range = Weapon->GetData() ? Weapon->GetData()->Range : 10000.0f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AimSpine), false, Player);
	Params.AddIgnoredActor(Weapon);
	FHitResult Hit;
	FVector AimPoint = CamLoc + CamDir * Range;
	if (GetWorld()->LineTraceSingleByChannel(Hit, CamLoc, AimPoint, ECC_Visibility, Params))
		AimPoint = Hit.ImpactPoint;

	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	const FVector MuzzleLoc = Muzzle.GetLocation();
	// 벽에 붙어 조준점이 너무 가까우면 상체가 크게 꺾이므로 카메라 정면으로 일정 거리 밀어 둔다
	const float MinFromCamera = FVector::Dist(CamLoc, MuzzleLoc) + AimMinDistance;
	if (FVector::Dist(CamLoc, AimPoint) < MinFromCamera)
		AimPoint = CamLoc + CamDir * MinFromCamera;

	// 컴포넌트 공간에서 총구 방향(지난 포즈)과 원하는 방향을 비교한다
	const FQuat CompQuat = Mesh->GetComponentQuat();
	const FVector Barrel = CompQuat.UnrotateVector(Muzzle.GetUnitAxis(EAxis::X));
	const FVector Desired = CompQuat.UnrotateVector((AimPoint - MuzzleLoc).GetSafeNormal());
	const float YawError = FMath::FindDeltaAngleDegrees(
		FMath::RadiansToDegrees(FMath::Atan2(Barrel.Y, Barrel.X)),
		FMath::RadiansToDegrees(FMath::Atan2(Desired.Y, Desired.X)));
	const float PitchError = FMath::RadiansToDegrees(
		FMath::Asin(FMath::Clamp(Desired.Z, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Barrel.Z, -1.0, 1.0)));
	DebugAimError = FVector2D(YawError, PitchError);

	// 프록시로 넘길 값: 조준점, 총구의 손 기준 위치, 척추 본 로컬 축
	const int32 HandIndex = Mesh->GetBoneIndex(FName(TEXT("hand_r")));
	const int32 RefIndex = Mesh->GetBoneIndex(FName(TEXT("spine_03")));
	if (HandIndex == INDEX_NONE || RefIndex == INDEX_NONE || !Mesh->GetSkinnedAsset())
	{
		bAimSolveActive = false;
		return;
	}
	// 조준점 거리는 부드럽게 바꾼다. 화면 가운데가 가까운 물체 모서리를 넘어 먼 곳으로 가면 조준점이 한 번에 멀어지고,
	// 총구와 카메라 위치가 달라 총이 한 프레임에 몇 도씩 튄다. (탄 판정은 카메라에서 하므로 명중엔 영향 없다)
	// 화면을 크게 돌렸으면(이전 조준점이 카메라 정면에서 10° 넘게 벗어남) 이전 거리는 의미가 없으니 바로 맞춘다
	const bool bViewJumped = FVector::DotProduct((AimPointWorld - CamLoc).GetSafeNormal(), CamDir) < FMath::Cos(FMath::DegreesToRadians(10.0f));
	if (bAimSolveActive && !bViewJumped)
	{
		const float PrevDist = FMath::Max(1.0f, float(FVector::Dist(CamLoc, AimPointWorld)));
		const float NewDist = FMath::Max(1.0f, float(FVector::Dist(CamLoc, AimPoint)));
		const float LogDist = FMath::Lerp(FMath::Loge(PrevDist), FMath::Loge(NewDist), 1.0f - FMath::Exp(-CVarAimDepthSmooth.GetValueOnGameThread() * DeltaSeconds));
		AimPoint = CamLoc + CamDir * FMath::Max(FMath::Exp(LogDist), MinFromCamera);
	}
	// 지향 사격: 총이 겨누는 방향을 지금 총열 방향에서 카메라 조준점 쪽으로 일정 속도(za.HipAimTurnSpeed)로 돌린다.
	// 바로 조준점에 고정하면 상체가 한 프레임에 크게 돌아 순간이동처럼 보인다. 첫 발은 총열이 진짜 조준점에 맞을 때 나간다(DebugAimError).
	if (bHipAimAligning)
	{
		const FVector Pivot = Player->GetActorLocation();
		const float TargetYaw = (AimPoint - Pivot).Rotation().Yaw;
		if (!bHipAimYawValid)
		{
			HipAimYaw = AimSpineAlpha < 0.9f ? Muzzle.Rotator().Yaw : TargetYaw;
			bHipAimYawValid = true;
		}
		const float MaxStep = CVarHipAimTurnSpeed.GetValueOnGameThread() * DeltaSeconds;
		HipAimYaw = FRotator::NormalizeAxis(HipAimYaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(HipAimYaw, TargetYaw), -MaxStep, MaxStep));
		AimPoint = Pivot + FRotator(0.0f, FMath::FindDeltaAngleDegrees(TargetYaw, HipAimYaw), 0.0f).RotateVector(AimPoint - Pivot);
	}
	AimPointWorld = AimPoint;
	MuzzleInHand = Muzzle.GetRelativeTransform(Mesh->GetBoneTransform(HandIndex));
	MuzzleInHand.SetScale3D(FVector::OneVector);

	// 숙이기/젖히기는 척추 본의 '옆' 축(본 공간), 좌우는 척추 길이 방향 축(몸통 비틀기)으로 돌린다.
	// 컴포넌트 공간의 고정 축으로 걸면 상체가 비틀려 있을 때 축이 비스듬해져 허리가 옆으로 꺾인다.
	const FTransform RefTM = FAnimationRuntime::GetComponentSpaceTransformRefPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), RefIndex);
	const FVector CompForward = CompQuat.UnrotateVector(Player->GetActorForwardVector()).GetSafeNormal2D();
	const FVector Local = RefTM.GetRotation().UnrotateVector(FVector::CrossProduct(CompForward, FVector::UpVector));
	const FVector LocalUp = RefTM.GetRotation().UnrotateVector(FVector::UpVector);
	const auto SnapAxis = [](const FVector& V)
	{
		const FVector A = V.GetAbs();
		if (A.X >= A.Y && A.X >= A.Z)	return FVector(FMath::Sign(V.X), 0, 0);
		if (A.Y >= A.Z)					return FVector(0, FMath::Sign(V.Y), 0);
		return FVector(0, 0, FMath::Sign(V.Z));
	};
	AimLateralAxis = SnapAxis(Local);
	AimTwistAxis = SnapAxis(LocalUp);
	bAimSolveActive = true;
}

static TAutoConsoleVariable<int32> CVarAimUpperBodyLock(
	TEXT("za.AimUpperBodyLock"),
	1,
	TEXT("1이면 견착 중 상체를 하체 클립 대신 조준 대기 자세로 둔다(하체 돌기 스텝이 상체를 흔들지 않음). 0이면 끈다."));

void UPlayerAnim::UpdateUpperBodyLock(float DeltaSeconds)
{
	// 장전·발사 등 몽타주가 재생되는 동안엔 그 상체 동작이 보이도록 고정을 그만큼 푼다
	float MontageWeight = 0.0f;
	for (const FAnimMontageInstance* Instance : MontageInstances)
		if (Instance && Instance->IsActive())
			MontageWeight = FMath::Max(MontageWeight, Instance->GetWeight());
	const bool bWant = CVarAimUpperBodyLock.GetValueOnGameThread() != 0 && bIsAiming && bAimSolveActive;
	const float Target = bWant ? 1.0f - MontageWeight : 0.0f;
	UpperBodyAlpha = FMath::FInterpConstantTo(UpperBodyAlpha, Target, DeltaSeconds,
		1.0f / FMath::Max(0.01f, CVarAimBlendTime.GetValueOnGameThread()));
	if (UpperBodyAlpha < 0.01f && Target <= 0.0f)
		UpperBodyAlpha = 0.0f;
	if (const UAnimSequenceBase* Pose = bIsCrouching ? UpperPoseCrouch : UpperPoseStand)
	{
		const float Length = Pose->GetPlayLength();
		UpperPoseTime = Length > 0.0f ? FMath::Fmod(UpperPoseTime + DeltaSeconds, Length) : 0.0f;
	}
}

static TAutoConsoleVariable<int32> CVarAimYawAxisMode(
	TEXT("za.AimYawAxisMode"),
	2,
	TEXT("척추 좌우 보정 축. 0=수직축, 1=상체 축(골반→목), 2=앉았을 때만 상체 축. 서 있을 땐 수직축이, 앉아서(상체를 많이 숙임)는 상체 축이 허리가 덜 옆으로 꺾인다."));
static TAutoConsoleVariable<int32> CVarAimPitchAxisMode(
	TEXT("za.AimPitchAxisMode"),
	2,
	TEXT("척추 숙이기/젖히기 축. 0=척추 본 옆축(몸통이 비틀리면 옆으로 숙여짐), 1=하체(루트) 기준 옆축, 2=총열 방향에 수직인 수평축."));
static TAutoConsoleVariable<int32> CVarAimSolvePasses(
	TEXT("za.AimSolvePasses"),
	3,
	TEXT("같은 프레임 척추 보정 반복 횟수. 척추 본마다 남은 오차를 다시 재서 나눠 돌린다."));

void FPlayerAnimProxy::ApplyUpperBodyPose(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 MeshIndex = Bones.GetReferenceSkeleton().FindBoneIndex(TEXT("spine_02"));
	if (MeshIndex == INDEX_NONE)
		return;
	const FCompactPoseBoneIndex UpperRoot = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	if (UpperRoot == INDEX_NONE)
		return;

	FCompactPose UpperPose;
	UpperPose.SetBoneContainer(&Bones);
	FBlendedCurve Curve;
	Curve.InitFrom(Output.Curve);
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(UpperPose, Curve, Attributes);
	UpperPoseAnim->GetAnimationPose(PoseData, FAnimExtractContext(double(UpperPoseTime), false));

	// spine_02와 그 자식(가슴·팔·머리) 로컬 회전만 바꾼다. 위치는 원래 포즈 그대로 둔다(본 길이 유지).
	// 컴팩트 포즈는 부모가 자식보다 앞에 있으므로 한 번 훑으며 상체 여부를 물려준다.
	TArray<bool, TInlineAllocator<128>> bUpper;
	bUpper.SetNumZeroed(Output.Pose.GetNumBones());
	for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index);
		bUpper[Index.GetInt()] = Index == UpperRoot || (Parent != INDEX_NONE && bUpper[Parent.GetInt()]);
		if (!bUpper[Index.GetInt()])
			continue;
		FTransform& Bone = Output.Pose[Index];
		Bone.SetRotation(FQuat::Slerp(Bone.GetRotation(), UpperPose[Index].GetRotation(), UpperAlpha).GetNormalized());
	}
}

static TAutoConsoleVariable<float> CVarAimHeadFollow(
	TEXT("za.AimHeadFollow"),
	1.0f,
	TEXT("조준 중 머리(얼굴 정면)가 조준점을 보게 하는 정도(0~1). 0이면 상체 자세 그대로 둔다."));
static TAutoConsoleVariable<float> CVarAimHeadMaxAngle(
	TEXT("za.AimHeadMaxAngle"),
	45.0f,
	TEXT("머리를 조준점 쪽으로 돌리는 최대 각도(도)."));
static TAutoConsoleVariable<float> CVarAimHeadPitchOffset(
	TEXT("za.AimHeadPitchOffset"),
	-10.0f,
	TEXT("머리가 조준점보다 아래를 보는 각도(도, 음수=아래)."));

// 척추 보정 뒤 목·머리를 돌려 얼굴 정면이 조준점을 보게 한다. 앉아서 숙여 쏘면 상체 자세의 머리가 조준보다 위를 본다.
// 얼굴 정면 = 참조 자세에서 캐릭터 앞(+Y)을 보던 머리 축.
void AimHeadAtPoint(FCompactPose& Pose, const FVector& AimCS, float Alpha)
{
	const float Follow = FMath::Clamp(CVarAimHeadFollow.GetValueOnAnyThread(), 0.0f, 1.0f) * Alpha;
	if (Follow <= 0.0f)
		return;
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const int32 HeadMesh = RefSkel.FindBoneIndex(TEXT("head"));
	const int32 NeckMesh = RefSkel.FindBoneIndex(TEXT("neck_01"));
	if (HeadMesh == INDEX_NONE || NeckMesh == INDEX_NONE)
		return;
	const FCompactPoseBoneIndex Head = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(HeadMesh));
	const FCompactPoseBoneIndex Neck = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(NeckMesh));
	if (Head == INDEX_NONE || Neck == INDEX_NONE)
		return;
	const FVector LocalFwd = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkel, HeadMesh).GetRotation().UnrotateVector(FVector(0, 1, 0));
	const float MaxAngle = FMath::DegreesToRadians(CVarAimHeadMaxAngle.GetValueOnAnyThread());

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Pose);
	// 목이 40%, 머리가 남은 만큼을 맡는다
	const FCompactPoseBoneIndex Chain[2] = { Neck, Head };
	const float Shares[2] = { 0.4f, 1.0f };
	for (int32 i = 0; i < 2; ++i)
	{
		const FTransform HeadCS = CSPose.GetComponentSpaceTransform(Head);
		const FVector Fwd = HeadCS.GetRotation().RotateVector(LocalFwd).GetSafeNormal();
		// 조준점보다 조금 아래를 본다(가늠자를 내려다보는 자세). 정확히 조준점을 보면 고개를 든 것처럼 보인다.
		FRotator WantRot = (AimCS - HeadCS.GetLocation()).Rotation();
		WantRot.Pitch += CVarAimHeadPitchOffset.GetValueOnAnyThread();
		const FVector Want = WantRot.Vector();
		FQuat Delta = FQuat::FindBetweenNormals(Fwd, Want);
		FVector Axis; float Angle;
		Delta.ToAxisAndAngle(Axis, Angle);
		Angle = FMath::Min(Angle, MaxAngle) * Shares[i] * Follow;
		if (Angle < 1.e-4f)
			continue;
		Delta = FQuat(Axis, Angle);
		FTransform BoneCS = CSPose.GetComponentSpaceTransform(Chain[i]);
		BoneCS.SetRotation((Delta * BoneCS.GetRotation()).GetNormalized());
		TArray<FBoneTransform> One;
		One.Emplace(Chain[i], BoneCS);
		CSPose.SafeSetCSBoneTransforms(One);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CSPose), Pose);
}

void FPlayerAnimProxy::SolveAimSpine(FPoseContext& Output)
{
	static const FName SpineNames[] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") };
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](FName Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex Hand = ToCompact(TEXT("hand_r"));
	if (Hand == INDEX_NONE)
		return;
	// 위쪽 척추가 더 많이 맡는다. 고르게 나누면 허리(spine_01)가 크게 비틀려 몸이 허리에서 옆으로 꺾여 보인다.
	static const float SpineWeights[] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
	TArray<FCompactPoseBoneIndex, TInlineAllocator<5>> Spine;
	TArray<float, TInlineAllocator<5>> Weights;
	for (int32 i = 5 - NumBones; i < 5; ++i)
	{
		const FCompactPoseBoneIndex Index = ToCompact(SpineNames[i]);
		if (Index != INDEX_NONE)
		{
			Spine.Add(Index);
			Weights.Add(SpineWeights[i]);
		}
	}
	if (Spine.Num() == 0)
		return;

	// 끝까지 맞춘 자세를 구한 뒤 척추 로컬 회전을 원래 자세와 AimAlpha로 한 번만 섞는다.
	// 반복마다 AimAlpha를 곱하면 (1-(1-a)^반복)처럼 커져 켜지는 첫 프레임에 상체가 크게 튄다.
	TArray<FQuat, TInlineAllocator<5>> Original;
	for (const FCompactPoseBoneIndex Index : Spine)
		Original.Add(Output.Pose[Index].GetRotation());

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);
	// 좌우 보정 축: 상체 축(골반→목). 수직축으로 돌리면 앞으로 숙인 상체(특히 앉은 자세)가 골반 위에서 옆으로 휘어
	// 허리가 옆으로 꺾여 보인다. 상체 축으로 돌리면 목이 골반 위 제자리에서 몸통만 돈다.
	FVector YawAxis = FVector::UpVector;
	{
		const FCompactPoseBoneIndex Pelvis = ToCompact(TEXT("pelvis"));
		const FCompactPoseBoneIndex Neck = ToCompact(TEXT("neck_01"));
		const int32 YawMode = CVarAimYawAxisMode.GetValueOnAnyThread();
		if ((YawMode == 1 || (YawMode == 2 && bCrouching)) && Pelvis != INDEX_NONE && Neck != INDEX_NONE)
		{
			const FVector Torso = CSPose.GetComponentSpaceTransform(Neck).GetLocation() - CSPose.GetComponentSpaceTransform(Pelvis).GetLocation();
			if (Torso.Z > 1.0f)
				YawAxis = Torso.GetSafeNormal();
		}
	}
	// 숙이기/젖히기 축: 하체(루트 본) 기준 옆축(컴포넌트 공간). 비틀린 몸통의 옆축으로 숙이면 다리 기준으로는 옆으로 숙여
	// 허리가 옆으로 꺾인다(앉은 자세처럼 많이 숙일수록 심하다).
	FVector PitchAxisCS = FVector::ZeroVector;
	if (CVarAimPitchAxisMode.GetValueOnAnyThread() == 1)
	{
		const FVector RootFwd = CSPose.GetComponentSpaceTransform(FCompactPoseBoneIndex(0)).GetRotation().RotateVector(FVector(0, 1, 0)).GetSafeNormal2D();
		PitchAxisCS = FVector::CrossProduct(RootFwd, FVector::UpVector).GetSafeNormal();
	}
	const FVector AimCS = GetComponentTransform().InverseTransformPosition(AimPointWorld);

	// 총열(이번 프레임 자세)과 조준점 방향의 차이 (Yaw, Pitch, 도)
	const auto MeasureError = [&](float& OutCosPitch)
	{
		const FTransform MuzzleCS = MuzzleInHand * CSPose.GetComponentSpaceTransform(Hand);
		const FVector Barrel = MuzzleCS.GetUnitAxis(EAxis::X);
		const FVector Desired = (AimCS - MuzzleCS.GetLocation()).GetSafeNormal();
		OutCosPitch = FMath::Max(0.25f, FMath::Sqrt(FMath::Max(0.0, 1.0 - Desired.Z * Desired.Z)));
		return FVector2D(
			FMath::FindDeltaAngleDegrees(FMath::RadiansToDegrees(FMath::Atan2(Barrel.Y, Barrel.X)), FMath::RadiansToDegrees(FMath::Atan2(Desired.Y, Desired.X))),
			FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Desired.Z, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Barrel.Z, -1.0, 1.0))));
	};

	float CosPitch = 1.0f;
	SolvedError = MeasureError(CosPitch);
	FVector2D Total = FVector2D::ZeroVector;
	const int32 Passes = FMath::Clamp(CVarAimSolvePasses.GetValueOnAnyThread(), 1, 8);
	for (int32 Pass = 0; Pass < Passes; ++Pass)
	{
		for (int32 i = 0; i < Spine.Num(); ++i)
		{
			const FVector2D Err = MeasureError(CosPitch);
			// 남은 오차를 남은 본들의 가중치 비율로 나눠 이 본이 맡는다. 좌우는 수직축으로 돌리므로 돌린 만큼 총열 Yaw가 정확히 바뀐다.
			float RemainingWeight = 0.0f;
			for (int32 j = i; j < Spine.Num(); ++j)
				RemainingWeight += Weights[j];
			const float Share = Weights[i] / RemainingWeight;
			float YawStep = Err.X * Share;
			float PitchStep = Err.Y * Share;
			YawStep = FMath::Clamp(Total.X + YawStep, -MaxYaw, MaxYaw) - Total.X;
			PitchStep = FMath::Clamp(Total.Y + PitchStep, -MaxPitch, MaxPitch) - Total.Y;
			Total += FVector2D(YawStep, PitchStep);
			if (FMath::IsNearlyZero(YawStep, 1.e-3f) && FMath::IsNearlyZero(PitchStep, 1.e-3f))
				continue;
			// 좌우: 컴포넌트 수직축으로 돌린다. 척추 길이 축으로 비틀면 앞으로 기운 조준 자세에선 비튼 만큼 Yaw가 안 바뀌고 몸이 구른다.
			// 숙이기/젖히기: 본의 옆 축(본 공간)으로 건다. 고정 축으로 걸면 상체가 돌아 있을 때 허리가 옆으로 꺾인다.
			FTransform BoneCS = CSPose.GetComponentSpaceTransform(Spine[i]);
			const FQuat YawQuat(YawAxis, FMath::DegreesToRadians(YawStep / FMath::Max(0.5f, float(YawAxis.Z))));
			if (CVarAimPitchAxisMode.GetValueOnAnyThread() == 2)
			{
				// 총열 방향에 수직인 수평축: 숙이면 총열이 위아래로만 움직이고 좌우는 그대로다
				const FVector Heading = (MuzzleInHand * CSPose.GetComponentSpaceTransform(Hand)).GetUnitAxis(EAxis::X).GetSafeNormal2D();
				const FQuat PitchCS(FVector::CrossProduct(Heading, FVector::UpVector).GetSafeNormal(), FMath::DegreesToRadians(PitchStep));
				BoneCS.SetRotation((PitchCS * YawQuat * BoneCS.GetRotation()).GetNormalized());
			}
			else if (!PitchAxisCS.IsZero())
			{
				const FQuat PitchCS(PitchAxisCS, FMath::DegreesToRadians(PitchStep));
				BoneCS.SetRotation((PitchCS * YawQuat * BoneCS.GetRotation()).GetNormalized());
			}
			else
			{
				const FQuat PitchQuat(LateralAxis, FMath::DegreesToRadians(PitchStep));
				BoneCS.SetRotation((YawQuat * BoneCS.GetRotation() * PitchQuat).GetNormalized());
			}
			TArray<FBoneTransform> One;
			One.Emplace(Spine[i], BoneCS);
			CSPose.SafeSetCSBoneTransforms(One);
		}
	}
	SolvedTotal = Total;
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CSPose), Output.Pose);
	if (AimAlpha < 1.0f)
		for (int32 i = 0; i < Spine.Num(); ++i)
			Output.Pose[Spine[i]].SetRotation(FQuat::Slerp(Original[i], Output.Pose[Spine[i]].GetRotation(), AimAlpha).GetNormalized());
}
