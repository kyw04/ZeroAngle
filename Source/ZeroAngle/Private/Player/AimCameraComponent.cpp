#include "Player/AimCameraComponent.h"

#include "Player/PlayerCharacter.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Cover/ShooterCoverComponent.h"
#include "Cover/CoverMath.h"
#include "Components/CapsuleComponent.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"

static TAutoConsoleVariable<int32> CVarCameraOwnCollision(TEXT("za.CameraOwnCollision"), 1,
	TEXT("1이면 카메라 막힘을 직접 재서 부드럽게 당기고 편다(튐 방지). 0이면 스프링암 기본 충돌 검사"));
static TAutoConsoleVariable<float> CVarCameraPullSpeed(TEXT("za.CameraPullSpeed"), 14.f,
	TEXT("카메라가 막혀 당겨질 때 속도(보간). 0이면 한 프레임에 바로 당긴다(문틀·얇은 물체를 지날 때 화면이 튄다)"));
static TAutoConsoleVariable<int32> CVarCameraPivotGuard(TEXT("za.CameraPivotGuard"), 1,
	TEXT("1이면 어깨 오프셋이 벽 너머로 가지 않게 몸 중심에서 먼저 잰다 (벽 뚫림 방지). 0이면 끈다 (떨림 비교용)"));

APlayerCharacter* UAimCameraComponent::PlayerOwner() const
{
	return Cast<APlayerCharacter>(Me);
}

UAimCameraComponent::UAimCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UAimCameraComponent::BeginPlay()
{
	Super::BeginPlay();

	// 지향(기본) 값은 플레이어에 설정된 스프링암·카메라 값을 그대로 쓴다
	if (PlayerOwner() && PlayerOwner()->GetSpringArm() && PlayerOwner()->GetCamera())
	{
		HipArmLength = PlayerOwner()->GetSpringArm()->TargetArmLength;
		DesiredArmLength = HipArmLength;
		bArmCollision = PlayerOwner()->GetSpringArm()->bDoCollisionTest;
		HipOffset = PlayerOwner()->GetSpringArm()->GetRelativeLocation();
		HipFOV = PlayerOwner()->GetCamera()->FieldOfView;
		CurrentOffset = HipOffset;
		bInitialized = true;
		// 캡슐 회전이 정해진 뒤 카메라 축을 옮기고, 그 뒤에 애니메이션이 카메라 위치로 조준점을 잡는다
		if (Me->GetCharacterMovement())
			AddTickPrerequisiteComponent(Me->GetCharacterMovement());
		Me->GetMesh()->AddTickPrerequisiteComponent(this);
		// 엄폐 전환이 끝나며 캡슐 방향을 바꾼 뒤에 축 위치를 잡는다. 먼저 잡으면 그 프레임에 축이 반대쪽 어깨로 가 화면이 튄다.
		if (UShooterCoverComponent* Cover = Me->GetCoverComp())
			AddTickPrerequisiteComponent(Cover);

		USkeletalMeshComponent* Body = Me->GetMesh();
		ShadowMesh = NewObject<UPoseableMeshComponent>(Me, TEXT("ADSShadowMesh"));
		ShadowMesh->SetupAttachment(Body);
		ShadowMesh->SetSkinnedAssetAndUpdate(Body->GetSkinnedAsset());
		ShadowMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ShadowMesh->SetRenderInMainPass(false);
		ShadowMesh->SetRenderInDepthPass(false);
		ShadowMesh->SetCastShadow(true);
		ShadowMesh->SetVisibility(false);
		ShadowMesh->SetComponentTickEnabled(false);
		ShadowMesh->RegisterComponent();
		ShadowPoseHandle = Body->RegisterOnBoneTransformsFinalizedDelegate(
			FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this, &UAimCameraComponent::CopyShadowPose));
	}
}

void UAimCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ShadowPoseHandle.IsValid() && Me && Me->GetMesh())
		Me->GetMesh()->UnregisterOnBoneTransformsFinalizedDelegate(ShadowPoseHandle);
	ShadowPoseHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void UAimCameraComponent::CopyShadowPose()
{
	if (ShadowMesh && ShadowMesh->IsVisible() && Me && Me->GetMesh())
	{
		ShadowMesh->CopyPoseFromSkeletalComponent(Me->GetMesh());
		ShadowMesh->RefreshBoneTransforms();
	}
}

void UAimCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                        FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 카메라 연출은 사람이 조종하는 몸에만 (AI 몸은 카메라를 쓰지 않는다)
	if (!bInitialized || !Me->GetWeaponComp() || !Me->IsPlayerControlled())
	{
		return;
	}

	const EAimState State = Me->GetWeaponComp()->GetAimState();
	const AWeapon* Weapon = Me->GetWeaponComp()->GetCurrentWeapon();
	const UWeaponData* Data = Weapon ? Weapon->GetData() : nullptr;

	float TargetArm = HipArmLength;
	FVector TargetOffset = HipOffset;
	float TargetFOV = HipFOV;
	if (State == EAimState::Shoulder)
	{
		TargetArm = ShoulderArmLength;
		TargetOffset = ShoulderOffset;
		TargetFOV = Data ? Data->ShoulderFOV : 70.f;
	}
	else if (State == EAimState::ADS)
	{
		TargetArm = ADSArmLength;
		TargetOffset = ADSOffset;
		TargetFOV = Data ? Data->ADSFOV : 55.f;
	}

	const float Alpha = 1.f - FMath::Exp(-BlendSpeed * DeltaTime);

	// 엄폐 중엔 몸이 향한 쪽 어깨 너머로 본다. 카메라 오른쪽과 몸 방향이 같은 쪽이면 오른쪽 어깨.
	float TargetSign = 1.f;
	if (const UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsInCover())
		{
			const FVector R = FCoverMath::WallRight(Cover->GetCoverInfo().WallNormal);
			const FVector FacingDir = Cover->GetFacingSide() == ECoverSide::Right ? R : -R;
			const FVector CamRight = FRotationMatrix(FRotator(0.f, Me->GetControlRotation().Yaw, 0.f)).GetUnitAxis(EAxis::Y);
			const float Dot = FVector::DotProduct(FacingDir, CamRight);
			// 카메라가 벽과 나란할 때 어깨가 왔다 갔다 하지 않게 애매한 구간에선 지금 쪽을 유지한다
			TargetSign = FMath::Abs(Dot) < 0.2f ? (ShoulderSign >= 0.f ? 1.f : -1.f) : (Dot > 0.f ? 1.f : -1.f);
		}
	}
	ShoulderSign = FMath::Lerp(ShoulderSign, TargetSign, Alpha);
	if (State != EAimState::ADS)
		TargetOffset.Y *= ShoulderSign;
	USpringArmComponent* Arm = PlayerOwner()->GetSpringArm();
	DesiredArmLength = FMath::Lerp(DesiredArmLength, TargetArm, Alpha);
	Arm->TargetArmLength = DesiredArmLength;
	// 축 오프셋은 카메라 Yaw 기준으로 둔다. 캡슐 기준이면 몸이 돌 때(지향 사격·이동 방향 전환) 축이 캡슐 둘레를 돌며
	// 카메라가 옆으로 밀려 화면이 흔들리고 조준점이 바뀐다. 조준 중엔 캡슐이 카메라 Yaw를 따르므로 결과가 같다.
	if (State == EAimState::ADS)
	{
		// 내려다본 정도(0~1)만큼 눈을 앞·아래로 옮긴다
		const float LookDown = FMath::Max(0.f, -FMath::Sin(FMath::DegreesToRadians(FRotator::NormalizeAxis(Me->GetControlRotation().Pitch))));
		TargetOffset += ADSLookDownOffset * LookDown;
	}
	CurrentOffset = FMath::Lerp(CurrentOffset, TargetOffset, Alpha);
	const FRotator ViewYaw(0.f, Me->GetControlRotation().Yaw, 0.f);
	// 웅크리면 캡슐 중심이 한 번에 내려가 카메라도 같이 떨어진다(일어서면 튀어 오른다). 그만큼 되돌려 두고 서서히 따라간다.
	const float HalfHeight = Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (LastHalfHeight > 0.f && !FMath::IsNearlyEqual(HalfHeight, LastHalfHeight, 0.01f) && !Me->GetCharacterMovement()->IsFalling())
		CrouchZOffset += LastHalfHeight - HalfHeight;
	LastHalfHeight = HalfHeight;
	CrouchZOffset *= FMath::Exp(-CrouchCameraSpeed * DeltaTime);
	if (FMath::Abs(CrouchZOffset) < 0.05f)
		CrouchZOffset = 0.f;
	// 정조준: 몸이 캡슐에서 밀려난 만큼(수평) 카메라도 옮긴다. 보간 없이 바로 따라가야 몸과 카메라 사이가 벌어지지 않는다.
	ADSWeight = FMath::Lerp(ADSWeight, State == EAimState::ADS ? 1.f : 0.f, Alpha);
	FVector BodyOffset = FVector::ZeroVector;
	if (ADSWeight > 0.001f && ADSFollowBody > 0.f)
	{
		const USkeletalMeshComponent* Body = Me->GetMesh();
		const TArray<FTransform>& Pose = Body->GetComponentSpaceTransforms();
		if (Pose.Num() > 0)
		{
			BodyOffset = Me->GetActorQuat().UnrotateVector(Body->GetComponentQuat().RotateVector(Pose[0].GetLocation()));
			BodyOffset.Z = 0.f;
			BodyOffset *= ADSWeight * ADSFollowBody;
		}
	}
	FVector ArmRel = Me->GetActorQuat().UnrotateVector(ViewYaw.RotateVector(CurrentOffset)) + BodyOffset + FVector(0.f, 0.f, CrouchZOffset);
	// 스프링암은 자기 시작점에서 카메라까지만 막힘을 잰다. 어깨 오프셋이 시작점을 벽 너머로 밀면(벽에 붙어 옆을 볼 때)
	// 그 검사가 벽 안에서 시작해 카메라가 벽 뒤로 간다. 캡슐 중심에서 시작점까지 먼저 재서 벽 앞에 둔다.
	// 막히면 바로 당기고, 풀리면 천천히 편다 (막힘 경계에서 매 프레임 붙었다 떨어지며 떨리지 않게).
	if (bArmCollision && CVarCameraPivotGuard.GetValueOnGameThread() != 0)
	{
		const FTransform& ActorXf = Me->GetActorTransform();
		const FVector PivotRel(0.f, 0.f, ArmRel.Z);
		const FVector Pivot = ActorXf.TransformPosition(PivotRel);
		const FVector Desired = ActorXf.TransformPosition(ArmRel);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AimCameraPivot), false, Me);
		TArray<AActor*> Attached;
		Me->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
		FHitResult Hit;
		float Frac = 1.f;
		if (GetWorld()->SweepSingleByChannel(Hit, Pivot, Desired, FQuat::Identity, Arm->ProbeChannel, FCollisionShape::MakeSphere(Arm->ProbeSize), Params)
			&& !Hit.bStartPenetrating)
			Frac = Hit.Time;
		if (Frac < PivotFrac - 0.2f)
			UE_LOG(LogTemp, Verbose, TEXT("[CamJump] 어깨 쪽 막힘으로 카메라를 당김: %.2f -> %.2f 물체=%s/%s"), PivotFrac, Frac,
				*GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()));
		PivotFrac = Frac < PivotFrac ? Frac : FMath::FInterpTo(PivotFrac, Frac, DeltaTime, PivotReturnSpeed);
		ArmRel = FMath::Lerp(PivotRel, ArmRel, PivotFrac);
	}
	else
	{
		PivotFrac = 1.f;
	}
	Arm->SetRelativeLocation(ArmRel);

	// 팔 길이 막힘 (직접 잼)
	const bool bOwnCollision = bArmCollision && CVarCameraOwnCollision.GetValueOnGameThread() != 0;
	Arm->bDoCollisionTest = bArmCollision && !bOwnCollision;
	if (bOwnCollision)
	{
		const FVector Origin = Me->GetActorTransform().TransformPosition(ArmRel);
		const FRotator ViewRot = Arm->bUsePawnControlRotation ? Me->GetControlRotation() : Arm->GetComponentRotation();
		const FVector End = Origin + ViewRot.RotateVector(FVector(-DesiredArmLength, 0.f, 0.f) + Arm->SocketOffset) + Arm->TargetOffset;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AimCameraArm), false, Me);
		TArray<AActor*> Attached;
		Me->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
		FHitResult Hit;
		float Frac = ArmCollisionFrac;	// 벽 안에서 시작하면 판정 불가: 지금 길이 유지
		if (!GetWorld()->SweepSingleByChannel(Hit, Origin, End, FQuat::Identity, Arm->ProbeChannel, FCollisionShape::MakeSphere(Arm->ProbeSize), Params))
			Frac = 1.f;
		else if (!Hit.bStartPenetrating)
			Frac = Hit.Time;
		const float PullSpeed = CVarCameraPullSpeed.GetValueOnGameThread();
		ArmCollisionFrac = Frac < ArmCollisionFrac
			? (PullSpeed > 0.f ? FMath::FInterpTo(ArmCollisionFrac, Frac, DeltaTime, PullSpeed) : Frac)
			: FMath::FInterpTo(ArmCollisionFrac, Frac, DeltaTime, ArmReturnSpeed);
		Arm->TargetArmLength = DesiredArmLength * ArmCollisionFrac;
	}
	else
	{
		ArmCollisionFrac = 1.f;
	}
	UCameraComponent* Camera = PlayerOwner()->GetCamera();
	Camera->SetFieldOfView(FMath::Lerp(Camera->FieldOfView, TargetFOV, Alpha));

	// 진단: 카메라가 한 프레임에 크게 튀면 무엇 때문인지 남긴다 (스프링암 충돌이면 막은 물체를 쓸어서 찾는다)
	{
		// 몸이 돌거나 마우스로 시점을 돌리는 것은 튐이 아니다: 보는 방향(컨트롤 Yaw) 기준으로 본다
		const FVector CamRel = FRotator(0.f, Me->GetControlRotation().Yaw, 0.f).UnrotateVector(Camera->GetComponentLocation() - Me->GetActorLocation());
		if (bHasLastCamRel && FVector::Dist(CamRel, LastCamRel) > 40.f)
		{
			FString What = TEXT("-");
			const FVector ArmOrigin = Arm->GetComponentLocation();
			const FVector Want = ArmOrigin - Arm->GetComponentRotation().Vector() * DesiredArmLength;
			FCollisionQueryParams P(SCENE_QUERY_STAT(CamJumpDiag), false, Me);
			FHitResult H;
			if (GetWorld()->SweepSingleByChannel(H, ArmOrigin, Want, FQuat::Identity, Arm->ProbeChannel, FCollisionShape::MakeSphere(Arm->ProbeSize), P))
				What = FString::Printf(TEXT("%s/%s"), *GetNameSafe(H.GetActor()), *GetNameSafe(H.GetComponent()));
			UE_LOG(LogTemp, Verbose, TEXT("[CamJump] 카메라 튐 %.0fcm (보는방향 기준 %s -> %s) 팔길이=%.0f 어깨막힘=%.2f 팔막는물체=%s 조준=%d"),
				FVector::Dist(CamRel, LastCamRel), *LastCamRel.ToCompactString(), *CamRel.ToCompactString(), Arm->TargetArmLength, PivotFrac, *What,
				Me->GetWeaponComp() ? (int32)Me->GetWeaponComp()->GetAimState() : -1);
		}
		LastCamRel = CamRel;
		bHasLastCamRel = true;
	}

	ApplyHeadVisibility(State == EAimState::ADS);
}

void UAimCameraComponent::ApplyHeadVisibility(bool bHideHead)
{
	if (bHideHead == bHeadHidden)
	{
		return;
	}
	bHeadHidden = bHideHead;
	USkeletalMeshComponent* Mesh = Me->GetMesh();
	if (bHideHead)
	{
		Mesh->HideBoneByName(HeadBoneName, PBO_None);
	}
	else
	{
		Mesh->UnHideBoneByName(HeadBoneName);
	}
	if (ShadowMesh)
	{
		ShadowMesh->SetVisibility(bHideHead);
		Mesh->SetCastShadow(!bHideHead);
		if (bHideHead)
			CopyShadowPose();
	}
}
