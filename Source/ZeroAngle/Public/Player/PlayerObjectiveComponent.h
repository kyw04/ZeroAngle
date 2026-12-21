#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterComponentBase.h"
#include "PlayerObjectiveComponent.generated.h"

class UObjectiveSubsystem;

// F 키: 지금 미션 목표 가까이서 그쪽을 보고 누르면 상호작용(줍기/누르기), 아니면 목표 찾기(반짝임)
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPlayerObjectiveComponent : public UShooterComponentBase
{
	GENERATED_BODY()

public:
	UPlayerObjectiveComponent();

	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) override;

	// 상호작용/찾기 키 (IA_Interact, 기본 F)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> InteractAction;

	UPROPERTY(EditAnywhere, Category = Objective)
	float InteractRange = 200.f;

	// 이 각도 안으로 목표를 보고 있어야 상호작용 (카메라 방향 기준)
	UPROPERTY(EditAnywhere, Category = Objective)
	float InteractAngle = 60.f;

	// 지금 F를 누르면 상호작용이 되는가 (HUD 안내용)
	bool CanInteractNow() const;

private:
	void HandleInteractKey();
	UObjectiveSubsystem* GetObjectives() const;
};
