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
	FVector2D MouseVector = Value.Get<FVector2D>();

	Me->AddControllerYawInput(MouseVector.X);
	Me->AddControllerPitchInput(MouseVector.Y);
}

void UPlayerMoveComponent::Move(const FInputActionValue& Value)
{
	FVector2D MovementVector = Value.Get<FVector2D>();
	MovementVector.Normalize();
	
	GEngine->AddOnScreenDebugMessage(
		1,
		5.0f,
		FColor::Green,
		MovementVector.ToString()
	);
	
	if (MovementVector.X != 0)
		Me->AddMovementInput(Me->GetActorForwardVector(), MovementVector.X);
	if (MovementVector.Y != 0)
		Me->AddMovementInput(Me->GetActorRightVector(), MovementVector.Y);
}

void UPlayerMoveComponent::PlayerJump()
{
	Me->Jump();
}

