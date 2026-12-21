#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CameraCorridorSubsystem.generated.h"

/**
 * 카메라 ~ 플레이어 사이 구역(통로).
 * 적이 이 안에 서거나 가로질러 가면 화면을 가리므로 이동/위치 선정에서 피함.
 */
UCLASS()
class ZEROANGLE_API UCameraCorridorSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 통로 반경 (적 캡슐 반경 포함해서 넉넉히) */
	float CorridorRadius = 130.f;

	/** 플레이어 바로 앞은 통로에서 제외 (근접했을 때 막힘 방지) */
	float PlayerEndTrim = 100.f;

	/** 2D(Z=0) 통로 선분 */
	bool GetCorridor(FVector& OutStart, FVector& OutEnd) const;
	bool GetCameraView(FVector& OutLocation, FVector& OutForward) const;
	bool IsPointInCorridor(const FVector& Point, float ExtraRadius = 0.f) const;

	/** A→B 이동이 통로를 지나면 true + 우회 지점 */
	bool FindDetour(const FVector& A, const FVector& B, float Margin, FVector& OutDetour) const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
};