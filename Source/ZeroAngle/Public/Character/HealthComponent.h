#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weapon/WeaponTypes.h"
#include "HealthComponent.generated.h"

// 죽음: Killer = 마지막 피해를 준 쪽(모르면 null)
DECLARE_MULTICAST_DELEGATE_OneParam(FOnDeath, AActor* /*Killer*/);
// 체력 변화: Delta < 0 피해, > 0 회복. Instigator = 피해를 준 쪽(회복이거나 모르면 null)
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnDamaged, float /*NewHealth*/, float /*Delta*/, AActor* /*Instigator*/);

// 공용 체력. 사망 이벤트는 한 번만 나가고 체력은 음수가 되지 않는다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "1"))
	float MaxHealth = 100.f;

	UFUNCTION(BlueprintPure)
	float GetHealth() const { return Health < 0.f ? MaxHealth : Health; }

	UFUNCTION(BlueprintPure)
	bool IsDead() const { return bDead; }

	// 0~1. 죽으면 0
	UFUNCTION(BlueprintPure)
	float GetHealthRatio() const { return MaxHealth > 0.f ? GetHealth() / MaxHealth : 0.f; }

	UFUNCTION(BlueprintCallable)
	void ResetHealth();

	// 피해를 적용한다. 이미 죽었거나 피해가 0 이하면 None, 이번 피해로 죽으면 Kill, 아니면 Body.
	// 헤드샷 구분(Head)은 부위를 아는 호출자가 한다.
	// Instigator는 알림(OnDamaged·OnDeath)에 그대로 실린다.
	EHitKind ApplyDamage(float Amount, AActor* Instigator = nullptr);

	// 회복한다. 실제로 오른 양을 반환한다 (죽었거나 Amount <= 0이면 0, MaxHealth를 넘지 않음).
	// OnDamaged를 (새 체력, +오른 양, null)으로 알린다.
	float Heal(float Amount);

	FOnDeath OnDeath;
	FOnDamaged OnDamaged;

private:
	// 음수는 "아직 초기화 안 됨" = MaxHealth. BeginPlay 없이 NewObject로 만들어도 동작하게 한다.
	float Health = -1.f;
	bool bDead = false;
};
