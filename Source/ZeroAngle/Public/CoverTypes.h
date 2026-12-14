#pragma once

#include "CoreMinimal.h"
#include "CoverTypes.generated.h"

// 엄폐물 높이. Low는 웅크려 숨고, High는 서서 숨는다.
UENUM(BlueprintType)
enum class ECoverHeight : uint8
{
	None,
	Low,
	High
};

// 벽을 바라볼 때 기준의 좌우.
UENUM(BlueprintType)
enum class ECoverSide : uint8
{
	Left,
	Right
};

// 엄폐 중 이동 입력을 해석한 결과.
UENUM(BlueprintType)
enum class ECoverMove : uint8
{
	Stay,
	MoveLeft,
	MoveRight,
	Leave,
	BlockedLeft,
	BlockedRight
};

// 트레이스로 알아낸 벽 정보. 좌우는 벽을 바라볼 때 기준이다.
USTRUCT(BlueprintType)
struct FCoverInfo
{
	GENERATED_BODY()

	// 벽에서 캐릭터 쪽으로 향하는 수평 법선
	UPROPERTY(BlueprintReadOnly)
	FVector WallNormal = FVector::ZeroVector;

	// 허리 높이 트레이스가 벽에 닿은 점
	UPROPERTY(BlueprintReadOnly)
	FVector WallPoint = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly)
	ECoverHeight Height = ECoverHeight::None;

	UPROPERTY(BlueprintReadOnly)
	bool bAtLeftEdge = false;
	UPROPERTY(BlueprintReadOnly)
	bool bAtRightEdge = false;

	// 끝 너머에 같은 엄폐물의 옆면(바깥 모서리)이 있는지
	UPROPERTY(BlueprintReadOnly)
	bool bLeftCorner = false;
	UPROPERTY(BlueprintReadOnly)
	bool bRightCorner = false;

	UPROPERTY(BlueprintReadOnly)
	FVector LeftCornerNormal = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly)
	FVector RightCornerNormal = FVector::ZeroVector;
};
