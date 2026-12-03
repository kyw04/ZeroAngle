// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerMoveComponent.h"
#include "EnhancedInputComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"


// Sets default values for this component's properties
UPlayerMoveComponent::UPlayerMoveComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = true;

	// ...
}


// Called when the game starts
void UPlayerMoveComponent::BeginPlay()
{
	Super::BeginPlay();

	UpdateMaxSpeed();
}


// Called every frame
void UPlayerMoveComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bDebugDrive)
		TickDebugDrive(DeltaTime);
}

void UPlayerMoveComponent::TickDebugDrive(float DeltaTime)
{
	if (DebugYawRate != 0.0f)
	{
		if (AController* Controller = Me->GetController())
			Controller->SetControlRotation(Controller->GetControlRotation() + FRotator(0.0f, DebugYawRate * DeltaTime, 0.0f));
	}

	bWalkToggled = DebugGait == EGait::Walk;
	bSprintHeld = DebugGait == EGait::Sprint;

	if (bDebugCrouch && !Me->bIsCrouched)
		Me->Crouch();
	else if (!bDebugCrouch && Me->bIsCrouched)
		Me->UnCrouch();

	UpdateMaxSpeed();

	if (!DebugMoveInput.IsNearlyZero())
		MoveByInput(DebugMoveInput);
}

void UPlayerMoveComponent::SetupPlayerInputBinding(class UEnhancedInputComponent* EnhancedInputComponent)
{
	Super::SetupPlayerInputBinding(EnhancedInputComponent);
	
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &UPlayerMoveComponent::Look);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UPlayerMoveComponent::Move);
	EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Started, this, &UPlayerMoveComponent::ToggleWalk);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Started, this, &UPlayerMoveComponent::StartSprint);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &UPlayerMoveComponent::StopSprint);
	EnhancedInputComponent->BindAction(CrouchAction, ETriggerEvent::Started, this, &UPlayerMoveComponent::ToggleCrouch);
	
	// EnhancedInputComponent->BindAction(TEXT("Jump"), IE_Pressed, this, &UPlayerMoveComponent::PlayerJump);
	
	GEngine->AddOnScreenDebugMessage(
		3,
		5.0f,
		FColor::Green,
		TEXT("Binding Ok")
	);
}

void UPlayerMoveComponent::Look(const FInputActionValue& Value)
{
	FVector2D Input = Value.Get<FVector2D>();

	Me->AddControllerYawInput(Input.X);
	Me->AddControllerPitchInput(Input.Y);
}

void UPlayerMoveComponent::Move(const FInputActionValue& Value)
{
	MoveByInput(Value.Get<FVector2D>());
}

void UPlayerMoveComponent::MoveByInput(const FVector2D& Input)
{
	const FRotator YawRot(0.f, Me->GetControlRotation().Yaw, 0.f);

	const FVector Forward = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	const FVector Right   = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	const FVector MoveDir = (Forward * Input.X + Right * Input.Y).GetSafeNormal();
	
	if (IsPushingIntoWall(MoveDir))
		return;
	
	Me->AddMovementInput(Forward, Input.X);
	Me->AddMovementInput(Right,   Input.Y);
}

bool UPlayerMoveComponent::IsPushingIntoWall(const FVector& MoveDir) const
{
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	const UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();
	
	const FVector Start = Me->GetActorLocation();
	const FVector End = Start + MoveDir * WallCheckDistance;
	
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Me);
	
	FHitResult Hit;
	const bool bHit = GetWorld()->SweepSingleByChannel(
		Hit,
		Start,
		End,
		FQuat::Identity,
		ECC_Pawn,
		Capsule->GetCollisionShape(-1.0f),
		Params
	);
	if (!bHit)
		return false;

	if (CharMove->IsWalkable(Hit))
		return false;

	const float FootZ = Start.Z - Capsule->GetScaledCapsuleHalfHeight();
	if (Hit.ImpactPoint.Z < FootZ + CharMove->MaxStepHeight)
		return false;
	
	const FVector WallNormal = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0f).GetSafeNormal();
	const float Dot = FVector::DotProduct(-WallNormal, MoveDir);
	return Dot > FMath::Cos(FMath::DegreesToRadians(WallStopAngle));
}

void UPlayerMoveComponent::ToggleWalk()
{
	bWalkToggled = !bWalkToggled;
	UpdateMaxSpeed();
}

void UPlayerMoveComponent::StartSprint()
{
	bSprintHeld = true;
	if (Me->bIsCrouched)
		Me->UnCrouch();
	UpdateMaxSpeed();
}

void UPlayerMoveComponent::StopSprint()
{
	bSprintHeld = false;
	UpdateMaxSpeed();
}

void UPlayerMoveComponent::ToggleCrouch()
{
	if (Me->bIsCrouched)
		Me->UnCrouch();
	else
		Me->Crouch();
}

EGait UPlayerMoveComponent::GetGait() const
{
	if (bSprintHeld)
		return EGait::Sprint;
	if (bWalkToggled)
		return EGait::Walk;
	
	return EGait::Run;
}

void UPlayerMoveComponent::UpdateMaxSpeed()
{
	float Speed;
	switch (GetGait())
	{
	case EGait::Walk:
		Speed = WalkSpeed;
		break;
	case EGait::Run:
		Speed = RunSpeed;
		break;
	case EGait::Sprint:
		Speed = SprintSpeed;
		break;
	default: 
		Speed = RunSpeed;
	}
	
	Me->GetCharacterMovement()->MaxWalkSpeed = Speed;
	Me->GetCharacterMovement()->MaxWalkSpeedCrouched = CrouchSpeed;
}

void UPlayerMoveComponent::PlayerJump()
{
	Me->Jump();
}

