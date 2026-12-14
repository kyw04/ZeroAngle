#include "AttackTokenSubsystem.h"

#include "Engine/World.h"
#include "GameFramework/Actor.h"

void UAttackTokenSubsystem::SetMaxTokens(AActor* Target, int32 MaxTokens)
{
	if (Target)
		Pools.FindOrAdd(TWeakObjectPtr<AActor>(Target)).MaxTokens = FMath::Max(0, MaxTokens);
}

bool UAttackTokenSubsystem::TryAcquire(AActor* Target, UObject* Requester)
{
	if (!Target || !Requester)
		return false;

	// 파괴된 대상 정리
	for (auto It = Pools.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid())
			It.RemoveCurrent();
	}

	FTokenPool& Pool = Pools.FindOrAdd(TWeakObjectPtr<AActor>(Target));
	Pool.Holders.RemoveAll([](const TWeakObjectPtr<UObject>& H) { return !H.IsValid(); });

	const TWeakObjectPtr<UObject> Key(Requester);
	if (Pool.Holders.Contains(Key))
		return true;

	if (const double* Until = CooldownUntil.Find(Key))
	{
		if (GetWorld()->GetTimeSeconds() < *Until)
			return false;
		CooldownUntil.Remove(Key);
	}

	const int32 Limit = Pool.MaxTokens >= 0 ? Pool.MaxTokens : DefaultMaxTokens;
	if (Pool.Holders.Num() >= Limit)
		return false;

	Pool.Holders.Add(Key);
	return true;
}

void UAttackTokenSubsystem::Release(AActor* Target, UObject* Requester, float Cooldown)
{
	if (!Requester)
		return;

	const TWeakObjectPtr<UObject> Key(Requester);
	if (FTokenPool* Pool = Pools.Find(TWeakObjectPtr<AActor>(Target)))
		Pool->Holders.Remove(Key);

	if (Cooldown > 0.f)
		CooldownUntil.Add(Key, GetWorld()->GetTimeSeconds() + Cooldown);
}

void UAttackTokenSubsystem::ReleaseAll(UObject* Requester)
{
	const TWeakObjectPtr<UObject> Key(Requester);
	for (TPair<TWeakObjectPtr<AActor>, FTokenPool>& Pair : Pools)
		Pair.Value.Holders.Remove(Key);
}

bool UAttackTokenSubsystem::HasToken(const AActor* Target, const UObject* Requester) const
{
	const FTokenPool* Pool = Pools.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(Target)));
	return Pool && Pool->Holders.Contains(TWeakObjectPtr<UObject>(const_cast<UObject*>(Requester)));
}

int32 UAttackTokenSubsystem::GetHolderCount(const AActor* Target) const
{
	const FTokenPool* Pool = Pools.Find(TWeakObjectPtr<AActor>(const_cast<AActor*>(Target)));
	return Pool ? Pool->Holders.Num() : 0;
}