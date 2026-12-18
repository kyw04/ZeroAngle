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

// 엄폐 전환 클립 종류. 재생하는 동안 조작을 막는다.
UENUM(BlueprintType)
enum class ECoverTransition : uint8
{
	None,
	Enter,		// 벽에 붙기
	Exit,		// 벽에서 떨어지기
	Turn,		// 벽에 붙은 채 보는 쪽 바꾸기
	ToCover,	// 옆에 떨어진 다른 벽으로 건너가기
	AimReturn	// 조준을 풀고 벽 쪽에서 몸을 돌려 다시 벽을 등지기
};

// 엄폐 키(E)를 눌렀을 때 할 일.
UENUM(BlueprintType)
enum class ECoverKeyAction : uint8
{
	None,			// 무시 (조준·전환 중)
	Approach,		// 앞의 벽으로 다가가 붙기
	CrossOrExit,	// 벽 끝: 옆 벽으로 건너가고, 없으면 떼기
	Exit			// 떼기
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
