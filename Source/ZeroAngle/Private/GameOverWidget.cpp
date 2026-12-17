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

void UGameOverWidget::HandleRestartClicked()
{
	OnRestartRequested.Broadcast();
}
