#include "UI/GameOverWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Kismet/KismetSystemLibrary.h"

void UGameOverWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (RestartButton)
	{
		RestartButton->OnClicked.AddUniqueDynamic(this, &UGameOverWidget::HandleRestartClicked);
		RestartButton->SetKeyboardFocus();
	}
	if (QuitButton)
		QuitButton->OnClicked.AddUniqueDynamic(this, &UGameOverWidget::HandleQuitClicked);
}

void UGameOverWidget::SetTitle(const FText& InTitle)
{
	if (Title)
		Title->SetText(InTitle);
}

void UGameOverWidget::HandleQuitClicked()
{
	UE_LOG(LogTemp, Display, TEXT("[GameOver] 게임 종료 버튼"));
	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

UWidget* UGameOverWidget::GetFocusTarget() const
{
	return RestartButton ? static_cast<UWidget*>(RestartButton) : const_cast<UGameOverWidget*>(this);
}

void UGameOverWidget::HandleRestartClicked()
{
	UE_LOG(LogTemp, Display, TEXT("[GameOver] 다시 시작 버튼"));
	OnRestartRequested.Broadcast();
}
