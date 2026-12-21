#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ShootingTarget.generated.h"

// 맞으면 뒤로 넘어졌다가 잠시 뒤 다시 일어서는 표적. 넘어진 동안의 피격은 무시한다.
UCLASS()
class ZEROANGLE_API AShootingTarget : public AActor
{
	GENERATED_BODY()

public:
	AShootingTarget();

	virtual void Tick(float DeltaTime) override;
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
	                         class AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintPure)
	bool IsStanding() const { return State == EState::Standing; }

	// 넘어지는 데 걸리는 시간
	UPROPERTY(EditAnywhere, Category = Target)
	float FallTime = 0.2f;

	// 넘어진 채로 있는 시간
	UPROPERTY(EditAnywhere, Category = Target)
	float DownTime = 3.f;

	// 일어서는 데 걸리는 시간
	UPROPERTY(EditAnywhere, Category = Target)
	float RiseTime = 0.4f;

private:
	enum class EState : uint8 { Standing, Falling, Down, Rising };

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Pivot;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Board;

	EState State = EState::Standing;
	float StateTime = 0.f;
};
