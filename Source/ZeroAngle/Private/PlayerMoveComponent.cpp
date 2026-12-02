// Fill out your copyright notice in the Description page of Project Settings.


#include "PlayerMoveComponent.h"
#include "EnhancedInputComponent.h"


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

	// ...
	
}


// Called every frame
void UPlayerMoveComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// ...
}

void UPlayerMoveComponent::SetupPlayerInputBinding(class UEnhancedInputComponent* EnhancedInputComponent)
{
	Super::SetupPlayerInputBinding(EnhancedInputComponent);
	
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UPlayerMoveComponent::Move);
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &UPlayerMoveComponent::Look);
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
	const FVector2D Input = Value.Get<FVector2D>();
	const FRotator YawRot(0.f, Me->GetControlRotation().Yaw, 0.f);

	const FVector Forward = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	const FVector Right   = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);

	Me->AddMovementInput(Forward, Input.X);
	Me->AddMovementInput(Right,   Input.Y);
}

void UPlayerMoveComponent::PlayerJump()
{
	Me->Jump();
}

