#pragma once

// 플레이어 동작 테스트(엄폐·이동)용: 맵에 놓인 적이 결과를 흔들지 않게 한다.
// 적은 플레이어를 쏘고(무적으로 막음), 플레이어 곁의 같은 벽으로 엄폐하러 와서 엄폐 이동 길과 카메라를 막는다(PIE 월드에서만 지움).
#include "CoreMinimal.h"
#include "EngineUtils.h"
#include "AI/Enemy.h"
#include "Player/PlayerCharacter.h"

namespace PlayerTestIsolation
{
	inline void Isolate(APlayerCharacter* Player)
	{
		if (!Player)
			return;
		Player->SetCanBeDamaged(false);
		UWorld* World = Player->GetWorld();
		if (!World || !World->IsGameWorld())
			return;
		int32 Removed = 0;
		for (TActorIterator<AEnemy> It(World); It; ++It)
		{
			It->Destroy();
			++Removed;
		}
		if (Removed > 0)
			UE_LOG(LogTemp, Display, TEXT("[Test] 플레이어 동작 테스트: 맵의 적 %d명을 치움"), Removed);
	}
}
