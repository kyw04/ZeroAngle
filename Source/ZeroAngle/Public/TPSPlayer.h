// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "InputActionValue.h"
#include "GameFramework/Character.h"
#include "TPSPlayer.generated.h"

UCLASS()
class ZEROANGLE_API ATPSPlayer : public ACharacter
{
	GENERATED_BODY()

public:
	// Sets default values for this character's properties
	ATPSPlayer();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;
	
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputMappingContext> InputMappingContext;
	
	UPROPERTY(VisibleAnywhere)
	class USpringArmComponent* SpringArm;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UCameraComponent* Camera;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UPlayerMoveComponent* MoveComp; 

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UPlayerWeaponComponent* WeaponComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UAimCameraComponent* AimCameraComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UPlayerCoverComponent* CoverComp;

	// 시작 때 화면에 올리는 HUD (WBP_ShooterHUD)
	UPROPERTY(EditAnywhere, Category = UI)
	TSubclassOf<class UShooterHUDWidget> HUDClass;

	UPROPERTY(Transient)
	TObjectPtr<class UShooterHUDWidget> HUD;

public:
	class UCameraComponent* GetCamera() const { return Camera; }
	class USpringArmComponent* GetSpringArm() const { return SpringArm; }
	class UPlayerMoveComponent* GetMoveComp() const { return MoveComp; }
	class UPlayerWeaponComponent* GetWeaponComp() const { return WeaponComp; }
	class UPlayerCoverComponent* GetCoverComp() const { return CoverComp; }

	// Called every frame
	virtual void Tick(float DeltaTime) override;

	// Called to bind functionality to input
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

};
