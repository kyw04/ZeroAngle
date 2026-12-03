// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "PlayerBaseComponent.h"
#include "LocomotionTypes.h"
#include "Components/ActorComponent.h"
#include "PlayerMoveComponent.generated.h"


struct FInputActionValue;

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPlayerMoveComponent : public UPlayerBaseComponent
{
	GENERATED_BODY()

public:
	// Sets default values for this component's properties
	UPlayerMoveComponent();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

public:
	// Called every frame
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;
	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) override;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> MoveAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> LookAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> WalkAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> SprintAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> CrouchAction;
	
	UPROPERTY(EditAnywhere, Category = WallStop)
	float WallStopAngle = 30.0f;
	UPROPERTY(EditAnywhere, Category = WallStop)
	float WallCheckDistance = 20.0f;
	
	UPROPERTY(EditAnywhere, Category = Gait)
	float WalkSpeed = 300.0f;
	UPROPERTY(EditAnywhere, Category = Gait)
	float RunSpeed = 750.0f;
	UPROPERTY(EditAnywhere, Category = Gait)
	float SprintSpeed = 1040.0f;
	UPROPERTY(EditAnywhere, Category = Gait)
	float CrouchSpeed = 336.0f;
	
	bool bWalkToggled = false;
	bool bSprintHeld = false;
	
	void Look(const FInputActionValue& InputValue);
	void Move(const FInputActionValue& Value);
	bool IsPushingIntoWall(const FVector& MoveDir) const;
	void ToggleWalk();
	void StartSprint();
	void StopSprint();
	void ToggleCrouch();
	EGait GetGait() const;
	void UpdateMaxSpeed();
	
	void PlayerJump();
};
