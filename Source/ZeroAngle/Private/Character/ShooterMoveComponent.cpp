// Fill out your copyright notice in the Description page of Project Settings.


#include "Character/ShooterMoveComponent.h"
#include "Game/ZeroAngleDebug.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Cover/ShooterCoverComponent.h"
#include "Character/ShooterCharacter.h"
#include "EnhancedInputComponent.h"
#include "Character/LocomotionSettings.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

static TAutoConsoleVariable<int32> CVarDebugMoveBlock(TEXT("za.DebugMoveBlock"), 0,
	TEXT("1이면 이동이 막힐 때 막은 물체·높이(발 기준)·법선·걸을 수 있는지를 [MoveBlock] 로그로 남긴다 (0.2초에 한 번)"));

static TAutoConsoleVariable<float> CVarCoverAcceleration(TEXT("za.CoverAcceleration"), 2000.0f,
	TEXT("엄폐 중 벽을 따라 움직일 때 가속도(cm/s^2). 평소는 800"));


// Sets default values for this component's properties
UShooterMoveComponent::UShooterMoveComponent()
{
	// Set this component to be initialized when the game starts, and to be ticked every frame.  You can turn these features
	// off to improve performance if you don't need them.
	PrimaryComponentTick.bCanEverTick = true;

	// ...
}


// Called when the game starts
void UShooterMoveComponent::BeginPlay()
{
	Super::BeginPlay();

	ApplyGaitSettings();
	if (Me)
		Me->GetCapsuleComponent()->OnComponentHit.AddDynamic(this, &UShooterMoveComponent::OnCapsuleHit);
}

void UShooterMoveComponent::OnCapsuleHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	LogMoveBlock(TEXT("캡슐 충돌"), Hit);
}

void UShooterMoveComponent::LogMoveBlock(const TCHAR* Who, const FHitResult& Hit) const
{
	if (CVarDebugMoveBlock.GetValueOnGameThread() == 0 || !Me || !Me->IsPlayerControlled())
		return;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastMoveBlockLog < 0.2)
		return;
	LastMoveBlockLog = Now;
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	const UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();
	const float FootZ = Me->GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
	UE_LOG(LogTemp, Display, TEXT("[MoveBlock] %s: 물체=%s/%s 충돌높이(발 기준)=%.1fcm 법선Z=%.2f 걸을수있음=%d 땅=%d 웅크림=%d 반지름=%.1f 반높이=%.1f 계단한도=%.1f 속도=%.0f 위치=%s"),
		Who, *GetNameSafe(Hit.GetActor()), *GetNameSafe(Hit.GetComponent()), Hit.ImpactPoint.Z - FootZ, Hit.ImpactNormal.Z,
		CharMove->IsWalkable(Hit) ? 1 : 0, CharMove->IsMovingOnGround() ? 1 : 0, Me->bIsCrouched ? 1 : 0,
		Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight(), CharMove->MaxStepHeight, Me->GetVelocity().Size2D(),
		*Me->GetActorLocation().ToCompactString());
}


// Called every frame
void UShooterMoveComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bDebugDrive)
		TickDebugDrive(DeltaTime);

	// 엄폐 중(내밀기 제외)엔 몸 방향을 엄폐 컴포넌트가 정한다
	const UShooterCoverComponent* Cover = Me->GetCoverComp();
	if (!Cover || !Cover->WantsRotationControl())
		SetStrafe(IsAiming());

	// 웅크리기는 천장에 막히면 실패하거나 늦게 풀리므로, 입력 이벤트 대신 매 프레임 실제 상태에 맞춰 적용한다.
	ApplyGaitSettings();
}

void UShooterMoveComponent::TickDebugDrive(float DeltaTime)
{
	if (DebugYawRate != 0.0f)
	{
		if (AController* Controller = Me->GetController())
			Controller->SetControlRotation(Controller->GetControlRotation() + FRotator(0.0f, DebugYawRate * DeltaTime, 0.0f));
	}

	bWalkToggled = DebugGait == EGait::Walk;
	bSprintHeld = DebugGait == EGait::Sprint;

	// 엄폐 중엔 엄폐가 웅크림을 정한다 (낮은 엄폐 자동 웅크림)
	const UShooterCoverComponent* Cover = Me->GetCoverComp();
	if (!Cover || !Cover->IsInCover())
	{
		if (bDebugCrouch && !Me->bIsCrouched)
			Me->Crouch();
		else if (!bDebugCrouch && Me->bIsCrouched)
			Me->UnCrouch();
	}

	if (!DebugMoveInput.IsNearlyZero())
		MoveByInput(DebugMoveInput);
}

void UShooterMoveComponent::SetupPlayerInputBinding(class UEnhancedInputComponent* EnhancedInputComponent)
{
	Super::SetupPlayerInputBinding(EnhancedInputComponent);
	
	EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &UShooterMoveComponent::Look);
	EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UShooterMoveComponent::Move);
	EnhancedInputComponent->BindAction(WalkAction, ETriggerEvent::Started, this, &UShooterMoveComponent::ToggleWalk);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Started, this, &UShooterMoveComponent::StartSprint);
	EnhancedInputComponent->BindAction(SprintAction, ETriggerEvent::Completed, this, &UShooterMoveComponent::StopSprint);
	EnhancedInputComponent->BindAction(CrouchAction, ETriggerEvent::Started, this, &UShooterMoveComponent::ToggleCrouch);
	
	// EnhancedInputComponent->BindAction(TEXT("Jump"), IE_Pressed, this, &UShooterMoveComponent::PlayerJump);
	
	if (ZeroAngleDebug::IsShown())
		GEngine->AddOnScreenDebugMessage(
		3,
		5.0f,
		FColor::Green,
		TEXT("Binding Ok")
	);
}

void UShooterMoveComponent::Look(const FInputActionValue& Value)
{
	FVector2D Input = Value.Get<FVector2D>();

	Me->AddControllerYawInput(Input.X);
	Me->AddControllerPitchInput(Input.Y);
}

void UShooterMoveComponent::Move(const FInputActionValue& Value)
{
	MoveByInput(Value.Get<FVector2D>());
}

void UShooterMoveComponent::MoveByInput(const FVector2D& Input, bool bSkipWallStop)
{
	const FRotator YawRot(0.f, Me->GetControlRotation().Yaw, 0.f);

	const FVector Forward = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
	const FVector Right   = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
	const FVector WorldInput = Forward * Input.X + Right * Input.Y;
	const FVector MoveDir = WorldInput.GetSafeNormal();

	// 엄폐 중이면 입력을 벽 따라 이동으로 바꿔 넣는다
	UShooterCoverComponent* Cover = Me->GetCoverComp();
	if (Cover && Cover->HandleMoveInput(WorldInput, Input, Forward, Right))
		return;
	
	FVector WallNormal;
	FHitResult WallHit;
	if (!bSkipWallStop && IsPushingIntoWall(MoveDir, &WallNormal, &WallHit))
	{
		LogMoveBlock(TEXT("벽 밀기 검사가 이동 입력을 막음"), WallHit);
		LastWallBlockTime = GetWorld()->GetTimeSeconds();
		LastWallBlockWhat = FString::Printf(TEXT("%s/%s"), *GetNameSafe(WallHit.GetActor()), *GetNameSafe(WallHit.GetComponent()));
		if (Cover)
			Cover->NotifyPushingIntoWall(MoveDir, WallNormal);
		return;
	}
	
	Me->AddMovementInput(Forward, Input.X);
	Me->AddMovementInput(Right,   Input.Y);
}

bool UShooterMoveComponent::IsPushingIntoWall(const FVector& MoveDir, FVector* OutWallNormal, FHitResult* OutHit) const
{
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	const UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();
	
	const FVector Start = Me->GetActorLocation();
	const FVector End = Start + MoveDir * WallCheckDistance;
	
	FCollisionQueryParams Params;
	Params.AddIgnoredActor(Me);
	
	FHitResult Hit;
	const bool bHit = GetWorld()->SweepSingleByChannel(
		Hit,
		Start,
		End,
		FQuat::Identity,
		ECC_Pawn,
		Capsule->GetCollisionShape(-1.0f),
		Params
	);
	if (!bHit)
		return false;
	if (OutHit)
		*OutHit = Hit;

	if (CharMove->IsWalkable(Hit))
		return false;

	const float FootZ = Start.Z - Capsule->GetScaledCapsuleHalfHeight();
	if (Hit.ImpactPoint.Z < FootZ + CharMove->MaxStepHeight)
		return false;
	
	const FVector WallNormal = FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0f).GetSafeNormal();
	const float Dot = FVector::DotProduct(-WallNormal, MoveDir);
	if (OutWallNormal)
		*OutWallNormal = WallNormal;
	return Dot > FMath::Cos(FMath::DegreesToRadians(WallStopAngle));
}

void UShooterMoveComponent::ToggleWalk()
{
	bWalkToggled = !bWalkToggled;
}

void UShooterMoveComponent::StartSprint()
{
	bSprintHeld = true;
	// 엄폐 중: 벽에서 떨어지거나 옆으로 가는 입력이면 엄폐를 풀고 달린다. 벽 쪽·무입력이면 키만 기억하고 무시한다.
	if (UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsInCover() && !Cover->HandleSprintPressed())
			return;
	}
	if (Me->bIsCrouched)
		Me->UnCrouch();
	if (Me->GetWeaponComp())
		Me->GetWeaponComp()->OnSprintStarted();
}

void UShooterMoveComponent::StopSprint()
{
	bSprintHeld = false;
}

void UShooterMoveComponent::ToggleCrouch()
{
	// 낮은 엄폐에서 일어서면 몸이 드러나므로 막는다
	if (const UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		if (!Cover->CanToggleCrouch())
			return;
	}
	if (Me->bIsCrouched)
		Me->UnCrouch();
	else
		Me->Crouch();
}

bool UShooterMoveComponent::IsAiming() const
{
	const UShooterWeaponComponent* Weapon = Me ? Me->GetWeaponComp() : nullptr;
	return Weapon && (Weapon->GetAimState() != EAimState::None || Weapon->IsHipAiming());
}

void UShooterMoveComponent::SetStrafe(bool bStrafe)
{
	bStrafing = bStrafe;
	UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();
	CharMove->bOrientRotationToMovement = !bStrafe;
	CharMove->bUseControllerDesiredRotation = bStrafe;
}

EGait UShooterMoveComponent::GetGait() const
{
	// 엄폐 중 벽 따라 이동은 걷기 속도
	if (const UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
	{
		if (Cover->IsInCover())
			return EGait::Walk;
	}
	if (bSprintHeld && !IsAiming())
		return EGait::Sprint;
	if (bWalkToggled)
		return EGait::Walk;
	
	return EGait::Run;
}

const FGaitSettings& UShooterMoveComponent::GetCurrentGaitSettings() const
{
	const ULocomotionSettings* Settings = LocomotionSettings ? LocomotionSettings.Get() : GetDefault<ULocomotionSettings>();
	return Settings->GetGaitSettings(GetGait(), Me->bIsCrouched, IsAiming());
}

void UShooterMoveComponent::ApplyGaitSettings()
{
	const FGaitSettings& Settings = GetCurrentGaitSettings();
	UCharacterMovementComponent* CharMove = Me->GetCharacterMovement();

	// 웅크린 동안 CharacterMovement는 MaxWalkSpeedCrouched를 쓰므로 둘 다 맞춰 둔다.
	CharMove->MaxWalkSpeed = Settings.MaxSpeed;
	CharMove->MaxWalkSpeedCrouched = Settings.MaxSpeed;
	CharMove->MaxAcceleration = Settings.MaxAcceleration;
	CharMove->BrakingDecelerationWalking = Settings.BrakingDeceleration;
	CharMove->GroundFriction = Settings.GroundFriction;
	CharMove->RotationRate = FRotator(0.0f, Settings.RotationRate, 0.0f);

	// 조준 중엔 제동 때 마찰을 빼고 일정한 감속(BrakingDeceleration)으로만 멈춘다. 마찰이 들어가면 0.1초 만에 멈춰
	// 마지막 걸음을 딛는 정지 클립(약 0.2초에 걸쳐 멈춤)보다 빨라 발이 미끄러진다. 가속 중 방향 전환엔 GroundFriction을 그대로 쓴다.
	CharMove->bUseSeparateBrakingFriction = bStrafing;
	CharMove->BrakingFriction = 0.0f;

	// 엄폐 중 벽 따라 이동은 엄폐 이동 클립 속도에 맞춘다
	if (const UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		if (Cover->IsInCover() && !Cover->IsPeeking())
		{
			CharMove->MaxWalkSpeed = Cover->GetMoveSpeed();
			CharMove->MaxWalkSpeedCrouched = Cover->GetMoveSpeed();
			// 키를 누르면 바로 움직이기 시작하고 반대 키엔 바로 돌아선다. 가속이 느리면 걷기 클립을 튼 뒤에도 몸이 한참 늦게 따라온다.
			CharMove->MaxAcceleration = FMath::Max(CVarCoverAcceleration.GetValueOnGameThread(), 1.0f);
			return;
		}
	}

	// 엄폐로 쓸 벽으로 다가가면 속도를 점점 줄인다 (붙기 클립 걸음 속도에 맞춰 들어가게)
	if (const UShooterCoverComponent* Cover = Me->GetCoverComp())
	{
		const float Alpha = Cover->GetApproachAlpha();
		if (!Cover->IsInCover() && Alpha < 1.0f)
		{
			const float Speed = FMath::Min(Settings.MaxSpeed, FMath::Lerp(Cover->ApproachMinSpeed, Settings.MaxSpeed, Alpha));
			CharMove->MaxWalkSpeed = Speed;
			CharMove->MaxWalkSpeedCrouched = Speed;
		}
	}

	// 조준 이동: 이동 방향(정면/옆/뒤)에 따라 최대 속도를 클립 속도에 맞춘다
	if (bStrafing)
	{
		const ULocomotionSettings* Loco = LocomotionSettings ? LocomotionSettings.Get() : GetDefault<ULocomotionSettings>();
		const bool bCrouch = Me->bIsCrouched;
		const float Side = bCrouch ? Loco->AimCrouchSideSpeedRatio : Loco->AimSideSpeedRatio;
		const float Back = bCrouch ? Loco->AimCrouchBackSpeedRatio : Loco->AimBackSpeedRatio;

		const FVector Accel = CharMove->GetCurrentAcceleration();
		if (!Accel.IsNearlyZero())
		{
			const FRotator Facing(0.0f, Me->GetActorRotation().Yaw, 0.0f);
			const FVector Local = Facing.UnrotateVector(Accel.GetSafeNormal2D());
			const float Angle = FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)));	// 0=정면, 180=뒤
			const float Ratio = Angle <= 90.0f
				? FMath::Lerp(1.0f, Side, Angle / 90.0f)
				: FMath::Lerp(Side, Back, (Angle - 90.0f) / 90.0f);
			CharMove->MaxWalkSpeed = Settings.MaxSpeed * Ratio;
			CharMove->MaxWalkSpeedCrouched = Settings.MaxSpeed * Ratio;
		}
	}
}

void UShooterMoveComponent::PlayerJump()
{
	Me->Jump();
}

