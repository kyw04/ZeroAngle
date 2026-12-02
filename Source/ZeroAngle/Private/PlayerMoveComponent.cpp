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

void UPlayerMoveComponent::SetupPlayerInputBinding(class UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputBinding(PlayerInputComponent);
	if (auto* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		EnhancedInputComponent ->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UPlayerMoveComponent::Move);
		// EnhancedInputComponent ->BindAxis(MoveAction, this, &UPlayerMoveComponent::Turn);
		// EnhancedInputComponent ->BindAction(TEXT("Jump"), IE_Pressed, this, &UPlayerMoveComponent::PlayerJump);
	}
	
}

void UPlayerMoveComponent::Turn(const FInputActionValue& InputValue)
{
	
}

void UPlayerMoveComponent::Move(const FInputActionValue& InputValue)
{
	FVector2D MovementVector = InputValue.Get<FVector2D>();

	if (MovementVector.X != 0)
	{
		FVector Direction = FVector::ForwardVector * MovementVector.X;
		Me->AddActorWorldOffset(Direction * 50.f);
	}
	if (MovementVector.Y != 0)
	{
		FVector Direction = FVector::RightVector * MovementVector.Y;
		Me->AddActorWorldOffset(Direction * 50.f);
	}
}

void UPlayerMoveComponent::PlayerJump()
{
	Me->Jump();
}

