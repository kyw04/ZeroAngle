// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "EnemyFSM.h"
#include "GameFramework/Character.h"
#include "Enemy.generated.h"

class UEnemyNavigatorComponent;
class UEnemyPerceptionComponent;
class UEnemyAwarenessComponent;
class UEnemyHealthComponent;
class UEnemyStaggerComponent;
class UEnemyWeaponComponent;
class UEnemyCombatPositionComponent;
class UPatrolRouteComponent;

/** 조립만 담당: 컴포넌트 생성 + 데미지 입력을 체력/저지력으로 전달 */
UCLASS()
class ZEROANGLE_API AEnemy : public ACharacter
{
	GENERATED_BODY()

public:
	AEnemy();

	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent,
							 AController* EventInstigator, AActor* DamageCauser) override;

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

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyStaggerComponent> Stagger;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyWeaponComponent> Weapon;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI")
	TObjectPtr<UEnemyCombatPositionComponent> CombatPosition;
};