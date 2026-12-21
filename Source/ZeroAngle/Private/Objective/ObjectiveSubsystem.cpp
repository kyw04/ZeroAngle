#include "Objective/ObjectiveSubsystem.h"

#include "Objective/ObjectiveActor.h"
#include "Objective/ObjectiveMath.h"
#include "EngineUtils.h"
#include "Engine/World.h"

void UObjectiveSubsystem::Register(AObjectiveActor* Objective)
{
	if (!Objective || Objectives.Contains(Objective))
		return;
	Objectives.RemoveAll([](const TWeakObjectPtr<AObjectiveActor>& O) { return !O.IsValid(); });
	RegisterOrder.Add(Objective, NextRegisterIndex++);
	Objectives.Add(Objective);
	Objectives.Sort([this](const TWeakObjectPtr<AObjectiveActor>& A, const TWeakObjectPtr<AObjectiveActor>& B)
	{
		if (A->Order != B->Order)
			return A->Order < B->Order;
		return RegisterOrder.FindRef(A) < RegisterOrder.FindRef(B);
	});
	UE_LOG(LogTemp, Log, TEXT("[Objective] 등록: %s (순서 %d) 총 %d개"), *Objective->Title.ToString(), Objective->Order, Objectives.Num());
}

void UObjectiveSubsystem::Unregister(AObjectiveActor* Objective)
{
	Objectives.Remove(Objective);
	RegisterOrder.Remove(Objective);
}

AObjectiveActor* UObjectiveSubsystem::GetCurrent() const
{
	TArray<bool> Done;
	for (const TWeakObjectPtr<AObjectiveActor>& O : Objectives)
		Done.Add(!O.IsValid() || O->IsDone());
	const int32 Index = FObjectiveMath::FirstUndone(Done);
	return Index == INDEX_NONE ? nullptr : Objectives[Index].Get();
}

void UObjectiveSubsystem::CompleteCurrent()
{
	AObjectiveActor* Current = GetCurrent();
	if (!Current)
		return;
	Current->Complete();
	PingStartTime = -1000.0;	// 다음 목표는 다시 찾아야 보인다
	const AObjectiveActor* Next = GetCurrent();
	UE_LOG(LogTemp, Log, TEXT("[Objective] 완료: %s -> 다음 %s"), *Current->Title.ToString(), Next ? *Next->Title.ToString() : TEXT("없음"));
	OnObjectiveCompleted.Broadcast();
	if (!Next)
		OnAllCompleted.Broadcast();
}

bool UObjectiveSubsystem::IsAllDone() const
{
	return Objectives.Num() > 0 && GetCurrent() == nullptr;
}

bool UObjectiveSubsystem::TryPing()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (!GetCurrent() || Now - PingStartTime < PingCooldown)
		return false;
	PingStartTime = Now;
	return true;
}

float UObjectiveSubsystem::GetPingAlpha() const
{
	const UWorld* World = GetWorld();
	if (!World)
		return 0.f;
	return FObjectiveMath::PingAlpha(static_cast<float>(World->GetTimeSeconds() - PingStartTime), PingDuration, PingPulseHz);
}

void UObjectiveSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	AObjectiveActor* Current = GetCurrent();
	if (AObjectiveActor* Last = LastHighlighted.Get(); Last && Last != Current)
		Last->SetHighlight(0.f);
	if (Current)
		Current->SetHighlight(GetPingAlpha());
	LastHighlighted = Current;
}
