#include "ShooterAIDriver.h"
#include "ShooterAIMath.h"
#include "TPSPlayer.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "PlayerCoverComponent.h"
#include "AIController.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

UShooterAIDriver::UShooterAIDriver()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UShooterAIDriver::BeginPlay()
{
	Super::BeginPlay();
	// 이동 입력은 이번 프레임 CharacterMovement가 쓰기 전에 넣는다
	if (Me && Me->GetCharacterMovement())
		Me->GetCharacterMovement()->AddTickPrerequisiteComponent(this);
}

void UShooterAIDriver::TakeControl()
{
	if (bActive || !Me)
		return;
	bActive = true;
	// 컨트롤 회전은 드라이버가 정한다 (AIController가 몸 방향으로 덮어쓰지 않게)
	if (AAIController* AI = Cast<AAIController>(Me->GetController()))
	{
		AI->bSetControlRotationFromPawnOrientation = false;
		AI->ClearFocus(EAIFocusPriority::Gameplay);
		AI->StopMovement();
	}
}

bool UShooterAIDriver::MoveTo(const FVector& Goal, float AcceptRadius)
{
	TakeControl();
	// 새 이동 명령은 진행 중인 엄폐 붙기를 취소한다 (EnterCoverAt은 이 뒤에 다시 건다)
	bCoverPending = false;
	bArrived = false;
	bMoveFailed = false;
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation Projected;
	if (!Me || !Nav || !Nav->ProjectPointToNavigation(Goal, Projected, FVector(50.f, 50.f, 200.f)))
	{
		StopMove();
		bMoveFailed = true;
		return false;
	}
	UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Me->GetNavAgentLocation(), Projected.Location, Me);
	if (!Path || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 1)
	{
		StopMove();
		bMoveFailed = true;
		return false;
	}
	PathPoints = Path->PathPoints;
	PathIndex = PathPoints.Num() > 1 ? 1 : 0;
	MoveGoal = Projected.Location;
	MoveAcceptRadius = AcceptRadius;
	bMoving = true;
	StuckTimer = 0.f;
	return true;
}

void UShooterAIDriver::StopMove()
{
	bMoving = false;
	PathPoints.Reset();
	LastMoveDir = FVector::ZeroVector;
}

void UShooterAIDriver::SetGait(EGait Gait)
{
	TakeControl();
	if (UPlayerMoveComponent* Move = Me ? Me->GetMoveComp() : nullptr)
	{
		Move->bWalkToggled = Gait == EGait::Walk;
		Move->bSprintHeld = Gait == EGait::Sprint;
	}
}

void UShooterAIDriver::SetCrouch(bool bCrouch)
{
	TakeControl();
	bWantCrouch = bCrouch;
	bCrouchSet = true;
}

void UShooterAIDriver::SetAimLocation(const FVector& Point)
{
	TakeControl();
	bHasAim = true;
	AimLocation = Point;
}

void UShooterAIDriver::ClearAimLocation()
{
	bHasAim = false;
}

FVector UShooterAIDriver::DesiredAimDir() const
{
	if (!Me)
		return FVector::ForwardVector;
	if (bHasAim)
	{
		FVector Eye, Dir;
		Me->GetAimView(Eye, Dir);
		return (AimLocation - Eye).GetSafeNormal();
	}
	if (bMoving && !LastMoveDir.IsNearlyZero())
		return LastMoveDir;
	return Me->GetControlRotation().Vector();
}

bool UShooterAIDriver::IsAimSettled(float ToleranceDeg) const
{
	if (!Me || !bHasAim)
		return false;
	const FVector Cur = Me->GetControlRotation().Vector();
	const float Cos = FVector::DotProduct(Cur, DesiredAimDir());
	return Cos >= FMath::Cos(FMath::DegreesToRadians(ToleranceDeg));
}

void UShooterAIDriver::SetAiming(bool bAim)
{
	TakeControl();
	bWantAim = bAim;
}

void UShooterAIDriver::PullTrigger()
{
	TakeControl();
	if (UPlayerWeaponComponent* Weapon = Me ? Me->GetWeaponComp() : nullptr)
	{
		// 반자동: 누른 한 발은 몸이 조준선에 들어올 때까지 대기열에 남는다
		Weapon->StartFire();
		Weapon->StopFire();
	}
}

void UShooterAIDriver::Reload()
{
	TakeControl();
	if (UPlayerWeaponComponent* Weapon = Me ? Me->GetWeaponComp() : nullptr)
		Weapon->Reload();
}

bool UShooterAIDriver::EnterCoverAt(const FCoverInfo& Info)
{
	TakeControl();
	if (!Me || Info.WallNormal.IsNearlyZero())
		return false;
	const float Radius = Me->GetCapsuleComponent()->GetScaledCapsuleRadius();
	FVector Stand = Info.WallPoint + Info.WallNormal * (Radius + 8.f);
	Stand.Z = Me->GetActorLocation().Z;
	// 붙기 전에 조준을 푼다 (조준 중엔 붙지 않는다)
	bWantAim = false;
	if (!MoveTo(Stand, 25.f))
		return false;
	PendingCover = Info;
	bCoverPending = true;
	CoverPushTimer = 0.f;
	return true;
}

void UShooterAIDriver::LeaveCover()
{
	bCoverPending = false;
	if (UPlayerCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
	{
		if (Cover->IsInCover())
			Cover->LeaveCover();
	}
}

bool UShooterAIDriver::IsInCover() const
{
	const UPlayerCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr;
	return Cover && Cover->IsInCover();
}

bool UShooterAIDriver::IsBusy() const
{
	const UPlayerCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr;
	return Cover && Cover->IsTransitioning();
}

void UShooterAIDriver::FeedMove(const FVector& WorldDir)
{
	UPlayerMoveComponent* Move = Me->GetMoveComp();
	if (!Move)
		return;
	FVector Dir = WorldDir.GetSafeNormal2D();
	if (UPlayerCoverComponent* Cover = Me->GetCoverComp(); Cover && Cover->IsInCover())
	{
		const FVector N = Cover->GetCoverInfo().WallNormal.GetSafeNormal2D();
		// 목적지가 벽에서 멀리 떨어진 곳이 아니면 벽 따라 움직이기만 한다.
		// 내비 경로 점은 벽에서 에이전트 반지름만큼 떨어져 있어, 그대로 넣으면 벽에서 떨어지는 입력(엄폐 풀기)이 된다.
		if (bMoving && FVector::DotProduct(MoveGoal - Me->GetActorLocation(), N) < CoverLeaveDistance)
			Dir = (Dir - N * FVector::DotProduct(Dir, N)).GetSafeNormal2D();
		// 엄폐 입력은 카메라 기준 키(W/S=벽에서 멀어짐, A/D=벽 따라)로 판단한다. AI는 조준 때문에 컨트롤 회전이
		// 벽과 비스듬할 수 있으므로, 카메라가 벽을 정면으로 보는 것처럼 키를 만들어 넣는다.
		const FVector CamForward = -N;
		const FVector CamRight = FVector::CrossProduct(FVector::UpVector, CamForward);
		const FVector2D Keys(FVector::DotProduct(Dir, CamForward), FVector::DotProduct(Dir, CamRight));
		if (Keys.IsNearlyZero())
			return;
		if (Cover->HandleMoveInput(CamForward * Keys.X + CamRight * Keys.Y, Keys, CamForward, CamRight))
			return;
	}
	// 길을 가다 벽에 비스듬히 막히면 몸은 입력을 버린다(사람은 스틱을 틀어 벽을 따라 미끄러진다): 벽을 따라가는 방향으로 바꿔 넣는다.
	// 엄폐하려고 일부러 벽 쪽으로 미는 중(bCoverPending)이면 그대로 민다.
	FVector WallN;
	if (!bCoverPending && Move->IsPushingIntoWall(Dir, &WallN))
	{
		const FVector N = WallN.GetSafeNormal2D();
		const FVector Slide = (Dir - N * FVector::DotProduct(Dir, N)).GetSafeNormal2D();
		if (!Slide.IsNearlyZero() && !Move->IsPushingIntoWall(Slide))
			Dir = Slide;
	}
	const FVector2D Input = FShooterAIMath::WorldDirToInput(Dir, Me->GetControlRotation().Yaw);
	if (!Input.IsNearlyZero())
		Move->MoveByInput(Input);
}

void UShooterAIDriver::TickMove(float DeltaTime)
{
	if (!bMoving)
		return;
	const FVector Loc = Me->GetNavAgentLocation();
	if (FVector::Dist2D(Loc, MoveGoal) <= MoveAcceptRadius)
	{
		StopMove();
		bArrived = true;
		return;
	}
	if (IsBusy())
		return;
	// 마지막 점은 MoveAcceptRadius로만 끝낸다 (중간 점만 넘긴다)
	PathIndex = FMath::Min(FShooterAIMath::AdvancePathIndex(PathPoints, PathIndex, Loc, PathReachRadius), PathPoints.Num() - 1);
	const FVector Dir = (PathPoints[PathIndex] - Loc).GetSafeNormal2D();
	LastMoveDir = Dir;
	FeedMove(Dir);

	if (Me->GetVelocity().Size2D() < 20.f)
	{
		StuckTimer += DeltaTime;
		if (StuckTimer >= StuckTime)
		{
			StopMove();
			bMoveFailed = true;
		}
	}
	else
	{
		StuckTimer = 0.f;
	}
}

void UShooterAIDriver::TickCover(float DeltaTime)
{
	const FVector Slide = CoverSlideDir;
	CoverSlideDir = FVector::ZeroVector;
	if (!bCoverPending)
	{
		if (!Slide.IsNearlyZero() && !bMoving && IsInCover())
			FeedMove(Slide);
		return;
	}
	if (IsInCover())
	{
		// 벽 앞에 다 오기 전에 붙을 수 있다 (붙기 클립이 나머지를 간다): 남은 이동은 버린다
		bCoverPending = false;
		StopMove();
		bArrived = true;
		return;
	}
	if (bMoveFailed)
	{
		bCoverPending = false;
		return;
	}
	if (bMoving)
		return;
	// 벽 앞에 섰다: 벽 쪽으로 밀어 붙는다
	CoverPushTimer += DeltaTime;
	if (CoverPushTimer > CoverPushTimeout)
	{
		bCoverPending = false;
		bMoveFailed = true;
		return;
	}
	FeedMove(-PendingCover.WallNormal);
}

void UShooterAIDriver::TickAim(float DeltaTime)
{
	AController* Ctl = Me->GetController();
	if (!Ctl)
		return;
	const FRotator Desired = DesiredAimDir().Rotation();
	Ctl->SetControlRotation(FShooterAIMath::StepAim(Ctl->GetControlRotation(), Desired, AimYawRate, AimPitchRate, DeltaTime));

	UPlayerWeaponComponent* Weapon = Me->GetWeaponComp();
	if (Weapon && bWantAim != bAimApplied && !IsBusy())
	{
		if (bWantAim)
			Weapon->PressAim();
		else
		{
			Weapon->ReleaseAim();
			// 짧게 눌렀다 떼면 플레이어 규칙상 정조준 토글(탭)이 된다. AI는 토글을 쓰지 않는다: 떼면 푼다
			if (Weapon->GetAimState() != EAimState::None)
				Weapon->SetAimState(EAimState::None);
		}
		bAimApplied = bWantAim;
	}
}

void UShooterAIDriver::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bActive || !Me || Me->IsPlayerControlled())
		return;

	if (bCrouchSet && !IsInCover() && Me->bIsCrouched != bWantCrouch && Me->GetCharacterMovement()->bWantsToCrouch != bWantCrouch)
	{
		if (bWantCrouch)
			Me->Crouch();
		else
			Me->UnCrouch();
	}

	// 길을 가다 벽에 스쳐 저절로 붙지 않게: 엄폐 명령(EnterCoverAt)으로 벽 앞에 다 와서 미는 동안만 자동 붙기를 켠다
	// (가는 길에 벽 모서리를 스치면 고른 자리 밖·벽 끝에서 붙어 곧 풀린다)
	if (UPlayerCoverComponent* Cover = Me->GetCoverComp())
		Cover->bAutoAttach = bCoverPending && !bMoving;

	TickMove(DeltaTime);
	TickCover(DeltaTime);
	TickAim(DeltaTime);
}
