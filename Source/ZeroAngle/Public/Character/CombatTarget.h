#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "CombatTarget.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UCombatTarget : public UInterface
{
	GENERATED_BODY()
};

// 적이 노리는 목표. 적 AI는 목표의 구체 클래스 대신 이것만 묻는다.
class ZEROANGLE_API ICombatTarget
{
	GENERATED_BODY()

public:
	// 살아 있어 노릴 가치가 있는가 (죽은 목표는 보이지 않고 들리지 않는 것으로 친다)
	virtual bool IsCombatAlive() const = 0;
};
