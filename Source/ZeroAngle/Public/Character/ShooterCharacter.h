#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Character/CombatTarget.h"
#include "ShooterCharacter.generated.h"

class AShooterCharacter;
class UHealthComponent;
class UShooterMoveComponent;
class UShooterWeaponComponent;
class UShooterCoverComponent;

// 맞음: 체력이 실제로 깎였을 때. Source = 쏜 쪽(가해 컨트롤러의 폰, 없으면 피해를 준 액터, 둘 다 없으면 null), SourceLocation = 그 위치
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnBodyHit, float /*Damage*/, AActor* /*Source*/, FVector /*SourceLocation*/);
// 죽음: 몸을 쓰러뜨린 직후 한 번
DECLARE_MULTICAST_DELEGATE_OneParam(FOnBodyDied, AShooterCharacter* /*Body*/);

// 적·플레이어 공용 몸: 이동·무기·엄폐·체력·쓰러짐. 누가 조종하는지(입력·AI)와 카메라·HUD는 모른다.
// 플레이어는 APlayerCharacter, 적은 AEnemy가 이 몸을 물려받는다.
UCLASS(Abstract)
class ZEROANGLE_API AShooterCharacter : public ACharacter, public ICombatTarget
{
	GENERATED_BODY()

public:
	AShooterCharacter(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual void BeginPlay() override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UShooterMoveComponent> MoveComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UShooterWeaponComponent> WeaponComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UShooterCoverComponent> CoverComp;

	// 체력. 파생 클래스가 생성자에서 만든다 (BP·맵에 저장된 이름 유지: 플레이어 "PlayerHealth" = 회복 체력, 적 "Health")
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	TObjectPtr<UHealthComponent> HealthComp;

	// 살아 있는 몸의 탄 판정(부위별 피직스 바디)용. 메시에 피직스 에셋이 없으면 시작할 때 넣는다.
	UPROPERTY(EditAnywhere, Category = "Combat")
	TObjectPtr<class UPhysicsAsset> HitPhysicsAsset;

	// 쓰러질 때 바꿔 끼우는 래그돌 전용 물리 에셋. 비우면 살아 있을 때 에셋을 그대로 쓴다.
	// 탄 판정용 에셋은 손 바디가 곧은 팔(위팔+아래팔 한 덩어리)에 바로 붙어 있어, 팔꿈치를 굽혀 총을 든 자세에서 래그돌을 켜면
	// 손 관절이 수십 cm 어긋난 채 시작해 물리가 한 번에 당겨 몸 전체가 튄다. 래그돌 에셋은 손 바디를 뺐다.
	UPROPERTY(EditAnywhere, Category = "Combat")
	TObjectPtr<class UPhysicsAsset> RagdollPhysicsAsset;

	// 체력이 0이 됐을 때 한 번: 기본은 몸을 쓰러뜨리고 OnBodyDied를 알린다
	virtual void HandleBodyDeath();

public:
	UShooterMoveComponent* GetMoveComp() const { return MoveComp; }
	UShooterWeaponComponent* GetWeaponComp() const { return WeaponComp; }
	UShooterCoverComponent* GetCoverComp() const { return CoverComp; }
	UHealthComponent* GetHealthComp() const { return HealthComp; }

	FOnBodyHit OnBodyHit;
	FOnBodyDied OnBodyDied;

	// 피해 → 체력. 실제로 깎이면 OnBodyHit, 0이 되면 HandleBodyDeath
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
							 AController* EventInstigator, AActor* DamageCauser) override;

	// 몸 쓰러뜨리기 (적·플레이어 공용): 엄폐 해제, 사격·장전·조준 중지, 이동 멈춤, 캡슐 충돌 끔, 래그돌, 입력 막기. 한 번만 한다
	virtual void EnterDeadBody();
	bool IsBodyDead() const { return bBodyDead; }

	// ICombatTarget
	virtual bool IsCombatAlive() const override { return !bBodyDead; }

	// 조준 시점: 사격 트레이스·조준 상체·총이 벽에 걸렸나 판정이 쓰는 눈 위치와 방향.
	// 기본은 폰 시점 위치와 컨트롤 회전. 플레이어는 카메라, 적은 머리 위치를 쓴다.
	virtual void GetAimView(FVector& OutLoc, FVector& OutDir) const;

	// 몸 컴포넌트 로그를 Verbose로 낮출지 (AI가 조종하는 몸이면 true: 여러 명 로그가 쏟아지지 않게)
	bool IsBodyLogVerbose() const { return !IsPlayerControlled(); }

private:
	bool bBodyDead = false;
};
