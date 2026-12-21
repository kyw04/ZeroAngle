#include "Player/PlayerObjectiveComponent.h"

#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "Objective/ObjectiveActor.h"
#include "Objective/ObjectiveMath.h"
#include "Objective/ObjectiveSubsystem.h"
#include "UObject/ConstructorHelpers.h"

UPlayerObjectiveComponent::UPlayerObjectiveComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinder<UInputAction> Interact(TEXT("/Game/Input/IA_Interact.IA_Interact"));
	if (Interact.Succeeded())
		InteractAction = Interact.Object;
}

UObjectiveSubsystem* UPlayerObjectiveComponent::GetObjectives() const
{
	const UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UObjectiveSubsystem>() : nullptr;
}

bool UPlayerObjectiveComponent::CanInteractNow() const
{
	const UObjectiveSubsystem* Objectives = GetObjectives();
	const AObjectiveActor* Current = Objectives ? Objectives->GetCurrent() : nullptr;
	if (!Current || !Me || Me->IsBodyDead())	// 살아 있어야 한다
		return false;
	return FObjectiveMath::CanInteract(Me->GetActorLocation(), Me->GetControlRotation().Vector(), Current->GetActorLocation(),
		InteractRange, InteractAngle);
}

void UPlayerObjectiveComponent::SetupPlayerInputBinding(UEnhancedInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputBinding(PlayerInputComponent);
	if (InteractAction)
		PlayerInputComponent->BindAction(InteractAction, ETriggerEvent::Started, this, &UPlayerObjectiveComponent::HandleInteractKey);
	else
		UE_LOG(LogTemp, Warning, TEXT("[Objective] InteractAction이 비어 있어 F 키가 동작하지 않음 (IA_Interact 필요)"));
}

void UPlayerObjectiveComponent::HandleInteractKey()
{
	UObjectiveSubsystem* Objectives = GetObjectives();
	if (!Objectives || !Me || Me->IsBodyDead())
		return;
	if (CanInteractNow())
		Objectives->CompleteCurrent();
	else
		Objectives->TryPing();
}
