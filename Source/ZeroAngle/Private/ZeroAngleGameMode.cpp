#include "ZeroAngleGameMode.h"

#include "GameOverWidget.h"
#include "TPSPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

void AZeroAngleGameMode::HandlePlayerDeath(ATPSPlayer* Player)
{
	if (bGameOver || !Player)
		return;
	bGameOver = true;
	DeadPlayerController = Cast<APlayerController>(Player->GetController());
	GetWorldTimerManager().SetTimer(GameOverTimer, this, &AZeroAngleGameMode::ShowGameOver, FMath::Max(GameOverDelay, 0.01f), false);
}

void AZeroAngleGameMode::ShowGameOver()
{
	APlayerController* PC = DeadPlayerController.Get();
	if (!PC)
		PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC)
		return;

	UClass* WidgetClass = GameOverWidgetClass.LoadSynchronous();
	UGameOverWidget* Widget = WidgetClass ? CreateWidget<UGameOverWidget>(PC, WidgetClass) : nullptr;
	if (!Widget)
	{
		UE_LOG(LogTemp, Warning, TEXT("[GameMode] 게임 오버 위젯을 만들 수 없음: %s"), *GameOverWidgetClass.ToString());
		return;
	}
	Widget->OnRestartRequested.AddUObject(this, &AZeroAngleGameMode::RestartLevel);
	Widget->SetIsFocusable(true);	// UI 전용 입력에서 포커스를 받을 수 있어야 한다
	Widget->AddToViewport(100);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Widget->GetFocusTarget()->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
	UE_LOG(LogTemp, Display, TEXT("[GameMode] 게임 오버"));
}

void AZeroAngleGameMode::RestartLevel()
{
	if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
	}
	UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));
}
