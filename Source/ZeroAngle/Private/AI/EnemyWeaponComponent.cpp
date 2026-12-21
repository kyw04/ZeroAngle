#include "AI/EnemyWeaponComponent.h"

#include "AI/Enemy.h"
#include "AI/EnemyAIUtils.h"
#include "AI/EnemyAwarenessComponent.h"
#include "Cover/ShooterCoverComponent.h"
#include "AI/ShooterAIMath.h"
#include "Character/ShooterCharacter.h"
#include "Character/CombatTarget.h"
#include "Weapon/HitscanLibrary.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "AI/ShooterAIDriver.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Engine/World.h"

UEnemyWeaponComponent::UEnemyWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UEnemyWeaponComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerEnemy = Cast<AEnemy>(GetOwner());
	if (UShooterWeaponComponent* Body = GetBodyWeapon())
		Body->OnShotFired.AddDynamic(this, &UEnemyWeaponComponent::HandleBodyShot);
}

void UEnemyWeaponComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UShooterWeaponComponent* Body = GetBodyWeapon())
		Body->OnShotFired.RemoveDynamic(this, &UEnemyWeaponComponent::HandleBodyShot);
	Super::EndPlay(EndPlayReason);
}

UShooterAIDriver* UEnemyWeaponComponent::GetDriver() const
{
	return OwnerEnemy ? OwnerEnemy->Driver.Get() : nullptr;
}

UShooterWeaponComponent* UEnemyWeaponComponent::GetBodyWeapon() const
{
	return OwnerEnemy ? OwnerEnemy->GetWeaponComp() : nullptr;
}

AWeapon* UEnemyWeaponComponent::GetGun() const
{
	const UShooterWeaponComponent* Body = GetBodyWeapon();
	return Body ? Body->GetCurrentWeapon() : nullptr;
}

void UEnemyWeaponComponent::SetTarget(AActor* NewTarget)
{
	if (Target.Get() != NewTarget)
	{
		Target = NewTarget;
		SettleTimer = AimSettleTime;
		LastClearShotCheck = -1.0;
		bHasShotAim = false;
	}
}

void UEnemyWeaponComponent::StartSuppressingAt(const FVector& Point)
{
	if (!bFireAtPoint || !FirePoint.Equals(Point, 50.f))
		bHasShotAim = false;
	FirePoint = Point;
	if (bTriggerHeld && bFireAtPoint)
		return;
	bFireAtPoint = true;
	bSuppressive = false;
	bTriggerHeld = true;
	SettleTimer = 0.f;
	ShotTimer = FMath::Max(ShotTimer, FMath::FRandRange(ReactionTimeMin, ReactionTimeMax));
}

void UEnemyWeaponComponent::StartFiring(bool bInSuppressive)
{
	if (bFireAtPoint)
	{
		bFireAtPoint = false;
		bHasShotAim = false;
		bTriggerHeld = false;
	}
	if (bSuppressive != bInSuppressive)
		bHasShotAim = false;
	bSuppressive = bInSuppressive;
	if (bTriggerHeld)
		return;

	bTriggerHeld = true;
	// 숨었다 곧 다시 나온 목표: 조준을 처음부터 하지 않고 반응도 빠르다
	const bool bReacquire = FShooterAIMath::IsReacquire(float(GetWorld()->GetTimeSeconds() - LastTriggerTime), ReacquireGrace);
	SettleTimer = bReacquire ? 0.f : AimSettleTime;
	ShotTimer = FMath::Max(ShotTimer, FMath::FRandRange(ReactionTimeMin, ReactionTimeMax) * (bReacquire ? 0.5f : 1.f));
}

void UEnemyWeaponComponent::StopFiring()
{
	bTriggerHeld = false;
	bFireAtPoint = false;
	ShotsLeftInBurst = 0;
	bHasShotAim = false;
	PendingShotTime = -1.f;
}

void UEnemyWeaponComponent::StopAll()
{
	StopFiring();
	InterruptTimer = 0.f;
	if (UShooterAIDriver* Driver = GetDriver())
		Driver->SetAiming(false);
	bAimRequested = false;
	if (UShooterWeaponComponent* Body = GetBodyWeapon())
	{
		Body->StopFire();
		Body->CancelQueuedShot();
	}
}

void UEnemyWeaponComponent::Interrupt(float Duration)
{
	InterruptTimer = FMath::Max(InterruptTimer, Duration);
	ShotsLeftInBurst = 0;
	SettleTimer = AimSettleTime;	// 다시 조준해야 함
	Bloom = FMath::Min(Bloom + SpreadPerShot * 2.f, MaxSpread);
	bHasShotAim = false;
	PendingShotTime = -1.f;
}

bool UEnemyWeaponComponent::IsReloading() const
{
	const UShooterWeaponComponent* Body = GetBodyWeapon();
	return Body && Body->IsReloading();
}

bool UEnemyWeaponComponent::IsMagEmpty() const
{
	const AWeapon* Gun = GetGun();
	return Gun && Gun->AmmoInMag <= 0;
}

void UEnemyWeaponComponent::TickReload(float DeltaTime)
{
	const bool bReloading = IsReloading();
	if (bReloading && !bWasReloading)
		OnReloadStarted.Broadcast();
	bWasReloading = bReloading;
	if (bReloading)
		return;

	const AWeapon* Gun = GetGun();
	const UWeaponData* Data = Gun ? Gun->GetData() : nullptr;
	UShooterAIDriver* Driver = GetDriver();
	if (!Data || !Driver)
		return;
	// 빈 탄창이면 바로, 쏘지 않을 때 탄이 적으면 미리 장전한다 (엄폐 전환 중엔 무기 쪽이 거절 → 다음 틱에 다시)
	if (Gun->AmmoInMag <= 0 || (!bTriggerHeld && Gun->AmmoInMag < Data->MagazineSize * ReloadBelowRatio))
		Driver->Reload();
}

void UEnemyWeaponComponent::TickComponent(float DeltaTime, ELevelTick TickType,
                                          FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	UShooterAIDriver* Driver = GetDriver();
	if (!Driver)
		return;

	Bloom = FMath::Max(0.f, Bloom - SpreadRecoveryRate * DeltaTime);
	SettleTimer = FMath::Max(0.f, SettleTimer - DeltaTime);
	if (bTriggerHeld)
		LastTriggerTime = GetWorld()->GetTimeSeconds();

	// 노출 시간: 목표가 엄폐 밖에서 보이는 동안 쌓고, ReacquireGrace 넘게 못 보면 0으로
	{
		const bool bSee = OwnerEnemy && OwnerEnemy->Awareness && OwnerEnemy->Awareness->CanSeeTarget();
		const AShooterCharacter* TargetBody = Cast<AShooterCharacter>(Target.Get());
		const bool bTargetInCover = TargetBody && TargetBody->GetCoverComp() && TargetBody->GetCoverComp()->IsInCover();
		if (bSee)
		{
			UnseenTime = 0.f;
			if (!bTargetInCover)
				ExposedTime += DeltaTime;
		}
		else
		{
			UnseenTime += DeltaTime;
			if (UnseenTime > ReacquireGrace)
				ExposedTime = 0.f;
		}
	}

	TickReload(DeltaTime);

	if (InterruptTimer > 0.f)
	{
		InterruptTimer -= DeltaTime;
		return;
	}

	// 목표가 죽었으면 점사 중이든 몸 쪽에 대기 중인 발이든 바로 멈춘다 (시야 갱신을 기다리지 않는다)
	if (bTriggerHeld)
	{
		if (const ICombatTarget* CT = Cast<ICombatTarget>(Target.Get()); CT && !CT->IsCombatAlive())
			StopAll();
	}

	if (!bTriggerHeld || !Target.IsValid())
	{
		// 점사 사이·잠깐 못 쏘는 동안 팔을 접었다 폈다 하지 않게 조금 기다렸다 조준을 푼다
		// 내가 켠 조준만 푼다 (엄폐 내밀기 등 다른 쪽이 켠 조준은 건드리지 않는다)
		if (bAimRequested)
		{
			AimReleaseTimer += DeltaTime;
			if (AimReleaseTimer >= AimHoldTime)
			{
				Driver->SetAiming(false);
				bAimRequested = false;
			}
		}
		return;
	}
	AimReleaseTimer = 0.f;
	Driver->SetAiming(true);
	bAimRequested = true;

	const FVector AimBase = bFireAtPoint ? FirePoint : GetTargetCenter(Target.Get());
	if (!bHasShotAim)
	{
		ShotAimOffset = PickAimPoint() - AimBase;
		bHasShotAim = true;
	}
	Driver->SetAimLocation(AimBase + ShotAimOffset);

	if (IsReloading())
		return;
	const AWeapon* Gun = GetGun();
	if (!Gun || Gun->AmmoInMag <= 0)
		return;

	ShotTimer -= DeltaTime;
	if (ShotTimer > 0.f)
		return;

	// 당긴 한 발이 무기 쪽에서 대기 중(팔 뻗기·몸 돌리기)이면 기다린다. 너무 오래면 다시 당긴다.
	const float Now = GetWorld()->GetTimeSeconds();
	if (PendingShotTime >= 0.f)
	{
		if (Now - PendingShotTime < 0.3f)
			return;
		PendingShotTime = -1.f;
	}

	// 점사 첫 발만 조준이 맞기를 기다린다 (이어지는 발은 반동이 있어도 그대로 쏜다)
	const bool bBurstStart = ShotsLeftInBurst <= 0;
	// 제압 사격은 벽에 맞으라고 쏘므로 사선 검사를 하지 않는다
	if ((bBurstStart && !Driver->IsAimSettled(FireAimTolerance)) || (!bFireAtPoint && !HasClearShot()))
		return;

	if (ShotsLeftInBurst <= 0)
		ShotsLeftInBurst = FMath::RandRange(BurstMin, BurstMax);

	PendingShotTime = Now;
	Driver->PullTrigger();
}

void UEnemyWeaponComponent::HandleBodyShot(const FHitscanResult& Result)
{
	PendingShotTime = -1.f;
	Bloom = FMath::Min(Bloom + SpreadPerShot, MaxSpread);
	++ShotCount;
	--ShotsLeftInBurst;

	if (ShotsLeftInBurst > 0)
	{
		// 점사 안에서는 조준점을 그대로 두고(공용 무기가 발마다 퍼짐을 더한다) 무기 연사 간격보다 빨리 당기지 않는다
		const AWeapon* Gun = GetGun();
		const float Rpm = Gun && Gun->GetData() ? Gun->GetData()->RoundsPerMinute : 0.f;
		ShotTimer = FMath::Max(TimeBetweenShots, Rpm > 0.f ? 60.f / Rpm + 0.02f : 0.f);
	}
	else
	{
		++BurstsDone;
		bHasShotAim = false;	// 다음 점사는 새 조준점(오차)으로
		ShotsLeftInBurst = 0;
		const float Mult = bSuppressive ? SuppressiveIntervalMultiplier : 1.f;
		ShotTimer = FMath::FRandRange(BurstIntervalMin, BurstIntervalMax) * Mult;
	}

	const FVector Impact = Result.bHit ? FVector(Result.Hit.ImpactPoint) : Result.TraceEnd;
	OnShotFired.Broadcast(GetMuzzleLocation(), Impact, Result.bHit);
}

float UEnemyWeaponComponent::GetCurrentSpread() const
{
	float Spread = BaseSpread + Bloom;

	if (GetOwner()->GetVelocity().SizeSquared2D() > FMath::Square(50.f))
		Spread *= MovingSpreadMultiplier;

	if (AimSettleTime > 0.f)
		Spread *= FMath::Lerp(1.f, FirstShotSpreadMultiplier, SettleTimer / AimSettleTime);

	Spread *= ExternalSpreadMultiplier;	// 저지력
	// 엄폐 밖에서 오래 보인 목표는 점점 잘 맞힌다
	Spread *= FShooterAIMath::ExposureSpreadMultiplier(ExposedTime, ExposedAccuracyStart, ExposedAccuracyFull, ExposedAccuracyMinMultiplier);
	return FMath::Min(Spread, MaxSpread);
}

FVector UEnemyWeaponComponent::GetMuzzleLocation() const
{
	if (const AWeapon* Gun = GetGun())
		return Gun->GetMuzzleTransform().GetLocation();
	const APawn* Pawn = Cast<APawn>(GetOwner());
	const FVector Base = Pawn ? Pawn->GetPawnViewLocation() : GetOwner()->GetActorLocation();
	return Base + GetOwner()->GetActorForwardVector() * 60.f;
}

FVector UEnemyWeaponComponent::GetTargetCenter(const AActor* TargetActor) const
{
	// 가슴 높이
	return TargetActor->GetActorLocation() + FVector(0.f, 0.f, TargetActor->GetSimpleCollisionHalfHeight() * 0.3f);
}

FVector UEnemyWeaponComponent::PickAimPoint() const
{
	const AActor* TargetActor = Target.Get();
	FVector Aim = bFireAtPoint ? FirePoint : GetTargetCenter(TargetActor);

	FVector Eye, Dir;
	if (OwnerEnemy)
		OwnerEnemy->GetAimView(Eye, Dir);
	else
		Eye = GetOwner()->GetActorLocation();

	if (bSuppressive)
	{
		// 견제 사격: 옆/위로 일부러 빗나감 (위협만 줌)
		const FVector ToAim = (Aim - Eye).GetSafeNormal();
		const FVector Right = FVector::CrossProduct(ToAim, FVector::UpVector).GetSafeNormal();
		const float Side = FMath::RandBool() ? 1.f : -1.f;
		Aim += Right * Side * SuppressiveMissOffset * FMath::FRandRange(0.7f, 1.3f);
		Aim.Z += FMath::FRandRange(-40.f, 80.f);
	}

	// 조준 오차: 눈에서 조준점까지 방향을 원뿔 안에서 흔든다 (공용 무기의 퍼짐은 그 위에 더해진다)
	const float Dist = FVector::Dist(Eye, Aim);
	const FVector ErrDir = FMath::VRandCone((Aim - Eye).GetSafeNormal(), FMath::DegreesToRadians(GetCurrentSpread()));
	return Eye + ErrDir * Dist;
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
	if (const AWeapon* Gun = GetGun())
		Params.AddIgnoredActor(Gun);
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
