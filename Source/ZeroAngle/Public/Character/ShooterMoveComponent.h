// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterComponentBase.h"
#include "Character/LocomotionTypes.h"
#include "Components/ActorComponent.h"
#include "ShooterMoveComponent.generated.h"


struct FInputActionValue;

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UShooterMoveComponent : public UShooterComponentBase
{
	GENERATED_BODY()

public:
	// Sets default values for this component's properties
	UShooterMoveComponent();

protected:
	// Called when the game starts
	virtual void BeginPlay() override;

	// za.DebugMoveBlock: 이동이 막힐 때 무엇에 막혔는지 로그로 남긴다 (낮은 턱 못 오르는 문제 진단)
	UFUNCTION()
	void OnCapsuleHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);
	void LogMoveBlock(const TCHAR* Who, const FHitResult& Hit) const;
public:
	// 마지막으로 벽 밀기 검사가 이동 입력을 막은 시각과 그 물체 (AI 제자리 멈춤 진단용)
	double LastWallBlockTime = -1000.0;
	FString LastWallBlockWhat;
private:
	mutable double LastMoveBlockLog = 0.0;

public:
	// Called every frame
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;
	virtual void SetupPlayerInputBinding(class UEnhancedInputComponent* PlayerInputComponent) override;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> MoveAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> LookAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> WalkAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> SprintAction;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = Input)
	TObjectPtr<class UInputAction> CrouchAction;
	
	UPROPERTY(EditAnywhere, Category = WallStop)
	float WallStopAngle = 30.0f;
	UPROPERTY(EditAnywhere, Category = WallStop)
	float WallCheckDistance = 20.0f;
	
	// 보행 상태별 이동 수치. 비워 두면 ULocomotionSettings의 기본값을 쓴다.
	UPROPERTY(EditAnywhere, Category = Gait)
	TObjectPtr<class ULocomotionSettings> LocomotionSettings;
	
	bool bWalkToggled = false;
	bool bSprintHeld = false;

	// 테스트용 자동 조종: PIE 중 MCP로 값을 바꿔 키 입력 없이 이동 상태를 재현한다.
	// bDebugDrive가 켜져 있는 동안 Gait, 웅크림, 이동 입력을 아래 값으로 덮어쓴다.
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDebugDrive = false;
	UPROPERTY(EditAnywhere, Category = Debug)
	FVector2D DebugMoveInput = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, Category = Debug)
	EGait DebugGait = EGait::Run;
	UPROPERTY(EditAnywhere, Category = Debug)
	bool bDebugCrouch = false;
	// 카메라(컨트롤러) Yaw를 초당 이 각도(도)만큼 돌린다. 카메라를 돌리면서 이동하는 상황 재현용
	UPROPERTY(EditAnywhere, Category = Debug)
	float DebugYawRate = 0.0f;

	void Look(const FInputActionValue& InputValue);
	void Move(const FInputActionValue& Value);
	// bSkipWallStop: 벽 밀기 검사로 입력을 막지 않는다 (AI가 길을 따라갈 때: 문틀·모서리에 걸려 제자리에 서지 않게)
	void MoveByInput(const FVector2D& Input, bool bSkipWallStop = false);
	void TickDebugDrive(float DeltaTime);
	// 이동 방향으로 걸을 수 없는 벽을 밀고 있는지. 참이면 OutWallNormal에 벽의 수평 법선을 넣는다.
	bool IsPushingIntoWall(const FVector& MoveDir, FVector* OutWallNormal = nullptr, FHitResult* OutHit = nullptr) const;
	void ToggleWalk();
	void StartSprint();
	void StopSprint();
	void ToggleCrouch();
	// 조준 중엔 전력질주가 불가하므로 Walk/Run만 돌려준다.
	EGait GetGait() const;
	const struct FGaitSettings& GetCurrentGaitSettings() const;
	void ApplyGaitSettings();
	
	void PlayerJump();

	// 조준 중엔 몸이 이동 방향이 아니라 카메라 방향을 바라보며 스트레이프한다.
	void SetStrafe(bool bStrafe);
	bool IsStrafing() const { return bStrafing; }
	bool IsAiming() const;

	bool bStrafing = false;
};
