// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterCharacter.h"
#include "Components/ActorComponent.h"
#include "ShooterComponentBase.generated.h"

// 공용 몸(AShooterCharacter)에 붙는 부품의 기반: 소유 몸(Me)을 시작 때 찾아 둔다
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UShooterComponentBase : public UActorComponent
{
	GENERATED_BODY()

public:
	// Sets default values for this component's properties
	UShooterComponentBase();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

	// 이 부품을 가진 몸 (InitializeComponent에서 채움)
	UPROPERTY()
	TObjectPtr<AShooterCharacter> Me;

public:
	// Called every frame
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;
	
	AShooterCharacter* GetOwnerCharacter() const { return Me; }

	virtual void InitializeComponent() override;
	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) {};
};
