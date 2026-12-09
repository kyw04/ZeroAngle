#pragma once

#include "CoreMinimal.h"
#include "PlayerBaseComponent.h"
#include "AimInputResolver.h"
#include "WeaponTypes.h"
#include "PlayerWeaponComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnAimStateChanged, EAimState, NewState);

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPlayerWeaponComponent : public UPlayerBaseComponent
{
	GENERATED_BODY()

public:
	UPlayerWeaponComponent();

	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure)
	EAimState GetAimState() const { return AimState; }

	UFUNCTION(BlueprintCallable)
	void SetAimState(EAimState NewState);

	UPROPERTY(BlueprintAssignable)
	FOnAimStateChanged OnAimStateChanged;

protected:
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputAction> AimAction;

private:
	void AimPressed();
	void AimReleased();

	EAimState AimState = EAimState::None;
	FAimInputResolver AimResolver;
	double AimPressTime = 0.0;
};
