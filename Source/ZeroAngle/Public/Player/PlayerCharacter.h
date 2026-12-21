#pragma once

#include "CoreMinimal.h"
#include "InputActionValue.h"
#include "Character/ShooterCharacter.h"
#include "PlayerCharacter.generated.h"

class UPlayerHealthComponent;

// 플레이어가 조종하는 몸: 공용 몸에 카메라·입력·HUD·미션 상호작용을 더한다.
// 죽으면 게임 규칙(IPlayerDeathHandler)에 알린다.
UCLASS()
class ZEROANGLE_API APlayerCharacter : public AShooterCharacter
{
	GENERATED_BODY()

public:
	APlayerCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void BeginPlay() override;
	virtual void HandleBodyDeath() override;

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputMappingContext> InputMappingContext;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<class UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<class UAimCameraComponent> AimCameraComp;

	// 미션 목표 상호작용/찾기 (F)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<class UPlayerObjectiveComponent> ObjectiveComp;

	// 시작 때 화면에 올리는 HUD (WBP_ShooterHUD)
	UPROPERTY(EditAnywhere, Category = UI)
	TSubclassOf<class UShooterHUDWidget> HUDClass;

	UPROPERTY(Transient)
	TObjectPtr<class UShooterHUDWidget> HUD;

public:
	class UCameraComponent* GetCamera() const { return Camera; }
	class USpringArmComponent* GetSpringArm() const { return SpringArm; }
	class UPlayerObjectiveComponent* GetObjectiveComp() const { return ObjectiveComp; }
	const class UInputMappingContext* GetInputMappingContext() const { return InputMappingContext; }
	UPlayerHealthComponent* GetPlayerHealthComp() const;

	// 플레이어는 카메라 위치와 방향으로 조준한다
	virtual void GetAimView(FVector& OutLoc, FVector& OutDir) const override;

	virtual void Tick(float DeltaTime) override;
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;
};
