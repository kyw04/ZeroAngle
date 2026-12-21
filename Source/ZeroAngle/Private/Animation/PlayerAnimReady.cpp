// Fill out your copyright notice in the Description page of Project Settings.
// 하이 레디(조준하지 않을 때 총을 세운 자세)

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

static TAutoConsoleVariable<int32> CVarHighReady(TEXT("za.HighReady"), 1, TEXT("조준하지 않을 때 하이 레디 자세. 0이면 끈다."));
static TAutoConsoleVariable<float> CVarReadyExtendTime(TEXT("za.ReadyExtendTime"), 0.18f, TEXT("하이 레디에서 조준 자세로 팔을 뻗는 시간(초)"));
TAutoConsoleVariable<float> CVarReadyFwd(TEXT("za.ReadyFwd"), 30.0f, TEXT("하이 레디 총구 위치: 가슴에서 앞(cm). 너무 작으면 총을 잡은 왼팔이 가슴을 파고든다"));
TAutoConsoleVariable<float> CVarReadyRight(TEXT("za.ReadyRight"), 12.0f, TEXT("하이 레디 총구 위치: 가슴에서 오른쪽(cm)"));
TAutoConsoleVariable<float> CVarReadyUp(TEXT("za.ReadyUp"), 25.0f, TEXT("하이 레디 총구 위치: 가슴에서 위(cm)"));
TAutoConsoleVariable<float> CVarReadyPitch(TEXT("za.ReadyPitch"), 80.0f, TEXT("하이 레디 총구 각도: 수평에서 위로(도, 90=수직)"));
TAutoConsoleVariable<float> CVarReadyYaw(TEXT("za.ReadyYaw"), 0.0f, TEXT("하이 레디 총구 좌우 각도(도)"));
TAutoConsoleVariable<float> CVarReadyRoll(TEXT("za.ReadyRoll"), 0.0f, TEXT("하이 레디 총 롤(도)"));
TAutoConsoleVariable<float> CVarReadyPoleOut(TEXT("za.ReadyPoleOut"), 30.0f, TEXT("하이 레디 팔꿈치 방향: 어깨에서 바깥(cm)"));
static TAutoConsoleVariable<float> CVarReadyFollowChest(TEXT("za.ReadyFollowChest"), 0.6f, TEXT("하이 레디 손 위치가 상체(가슴) 기울기를 따라가는 정도. 0=몸 정면 방향만, 1=가슴 본을 그대로"));
static TAutoConsoleVariable<float> CVarReadyWallMargin(TEXT("za.ReadyWallMargin"), 10.0f, TEXT("벽 앞 하이 레디: 총구와 벽 사이 여유(cm, 손·총 두께)"));
TAutoConsoleVariable<float> CVarReadyWallMinFwd(TEXT("za.ReadyWallMinFwd"), 18.0f, TEXT("벽 앞 하이 레디: 총을 당길 수 있는 최소 앞 거리(cm). 더 당기면 왼팔이 가슴을 파고든다"));
static TAutoConsoleVariable<float> CVarReadyWallReturnSpeed(TEXT("za.ReadyWallReturnSpeed"), 150.0f, TEXT("벽에서 멀어질 때 하이 레디 총이 원래 자리로 돌아가는 속도(cm/s)"));
TAutoConsoleVariable<float> CVarReadyPoleDown(TEXT("za.ReadyPoleDown"), 40.0f, TEXT("하이 레디 팔꿈치 방향: 어깨에서 아래(cm)"));

// ---- 하이 레디와 팔 뻗기 ----
// 엄폐 컴포넌트가 PlaySlotAnimationAsDynamicMontage로 튼 전환 클립(A_Cover_<높이>_<종류>[_Mirror])인지
static bool IsCoverTransitionMontage(const UAnimMontage* Montage)
{
	if (!Montage || Montage->SlotAnimTracks.Num() == 0 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() == 0)
		return false;
	const UAnimSequenceBase* Anim = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference();
	if (!Anim)
		return false;
	const FString Name = Anim->GetName();
	// 조준 후 돌아오기(제자리 180도 돌기)도 엄폐 컴포넌트가 트는 전환 클립이다
	if (Name.Contains(TEXT("_Turn_180_")))
		return true;
	return Name.StartsWith(TEXT("A_Cover_")) && (Name.Contains(TEXT("_Enter")) || Name.Contains(TEXT("_Exit")) || Name.Contains(TEXT("_Turn")) || Name.Contains(TEXT("_ToCover")));
}

void UPlayerAnim::UpdateReadyPose(float DeltaSeconds)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(Character);
	const UShooterWeaponComponent* WeaponComp = Player ? Player->GetWeaponComp() : nullptr;
	const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();

	// 장전·교체 몽타주 중엔 그 동작이 보이도록 하이 레디를 그만큼 푼다.
	// 빠져나가는(blend out) 중인 몽타주도 무게를 센다. 사격 반동 몽타주는 팔을 다 뻗은 뒤에만 나오므로 빼고 센다.
	// 장전 몽타주도 뺀다: 장전은 하이 레디를 풀지 않고 팔을 뻗어서(ExtendAlpha) 한다.
	const UWeaponData* Data = Weapon ? Weapon->GetData() : nullptr;
	float MontageWeight = 0.0f;
	for (const FAnimMontageInstance* Instance : MontageInstances)
	{
		if (!Instance || !Instance->Montage)
			continue;
		if (Data && (Instance->Montage == Data->FireMontage || Instance->Montage == Data->CrouchFireMontage || Instance->Montage == Data->ReloadMontage))
			continue;
		// 엄폐 전환 클립(붙기·떼기·좌우 전환·건너가기) 중에도 손은 하이 레디로 든다
		if (IsCoverTransitionMontage(Instance->Montage))
			continue;
		MontageWeight = FMath::Max(MontageWeight, Instance->GetWeight());
	}
	const bool bHasGun = Weapon && Mesh && Player && !WeaponComp->IsSwitching();
	const float ReadyTarget = (CVarHighReady.GetValueOnGameThread() != 0 && bHasGun) ? 1.0f - MontageWeight : 0.0f;
	// 몽타주가 들어올 땐 그 섞임을 그대로 따르고, 하이 레디로 돌아올 땐 몽타주가 한 번에 끝나도 천천히(0.2초) 돌아온다
	ReadyAlpha = ReadyTarget < ReadyAlpha ? ReadyTarget : FMath::FInterpConstantTo(ReadyAlpha, ReadyTarget, DeltaSeconds, 1.0f / 0.2f);

	// 조준하거나 장전할 때 팔을 뻗는다 (장전 몽타주가 빠져나가는 동안에도 뻗은 채로 둔다)
	bool bReloadPose = WeaponComp && WeaponComp->IsReloading();
	if (Data && Data->ReloadMontage)
		for (const FAnimMontageInstance* Instance : MontageInstances)
			if (Instance && Instance->Montage == Data->ReloadMontage && Instance->GetWeight() > 0.05f)
				bReloadPose = true;
	ExtendTarget = (bIsAiming || bReloadPose) ? AllowedExtend : 0.0f;
	ExtendAlpha = FReadyPoseMath::StepExtend(ExtendAlpha, ExtendTarget, DeltaSeconds, CVarReadyExtendTime.GetValueOnGameThread());

	bReadyMuzzleValid = false;
	const float ReadyFwd = CVarReadyFwd.GetValueOnGameThread();
	if (!bHasGun)
	{
		ReadyFwdNow = ReadyFwd;
		return;
	}
	{
		// 벽 앞에선 하이 레디 총을 몸 쪽으로 당긴다: 가슴에서 몸 정면(수평)으로 벽까지 잰다
		const float Margin = CVarReadyWallMargin.GetValueOnGameThread();
		const FVector ChestLoc = Mesh->GetSocketLocation(TEXT("spine_05"));
		const FVector BodyFwd = Player->GetActorForwardVector().GetSafeNormal2D();
		FCollisionQueryParams WallParams(SCENE_QUERY_STAT(ReadyPullWall), false, Player);
		WallParams.AddIgnoredActor(Weapon);
		FHitResult WallHit;
		const bool bFrontWall = GetWorld()->SweepSingleByChannel(WallHit, ChestLoc, ChestLoc + BodyFwd * (ReadyFwd + Margin + 5.0f), FQuat::Identity,
			ECC_Visibility, FCollisionShape::MakeSphere(5.0f), WallParams);
		const float Target = FReadyPoseMath::WallPullFwd(bFrontWall ? WallHit.Distance : -1.0f, ReadyFwd, CVarReadyWallMinFwd.GetValueOnGameThread(), Margin);
		// 당길 땐 바로(벽을 뚫지 않게), 돌아올 땐 천천히
		ReadyFwdNow = Target <= ReadyFwdNow ? Target : FMath::FInterpConstantTo(ReadyFwdNow, Target, DeltaSeconds, CVarReadyWallReturnSpeed.GetValueOnGameThread());
	}
	const int32 HandIndex = Mesh->GetBoneIndex(TEXT("hand_r"));
	if (HandIndex == INDEX_NONE)
		return;
	// 총구의 손 기준 변환 (조준 중이 아니어도 하이 레디 손 목표를 구하려면 필요하다)
	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	MuzzleInHand = Muzzle.GetRelativeTransform(Mesh->GetBoneTransform(HandIndex));
	bReadyMuzzleValid = true;

	// 조준 방향으로 잰 총구 거리 (쇄골 기준). 벽 앞 뻗기 허용량 계산에 쓴다.
	const FVector Clavicle = Mesh->GetSocketLocation(TEXT("clavicle_r"));
	FVector AimViewLoc, CamDir;
	Player->GetAimView(AimViewLoc, CamDir);
	const float MuzzleDist = FVector::DotProduct(Muzzle.GetLocation() - Clavicle, CamDir);
	if (ExtendAlpha < 0.05f && ExtendTarget <= 0.0f)
		ReadyMuzzleDist = MuzzleDist;
	else if (ExtendAlpha > 0.98f && AllowedExtend >= 1.0f)
		AimMuzzleDist = MuzzleDist;

	// 조준 방향 앞 벽: 쇄골에서 다 뻗은 총구보다 조금 더 멀리까지 반지름 5cm 구로 훑는다.
	// 구가 벽에 닿은 거리 = 총구 중심이 벽에서 5cm 떨어지는 거리. 덜 뻗은 총구는 곡선으로 움직여 조금 더 나가므로 3cm를 더 둔다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ReadyWall), false, Player);
	Params.AddIgnoredActor(Weapon);
	FHitResult Hit;
	const float TraceLen = AimMuzzleDist + 20.0f;
	const bool bWall = GetWorld()->SweepSingleByChannel(Hit, Clavicle, Clavicle + CamDir * TraceLen, FQuat::Identity, ECC_Visibility,
		FCollisionShape::MakeSphere(5.0f), Params);
	AllowedExtend = FReadyPoseMath::AllowedExtend(bWall ? Hit.Distance : -1.0f, ReadyMuzzleDist, AimMuzzleDist, 3.0f);
	DebugMuzzleWallDist = bWall ? Hit.Distance - MuzzleDist : -1.0f;

	// 디버그 값
	DebugReadyHandInShoulder = Mesh->GetSocketTransform(TEXT("upperarm_r")).InverseTransformPosition(Mesh->GetSocketLocation(TEXT("hand_r")));
	DebugMuzzlePitch = Muzzle.GetUnitAxis(EAxis::X).Rotation().Pitch;
	const FVector Head = Mesh->GetSocketLocation(TEXT("head"));
	DebugHandHeadDist = FMath::Min3(FVector::Dist(Head, Muzzle.GetLocation()), FVector::Dist(Head, Mesh->GetSocketLocation(TEXT("hand_r"))),
		FVector::Dist(Head, Mesh->GetSocketLocation(TEXT("hand_l"))));
}

bool UPlayerAnim::IsArmExtended() const
{
	if (ReadyAlpha <= 0.0f)
		return true;
	return FReadyPoseMath::IsExtended(ExtendAlpha, ExtendTarget);
}

// 양손 파지: 왼손(hand_l)의 오른손(hand_r) 기준 변환. 평소 권총 클립에서 잰 값 (za.LogGrip)
const FTransform& GripLeftInRight()
{
	static const FTransform Grip(FQuat(0.2372, -0.8891, 0.3903, -0.0310).GetNormalized(), FVector(-0.17, 8.27, -4.60));
	return Grip;
}

static TAutoConsoleVariable<float> CVarReadyClavicleRef(TEXT("za.ReadyClavicleRef"), 1.0f,
	TEXT("엄폐 중 하이 레디일 때 쇄골을 기본 자세 쪽으로 돌리는 정도(0~1). 0이면 끈다"));

void FPlayerAnimProxy::ApplyReadyPose(FPoseContext& Output)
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
	const FCompactPoseBoneIndex Chest = ToCompact(TEXT("spine_05")), ClavL = ToCompact(TEXT("clavicle_l")), ClavR = ToCompact(TEXT("clavicle_r"));
	const FCompactPoseBoneIndex Spine3 = ToCompact(TEXT("spine_03")), Neck = ToCompact(TEXT("neck_01"));
	for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL, Chest, ClavL, ClavR, Spine3, Neck })
		if (I == INDEX_NONE)
			return;

	// 엄폐 중엔 쇄골을 기본 자세 쪽으로 돌린다. 한 손으로 총을 든 엄폐 클립을 좌우 반전하면 왼쪽 쇄골이 총 든 팔 자세(앞으로 나옴)를 받아
	// 왼팔 위쪽이 가슴 앞을 가로지르며 파고든다.
	const float ClavicleRef = !bReadyInCover ? 0.0f : FMath::Clamp(CVarReadyClavicleRef.GetValueOnAnyThread(), 0.0f, 1.0f) * ReadyAlpha * (1.0f - ExtendAlpha);
	if (ClavicleRef > 0.0f)
		for (const FCompactPoseBoneIndex I : { ClavL, ClavR })
			Output.Pose[I].SetRotation(FQuat::Slerp(Output.Pose[I].GetRotation(), Bones.GetRefPoseTransform(I).GetRotation(), ClavicleRef).GetNormalized());

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	const FTransform HandRNow = CS.GetComponentSpaceTransform(HandR);

	// 몸 기준 프레임: 가슴 위치, 어깨선으로 정한 정면(Yaw만)
	const FVector ShoulderLine = CS.GetComponentSpaceTransform(ClavR).GetLocation() - CS.GetComponentSpaceTransform(ClavL).GetLocation();
	const FVector Right = FVector(ShoulderLine.X, ShoulderLine.Y, 0.0).GetSafeNormal();
	const FVector Forward = FVector::CrossProduct(Right, FVector::UpVector);
	const FQuat YawOnly = FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat();
	// 가슴 프레임: 위 = 척추(spine_03→neck_01), 오른쪽 = 어깨선. 숙이거나 기울면 같이 기운다.
	const FVector ChestUp = (CS.GetComponentSpaceTransform(Neck).GetLocation() - CS.GetComponentSpaceTransform(Spine3).GetLocation()).GetSafeNormal();
	const FVector ChestForward = FVector::CrossProduct(ShoulderLine.GetSafeNormal(), ChestUp).GetSafeNormal();
	const FQuat ChestRot = FRotationMatrix::MakeFromXZ(ChestForward, ChestUp).ToQuat();
	const float Follow = FMath::Clamp(CVarReadyFollowChest.GetValueOnAnyThread(), 0.0f, 1.0f);
	const FTransform BodyFrame(FQuat::Slerp(YawOnly, ChestRot, Follow), CS.GetComponentSpaceTransform(Chest).GetLocation());

	// 팔을 하이 레디 자세로 다 풀어 둔 뒤(IK), 원래 자세와 본 회전끼리 섞는다(W).
	// 손 목표만 섞으면 IK가 켜지고 꺼지는 순간 팔꿈치 방향이 바뀌어 팔이 튄다. 회전으로 섞으면 W=0에서 원래 자세와 똑같다.
	const FTransform Ready = FReadyPoseMath::ReadyHandTarget(BodyFrame, ReadyOffset, ReadyMuzzleRot, MuzzleInHand);
	const float W = ReadyAlpha * (1.0f - ExtendAlpha);
	const FTransform TargetR = Ready;
	// 왼손은 오른손 기준 양손 파지 위치에 둔다. 클립의 왼손을 그대로 따르면 한 손으로 드는 클립(엄폐 클립)에서 왼손이 총에서 떨어진다.
	const FTransform TargetL = GripLeftInRight() * TargetR;
	const FCompactPose Original(Output.Pose);

	auto SolveArm = [&](FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Lower, FCompactPoseBoneIndex Hand, const FTransform& Target, float Side, TArray<FBoneTransform>& Out)
	{
		FTransform U = CS.GetComponentSpaceTransform(Upper);
		FTransform L = CS.GetComponentSpaceTransform(Lower);
		FTransform H = CS.GetComponentSpaceTransform(Hand);
		const FVector Pole = U.GetLocation() + BodyFrame.TransformVectorNoScale(FVector(0.0, Side * ReadyPoleOut, -ReadyPoleDown));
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
	for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL })
	{
		FTransform& Bone = Output.Pose[I];
		Bone.SetRotation(FQuat::Slerp(Original[I].GetRotation(), Bone.GetRotation(), W).GetNormalized());
		Bone.SetTranslation(Original[I].GetTranslation());
	}
}
