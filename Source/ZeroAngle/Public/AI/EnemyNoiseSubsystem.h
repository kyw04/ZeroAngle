#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/Interface.h"
#include "AI/EnemyAITypes.h"
#include "EnemyNoiseSubsystem.generated.h"

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UNoiseListener : public UInterface
{
	GENERATED_BODY()
};

/** 소리를 들을 수 있는 객체 (ISP: 이것 하나만 구현하면 됨) */
class ZEROANGLE_API INoiseListener
{
	GENERATED_BODY()

public:
	virtual void OnNoiseHeard(const FNoiseEvent& Noise) = 0;
};

/** 소리 이벤트 중계. 발생자는 누가 듣는지 모름 (옵저버 패턴) */
UCLASS()
class ZEROANGLE_API UEnemyNoiseSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void RegisterListener(UObject* Listener);
	void UnregisterListener(UObject* Listener);
	void ReportNoise(const FNoiseEvent& Noise);

	/** 플레이어 발소리 / 총소리 / 착탄음 등에서 호출 */
	UFUNCTION(BlueprintCallable, Category = "AI|Noise", meta = (WorldContext = "WorldContextObject"))
	static void ReportNoiseEvent(UObject* WorldContextObject, FVector Location, float Loudness,
								 AActor* Instigator, ENoiseType Type = ENoiseType::Generic);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	TArray<TWeakObjectPtr<UObject>> Listeners;
};