#include "Objective/ObjectiveActor.h"

#include "Objective/ObjectiveSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

AObjectiveActor::AObjectiveActor()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> PingMat(TEXT("/Game/Materials/M_ObjectivePing.M_ObjectivePing"));
	if (PingMat.Succeeded())
		PingMaterial = PingMat.Object;
}

void AObjectiveActor::BeginPlay()
{
	Super::BeginPlay();
	if (UObjectiveSubsystem* Sub = GetWorld()->GetSubsystem<UObjectiveSubsystem>())
		Sub->Register(this);
}

void AObjectiveActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UObjectiveSubsystem* Sub = GetWorld() ? GetWorld()->GetSubsystem<UObjectiveSubsystem>() : nullptr)
		Sub->Unregister(this);
	Super::EndPlay(EndPlayReason);
}

void AObjectiveActor::Complete()
{
	if (bDone)
		return;
	bDone = true;
	SetHighlight(0.f);
	if (Kind == EObjectiveKind::Pickup)
	{
		SetActorHiddenInGame(true);
		SetActorEnableCollision(false);
	}
	OnCompleted();
}

void AObjectiveActor::SetHighlight(float Alpha)
{
	if (!Mesh || !PingMaterial || (Alpha <= 0.f && LastAlpha <= 0.f))
		return;
	LastAlpha = Alpha;
	if (Alpha <= 0.f)
	{
		Mesh->SetOverlayMaterial(nullptr);
		return;
	}
	if (!PingMID)
		PingMID = UMaterialInstanceDynamic::Create(PingMaterial, this);
	PingMID->SetScalarParameterValue(TEXT("Alpha"), Alpha);
	if (Mesh->GetOverlayMaterial() != PingMID)
		Mesh->SetOverlayMaterial(PingMID);
}
