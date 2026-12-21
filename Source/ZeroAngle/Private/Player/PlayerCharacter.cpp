#include "Player/PlayerCharacter.h"

#include "Game/ZeroAngleDebug.h"
#include "Player/AimCameraComponent.h"
#include "Player/PlayerDeathHandler.h"
#include "Player/PlayerHealthComponent.h"
#include "Character/ShooterMoveComponent.h"
#include "Player/PlayerObjectiveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Cover/ShooterCoverComponent.h"
#include "UI/ShooterHUDWidget.h"
#include "Blueprint/UserWidget.h"
#include "Camera/CameraComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"

APlayerCharacter::APlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AutoPossessPlayer = EAutoReceiveInput::Player0;

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(RootComponent);
	SpringArm->bUsePawnControlRotation = true;
	SpringArm->TargetArmLength = 250.0f;
	SpringArm->SetRelativeLocation(FVector(0.0f, 30.0f, 80.0f));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm);

	AimCameraComp = CreateDefaultSubobject<UAimCameraComponent>(TEXT("AimCameraComp"));
	ObjectiveComp = CreateDefaultSubobject<UPlayerObjectiveComponent>(TEXT("ObjectiveComp"));
	// 이름 "PlayerHealth"는 BP_TPSPlayer·맵에 저장된 이름이라 바꾸지 않는다 (바꾸면 옛 부품이 남아 체력 부품이 둘이 된다)
	HealthComp = CreateDefaultSubobject<UPlayerHealthComponent>(TEXT("PlayerHealth"));
}

UPlayerHealthComponent* APlayerCharacter::GetPlayerHealthComp() const
{
	return Cast<UPlayerHealthComponent>(GetHealthComp());
}

void APlayerCharacter::BeginPlay()
{
	Super::BeginPlay();

	auto* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController)
		return;

	// 다시 시작 확인용: 새 맵에서 체력·입력·커서가 처음 상태인지
	UE_LOG(LogTemp, Display, TEXT("[Player] 시작 체력=%.0f 입력=%d 커서=%d"), GetHealthComp() ? GetHealthComp()->GetHealth() : -1.f,
		InputEnabled() ? 1 : 0, PlayerController->bShowMouseCursor ? 1 : 0);
	if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
		Subsystem->AddMappingContext(InputMappingContext, 0);

	if (HUDClass)
	{
		HUD = CreateWidget<UShooterHUDWidget>(PlayerController, HUDClass);
		if (HUD)
		{
			HUD->Init(GetWeaponComp(), Camera);
			HUD->BindBody(this);
			HUD->AddToViewport(0);
		}
	}
}

void APlayerCharacter::HandleBodyDeath()
{
	Super::HandleBodyDeath();
	if (UWorld* World = GetWorld())
	{
		if (IPlayerDeathHandler* Handler = Cast<IPlayerDeathHandler>(World->GetAuthGameMode()))
			Handler->HandlePlayerDeath(this);
	}
}

void APlayerCharacter::GetAimView(FVector& OutLoc, FVector& OutDir) const
{
	OutLoc = Camera->GetComponentLocation();
	OutDir = Camera->GetForwardVector();
}

void APlayerCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (HUD)
		HUD->UpdateHUD(DeltaTime);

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
			*UEnum::GetValueAsString(GetMoveComp()->GetGait()),
			bIsCrouched,
			GetVelocity().Size2D(),
			GetCharacterMovement()->GetMaxSpeed())
		);
}

void APlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (auto EnhancedInput = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		GetMoveComp()->SetupPlayerInputBinding(EnhancedInput);
		GetWeaponComp()->SetupPlayerInputBinding(EnhancedInput);
		GetCoverComp()->SetupPlayerInputBinding(EnhancedInput);
		ObjectiveComp->SetupPlayerInputBinding(EnhancedInput);
	}
}
