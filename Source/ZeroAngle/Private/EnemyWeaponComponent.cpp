#include "EnemyWeaponComponent.h"

#include "DrawDebugHelpers.h"
#include "EnemyAIUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

UEnemyWeaponComponent::UEnemyWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyWeaponComponent::BeginPlay()
{
	Super::BeginPlay();
	Ammo = MagazineSize;
	OwnerMesh = GetOwner()->FindComponentByClass<USkeletalMeshComponent>();
}

void UEnemyWeaponComponent::SetTarget(AActor* NewTarget)
{
	if (Target.Get() != NewTarget)
	{
		Target = NewTarget;
		SettleTimer = AimSettleTime;
		LastClearShotCheck = -1.0;
	}
}

void UEnemyWeaponComponent::StartFiring(bool bInSuppressive)
{
	bSuppressive = bInSuppressive;
	if (bTriggerHeld)
		return;

	bTriggerHeld = true;
	SettleTimer = AimSettleTime;
	ShotTimer = FMath::Max(ShotTimer, FMath::FRandRange(ReactionTimeMin, ReactionTimeMax));
}

void UEnemyWeaponComponent::StopFiring()
{
	bTriggerHeld = false;
	ShotsLeftInBurst = 0;
}

void UEnemyWeaponComponent::Interrupt(float Duration)
{
	InterruptTimer = FMath::Max(InterruptTimer, Duration);
	ShotsLeftInBurst = 0;
	SettleTimer = AimSettleTime;	// 다시 조준해야 함
	Bloom = FMath::Min(Bloom + SpreadPerShot * 2.f, MaxSpread);
}

void UEnemyWeaponComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                          FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	Bloom = FMath::Max(0.f, Bloom - SpreadRecoveryRate * DeltaTime);
	SettleTimer = FMath::Max(0.f, SettleTimer - DeltaTime);

	if (ReloadTimer > 0.f)
	{
		ReloadTimer -= DeltaTime;
		if (ReloadTimer <= 0.f)
			Ammo = MagazineSize;
		return;
	}

	// 쏘지 않을 때 탄이 적으면 미리 재장전
	if (!bTriggerHeld && Ammo < MagazineSize * 0.3f)
	{
		StartReload();
		return;
	}

	if (InterruptTimer > 0.f)
	{
		InterruptTimer -= DeltaTime;
		return;
	}

	if (!bTriggerHeld || !Target.IsValid())
		return;

	ShotTimer -= DeltaTime;
	if (ShotTimer > 0.f)
		return;

	if (Ammo <= 0)
	{
		StartReload();
		return;
	}

	if (ShotsLeftInBurst <= 0)
		ShotsLeftInBurst = FMath::RandRange(BurstMin, BurstMax);

	FireShot();
	--Ammo;
	--ShotsLeftInBurst;

	if (ShotsLeftInBurst > 0)
	{
		ShotTimer = TimeBetweenShots;
	}
	else
	{
		const float Mult = bSuppressive ? SuppressiveIntervalMultiplier : 1.f;
		ShotTimer = FMath::FRandRange(BurstIntervalMin, BurstIntervalMax) * Mult;
	}
}

void UEnemyWeaponComponent::StartReload()
{
	ReloadTimer = ReloadTime;
	ShotsLeftInBurst = 0;
	OnReloadStarted.Broadcast();
}

float UEnemyWeaponComponent::GetCurrentSpread() const
{
	float Spread = BaseSpread + Bloom;

	if (GetOwner()->GetVelocity().SizeSquared2D() > FMath::Square(50.f))
		Spread *= MovingSpreadMultiplier;

	if (AimSettleTime > 0.f)
		Spread *= FMath::Lerp(1.f, FirstShotSpreadMultiplier, SettleTimer / AimSettleTime);

	Spread *= ExternalSpreadMultiplier;	// 저지력
	return FMath::Min(Spread, MaxSpread);
}

FVector UEnemyWeaponComponent::GetMuzzleLocation() const
{
	if (OwnerMesh && OwnerMesh->DoesSocketExist(MuzzleSocketName))
		return OwnerMesh->GetSocketLocation(MuzzleSocketName);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	const FVector Base = Pawn ? Pawn->GetPawnViewLocation() : GetOwner()->GetActorLocation();
	return Base + GetOwner()->GetActorForwardVector() * 60.f;
}

FVector UEnemyWeaponComponent::GetTargetCenter(const AActor* TargetActor) const
{
	// 가슴 높이
	return TargetActor->GetActorLocation() + FVector(0.f, 0.f, TargetActor->GetSimpleCollisionHalfHeight() * 0.3f);
}

FVector UEnemyWeaponComponent::ComputeAimPoint(const FVector& Muzzle) const
{
	const AActor* TargetActor = Target.Get();
	FVector Aim = GetTargetCenter(TargetActor);

	if (bSuppressive)
	{
		// 견제 사격: 옆/위로 일부러 빗나감 (위협만 줌)
		const FVector Dir = (Aim - Muzzle).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(Dir, FVector::UpVector).GetSafeNormal();
		const float Side = FMath::RandBool() ? 1.f : -1.f;
		Aim += Right * Side * SuppressiveMissOffset * FMath::FRandRange(0.7f, 1.3f);
		Aim.Z += FMath::FRandRange(-40.f, 80.f);
	}
	return Aim;
}

void UEnemyWeaponComponent::FireShot()
{
	AActor* OwnerActor = GetOwner();
	if (!OwnerActor || !Target.IsValid())
		return;

	const FVector Start = GetMuzzleLocation();
	const FVector AimDir = (ComputeAimPoint(Start) - Start).GetSafeNormal();
	const FVector ShotDir = FMath::VRandCone(AimDir, FMath::DegreesToRadians(GetCurrentSpread()));
	const FVector End = Start + ShotDir * Range;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyShot), true, OwnerActor);
	FHitResult Hit;
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, TraceChannel, Params);

	if (bHit && Hit.GetActor() && !EnemyAI::IsEnemyAI(Hit.GetActor()))
	{
		const APawn* Pawn = Cast<APawn>(OwnerActor);
		UGameplayStatics::ApplyPointDamage(Hit.GetActor(), Damage, ShotDir, Hit,
		                                   Pawn ? Pawn->GetController() : nullptr, OwnerActor,
		                                   DamageType ? DamageType : TSubclassOf<UDamageType>(UDamageType::StaticClass()));
	}

	Bloom = FMath::Min(Bloom + SpreadPerShot, MaxSpread);

	const FVector Impact = bHit ? Hit.ImpactPoint : End;
	OnShotFired.Broadcast(Start, Impact, bHit);

#if ENABLE_DRAW_DEBUG
	if (EnemyAI::IsDebugEnabled())
		DrawDebugLine(GetWorld(), Start, Impact, bSuppressive ? FColor::Yellow : FColor::Red, false, 0.2f, 0, 0.8f);
#endif
}

bool UEnemyWeaponComponent::HasClearShot()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastClearShotCheck < 0.15)
		return bCachedClearShot;
	LastClearShotCheck = Now;

	const AActor* TargetActor = Target.Get();
	if (!TargetActor)
		return bCachedClearShot = false;

	const FVector Start = GetMuzzleLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(EnemyClearShot), false, GetOwner());
	FHitResult Hit;

	if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, GetTargetCenter(TargetActor), TraceChannel, Params) ||
		Hit.GetActor() == TargetActor)
	{
		bCachedClearShot = true;
	}
	else if (EnemyAI::IsEnemyAI(Hit.GetActor()))
	{
		bCachedClearShot = false;	// 아군이 사선에 있음
	}
	else
	{
		bCachedClearShot = EnemyAI::HasLineOfSight(GetWorld(), Start, TargetActor, GetOwner(), TraceChannel);
	}
	return bCachedClearShot;
}