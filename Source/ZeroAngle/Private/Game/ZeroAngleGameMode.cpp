#include "Game/ZeroAngleGameMode.h"

#include "UI/GameOverWidget.h"
#include "Objective/ObjectiveSubsystem.h"
#include "Player/PlayerCharacter.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"

void AZeroAngleGameMode::HandlePlayerDeath(APlayerCharacter* Player)
{
	if (bGameOver || !Player)
		return;
	bGameOver = true;
	DeadPlayerController = Cast<APlayerController>(Player->GetController());
	GetWorldTimerManager().SetTimer(GameOverTimer, this, &AZeroAngleGameMode::ShowGameOver, FMath::Max(GameOverDelay, 0.01f), false);
}

void AZeroAngleGameMode::BeginPlay()
{
	Super::BeginPlay();
	if (UObjectiveSubsystem* Objectives = GetWorld()->GetSubsystem<UObjectiveSubsystem>())
		Objectives->OnAllCompleted.AddUObject(this, &AZeroAngleGameMode::HandleMissionComplete);
}

void AZeroAngleGameMode::HandleMissionComplete()
{
	if (bGameOver)
		return;
	bGameOver = true;
	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC)
		return;
	// 캐릭터와 적을 모두 멈춘다 (화면 UI는 멈춤 중에도 동작한다)
	UGameplayStatics::SetGamePaused(this, true);
	ShowEndScreen(PC, FText::FromString(TEXT("미션 완료")));
	UE_LOG(LogTemp, Display, TEXT("[GameMode] 미션 완료"));
}

void AZeroAngleGameMode::ShowGameOver()
{
	APlayerController* PC = DeadPlayerController.Get();
	if (!PC)
		PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC)
		return;
	ShowEndScreen(PC, FText::FromString(TEXT("GAME OVER")));
	UE_LOG(LogTemp, Display, TEXT("[GameMode] 게임 오버"));
}

void AZeroAngleGameMode::ShowEndScreen(APlayerController* PC, const FText& Title)
{

	UClass* WidgetClass = GameOverWidgetClass.LoadSynchronous();
	UGameOverWidget* Widget = WidgetClass ? CreateWidget<UGameOverWidget>(PC, WidgetClass) : nullptr;
	if (!Widget)
	{
		UE_LOG(LogTemp, Warning, TEXT("[GameMode] 게임 오버 위젯을 만들 수 없음: %s"), *GameOverWidgetClass.ToString());
		return;
	}
	Widget->OnRestartRequested.AddUObject(this, &AZeroAngleGameMode::RestartLevel);
	Widget->SetTitle(Title);
	Widget->SetIsFocusable(true);	// UI 전용 입력에서 포커스를 받을 수 있어야 한다
	Widget->AddToViewport(100);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Widget->GetFocusTarget()->TakeWidget());
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	PC->bShowMouseCursor = true;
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
