#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GameOverWidget.generated.h"

class UButton;

// 게임 오버 화면: [다시 시작] 버튼을 누르면 알린다. 무엇을 할지는 듣는 쪽(게임 규칙)이 정한다.
// 글자·배치는 위젯 블루프린트(WBP_GameOver)에서 꾸미고, 버튼 이름만 RestartButton으로 맞춘다.
UCLASS()
class ZEROANGLE_API UGameOverWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	FSimpleMulticastDelegate OnRestartRequested;

	// 화면이 뜰 때 포커스를 줄 위젯 (Enter·Space·패드 확인으로도 다시 시작)
	UWidget* GetFocusTarget() const;

protected:
	virtual void NativeConstruct() override;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UButton> RestartButton;

private:
	UFUNCTION()
	void HandleRestartClicked();
};
