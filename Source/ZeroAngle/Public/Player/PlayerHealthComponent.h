#pragma once

#include "CoreMinimal.h"
#include "Character/HealthComponent.h"
#include "PlayerHealthComponent.generated.h"

// 플레이어 체력: 공용 체력에 "잠깐 안 맞으면 회복"을 더한다. 화면·죽음 처리는 모른다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UPlayerHealthComponent : public UHealthComponent
{
	GENERATED_BODY()

public:
	UPlayerHealthComponent();

	// 마지막으로 맞은 뒤 회복을 시작하기까지 기다리는 시간(초)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health|Regen", meta = (ClampMin = "0"))
	float RegenDelay = 4.f;

	// 초당 회복량. 0이면 회복하지 않는다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Health|Regen", meta = (ClampMin = "0"))
	float RegenPerSecond = 25.f;

	float GetTimeSinceHit() const { return TimeSinceHit; }

	// 맞았다: 회복 대기를 처음부터 센다
	void NotifyHit() { TimeSinceHit = 0.f; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	void HandleDamaged(float NewHealth, float Delta, AActor* Instigator);

	float TimeSinceHit = 1000.f;
};
