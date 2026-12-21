#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "EnemyDummy.generated.h"

class UHealthComponent;

// 제자리에 서 있는 적. 피격 시 맞은 본이 움찔하고, 사망하면 래그돌이 되었다가 잠시 뒤 원위치로 재등장한다.
UCLASS()
class ZEROANGLE_API AEnemyDummy : public ACharacter
{
	GENERATED_BODY()

public:
	AEnemyDummy();

	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
	                         class AController* EventInstigator, AActor* DamageCauser) override;

	UFUNCTION(BlueprintPure)
	UHealthComponent* GetHealth() const { return Health; }

	// 사망 후 재등장까지 시간
	UPROPERTY(EditAnywhere, Category = Enemy)
	float RespawnDelay = 5.f;

	// 피격 시 맞은 본에 가하는 충격량
	UPROPERTY(EditAnywhere, Category = Enemy)
	float HitImpulse = 4000.f;

	// 피격 반응(물리 블렌드) 지속 시간
	UPROPERTY(EditAnywhere, Category = Enemy)
	float FlinchTime = 0.35f;

protected:
	virtual void BeginPlay() override;

private:
	void OnDeath(AActor* Killer);
	void Respawn();
	void EndFlinch();

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UHealthComponent> Health;

	// 헤드샷 판정용 구. 피직스 에셋의 머리 바디는 트레이스에 잡히지 않아서 별도 컴포넌트로 둔다.
	// 컴포넌트 태그 "Head"로 무기 쪽이 헤드샷을 구분한다.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USphereComponent> HeadHitbox;

	FTransform SpawnTransform;
	FVector MeshRelLoc = FVector::ZeroVector;
	FRotator MeshRelRot = FRotator::ZeroRotator;
	FTimerHandle RespawnTimer;
	FTimerHandle FlinchTimerHandle;
};
