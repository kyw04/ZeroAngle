#include "AimCameraComponent.h"

#include "TPSPlayer.h"
#include "PlayerWeaponComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"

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
		bInitialized = true;
	}
}

void UAimCameraComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                        FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bInitialized || !Me->GetWeaponComp())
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
	USpringArmComponent* Arm = Me->GetSpringArm();
	Arm->TargetArmLength = FMath::Lerp(Arm->TargetArmLength, TargetArm, Alpha);
	Arm->SetRelativeLocation(FMath::Lerp(Arm->GetRelativeLocation(), TargetOffset, Alpha));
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
}
