#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "EnemyWeaponComponent.generated.h"

class UDamageType;
class USkeletalMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEnemyShotFired, FVector, MuzzleLocation, FVector, ImpactLocation, bool, bHitSomething);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEnemyReloadStarted);

/** 총: 점사, 탄 퍼짐, 조준 안정화, 재장전, 아군 오사 방지 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyWeaponComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyWeaponComponent();

	// ---------- 데미지 ----------
	UPROPERTY(EditAnywhere, Category = "Weapon|Damage")
	float Damage = 10.f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Damage")
	float Range = 5000.f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Damage")
	TSubclassOf<UDamageType> DamageType;

	UPROPERTY(EditAnywhere, Category = "Weapon|Damage")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;

	// ---------- 발사 ----------
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	int32 BurstMin = 2;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	int32 BurstMax = 4;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float TimeBetweenShots = 0.12f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float BurstIntervalMin = 0.8f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float BurstIntervalMax = 1.6f;

	/** 견제 사격(토큰 없음)일 때 점사 간격 배율 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float SuppressiveIntervalMultiplier = 1.8f;

	/** 사격 시작 전 반응 시간 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float ReactionTimeMin = 0.25f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float ReactionTimeMax = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	int32 MagazineSize = 30;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float ReloadTime = 2.2f;

	// ---------- 탄 퍼짐 (원뿔 반각, 도) ----------
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float BaseSpread = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float MaxSpread = 12.f;

	/** 한 발 쏠 때마다 늘어나는 퍼짐 (반동) */
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float SpreadPerShot = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float SpreadRecoveryRate = 3.f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float MovingSpreadMultiplier = 1.7f;

	/** 조준 직후 첫 발 퍼짐 배율 → AimSettleTime 동안 1까지 줄어듦 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float FirstShotSpreadMultiplier = 3.f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float AimSettleTime = 0.8f;

	/** 견제 사격 시 일부러 빗나가게 하는 거리 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float SuppressiveMissOffset = 180.f;

	UPROPERTY(EditAnywhere, Category = "Weapon")
	FName MuzzleSocketName = TEXT("Muzzle");

	UPROPERTY(BlueprintAssignable, Category = "Weapon")
	FOnEnemyShotFired OnShotFired;

	UPROPERTY(BlueprintAssignable, Category = "Weapon")
	FOnEnemyReloadStarted OnReloadStarted;

	void SetTarget(AActor* NewTarget);
	void StartFiring(bool bInSuppressive);
	void StopFiring();

	/** 피격 등으로 사격 중단 + 조준 다시 */
	void Interrupt(float Duration);

	void SetExternalSpreadMultiplier(float Multiplier) { ExternalSpreadMultiplier = FMath::Max(0.1f, Multiplier); }

	/** 벽/아군에 막히지 않았는지 (0.15초 캐시) */
	bool HasClearShot();

	UFUNCTION(BlueprintPure, Category = "Weapon")
	float GetCurrentSpread() const;

	UFUNCTION(BlueprintPure, Category = "Weapon")
	bool IsReloading() const { return ReloadTimer > 0.f; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	void FireShot();
	void StartReload();
	FVector GetMuzzleLocation() const;
	FVector GetTargetCenter(const AActor* TargetActor) const;
	FVector ComputeAimPoint(const FVector& Muzzle) const;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> OwnerMesh;

	TWeakObjectPtr<AActor> Target;
	bool bTriggerHeld = false;
	bool bSuppressive = false;
	int32 Ammo = 0;
	int32 ShotsLeftInBurst = 0;
	float ShotTimer = 0.f;
	float ReloadTimer = 0.f;
	float InterruptTimer = 0.f;
	float SettleTimer = 0.f;
	float Bloom = 0.f;
	float ExternalSpreadMultiplier = 1.f;

	double LastClearShotCheck = -1.0;
	bool bCachedClearShot = false;
};