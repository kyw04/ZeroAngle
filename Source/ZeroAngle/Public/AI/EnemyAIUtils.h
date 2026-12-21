#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"

class UWorld;
class AActor;

/** 여러 컴포넌트가 함께 쓰는 순수 함수 모음 */
namespace EnemyAI
{
	/** 적 AI 액터에 붙는 태그 (아군 판별용) */
	extern ZEROANGLE_API const FName EnemyTag;

	/** 콘솔: ai.EnemyDebug 0/1 */
	ZEROANGLE_API bool IsDebugEnabled();
	// 시야 원뿔 그리기 (선이 많아 따로 끈다, ai.EnemyDebugSight)
	ZEROANGLE_API bool IsSightDebugEnabled();

	ZEROANGLE_API bool IsEnemyAI(const AActor* Actor);

	/** 머리/몸통/다리 중 하나라도 보이면 true (엄폐물 위로 머리만 나와도 보임) */
	ZEROANGLE_API bool HasLineOfSight(const UWorld* World, const FVector& From, const AActor* Target,
									   const AActor* Ignore, ECollisionChannel Channel = ECC_Visibility);

	ZEROANGLE_API bool ProjectToNav(const UObject* WorldContext, const FVector& In, FVector& Out,
									 const FVector& Extent = FVector(200.f, 200.f, 300.f));

	ZEROANGLE_API FVector ProjectToNavOrSelf(const UObject* WorldContext, const FVector& In);

	ZEROANGLE_API bool RandomReachablePoint(const UObject* WorldContext, const FVector& Origin, float Radius, FVector& Out);
}