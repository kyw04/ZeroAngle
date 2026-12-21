// UPlayerAnim을 기능별 .cpp로 나누며 둘 이상의 파일이 같이 쓰는 콘솔 변수와 도우미. 정의는 각 기능 파일에 있다.
#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "BonePose.h"

class UClass;

// 애님 BP의 Offset Root Bone 노드 상수(접힌 값)를 찾아 실행 중에 바꾼다 (PlayerAnimMotionMatching.cpp)
uint8* FindOffsetRootRotationMode(UClass* AnimClass);
float* FindOffsetRootMaxRotationError(UClass* AnimClass, float AuthoredValue);
extern TAutoConsoleVariable<float> CVarAimTurnLatchYawRate;
extern TAutoConsoleVariable<float> CVarAimTurnMaxFutureYaw;
extern TAutoConsoleVariable<float> CVarMaxRotationError;
extern TAutoConsoleVariable<float> CVarAimMoveMaxRotationError;
extern TAutoConsoleVariable<float> CVarAimMoveRotationErrorRate;
extern TAutoConsoleVariable<float> CVarHipAimBlendRate;
extern TAutoConsoleVariable<float> CVarAimBlendTime;
extern TAutoConsoleVariable<float> CVarHipAimTurnSpeed;
extern TAutoConsoleVariable<float> CVarAimStopAlignRate;
extern TAutoConsoleVariable<float> CVarFootPlantApart;
extern TAutoConsoleVariable<float> CVarFootPlantTogether;
extern TAutoConsoleVariable<float> CVarAimStopSettleTime;
float CoverMoveStartSpeed(float ClipSpeed);
extern TAutoConsoleVariable<float> CVarADSSpineMaxPitch;
extern TAutoConsoleVariable<float> CVarADSSway;
extern TAutoConsoleVariable<float> CVarADSSwaySmooth;
extern TAutoConsoleVariable<float> CVarADSSwayMax;
extern TAutoConsoleVariable<float> CVarADSSwayFullSpeed;
extern TAutoConsoleVariable<float> CVarADSPoleOut;
extern TAutoConsoleVariable<float> CVarADSPoleDown;
extern TAutoConsoleVariable<float> CVarReadyFwd;
extern TAutoConsoleVariable<float> CVarReadyRight;
extern TAutoConsoleVariable<float> CVarReadyUp;
extern TAutoConsoleVariable<float> CVarReadyPitch;
extern TAutoConsoleVariable<float> CVarReadyYaw;
extern TAutoConsoleVariable<float> CVarReadyRoll;
extern TAutoConsoleVariable<float> CVarReadyPoleOut;
extern TAutoConsoleVariable<float> CVarReadyWallMinFwd;
extern TAutoConsoleVariable<float> CVarReadyPoleDown;
extern TAutoConsoleVariable<float> CVarCoverLowPelvisHeight;
extern TAutoConsoleVariable<float> CVarCoverLowPelvisDrop;
extern TAutoConsoleVariable<float> CVarCoverReloadUpperFollow;
void AimHeadAtPoint(FCompactPose& Pose, const FVector& AimCS, float Alpha);
const FTransform& GripLeftInRight();
