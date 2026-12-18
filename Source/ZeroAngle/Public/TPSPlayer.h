// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "InputActionValue.h"
#include "GameFramework/Character.h"
#include "CombatTarget.h"
#include "TPSPlayer.generated.h"

class ATPSPlayer;
class UPlayerHealthComponent;

// 맞음: 플레이어 체력이 실제로 깎였을 때. Source = 쏜 쪽(가해 컨트롤러의 폰, 없으면 피해를 준 액터, 둘 다 없으면 null), SourceLocation = 그 위치
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnBodyHit, float /*Damage*/, AActor* /*Source*/, FVector /*SourceLocation*/);
// 죽음: 몸을 쓰러뜨린 직후 한 번
DECLARE_MULTICAST_DELEGATE_OneParam(FOnBodyDied, ATPSPlayer* /*Body*/);

UCLASS()
class ZEROANGLE_API ATPSPlayer : public ACharacter, public ICombatTarget
{
	GENERATED_BODY()

public:
	// Sets default values for this character's properties
	// 파생(적)은 ObjectInitializer로 카메라 부품을 만들지 않을 수 있다: SpringArm·Camera·AimCameraComp는 null일 수 있다
	ATPSPlayer(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;
	
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<class UInputMappingContext> InputMappingContext;
	
	UPROPERTY(VisibleAnywhere)
	class USpringArmComponent* SpringArm;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UCameraComponent* Camera;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UPlayerMoveComponent* MoveComp; 

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UPlayerWeaponComponent* WeaponComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UAimCameraComponent* AimCameraComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	class UPlayerCoverComponent* CoverComp;

	// 미션 목표 상호작용/찾기 (F). 입력은 플레이어만 바인딩한다
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<class UPlayerObjectiveComponent> ObjectiveComp;

	// 플레이어 체력 (회복 포함). 파생(적)은 DoNotCreateDefaultSubobject("PlayerHealth")로 만들지 않는다: null일 수 있다
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UPlayerHealthComponent> HealthComp;

	// 시작 때 화면에 올리는 HUD (WBP_ShooterHUD)
	UPROPERTY(EditAnywhere, Category = UI)
	TSubclassOf<class UShooterHUDWidget> HUDClass;

	UPROPERTY(Transient)
	TObjectPtr<class UShooterHUDWidget> HUD;

	// 살아 있는 몸의 탄 판정(부위별 피직스 바디)용. 메시에 피직스 에셋이 없으면 시작할 때 넣는다.
	UPROPERTY(EditAnywhere, Category = "Combat")
	TObjectPtr<class UPhysicsAsset> HitPhysicsAsset;

	// 쓰러질 때 바꿔 끼우는 래그돌 전용 물리 에셋. 비우면 살아 있을 때 에셋을 그대로 쓴다.
	// 탄 판정용 에셋은 손 바디가 곧은 팔(위팔+아래팔 한 덩어리)에 바로 붙어 있어, 팔꿈치를 굽혀 총을 든 자세에서 래그돌을 켜면
	// 손 관절이 수십 cm 어긋난 채 시작해 물리가 한 번에 당겨 몸 전체가 튄다. 래그돌 에셋은 손 바디를 뺐다.
	UPROPERTY(EditAnywhere, Category = "Combat")
	TObjectPtr<class UPhysicsAsset> RagdollPhysicsAsset;

public:
	class UCameraComponent* GetCamera() const { return Camera; }
	class USpringArmComponent* GetSpringArm() const { return SpringArm; }
	class UPlayerMoveComponent* GetMoveComp() const { return MoveComp; }
	class UPlayerWeaponComponent* GetWeaponComp() const { return WeaponComp; }
	class UPlayerCoverComponent* GetCoverComp() const { return CoverComp; }
	class UPlayerObjectiveComponent* GetObjectiveComp() const { return ObjectiveComp; }
	const class UInputMappingContext* GetInputMappingContext() const { return InputMappingContext; }
	UPlayerHealthComponent* GetHealthComp() const { return HealthComp; }

	FOnBodyHit OnBodyHit;
	FOnBodyDied OnBodyDied;

	// 피해 → 플레이어 체력 (체력 부품이 있을 때만). 0이 되면 몸을 쓰러뜨리고 알린다
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
							 AController* EventInstigator, AActor* DamageCauser) override;

	// 몸 쓰러뜨리기 (적·플레이어 공용): 엄폐 해제, 사격·장전·조준 중지, 이동 멈춤, 캡슐 충돌 끔, 래그돌, 입력 막기. 한 번만 한다
	virtual void EnterDeadBody();
	bool IsBodyDead() const { return bBodyDead; }

	// ICombatTarget
	virtual bool IsCombatAlive() const override { return !bBodyDead; }

	// 조준 시점: 사격 트레이스·조준 상체·총이 벽에 걸렸나 판정이 쓰는 눈 위치와 방향.
	// 플레이어는 카메라, 적(AI)은 머리 위치와 컨트롤 회전을 쓴다.
	virtual void GetAimView(FVector& OutLoc, FVector& OutDir) const;
	// 몸 컴포넌트 로그를 Verbose로 낮출지 (AI가 조종하는 몸이면 true: 여러 명 로그가 쏟아지지 않게)
	bool IsBodyLogVerbose() const { return !IsPlayerControlled(); }

	// Called every frame
	virtual void Tick(float DeltaTime) override;

	// Called to bind functionality to input
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

private:
	bool bBodyDead = false;
};
