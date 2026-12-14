#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "EnemyNavigatorComponent.generated.h"

class AAIController;
class ACharacter;

/** 이동/회전 담당. 카메라 통로를 가로지르는 경로는 우회 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UEnemyNavigatorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEnemyNavigatorComponent();

	UPROPERTY(EditAnywhere, Category = "Navigation")
	float TurnSpeed = 8.f;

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
	void StopMove();
	void SetSpeed(float Speed);

	bool IsMoving() const { return bMoving; }
	bool HasArrived() const { return bRequested && !bMoving && !bFailed && !bUsingDetour; }
	bool MoveFailed() const { return bRequested && bFailed; }

	/** 이동 방향과 상관없이 Location 을 바라봄 (교전 중 옆걸음 등) */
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
	AAIController* GetAI() const;
	void IssueMove();
	bool FindCorridorDetour(const FVector& From, const FVector& To, FVector& OutDetour) const;
	void UpdateRotation(float DeltaTime);

	UPROPERTY()
	TObjectPtr<ACharacter> OwnerCharacter;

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