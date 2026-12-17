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
	// 파생(적)은 ObjectInitializer로 카메라 부품을 만들지 않을 수 있다: SpringArm·Camera·AimCameraComp는 null일 수 있다
	ATPSPlayer(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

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

	// 살아 있는 몸의 탄 판정(부위별 피직스 바디)용. 메시에 피직스 에셋이 없으면 시작할 때 넣는다.
	UPROPERTY(EditAnywhere, Category = "Combat")
	TObjectPtr<class UPhysicsAsset> HitPhysicsAsset;

public:
	class UCameraComponent* GetCamera() const { return Camera; }
	class USpringArmComponent* GetSpringArm() const { return SpringArm; }
	class UPlayerMoveComponent* GetMoveComp() const { return MoveComp; }
	class UPlayerWeaponComponent* GetWeaponComp() const { return WeaponComp; }
	class UPlayerCoverComponent* GetCoverComp() const { return CoverComp; }

	// 조준 시점: 사격 트레이스·조준 상체·총이 벽에 걸렸나 판정이 쓰는 눈 위치와 방향.
	// 플레이어는 카메라, 적(AI)은 머리 위치와 컨트롤 회전을 쓴다.
	virtual void GetAimView(FVector& OutLoc, FVector& OutDir) const;
	// 몸 컴포넌트 로그를 Verbose로 낮출지 (AI가 조종하는 몸이면 true: 여러 명 로그가 쏟아지지 않게)
	bool IsBodyLogVerbose() const { return !IsPlayerControlled(); }

	// Called every frame
	virtual void Tick(float DeltaTime) override;

	// Called to bind functionality to input
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

};
