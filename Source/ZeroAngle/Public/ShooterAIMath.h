#pragma once

#include "CoreMinimal.h"

// 월드 없이 계산하는 AI 조종 규칙 (UShooterAIDriver가 쓴다)
struct ZEROANGLE_API FShooterAIMath
{
	// 월드 이동 방향을 플레이어 이동 입력(X 앞, Y 오른쪽, 컨트롤 Yaw 기준, 길이 1)으로 바꾼다. 방향이 없으면 0.
	static FVector2D WorldDirToInput(const FVector& WorldDir, float ControlYaw);

	// 조준 회전을 Desired 쪽으로 초당 MaxYawRate·MaxPitchRate(도)만큼만 돌린다 (짧은 쪽으로, 넘지 않게)
	static FRotator StepAim(const FRotator& Current, const FRotator& Desired, float MaxYawRate, float MaxPitchRate, float DeltaTime);

	// 경로 점 Index에 (수평으로) ReachRadius 안까지 왔으면 다음 점으로 넘긴다. 다 지나면 Points.Num().
	static int32 AdvancePathIndex(const TArray<FVector>& Points, int32 Index, const FVector& Location, float ReachRadius);
};
