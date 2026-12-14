#pragma once

#include "CoreMinimal.h"
#include "GameFramework/DamageType.h"
#include "StoppingPowerDamageType.generated.h"

/**
 * 저지력이 있는 데미지 타입. 무기마다 상속(또는 블루프린트 자식)해서 값만 바꿈.
 * 권총 15 / 소총 25 / 샷건 60 / 저격 100 정도 권장
 */
UCLASS()
class ZEROANGLE_API UStoppingPowerDamageType : public UDamageType
{
	GENERATED_BODY()

public:
	UPROPERTY(EditDefaultsOnly, Category = "Stopping Power")
	float StoppingPower = 25.f;
};