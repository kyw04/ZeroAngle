#include "AimCameraComponent.h"

#include "TPSPlayer.h"
#include "PlayerWeaponComponent.h"
#include "PlayerCoverComponent.h"
#include "CoverMath.h"
#include "Components/CapsuleComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

UAimCameraComponent::UAimCameraComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UAimCameraComponent::BeginPlay()
{
	Super::BeginPlay();

	// 지향(기본) 값은 플레이어에 설정된 스프링암·카메라 값을 그대로 쓴다
	if (Me && Me->GetSpringArm() && Me->GetCamera())
	{
		HipArmLength = Me->GetSpringArm()->TargetArmLength;
		HipOffset = Me->GetSpringArm()->GetRelativeLocation();
		HipFOV = Me->GetCamera()->FieldOfView;
		CurrentOffset = HipOffset;
		bInitialized = true;
		// 캡슐 회전이 정해진 뒤 카메라 축을 옮기고, 그 뒤에 애니메이션이 카메라 위치로 조준점을 잡는다
		if (Me->GetCharacterMovement())
			AddTickPrerequisiteComponent(Me->GetCharacterMovement());
		Me->GetMesh()->AddTickPrerequisiteComponent(this);
		// 엄폐 전환이 끝나며 캡슐 방향을 바꾼 뒤에 축 위치를 잡는다. 먼저 잡으면 그 프레임에 축이 반대쪽 어깨로 가 화면이 튄다.
		if (UPlayerCoverComponent* Cover = Me->GetCoverComp())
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
	if (const UPlayerCoverComponent* Cover = Me->GetCoverComp())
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
	USpringArmComponent* Arm = Me->GetSpringArm();
	Arm->TargetArmLength = FMath::Lerp(Arm->TargetArmLength, TargetArm, Alpha);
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
	Arm->SetRelativeLocation(Me->GetActorQuat().UnrotateVector(ViewYaw.RotateVector(CurrentOffset)) + BodyOffset + FVector(0.f, 0.f, CrouchZOffset));
	UCameraComponent* Camera = Me->GetCamera();
	Camera->SetFieldOfView(FMath::Lerp(Camera->FieldOfView, TargetFOV, Alpha));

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
