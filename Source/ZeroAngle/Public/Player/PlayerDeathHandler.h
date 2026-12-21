#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "PlayerDeathHandler.generated.h"

class APlayerCharacter;

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UPlayerDeathHandler : public UInterface
{
	GENERATED_BODY()
};

// 플레이어가 죽었을 때 그다음(게임 오버 등)을 정하는 쪽. 보통 게임 규칙(GameMode)이 구현한다.
// 플레이어 몸은 이 인터페이스만 알고 게임 흐름은 모른다.
class ZEROANGLE_API IPlayerDeathHandler
{
	GENERATED_BODY()

public:
	virtual void HandlePlayerDeath(APlayerCharacter* Player) = 0;
};
