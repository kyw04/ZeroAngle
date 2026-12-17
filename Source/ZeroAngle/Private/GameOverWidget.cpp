#include "GameOverWidget.h"

#include "Components/Button.h"

void UGameOverWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (RestartButton)
	{
		RestartButton->OnClicked.AddUniqueDynamic(this, &UGameOverWidget::HandleRestartClicked);
		RestartButton->SetKeyboardFocus();
	}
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
