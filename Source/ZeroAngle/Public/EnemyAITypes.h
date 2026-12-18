#pragma once

#include "CoreMinimal.h"
#include "EnemyAITypes.generated.h"

UENUM(BlueprintType)
enum class EEnemyStateId : uint8
{
	Idle,
	Patrol,
	Suspicious,		// 멈춰서 자극 방향 주시
	Investigate,	// 자극 위치로 이동
	Search,			// 주변 수색
	Return,			// 순찰 경로 복귀
	Combat,			// 교전 (위치 선정 + 사격)
	Stagger,		// 저지력 누적 경직
	Dead
};

UENUM(BlueprintType)
enum class ENoiseType : uint8
{
	Generic,
	Footstep,
	Gunshot,
	Impact,
	AllyShout		// 적끼리 "찾았다!" 호출
};

UENUM(BlueprintType)
enum class EStimulusType : uint8
{
	Hearing,
	Ally
};

/** 월드에 퍼지는 소리 */
USTRUCT(BlueprintType)
struct FNoiseEvent
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite)
	FVector Location = FVector::ZeroVector;

	/** AllyShout: 동료에게 알려줄 대상 위치. 일반 소리는 Location 과 같음 */
	UPROPERTY(BlueprintReadWrite)
	FVector InfoLocation = FVector::ZeroVector;

	/** 1 = 듣는 쪽 HearingRange 만큼 들림 (총소리 2, 발소리 0.3 정도) */
	UPROPERTY(BlueprintReadWrite)
	float Loudness = 1.f;

	UPROPERTY(BlueprintReadWrite)
	ENoiseType Type = ENoiseType::Generic;

	UPROPERTY()
	TWeakObjectPtr<AActor> Instigator;
};

/** 지각(Perception) → 인지(Awareness) 로 전달되는 자극 */
struct FEnemyStimulus
{
	EStimulusType Type = EStimulusType::Hearing;
	FVector Location = FVector::ZeroVector;
	float Intensity = 0.f;	// 클수록, 가까울수록 큼
	TWeakObjectPtr<AActor> Source;
};

/** 시야 판정 결과 */
struct FSightResult
{
	bool bVisible = false;
	float Factor = 0.f;		// 발견 속도 계수
	float Distance = 0.f;
	float Angle = 0.f;		// 보는 방향과 목표 사이 수평 각도 (진단용)
	FString WhyNot;			// 안 보이는 이유 (진단용)
};