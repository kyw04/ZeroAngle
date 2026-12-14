#include "EnemyAwarenessComponent.h"

#include "EnemyPerceptionComponent.h"
#include "GameFramework/Actor.h"

UEnemyAwarenessComponent::UEnemyAwarenessComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyAwarenessComponent::BeginPlay()
{
	Super::BeginPlay();

	const FVector Start = GetOwner()->GetActorLocation();
	StimulusLocation = LastKnownLocation = Start;

	Perception = GetOwner()->FindComponentByClass<UEnemyPerceptionComponent>();
	if (Perception)
		Perception->OnHeard.AddUObject(this, &UEnemyAwarenessComponent::HandleStimulus);
}

AActor* UEnemyAwarenessComponent::GetTarget() const
{
	return Perception ? Perception->GetTarget() : nullptr;
}

bool UEnemyAwarenessComponent::CanSeeTarget() const
{
	return Perception && Perception->GetSight().bVisible;
}

bool UEnemyAwarenessComponent::ConsumeNewStimulus()
{
	const bool bHad = bNewStimulus;
	bNewStimulus = false;
	return bHad;
}

void UEnemyAwarenessComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                             FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!Perception)
		return;

	AlertRemaining = bEngaged ? AlertDuration : FMath::Max(0.f, AlertRemaining - DeltaTime);
	Perception->SetModifiers(IsAlerted() ? AlertedSightRangeMultiplier : 1.f, bEngaged);

	const FSightResult& Sight = Perception->GetSight();
	const AActor* Target = Perception->GetTarget();

	if (Sight.bVisible && Target)
	{
		TimeSinceSeen = 0.f;
		LastKnownLocation = Target->GetActorLocation();
		LastKnownVelocity = Target->GetVelocity();

		if (!bEngaged)
		{
			if (Sight.Distance <= InstantDetectDistance)
			{
				AddSuspicion(MaxSuspicion, LastKnownLocation);
			}
			else
			{
				const float Mult = IsAlerted() ? AlertedSuspicionMultiplier : 1.f;
				AddSuspicion(SightSuspicionRate * Sight.Factor * Mult * DeltaTime, LastKnownLocation);
			}
		}
	}
	else
	{
		TimeSinceSeen += DeltaTime;

		// 교전 중 단기 기억: 막 놓친 직후엔 어디로 갔는지 앎
		if (bEngaged && Target && TimeSinceSeen < MemoryTime)
		{
			LastKnownLocation = Target->GetActorLocation();
			LastKnownVelocity = Target->GetVelocity();
		}
	}

	TimeSinceStimulus += DeltaTime;
	if (!bEngaged && TimeSinceStimulus > DecayDelay)
		Suspicion = FMath::Max(0.f, Suspicion - DecayRate * DeltaTime);
}

void UEnemyAwarenessComponent::HandleStimulus(const FEnemyStimulus& Stimulus)
{
	switch (Stimulus.Type)
	{
	case EStimulusType::Ally:
		AlertRemaining = AlertDuration;
		Suspicion = FMath::Max(Suspicion, InvestigateThreshold);
		StimulusLocation = LastKnownLocation = Stimulus.Location;
		TimeSinceStimulus = 0.f;
		bNewStimulus = true;
		break;

	case EStimulusType::Hearing:
	default:
		if (bEngaged)
		{
			// 교전 중 시야 밖 소리 → 대략적인 위치 갱신
			if (!CanSeeTarget())
			{
				LastKnownLocation = Stimulus.Location;
				LastKnownVelocity = FVector::ZeroVector;
			}
		}
		else
		{
			const float Mult = IsAlerted() ? AlertedSuspicionMultiplier : 1.f;
			AddSuspicion(HearingSuspicionAmount * Stimulus.Intensity * Mult, Stimulus.Location);
		}
		break;
	}
}

void UEnemyAwarenessComponent::NotifyDamaged(AActor* Attacker)
{
	Suspicion = MaxSuspicion;
	AlertRemaining = AlertDuration;
	TimeSinceStimulus = 0.f;
	TimeSinceSeen = 0.f;	// 맞으면 공격자 위치를 잠깐 정확히 앎

	if (Attacker)
	{
		LastKnownLocation = StimulusLocation = Attacker->GetActorLocation();
		LastKnownVelocity = Attacker->GetVelocity();
	}
}

void UEnemyAwarenessComponent::AddSuspicion(float Amount, const FVector& Location)
{
	Suspicion = FMath::Clamp(Suspicion + Amount, 0.f, MaxSuspicion);
	StimulusLocation = Location;
	TimeSinceStimulus = 0.f;
	bNewStimulus = true;
}

FVector UEnemyAwarenessComponent::PredictTargetLocation() const
{
	const FVector Offset = FVector(LastKnownVelocity.X, LastKnownVelocity.Y, 0.f) * PredictionTime;
	return LastKnownLocation + Offset.GetClampedToMaxSize(MaxPredictionDistance);
}