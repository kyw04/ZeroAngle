#include "AI/EnemyNoiseSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/World.h"

bool UEnemyNoiseSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UEnemyNoiseSubsystem::RegisterListener(UObject* Listener)
{
	if (Listener && Cast<INoiseListener>(Listener))
		Listeners.AddUnique(Listener);
}

void UEnemyNoiseSubsystem::UnregisterListener(UObject* Listener)
{
	Listeners.Remove(Listener);
}

void UEnemyNoiseSubsystem::ReportNoise(const FNoiseEvent& Noise)
{
	Listeners.RemoveAll([](const TWeakObjectPtr<UObject>& L) { return !L.IsValid(); });

	// 콜백 안에서 등록/해제가 일어나도 안전하도록 복사본으로 순회
	const TArray<TWeakObjectPtr<UObject>> Snapshot = Listeners;
	for (const TWeakObjectPtr<UObject>& Weak : Snapshot)
	{
		if (INoiseListener* Listener = Cast<INoiseListener>(Weak.Get()))
			Listener->OnNoiseHeard(Noise);
	}
}

void UEnemyNoiseSubsystem::ReportNoiseEvent(UObject* WorldContextObject, FVector Location, float Loudness,
											AActor* Instigator, ENoiseType Type)
{
	UWorld* World = GEngine
						? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull)
						: nullptr;
	if (!World)
		return;

	if (UEnemyNoiseSubsystem* Subsystem = World->GetSubsystem<UEnemyNoiseSubsystem>())
	{
		FNoiseEvent Noise;
		Noise.Location = Location;
		Noise.InfoLocation = Location;
		Noise.Loudness = Loudness;
		Noise.Type = Type;
		Noise.Instigator = Instigator;
		Subsystem->ReportNoise(Noise);
	}
}