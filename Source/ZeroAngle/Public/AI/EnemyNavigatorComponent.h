#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyNavigatorComponent.generated.h"

class AEnemy;
class UShooterAIDriver;

/** 이동/바라보기 담당. 몸은 UShooterAIDriver를 통해 플레이어와 같은 입력으로 움직인다. 카메라 통로를 가로지르는 경로는 우회 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyNavigatorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyNavigatorComponent();

	/** SetSpeed가 이 속도 이하면 걷기, SprintSpeedMin 미만이면 달리기, 그 이상이면 전력질주 */
	UPROPERTY(EditAnywhere, Category = "Navigation")
	float WalkSpeedMax = 250.f;

	UPROPERTY(EditAnywhere, Category = "Navigation")
	float SprintSpeedMin = 500.f;

	UPROPERTY(EditAnywhere, Category = "Navigation|LookAround")
	float LookAroundAngle = 60.f;

	UPROPERTY(EditAnywhere, Category = "Navigation|LookAround")
	float LookAroundSpeed = 1.5f;

	/** 카메라-플레이어 사이를 가로지르는 경로 우회 */
	UPROPERTY(EditAnywhere, Category = "Navigation|Camera")
	bool bAvoidCameraCorridor = true;

	UPROPERTY(EditAnywhere, Category = "Navigation|Camera")
	float CorridorMargin = 80.f;

	/** 이동 중 카메라가 움직였을 수 있으니 주기적으로 재검사 */
	UPROPERTY(EditAnywhere, Category = "Navigation|Camera")
	float CorridorRecheckInterval = 0.4f;

	UPROPERTY(EditAnywhere, Category = "Navigation|Camera")
	int32 MaxDetoursPerMove = 2;

	void MoveTo(const FVector& Location, float InAcceptRadius = 50.f);
	void StopMove(const TCHAR* Why = TEXT("?"));
	void SetSpeed(float Speed);

	bool IsMoving() const { return bMoving; }
	bool HasArrived() const { return bRequested && !bMoving && !bFailed && !bUsingDetour; }
	bool MoveFailed() const { return bRequested && bFailed; }

	/** 이동 방향과 상관없이 Location 을 바라봄 (조준점 = 머리·총이 보는 곳) */
	void SetFocus(const FVector& Location);
	void ClearFocus();
	bool IsFacing(const FVector& Location, float ToleranceDeg) const;

	void StartLookAround();
	void StopLookAround() { bLookAround = false; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	UShooterAIDriver* GetDriver() const;
	void IssueMove();
	bool FindCorridorDetour(const FVector& From, const FVector& To, FVector& OutDetour) const;
	void UpdateRotation(float DeltaTime);

	UPROPERTY()
	TObjectPtr<AEnemy> OwnerEnemy;

	FVector Goal = FVector::ZeroVector;
	FVector DetourPoint = FVector::ZeroVector;
	FVector FocusLocation = FVector::ZeroVector;
	float GoalAcceptRadius = 50.f;
	float RecheckTimer = 0.f;
	float LookTime = 0.f;
	float LookBaseYaw = 0.f;
	int32 DetourCount = 0;

	bool bRequested = false;
	bool bMoving = false;
	bool bFailed = false;
	bool bUsingDetour = false;
	bool bHasFocus = false;
	bool bLookAround = false;
};