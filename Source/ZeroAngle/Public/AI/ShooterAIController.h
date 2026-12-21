#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "ShooterAIController.generated.h"

/** 적 AI 컨트롤러: 컨트롤 회전(조준 Yaw·Pitch)은 UShooterAIDriver가 정한다.
 *  엔진 기본은 초점이 폰이 아니면 매 프레임 Pitch를 0으로 되돌려, 아래·위 목표(앉은 플레이어 등)를 수평으로 쏘게 된다. */
UCLASS()
class ZEROANGLE_API AShooterAIController : public AAIController
{
	GENERATED_BODY()

public:
	virtual void UpdateControlRotation(float DeltaTime, bool bUpdatePawn = true) override;
};
