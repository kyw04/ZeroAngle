#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ObjectiveSubsystem.generated.h"

class AObjectiveActor;

// 레벨의 미션 목표를 Order 순서로 모아 하나씩 진행시키고, 찾기(F) 반짝임 시간을 관리한다
UCLASS()
class ZEROANGLE_API UObjectiveSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// 목표 액터가 BeginPlay/EndPlay에서 스스로 등록·해제한다 (스트리밍·나중에 생기는 목표도 잡힌다)
	void Register(AObjectiveActor* Objective);
	void Unregister(AObjectiveActor* Objective);
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UObjectiveSubsystem, STATGROUP_Tickables); }

	const TArray<TWeakObjectPtr<AObjectiveActor>>& GetObjectives() const { return Objectives; }
	AObjectiveActor* GetCurrent() const;
	void CompleteCurrent();
	// 목표가 하나 이상 있고 전부 끝남
	bool IsAllDone() const;

	// 미션 하나를 끝낼 때마다 (상호작용 소리 등)
	FSimpleMulticastDelegate OnObjectiveCompleted;
	// 마지막 미션을 끝낸 순간 한 번
	FSimpleMulticastDelegate OnAllCompleted;

	// 찾기: 대기 중이면 false
	bool TryPing();
	float GetPingAlpha() const;

	float PingDuration = 2.5f;
	float PingCooldown = 4.f;
	float PingPulseHz = 2.f;

private:
	TArray<TWeakObjectPtr<AObjectiveActor>> Objectives;
	TMap<TWeakObjectPtr<AObjectiveActor>, int32> RegisterOrder;	// 같은 Order면 먼저 등록된 쪽
	int32 NextRegisterIndex = 0;
	double PingStartTime = -1000.0;
	TWeakObjectPtr<AObjectiveActor> LastHighlighted;
};
