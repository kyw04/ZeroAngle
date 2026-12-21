// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/ShooterComponentBase.h"

// Sets default values for this component's properties
UShooterComponentBase::UShooterComponentBase()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = true;
	bWantsInitializeComponent = true;

	// ...
}


// Called when the game starts
void UShooterComponentBase::BeginPlay()
{
	Super::BeginPlay();
}


// Called every frame
void UShooterComponentBase::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// ...
}

void UShooterComponentBase::InitializeComponent()
{
	Super::InitializeComponent();
	
	Me = Cast<AShooterCharacter>(GetOwner());
}
