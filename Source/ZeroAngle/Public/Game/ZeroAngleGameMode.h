#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Player/PlayerDeathHandler.h"
#include "ZeroAngleGameMode.generated.h"

class UGameOverWidget;

// 게임 규칙: 플레이어가 죽으면 잠시 뒤 게임 오버 화면을 띄우고, [다시 시작]이면 지금 맵을 처음부터 다시 불러온다.
// 폰·컨트롤러 기본값은 AGameModeBase 그대로 둔다 (맵에 놓인 플레이어가 그대로 빙의된다).
UCLASS()
class ZEROANGLE_API AZeroAngleGameMode : public AGameModeBase, public IPlayerDeathHandler
{
	GENERATED_BODY()

public:
	// 게임 오버 화면 위젯
	UPROPERTY(EditAnywhere, Category = "Game Over")
	TSoftClassPtr<UGameOverWidget> GameOverWidgetClass = TSoftClassPtr<UGameOverWidget>(FSoftObjectPath(TEXT("/Game/UI/WBP_GameOver.WBP_GameOver_C")));

	// 쓰러진 뒤 게임 오버 화면이 뜨기까지(초)
	UPROPERTY(EditAnywhere, Category = "Game Over", meta = (ClampMin = "0"))
	float GameOverDelay = 1.5f;

	// IPlayerDeathHandler
	virtual void HandlePlayerDeath(APlayerCharacter* Player) override;

	// 지금 맵을 처음부터 다시 불러온다
	void RestartLevel();

	virtual void BeginPlay() override;

private:
	void ShowGameOver();
	// 마지막 미션 완료: 게임을 멈추고 [다시 시작]/[게임 종료] 화면
	void HandleMissionComplete();
	void ShowEndScreen(APlayerController* PC, const FText& Title);

	TWeakObjectPtr<APlayerController> DeadPlayerController;
	FTimerHandle GameOverTimer;
	bool bGameOver = false;
};
