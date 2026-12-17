// Fill out your copyright notice in the Description page of Project Settings.


#include "TPSPlayer.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "AimCameraComponent.h"
#include "PlayerCoverComponent.h"
#include "ShooterHUDWidget.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UObject/ConstructorHelpers.h"

// Sets default values
ATPSPlayer::ATPSPlayer(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
 	// Set this character to call Tick() every frame.  You can turn this off to improve performance if you don't need it.
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessPlayer = EAutoReceiveInput::Player0;
	
	ConstructorHelpers::FObjectFinder<USkeletalMesh> TempMesh(TEXT("/Script/Engine.SkeletalMesh'/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin'"));
	
	if (TempMesh.Succeeded())
	{
		GetMesh()->SetSkeletalMesh(TempMesh.Object);
		GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -90.0f));
		GetMesh()->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	}
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> HitPhysFinder(
		TEXT("/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin_PhysicsAsset.SKM_UEFN_Mannequin_PhysicsAsset"));
	if (HitPhysFinder.Succeeded())
		HitPhysicsAsset = HitPhysFinder.Object;

	// 카메라 부품: 파생이 DoNotCreateDefaultSubobject로 빼면 null (적은 카메라를 쓰지 않는다)
	SpringArm = CreateOptionalDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	if (SpringArm)
	{
		SpringArm->SetupAttachment(RootComponent);
		SpringArm->bUsePawnControlRotation = true;
		SpringArm->TargetArmLength = 250.0f;
		SpringArm->SetRelativeLocation(FVector(0.0f, 30.0f, 80.0f));
	}
	
	Camera = CreateOptionalDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	if (Camera)
		Camera->SetupAttachment(SpringArm ? static_cast<USceneComponent*>(SpringArm) : RootComponent.Get());

	MoveComp = CreateDefaultSubobject<UPlayerMoveComponent>(TEXT("MoveComp"));
	WeaponComp = CreateDefaultSubobject<UPlayerWeaponComponent>(TEXT("WeaponComp"));
	AimCameraComp = CreateOptionalDefaultSubobject<UAimCameraComponent>(TEXT("AimCameraComp"));
	CoverComp = CreateDefaultSubobject<UPlayerCoverComponent>(TEXT("CoverComp"));
	
	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	// 속도, 가속, 감속, 마찰, 회전 속도는 PlayerMoveComponent가 ULocomotionSettings에서 상태별로 적용한다.
	Move->NavAgentProps.bCanCrouch = true;
}

// Called when the game starts or when spawned
void ATPSPlayer::BeginPlay()
{
	Super::BeginPlay();

	// 탄(Bullet 채널)은 캡슐이 아니라 메시의 피직스 바디가 받는다: 바디가 없으면 아무도 이 몸을 못 맞힌다
	if (USkeletalMeshComponent* Body = GetMesh(); Body && !Body->GetPhysicsAsset() && HitPhysicsAsset)
		Body->SetPhysicsAsset(HitPhysicsAsset, true);

	if (auto* PlayerController = Cast<APlayerController>(GetController()))
	{
		if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
		{
			Subsystem->AddMappingContext(InputMappingContext, 0);
		}

		if (HUDClass)
		{
			HUD = CreateWidget<UShooterHUDWidget>(PlayerController, HUDClass);
			if (HUD)
			{
				HUD->Init(WeaponComp, Camera);
				HUD->AddToViewport(0);
			}
		}
	}
}

void ATPSPlayer::GetAimView(FVector& OutLoc, FVector& OutDir) const
{
	if (!Camera)
	{
		OutLoc = GetPawnViewLocation();
		OutDir = GetControlRotation().Vector();
		return;
	}
	OutLoc = Camera->GetComponentLocation();
	OutDir = Camera->GetForwardVector();
}

// Called every frame
void ATPSPlayer::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (HUD)
	{
		HUD->UpdateHUD(DeltaTime);
	}
	
	if (!IsPlayerControlled())
		return;
	GEngine->AddOnScreenDebugMessage(
		5,
		0.1f,
		FColor::Red,
		FString::Printf(
			TEXT("Gait: %s \n"
					    "Crouch: %d \n"
					    "CurrentSpeed: %.0f\n"
					    "MaxSpeed: %.0f"), 
			*UEnum::GetValueAsString(MoveComp->GetGait()),
			bIsCrouched,
			GetVelocity().Size2D(),
			GetCharacterMovement()->GetMaxSpeed())
		);
}

// Called to bind functionality to input
void ATPSPlayer::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	
	if (auto EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		MoveComp->SetupPlayerInputBinding(EnhancedInput);
		WeaponComp->SetupPlayerInputBinding(EnhancedInput);
	}
}

