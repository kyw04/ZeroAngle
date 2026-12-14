#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyHealthComponent.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnEnemyDamaged, float /*Damage*/, AActor* /*Attacker*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnEnemyDied, AActor* /*Killer*/);

/** 체력만 관리 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyHealthComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyHealthComponent();

	UPROPERTY(EditAnywhere, Category = "Health", meta = (ClampMin = "1"))
	float MaxHealth = 100.f;

	float ApplyDamage(float Amount, AActor* Attacker);

	UFUNCTION(BlueprintPure, Category = "Health")
	bool IsDead() const { return Health <= 0.f; }

	UFUNCTION(BlueprintPure, Category = "Health")
	float GetHealthRatio() const { return MaxHealth > 0.f ? Health / MaxHealth : 0.f; }

	FOnEnemyDamaged OnDamaged;
	FOnEnemyDied OnDied;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleInstanceOnly, Category = "Health")
	float Health = 100.f;
};