// UShooterCoverComponent를 기능별 .cpp로 나누며 둘 이상의 파일이 같이 쓰는 콘솔 변수. 정의는 각 기능 파일에 있다.
#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"

extern TAutoConsoleVariable<int32> CVarCoverDebug;
