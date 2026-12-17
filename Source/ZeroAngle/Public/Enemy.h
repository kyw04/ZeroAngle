// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "EnemyFSM.h"
#include "TPSPlayer.h"
#include "Enemy.generated.h"

class UEnemyNavigatorComponent;
class UEnemyPerceptionComponent;
class UEnemyAwarenessComponent;
class UEnemyHealthComponent;
class UEnemyStaggerComponent;
class UEnemyWeaponComponent;
class UEnemyCombatPositionComponent;
class UPatrolRouteComponent;
class UShooterAIDriver;

/** 조립만 담당: 컴포넌트 생성 + 데미지 입력을 체력/저지력으로 전달.
 *  몸(이동·엄폐·무기·애니메이션)은 플레이어와 같은 ATPSPlayer를 쓰고, AI 컴포넌트가 그 몸을 조종한다. */
UCLASS()
class ZEROANGLE_API AEnemy : public ATPSPlayer
{
	GENERATED_BODY()

public:
	AEnemy(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
							 AController* EventInstigator, AActor* DamageCauser) override;

	// 적은 카메라가 없다: 머리에서 컨트롤 회전(AI가 보는 방향) 쪽으로 본다
	virtual void GetAimView(FVector& OutLoc, FVector& OutDir) const override;

	// 죽을 때: AI 조종을 멈추고(드라이버·엄폐 찾기·머리 판정) 몸 공용 쓰러뜨리기(EnterDeadBody)를 한다
	void OnDied();

	// 성능(za.EnemyAnimLOD): 켜면 먼 적은 애니메이션 갱신 프레임을 건너뛰고(화면 크기 구간별), 화면 밖이면 4프레임에 한 번 갱신하며,
	// 메시 LOD가 높으면 무거운 후처리를 건너뛴다. 끄면 플레이어와 같이 매 프레임 전부 한다
	void ApplyAnimLOD(bool bOn);

	// 애니메이션 갱신 빈도 구간 (엔진 MaxDistanceFactor 값: 7m≈0.026, 15m≈0.003, 카메라 뒤 그림자로만 그려지면 0).
	// 이보다 크면 매 프레임, 그다음 구간까지는 1프레임 건너뜀, 그보다 작으면 3프레임 건너뜀
	UPROPERTY(EditAnywhere, Category = "AI|Performance")
	float AnimFullRateScreenSize = 0.015f;
	UPROPERTY(EditAnywhere, Category = "AI|Performance")
	float AnimHalfRateScreenSize = 0.002f;

protected:
	virtual void BeginPlay() override;

private:
	void OnAnimUpdateRateParamsCreated(struct FAnimUpdateRateParameters* Params);

public:

	// 죽을 때 메시에 물리 에셋이 없으면 이걸 넣어 래그돌로 만든다 (마네킹 메시는 물리 에셋이 비어 있다)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<class UPhysicsAsset> RagdollPhysicsAsset;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyFSM> FSM;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyPerceptionComponent> Perception;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyAwarenessComponent> Awareness;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyNavigatorComponent> Navigator;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UPatrolRouteComponent> PatrolRoute;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyHealthComponent> Health;

	// 머리 판정 (EnemyDummy와 같음): 컴포넌트 태그 "Head"로 무기 쪽이 헤드샷 배율을 적용한다. 몸은 메시의 부위별 피직스 바디가 받는다
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Combat")
	TObjectPtr<class USphereComponent> HeadHitbox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyStaggerComponent> Stagger;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyWeaponComponent> Weapon;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyCombatPositionComponent> CombatPosition;

	// AI가 몸(이동·조준·사격·엄폐)을 입력으로 조종하는 계층
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UShooterAIDriver> Driver;

	// 목표를 가리고 내밀어 쏠 수 있는 엄폐 자리 찾기
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<class UEnemyCoverFinderComponent> CoverFinder;
};