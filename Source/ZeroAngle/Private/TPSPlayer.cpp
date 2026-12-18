// Fill out your copyright notice in the Description page of Project Settings.


#include "TPSPlayer.h"
#include "ZeroAngleDebug.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "AimCameraComponent.h"
#include "PlayerCoverComponent.h"
#include "PlayerObjectiveComponent.h"
#include "ShooterHUDWidget.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PlayerHealthComponent.h"
#include "PlayerDeathHandler.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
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
	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> RagdollPhysFinder(TEXT("/Game/Physics/PA_Mannequin_Ragdoll.PA_Mannequin_Ragdoll"));
	if (RagdollPhysFinder.Succeeded())
		RagdollPhysicsAsset = RagdollPhysFinder.Object;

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
	ObjectiveComp = CreateOptionalDefaultSubobject<UPlayerObjectiveComponent>(TEXT("ObjectiveComp"));
	HealthComp = CreateOptionalDefaultSubobject<UPlayerHealthComponent>(TEXT("PlayerHealth"));
	
	bUseControllerRotationYaw = false;
	UCharacterMovementComponent* Move = GetCharacterMovement();
	Move->bOrientRotationToMovement = true;
	// 속도, 가속, 감속, 마찰, 회전 속도는 PlayerMoveComponent가 ULocomotionSettings에서 상태별로 적용한다.
	Move->NavAgentProps.bCanCrouch = true;
	// 엔진 기본(44.77도)은 45도 경사를 근소하게 못 걷는다. 맵 턱의 단순 충돌이 45도로 깎여 있으면(Metro 철도 앞 턱)
	// 경사로도 계단으로도 못 올라가 막힌다.
	Move->SetWalkableFloorAngle(50.0f);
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
		// 다시 시작 확인용: 새 맵에서 체력·입력·커서가 처음 상태인지
		UE_LOG(LogTemp, Display, TEXT("[Player] 시작 체력=%.0f 입력=%d 커서=%d"), HealthComp ? HealthComp->GetHealth() : -1.f,
			InputEnabled() ? 1 : 0, PlayerController->bShowMouseCursor ? 1 : 0);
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
				HUD->BindBody(this);
				HUD->AddToViewport(0);
			}
		}
	}
}

float ATPSPlayer::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
                             AController* EventInstigator, AActor* DamageCauser)
{
	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (!HealthComp || HealthComp->IsDead() || bBodyDead || Actual <= 0.f)
		return Actual;

	const EHitKind Kind = HealthComp->ApplyDamage(Actual);
	if (Kind == EHitKind::None)
		return Actual;

	AActor* Source = (EventInstigator && EventInstigator->GetPawn()) ? EventInstigator->GetPawn() : DamageCauser;
	OnBodyHit.Broadcast(Actual, Source, Source ? Source->GetActorLocation() : FVector::ZeroVector);

	if (Kind == EHitKind::Kill)
	{
		EnterDeadBody();
		OnBodyDied.Broadcast(this);
		if (UWorld* World = GetWorld())
		{
			if (IPlayerDeathHandler* Handler = Cast<IPlayerDeathHandler>(World->GetAuthGameMode()))
				Handler->HandlePlayerDeath(this);
		}
	}
	return Actual;
}

void ATPSPlayer::EnterDeadBody()
{
	if (bBodyDead)
		return;
	bBodyDead = true;

	if (CoverComp)
	{
		CoverComp->LeaveCover();
		CoverComp->SetComponentTickEnabled(false);
	}
	if (WeaponComp)
	{
		WeaponComp->StopFire();
		WeaponComp->CancelReload(0.f);	// 엄폐를 풀며 다시 시작된 장전도 여기서 멈춘다
		WeaponComp->SetAimState(EAimState::None);
		WeaponComp->SetComponentTickEnabled(false);
	}
	if (MoveComp)
		MoveComp->SetComponentTickEnabled(false);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();

	if (APlayerController* PC = Cast<APlayerController>(GetController()))
		DisableInput(PC);

	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		if (RagdollPhysicsAsset && Body->GetPhysicsAsset() != RagdollPhysicsAsset)
			Body->SetPhysicsAsset(RagdollPhysicsAsset, true);	// 살아 있을 때(탄 판정) 에셋 → 래그돌 전용 에셋
		else if (!Body->GetPhysicsAsset() && HitPhysicsAsset)
			Body->SetPhysicsAsset(HitPhysicsAsset, true);
		if (!Body->GetPhysicsAsset())
			UE_LOG(LogTemp, Warning, TEXT("[Body] %s: 물리 에셋이 없어 래그돌을 못 한다"), *GetName());
		Body->SetCollisionProfileName(TEXT("Ragdoll"));
		Body->SetAllBodiesSimulatePhysics(true);
		Body->SetSimulatePhysics(true);
		Body->WakeAllRigidBodies();
		Body->bBlendPhysics = true;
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
	
	if (!IsPlayerControlled() || !ZeroAngleDebug::IsShown())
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
		CoverComp->SetupPlayerInputBinding(EnhancedInput);
		if (ObjectiveComp)
			ObjectiveComp->SetupPlayerInputBinding(EnhancedInput);
	}
}

