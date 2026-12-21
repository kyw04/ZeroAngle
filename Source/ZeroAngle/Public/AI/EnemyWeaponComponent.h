#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Weapon/HitscanLibrary.h"
#include "EnemyWeaponComponent.generated.h"

class AEnemy;
class AWeapon;
class UShooterWeaponComponent;
class UShooterAIDriver;
struct FHitscanResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnEnemyShotFired, FVector, MuzzleLocation, FVector, ImpactLocation, bool, bHitSomething);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnEnemyReloadStarted);

/** 사격 결정만 한다: 반응 시간·점사·조준 오차(퍼짐)·견제 빗나감·아군 오사 방지로 조준점과 쏠 때를 정해
 *  드라이버(UShooterAIDriver)로 플레이어와 같은 공용 무기(UShooterWeaponComponent)를 쏘고 장전한다. */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyWeaponComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyWeaponComponent();

	UPROPERTY(EditAnywhere, Category = "Weapon")
	TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Bullet;	// 탄과 같은 채널: 사선의 아군 몸도 막힌 것으로 본다

	// ---------- 발사 ----------
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	int32 BurstMin = 2;

	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	int32 BurstMax = 4;

	/** 점사 안 발 사이 간격 (공용 무기의 연사 속도보다 빠르면 무기 쪽이 정한다) */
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

	/** 쏘지 않을 때 탄창이 이 비율 아래면 미리 장전 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float ReloadBelowRatio = 0.3f;

	/** 조준점 방향에서 이 각도(도) 안에 들어와야 방아쇠를 당긴다 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float FireAimTolerance = 2.f;

	/** 사격을 멈춘 뒤 이 시간 동안 다시 쏘지 않으면 조준(팔 뻗기)을 푼다 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Fire")
	float AimHoldTime = 1.2f;

	// ---------- 조준 오차 (원뿔 반각, 도) ----------
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float BaseSpread = 1.5f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float MaxSpread = 12.f;

	/** 한 발 쏠 때마다 늘어나는 오차 (반동) */
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float SpreadPerShot = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float SpreadRecoveryRate = 3.f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float MovingSpreadMultiplier = 1.7f;

	/** 조준 직후 첫 발 오차 배율 → AimSettleTime 동안 1까지 줄어듦 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float FirstShotSpreadMultiplier = 3.f;

	/** 마지막으로 쏘려던 뒤 이 시간 안에 다시 쏘면 조준 안정을 처음부터 하지 않고 반응 시간도 절반 (숨었다 바로 나와도 이득이 없게) */
	UPROPERTY(EditAnywhere, Category = "AI|Weapon")
	float ReacquireGrace = 2.f;

	/** 플레이어를 엄폐 밖에서 계속 본 시간이 Start를 넘으면 퍼짐이 줄기 시작해 Full에서 MinMultiplier배가 된다 */
	UPROPERTY(EditAnywhere, Category = "AI|Weapon")
	float ExposedAccuracyStart = 1.5f;
	UPROPERTY(EditAnywhere, Category = "AI|Weapon")
	float ExposedAccuracyFull = 5.f;
	UPROPERTY(EditAnywhere, Category = "AI|Weapon")
	float ExposedAccuracyMinMultiplier = 0.5f;

	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float AimSettleTime = 0.8f;

	/** 견제 사격 시 일부러 빗나가게 하는 거리 */
	UPROPERTY(EditAnywhere, Category = "Weapon|Spread")
	float SuppressiveMissOffset = 180.f;

	UPROPERTY(BlueprintAssignable, Category = "Weapon")
	FOnEnemyShotFired OnShotFired;

	UPROPERTY(BlueprintAssignable, Category = "Weapon")
	FOnEnemyReloadStarted OnReloadStarted;

	void SetTarget(AActor* NewTarget);
	void StartFiring(bool bInSuppressive);
	/** 제압 사격: 목표가 아니라 Point(숨은 엄폐물 쪽)를 쏜다. 사이에 벽이 있어도 쏜다 */
	void StartSuppressingAt(const FVector& Point);
	bool IsSuppressingAtPoint() const { return bFireAtPoint && bTriggerHeld; }
	void StopFiring();
	bool IsTriggerHeld() const { return bTriggerHeld; }

	/** 피격 등으로 사격 중단 + 조준 다시 */
	void Interrupt(float Duration);

	/** 사격을 멈추고 조준도 바로 푼다 (경직·사망) */
	void StopAll();

	void SetExternalSpreadMultiplier(float Multiplier) { ExternalSpreadMultiplier = FMath::Max(0.1f, Multiplier); }

	/** 벽/아군에 막히지 않았는지 (0.15초 캐시) */
	bool HasClearShot();

	UFUNCTION(BlueprintPure, Category = "Weapon")
	float GetCurrentSpread() const;

	UFUNCTION(BlueprintPure, Category = "Weapon")
	bool IsReloading() const;

	// 지금까지 쏜 발 수 (테스트·디버그용)
	int32 GetShotCount() const { return ShotCount; }
	// 끝난 점사 수 (엄폐에서 내밀어 쏘다 점사 하나가 끝났는지 비교용)
	int32 GetBurstsDone() const { return BurstsDone; }
	bool IsMagEmpty() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UShooterAIDriver* GetDriver() const;
	UShooterWeaponComponent* GetBodyWeapon() const;
	AWeapon* GetGun() const;
	FVector GetMuzzleLocation() const;
	FVector GetTargetCenter(const AActor* TargetActor) const;
	/** 이번 발의 조준점: 목표 가슴 + 견제 빗나감 + 오차 원뿔 */
	FVector PickAimPoint() const;
	void TickReload(float DeltaTime);

	UFUNCTION()
	void HandleBodyShot(const FHitscanResult& Result);

	UPROPERTY()
	TObjectPtr<AEnemy> OwnerEnemy;

	TWeakObjectPtr<AActor> Target;
	bool bTriggerHeld = false;
	bool bFireAtPoint = false;
	FVector FirePoint = FVector::ZeroVector;
	// 마지막으로 방아쇠를 잡고 있던 때 (재포착 판정)
	double LastTriggerTime = -100.0;
	// 목표를 계속 본 시간(목표가 엄폐 중이면 쌓지 않음)과 못 본 시간
	float ExposedTime = 0.f;
	float UnseenTime = 0.f;
	int32 ShotCount = 0;
	int32 BurstsDone = 0;
	bool bSuppressive = false;
	int32 ShotsLeftInBurst = 0;
	float ShotTimer = 0.f;
	float InterruptTimer = 0.f;
	float SettleTimer = 0.f;
	float Bloom = 0.f;
	float ExternalSpreadMultiplier = 1.f;
	float AimReleaseTimer = 0.f;
	// 조준을 이 컴포넌트가 켰는지 (켠 것만 푼다)
	bool bAimRequested = false;
	bool bWasReloading = false;

	// 이번 발의 조준점 (오차 포함). 쏘고 나면 다시 고른다.
	bool bHasShotAim = false;
	FVector ShotAimOffset = FVector::ZeroVector;	// 목표 기준 상대 위치 (목표가 움직여도 따라간다)
	// 방아쇠를 당겼고 아직 발사(공용 무기 OnShotFired)를 못 봤다
	float PendingShotTime = -1.f;

	double LastClearShotCheck = -1.0;
	bool bCachedClearShot = false;
};
