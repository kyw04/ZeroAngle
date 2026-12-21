// 사격: 발사 판정, 반동, 지향 사격 준비, 탄피·총구 효과, 화면 흔들림, 탄착 효과
#include "Weapon/ShooterWeaponComponent.h"
#include "ShooterWeaponShared.h"
#include "Cover/ShooterCoverComponent.h"

#include "EnhancedInputComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Player/PlayerCharacter.h"
#include "Character/ShooterMoveComponent.h"
#include "Animation/PlayerAnim.h"
#include "Camera/CameraComponent.h"
#include "DrawDebugHelpers.h"
#include "Game/ZeroAngleDebug.h"
#include "Weapon/ShellCasing.h"
#include "Engine/StaticMesh.h"
#include "Weapon/RecoilModel.h"
#include "Weapon/DamageMath.h"
#include "Character/HealthComponent.h"
#include "Training/ShootingTarget.h"
#include "GameFramework/DamageType.h"
#include "Weapon/ImpactEffectsData.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/DecalComponent.h"
#include "Sound/SoundBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"

static TAutoConsoleVariable<float> CVarCoverPeekRecoilScale(TEXT("za.CoverPeekRecoilScale"), 0.7f,
	TEXT("엄폐에서 내밀어 쏠 때 반동 배율 (엄폐 보너스)"));

static TAutoConsoleVariable<int32> CVarDebugAIShotLines(
	TEXT("za.DebugAIShotLines"), 0, TEXT("적(AI 몸)이 쏜 탄선 그리기 (0 = 끔, 1 = 켬)"));

void UShooterWeaponComponent::StartFire()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData())
	{
		return;
	}
	// 전력질주 중 발사 버튼은 질주를 끊지 않는다(달리는 중엔 쏘지 않으므로). TryFire가 막는다.
	if (Weapon->GetData()->FireMode == EFireMode::Auto)
	{
		bFireHeld = true; // 다음 Tick부터 TryFire 반복
	}
	TryFire();
}

void UShooterWeaponComponent::StopFire()
{
	// Auto는 버튼을 떼면 대기 중인 첫 발도 취소한다 (Semi는 누른 한 발을 쏜다)
	if (bFireHeld)
		bHipFireQueued = false;
	bFireHeld = false;
	ShotIndex = 0;

	// 누적된 반동 중 일부만 되돌린다
	const AWeapon* Weapon = GetCurrentWeapon();
	if (Weapon && Weapon->GetData())
	{
		RecoveryRemaining += RecoilAccum * Weapon->GetData()->Recoil.RecoveryFraction;
	}
	RecoilAccum = FVector2D::ZeroVector;
}

void UShooterWeaponComponent::TickRecoil(float DeltaTime)
{
	const AWeapon* Weapon = GetCurrentWeapon();
	APlayerController* PC = Me ? Cast<APlayerController>(Me->GetController()) : nullptr;
	if (!Weapon || !Weapon->GetData() || !PC)
	{
		return;
	}
	const UWeaponData* Data = Weapon->GetData();

	if (!bFireHeld)
	{
		Bloom = FMath::Max(0.f, Bloom - Data->Spread.RecoverPerSecond * DeltaTime);
	}

	const FRotator Cur = PC->GetControlRotation();
	// 플레이어가 마우스로 직접 내린 만큼은 되돌릴 양에서 뺀다
	if (bHasLastRot && !RecoveryRemaining.IsNearlyZero())
	{
		const FRotator Delta = (Cur - LastControlRot).GetNormalized();
		if (RecoveryRemaining.X > 0.f && Delta.Pitch < 0.f)
		{
			RecoveryRemaining.X = FMath::Max(0.f, RecoveryRemaining.X + Delta.Pitch);
		}
		if (RecoveryRemaining.Y > 0.f && Delta.Yaw < 0.f)
		{
			RecoveryRemaining.Y = FMath::Max(0.f, RecoveryRemaining.Y + Delta.Yaw);
		}
		else if (RecoveryRemaining.Y < 0.f && Delta.Yaw > 0.f)
		{
			RecoveryRemaining.Y = FMath::Min(0.f, RecoveryRemaining.Y + Delta.Yaw);
		}
	}

	if (!bFireHeld && !RecoveryRemaining.IsNearlyZero())
	{
		const float Mag = RecoveryRemaining.Size();
		const float Take = FMath::Min(Data->Recoil.RecoveryRate * DeltaTime, Mag);
		const FVector2D Step = RecoveryRemaining / Mag * Take;
		FRotator Rot = Cur;
		Rot.Pitch = FRotator::NormalizeAxis(Rot.Pitch - Step.X);
		Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw - Step.Y);
		PC->SetControlRotation(Rot);
		RecoveryRemaining -= Step;
	}

	LastControlRot = PC->GetControlRotation();
	bHasLastRot = true;
}

// 지향 사격 첫 발: 총열 오차(도)가 이 안에 들어오거나 za.HipAimMaxWait초가 지나면 쏜다
static TAutoConsoleVariable<float> CVarHipAimFireBarrelError(
	TEXT("za.HipAimFireBarrelError"),
	1.5f,
	TEXT("지향 사격 첫 발이 나가는 총열-조준선 오차 한도(도)."));
static TAutoConsoleVariable<float> CVarHipAimMaxWait(
	TEXT("za.HipAimMaxWait"),
	0.5f,
	TEXT("지향 사격 첫 발을 몸이 돌아올 때까지 기다리는 최대 시간(초)."));

bool UShooterWeaponComponent::IsHipAiming() const
{
	return AimState == EAimState::None && GetWorld() && GetWorld()->GetTimeSeconds() < HipAimUntil;
}

bool UShooterWeaponComponent::CanFireWhileMoving() const
{
	const UShooterMoveComponent* Move = Me ? Me->GetMoveComp() : nullptr;
	if (!Move)
		return false;
	const bool bMoving = Me->GetVelocity().Size2D() > 50.f;
	if (!bMoving || Me->bIsCrouched || AimState != EAimState::None)
		return true; // 멈춤·앉기·견착/정조준(조준 중엔 걷기 속도)
	return Move->bWalkToggled && !Move->bSprintHeld;
}

bool UShooterWeaponComponent::CanHipAim() const
{
	const UShooterMoveComponent* Move = Me ? Me->GetMoveComp() : nullptr;
	if (!Move || Move->bSprintHeld)
		return false;
	return CanFireWhileMoving();
}

bool UShooterWeaponComponent::PrepareHipShot()
{
	if (AimState != EAimState::None || !CanHipAim())
	{
		bHipFireQueued = false;
		return true;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (!IsHipAiming())
		HipFireDeadline = Now + CVarHipAimMaxWait.GetValueOnGameThread(); // 새로 자세를 잡는다: 몸이 돌아올 때까지 첫 발을 기다린다
	HipAimUntil = Now + HipAimHoldTime;
	// 컨트롤러 종류와 상관없이(플레이어·AI) 컨트롤 회전과 몸 방향 차이를 본다
	const float YawGap = Me->GetController() ? FMath::Abs(FMath::FindDeltaAngleDegrees(Me->GetActorRotation().Yaw, Me->GetControlRotation().Yaw)) : 0.f;
	// 캡슐이 돌아와도 보이는 몸·총열은 조금 늦으므로 총열이 조준선에 들어올 때(지난 프레임 오차)까지 기다린다
	const UPlayerAnim* Anim = Me->GetMesh() ? Cast<UPlayerAnim>(Me->GetMesh()->GetAnimInstance()) : nullptr;
	// 자세가 대충인 몸(먼·화면 밖 적)은 지난 자세의 총열로 재면 안 맞으므로 이 검사를 건너뛴다 (플레이어는 해당 없음)
	const bool bBarrelOnTarget = !Anim || Anim->IsPoseApproximate() || (Anim->AimSpineAlpha > 0.9f && Anim->DebugAimError.GetAbsMax() <= CVarHipAimFireBarrelError.GetValueOnGameThread());
	if ((YawGap > HipAimFireYaw || !bBarrelOnTarget) && Now < HipFireDeadline)
	{
		bHipFireQueued = true;
		return false;
	}
	bHipFireQueued = false;
	return true;
}

void UShooterWeaponComponent::TryFire()
{
	AWeapon* Weapon = GetCurrentWeapon();
	if (!Weapon || !Weapon->GetData() || !Me)
	{
		return;
	}
	const UWeaponData* Data = Weapon->GetData();

	// 엄폐 중엔 조준(내밀기)해야만 쏜다. 숨은 채 쏘는 블라인드 파이어는 없다.
	// 단 벽 반대쪽(뚫린 쪽)을 보고 쏘면 엄폐에서 떨어져 그대로 쏜다.
	if (UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsInCover() && AimState == EAimState::None && !Cover->IsTransitioning() && Cover->IsLookingAwayFromWall())
			Cover->LeaveCover();
		if (Cover->IsInCover() && AimState == EAimState::None)
		{
			bHipFireQueued = false;
			bFireHeld = false;
			return;
		}
	}

	// 달리기·전력질주로 움직이는 중엔 쏘지 않는다. 누르고 있으면(연사) 걷거나 멈추는 순간부터 쏜다.
	if (!CanFireWhileMoving())
	{
		bHipFireQueued = false;
		return;
	}

	if (Weapon->AmmoInMag <= 0)
	{
		// 빈 소리만. 자동 재장전은 하지 않는다.
		bFireHeld = false;
		if (!bReloading && !bSwitching)
		{
			if (GEngine && ZeroAngleDebug::IsShown())
			{
				GEngine->AddOnScreenDebugMessage(7, 0.5f, FColor::Yellow, TEXT("*딸깍* 탄 없음"));
			}
			if (Data->DryFireSound)
			{
				UGameplayStatics::PlaySound2D(this, Data->DryFireSound);
			}
		}
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (!FireGate.CanFire(Now, Weapon->AmmoInMag, bReloading, bSwitching))
	{
		return;
	}
	if (!PrepareHipShot())
	{
		return;
	}
	// 엄폐 끝에서 총이 벽에 걸려 몸을 더 내미는 중이면 다 나간 뒤에 쏜다
	if (const UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsPeekClearing())
		{
			bHipFireQueued = true;
			return;
		}
	}
	// 하이 레디에서 팔을 다 뻗은 뒤에만 쏜다 (벽 앞이면 허용된 만큼 뻗은 것이 다 뻗은 것). 안 됐으면 기다렸다가 쏜다.
	if (const UPlayerAnim* ArmAnim = Me->GetMesh() ? Cast<UPlayerAnim>(Me->GetMesh()->GetAnimInstance()) : nullptr)
	{
		if (ArmAnim->ReadyAlpha > 0.0f && (!ArmAnim->bIsAiming || !ArmAnim->IsArmExtended()))
		{
			bHipFireQueued = true;
			return;
		}
	}

	FireGate.OnFired(Now, Data->RoundsPerMinute);
	Weapon->AmmoInMag--;
	++ShotIndex;

	TArray<AActor*> Ignore;
	Ignore.Add(Me);
	for (AWeapon* W : Weapons)
	{
		Ignore.Add(W);
	}

	FVector CameraLoc, CameraDir;
	Me->GetAimView(CameraLoc, CameraDir);
	const float Speed01 = Me->GetCharacterMovement() && Me->GetCharacterMovement()->MaxWalkSpeed > 0.f
		? Me->GetVelocity().Size2D() / Me->GetCharacterMovement()->MaxWalkSpeed
		: 0.f;
	// 조준하고 쏜 연속 첫 몇 발(AimedPerfectShots)은 퍼짐 없이 화면 가운데 점으로 간다
	AimedStreak = FRecoilModel::NextAimedStreak(Data->Spread, AimState, AimedStreak, Now - LastShotTime);
	LastShotTime = Now;
	// 퍼짐 없는 첫 몇 발은 거의 멈춰 서서 쐈을 때만 (뛰면서 쏴도 정확하면 엄폐할 이유가 없다)
	const float SpreadDeg = FRecoilModel::IsPerfectAimedShot(Data->Spread, AimState, AimedStreak) && Speed01 < 0.2f
		? 0.f
		: FRecoilModel::Spread(Data->Spread, AimState, Bloom, Speed01, Me->bIsCrouched) * CoverPeekScale(CVarCoverPeekSpreadScale.GetValueOnGameThread());
	const FVector AimDir = RecoilRandom.VRandCone(CameraDir, FMath::DegreesToRadians(SpreadDeg));
	Bloom = FMath::Min(Bloom + Data->Spread.PerShot, Data->Spread.Max);
	const FVector MuzzleLoc = Weapon->GetMuzzleTransform().GetLocation();
	const FHitscanResult Result = UHitscanLibrary::Trace(GetWorld(), CameraLoc, AimDir, MuzzleLoc, Data->Range, Ignore);

	if (Me->IsBodyLogVerbose() ? CVarDebugAIShotLines.GetValueOnGameThread() != 0 : ZeroAngleDebug::IsShown())
		DrawDebugLine(GetWorld(), MuzzleLoc, Result.TraceEnd, Result.bHit ? FColor::Red : FColor::Yellow, false, 1.0f, 0, 0.5f);
	// 탄이 엉뚱한 방향(예: 하늘)으로 나가는지 추적용: 카메라 정면과 실제 탄 방향(총구→끝점)의 차이
	{
		const FVector CamFwd = CameraDir;
		const FVector ShotDirLog = (Result.TraceEnd - MuzzleLoc).GetSafeNormal();
		const FString ShotLog = FString::Printf(TEXT("[Shot] %s 조준=%s 지향자세=%d 카메라Pitch=%.1f 탄Pitch=%.1f 카메라-탄 각도=%.1f 퍼짐=%.1f 연속조준=%d 맞음=%s 거리=%.0f 총구-카메라=%.0fcm"),
			*Me->GetName(), *UEnum::GetValueAsString(AimState), IsHipAiming() ? 1 : 0, CamFwd.Rotation().Pitch, ShotDirLog.Rotation().Pitch,
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(CamFwd, ShotDirLog), -1.0, 1.0))), SpreadDeg, AimedStreak,
			Result.bHit ? *GetNameSafe(Result.Hit.GetActor()) : TEXT("없음"), FVector::Dist(MuzzleLoc, Result.TraceEnd), FVector::Dist(MuzzleLoc, CameraLoc));
		if (Me->IsBodyLogVerbose())
		{
			UE_LOG(LogTemp, Verbose, TEXT("%s"), *ShotLog);
		}
		else
		{
			UE_LOG(LogTemp, Display, TEXT("%s"), *ShotLog);
		}
	}

	Weapon->PlayFireEffects();
	PlayFireFeedback(Weapon, Data);
	SpawnImpact(Result);
	if (Result.bHit && Result.Hit.GetActor())
	{
		// 머리 전용 판정 컴포넌트(태그 "Head")에 맞았으면 헤드샷
		FHitResult Hit = Result.Hit;
		if (Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("Head")))
		{
			Hit.BoneName = TEXT("head");
		}
		const float Damage = FDamageMath::Compute(Data->Damage, Hit.BoneName, Data->HeadMultiplier);
		const FVector ShotDir = (Result.TraceEnd - MuzzleLoc).GetSafeNormal();
		AActor* Victim = Result.Hit.GetActor();
		UHealthComponent* VictimHealth = Victim->FindComponentByClass<UHealthComponent>();
		// 체력이 실제로 깎였을 때만 명중 표시 (아군 오사 등으로 무시된 피해는 안 깎인다)
		const float HealthBefore = VictimHealth && !VictimHealth->IsDead() ? VictimHealth->GetHealth() : -1.f;
		const AShootingTarget* Target = Cast<AShootingTarget>(Victim);
		const bool bTargetWasUp = Target && Target->IsStanding();

		UGameplayStatics::ApplyPointDamage(Victim, Damage, ShotDir, Hit,
			Me->GetController(), Me, UDamageType::StaticClass());

		EHitKind Kind = EHitKind::None;
		if (HealthBefore >= 0.f && VictimHealth->GetHealth() < HealthBefore)
		{
			Kind = VictimHealth->IsDead() ? EHitKind::Kill
				: (FDamageMath::Compute(1.f, Hit.BoneName, 2.f) > 1.f ? EHitKind::Head : EHitKind::Body);
		}
		else if (bTargetWasUp)
		{
			Kind = EHitKind::Body;
		}
		if (Kind != EHitKind::None)
		{
			OnHitConfirmed.Broadcast(Kind);
		}
	}
	OnShotFired.Broadcast(Result);

	// 반동은 트레이스 뒤에 적용한다 (이번 발은 조준점 그대로 나가고, 다음 발부터 튄다)
	const FVector2D Kick = FRecoilModel::Kick(Data->Recoil, ShotIndex - 1, AimState, RecoilRandom) * CoverPeekScale(CVarCoverPeekRecoilScale.GetValueOnGameThread());
	if (APlayerController* PC = Cast<APlayerController>(Me->GetController()))
	{
		FRotator Rot = PC->GetControlRotation();
		Rot.Pitch = FRotator::NormalizeAxis(Rot.Pitch + Kick.X);
		Rot.Yaw = FRotator::NormalizeAxis(Rot.Yaw + Kick.Y);
		PC->SetControlRotation(Rot);
		LastControlRot = Rot;
		bHasLastRot = true;
	}
	RecoilAccum += Kick;
}

void UShooterWeaponComponent::EjectCasing(const FTransform& Muzzle, const UWeaponData* Data)
{
	if (Data->CasingMeshes.Num() == 0)
		return;
	UStaticMesh* CaseMesh = Data->CasingMeshes[FMath::RandHelper(Data->CasingMeshes.Num())];
	if (!CaseMesh)
		return;
	const FVector Loc = Muzzle.TransformPosition(Data->CasingEjectOffset);
	const FRotator Rot(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f));
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AShellCasing* Casing = GetWorld()->SpawnActor<AShellCasing>(AShellCasing::StaticClass(), Loc, Rot, Params);
	if (!Casing)
		return;
	const FVector LocalVel = Data->CasingEjectVelocity * FVector(FMath::FRandRange(0.8f, 1.2f), FMath::FRandRange(0.8f, 1.2f), FMath::FRandRange(0.8f, 1.2f));
	const FVector Velocity = Muzzle.TransformVectorNoScale(LocalVel) + (Me ? Me->GetVelocity() : FVector::ZeroVector);
	const FVector Spin(FMath::FRandRange(-1500.f, 1500.f), FMath::FRandRange(-1500.f, 1500.f), FMath::FRandRange(-1500.f, 1500.f));
	Casing->Launch(CaseMesh, Data->CasingDropSounds, Velocity, Spin);
}

void UShooterWeaponComponent::PlayFireFeedback(AWeapon* Weapon, const UWeaponData* Data)
{
	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	if (Data->MuzzleFlash)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Data->MuzzleFlash, Muzzle.GetLocation(), Muzzle.Rotator());
	}
	if (Data->FireSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Data->FireSound, Muzzle.GetLocation());
	}
	EjectCasing(Muzzle, Data);
	PlayCharacterMontage(Me, (Me->bIsCrouched && Data->CrouchFireMontage) ? Data->CrouchFireMontage.Get() : Data->FireMontage.Get());

	// 조준 단계별 셰이크 배율: 지향 1, 견착 0.7, 정조준 0.5 (반동 배율과 같은 값)
	float Scale = 1.f;
	if (AimState == EAimState::Shoulder)
	{
		Scale = Data->Recoil.ShoulderMultiplier;
	}
	else if (AimState == EAimState::ADS)
	{
		Scale = Data->Recoil.ADSMultiplier;
	}
	ShakeAmount = FMath::Min(ShakeAmount + Data->FireShake * Scale, 3.f);
}

void UShooterWeaponComponent::TickShake(float DeltaTime)
{
	// 화면 흔들림은 플레이어 카메라에만
	const APlayerCharacter* PlayerBody = Me && Me->IsPlayerControlled() ? Cast<APlayerCharacter>(Me) : nullptr;
	UCameraComponent* Camera = PlayerBody ? PlayerBody->GetCamera() : nullptr;
	if (!Camera)
	{
		return;
	}
	if (!bHasCameraBase)
	{
		CameraBaseRot = Camera->GetRelativeRotation();
		bHasCameraBase = true;
	}
	if (ShakeAmount <= KINDA_SMALL_NUMBER)
	{
		if (ShakeAmount != 0.f)
		{
			ShakeAmount = 0.f;
			Camera->SetRelativeRotation(CameraBaseRot);
		}
		return;
	}
	ShakeAmount *= FMath::Exp(-18.f * DeltaTime);
	const FRotator Jitter(RecoilRandom.FRandRange(-1.f, 1.f) * ShakeAmount, 0.f, RecoilRandom.FRandRange(-1.f, 1.f) * ShakeAmount);
	Camera->SetRelativeRotation(CameraBaseRot + Jitter);
}

void UShooterWeaponComponent::SpawnImpact(const FHitscanResult& Result)
{
	if (!Result.bHit || !ImpactEffects)
	{
		return;
	}
	// 사람(플레이어·적)에 맞으면 물리 재질과 상관없이 Flesh(SurfaceType4, DefaultEngine.ini) 효과 = 피
	const bool bHitPawn = Cast<APawn>(Result.Hit.GetActor()) != nullptr;
	const EPhysicalSurface Surface = bHitPawn ? SurfaceType4
		: Result.Hit.PhysMaterial.IsValid() ? Result.Hit.PhysMaterial->SurfaceType.GetValue()
		: SurfaceType_Default;
	const FImpactEffect& Effect = ImpactEffects->Find(Surface);
	const FVector Location = Result.Hit.ImpactPoint;
	const FVector Normal = Result.Hit.ImpactNormal;

	if (Effect.Decal)
	{
		FRotator Rot = FRotationMatrix::MakeFromX(-Normal).Rotator();
		Rot.Roll = RecoilRandom.FRandRange(0.f, 360.f);
		if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(GetWorld(), Effect.Decal, Effect.DecalSize, Location, Rot, 0.f))
		{
			Decal->SetFadeOut(8.f, 2.f, true); // 10초 뒤 사라짐
		}
	}
	if (Effect.Particles)
	{
		const FRotator PRot = Effect.bParticleUpAlongNormal ? FRotationMatrix::MakeFromZ(Normal).Rotator() : Normal.Rotation();
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Effect.Particles, Location + Normal * Effect.ParticleOffset,
			PRot, FVector(FMath::Max(Effect.ParticleScale, 0.01f)));
	}
	if (Effect.Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, Effect.Sound, Location);
	}
}
