#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AttackTokenSubsystem.generated.h"

/**
 * 공격 토큰: 한 대상을 동시에 공격할 수 있는 적 수 제한.
 * 토큰이 없는 적은 거리를 두고 대기하거나 일부러 빗나가는 견제 사격만 함.
 */
UCLASS()
class ZEROANGLE_API UAttackTokenSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** 대상별 동시 공격 수 (난이도 조절용) */
	UFUNCTION(BlueprintCallable, Category = "AI|Token")
	void SetMaxTokens(AActor* Target, int32 MaxTokens);

	UFUNCTION(BlueprintCallable, Category = "AI|Token")
	void SetDefaultMaxTokens(int32 MaxTokens) { DefaultMaxTokens = FMath::Max(0, MaxTokens); }

	bool TryAcquire(AActor* Target, UObject* Requester);

	/** Cooldown: 반납 후 이 시간 동안 다시 못 받음 → 다른 적에게 차례가 돌아감 */
	void Release(AActor* Target, UObject* Requester, float Cooldown = 0.f);
	void ReleaseAll(UObject* Requester);

	bool HasToken(const AActor* Target, const UObject* Requester) const;
	int32 GetHolderCount(const AActor* Target) const;

private:
	struct FTokenPool
	{
		int32 MaxTokens = -1;	// -1 = DefaultMaxTokens 사용
		TArray<TWeakObjectPtr<UObject>> Holders;
	};

	int32 DefaultMaxTokens = 2;
	TMap<TWeakObjectPtr<AActor>, FTokenPool> Pools;
	TMap<TWeakObjectPtr<UObject>, double> CooldownUntil;
};