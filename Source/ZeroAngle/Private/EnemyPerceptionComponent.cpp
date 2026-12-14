#include "EnemyPerceptionComponent.h"

#include "DrawDebugHelpers.h"
#include "EnemyAIUtils.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Kismet/GameplayStatics.h"

UEnemyPerceptionComponent::UEnemyPerceptionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyPerceptionComponent::BeginPlay()
{
	Super::BeginPlay();

	// 여러 적의 트레이스가 같은 프레임에 몰리지 않도록 분산
	SightTimer = FMath::FRandRange(0.f, SightCheckInterval);

	if (!Target.IsValid())
		Target = UGameplayStatics::GetPlayerPawn(this, 0);

	if (UEnemyNoiseSubsystem* Noise = GetWorld()->GetSubsystem<UEnemyNoiseSubsystem>())
		Noise->RegisterListener(this);
}

void UEnemyPerceptionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (UEnemyNoiseSubsystem* Noise = World->GetSubsystem<UEnemyNoiseSubsystem>())
			Noise->UnregisterListener(this);
	}
	Super::EndPlay(EndPlayReason);
}

void UEnemyPerceptionComponent::SetModifiers(float InRangeMultiplier, bool bInCombat)
{
	RangeMultiplier = InRangeMultiplier;
	bCombat = bInCombat;
}

void UEnemyPerceptionComponent::SetPerceptionEnabled(bool bInEnabled)
{
	bEnabled = bInEnabled;
	if (!bEnabled)
		Sight = FSightResult();
}

FVector UEnemyPerceptionComponent::GetEyeLocation() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn ? Pawn->GetPawnViewLocation() : GetOwner()->GetActorLocation();
}

void UEnemyPerceptionComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                              FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bEnabled)
		return;

	// 플레이어 리스폰 대비
	if (!Target.IsValid())
		Target = UGameplayStatics::GetPlayerPawn(this, 0);

	SightTimer -= DeltaTime;
	if (SightTimer <= 0.f)
	{
		SightTimer = SightCheckInterval;
		Sight = EvaluateSight();
	}

#if ENABLE_DRAW_DEBUG
	if (EnemyAI::IsDebugEnabled())
		DrawDebug();
#endif
}

FSightResult UEnemyPerceptionComponent::EvaluateSight() const
{
	FSightResult Result;
	const AActor* T = Target.Get();
	const AActor* OwnerActor = GetOwner();
	if (!T || !OwnerActor)
		return Result;

	const FVector Eye = GetEyeLocation();
	const FVector ToTarget = T->GetActorLocation() - Eye;
	const float Dist = ToTarget.Size();
	Result.Distance = Dist;

	const float Range = bCombat ? CombatSightRange : SightRange * RangeMultiplier;
	if (Dist > Range)
		return Result;

	// 시야각 (수평)
	const FVector Dir2D = FVector(ToTarget.X, ToTarget.Y, 0.f).GetSafeNormal();
	const float Cos = FVector::DotProduct(OwnerActor->GetActorForwardVector(), Dir2D);
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Cos, -1.f, 1.f)));
	const float HalfAngle = bCombat ? CombatSightHalfAngle : SightHalfAngle;

	if (Angle > HalfAngle && Dist > ProximityRadius)
		return Result;

	// 벽 가림
	if (!EnemyAI::HasLineOfSight(GetWorld(), Eye, T, OwnerActor, SightTraceChannel))
		return Result;

	// ---- 발견 속도 계수 ----
	const float DistFactor = FMath::Lerp(2.f, 0.3f, FMath::Clamp(Dist / Range, 0.f, 1.f));

	float AngleFactor = 1.f;
	if (Angle > FocusHalfAngle)
	{
		const float Alpha = FMath::Clamp(
			(Angle - FocusHalfAngle) / FMath::Max(HalfAngle - FocusHalfAngle, 1.f), 0.f, 1.f);
		AngleFactor = FMath::Lerp(1.f, 0.35f, Alpha);
	}

	const float MoveFactor = T->GetVelocity().SizeSquared2D() > 100.f ? 1.3f : 0.8f;

	float StanceFactor = 1.f;
	if (const ACharacter* TargetCharacter = Cast<ACharacter>(T))
	{
		if (TargetCharacter->bIsCrouched)
			StanceFactor = CrouchVisibilityMultiplier;
	}

	Result.bVisible = true;
	Result.Factor = DistFactor * AngleFactor * MoveFactor * StanceFactor;
	return Result;
}

void UEnemyPerceptionComponent::OnNoiseHeard(const FNoiseEvent& Noise)
{
	AActor* OwnerActor = GetOwner();
	if (!bEnabled || !OwnerActor || Noise.Loudness <= 0.f)
		return;

	AActor* Source = Noise.Instigator.Get();
	if (Source == OwnerActor)
		return;

	// 아군의 일반 소리는 무시, 고함은 아군 것만 인정
	const bool bFromAlly = EnemyAI::IsEnemyAI(Source);
	const bool bShout = Noise.Type == ENoiseType::AllyShout;
	if (bFromAlly != bShout)
		return;

	const FVector Ear = GetEyeLocation();
	const float Dist = FVector::Dist(Ear, Noise.Location);
	float EffectiveRange = HearingRange * Noise.Loudness;

	// 벽 너머 소리는 덜 들림
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyHearing), false, OwnerActor);
	if (Source)
		Params.AddIgnoredActor(Source);

	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByChannel(Hit, Ear, Noise.Location, SightTraceChannel, Params))
		EffectiveRange *= WallOcclusionFactor;

	if (Dist > EffectiveRange)
		return;

	FEnemyStimulus Stimulus;
	Stimulus.Source = Source;
	Stimulus.Intensity = Noise.Loudness * (0.5f + (1.f - FMath::Clamp(Dist / EffectiveRange, 0.f, 1.f)));

	if (bShout)
	{
		Stimulus.Type = EStimulusType::Ally;
		Stimulus.Location = Noise.InfoLocation;	// 동료가 알려준 위치는 정확
	}
	else
	{
		// 멀수록 위치 추정이 부정확
		const float Error = NoiseLocationError * FMath::Clamp(Dist / HearingRange, 0.f, 1.f);
		const FVector Offset(FMath::FRandRange(-Error, Error), FMath::FRandRange(-Error, Error), 0.f);
		Stimulus.Type = EStimulusType::Hearing;
		Stimulus.Location = EnemyAI::ProjectToNavOrSelf(this, Noise.Location + Offset);
	}

	OnHeard.Broadcast(Stimulus);
}

void UEnemyPerceptionComponent::DrawDebug() const
{
	const float Range = bCombat ? CombatSightRange : SightRange * RangeMultiplier;
	const float HalfRad = FMath::DegreesToRadians(bCombat ? CombatSightHalfAngle : SightHalfAngle);
	const FColor Color = Sight.bVisible ? FColor::Red : FColor::Green;

	DrawDebugCone(GetWorld(), GetEyeLocation(), GetOwner()->GetActorForwardVector(), Range,
	              HalfRad, FMath::DegreesToRadians(10.f), 16, Color, false, -1.f, 0, 1.f);
}