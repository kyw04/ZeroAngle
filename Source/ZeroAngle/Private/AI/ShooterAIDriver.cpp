#include "AI/ShooterAIDriver.h"
#include "AI/ShooterAIMath.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterMoveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Cover/ShooterCoverComponent.h"
#include "AI/EnemyFSM.h"
#include "AIController.h"
#include "GameFramework/PlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

static TAutoConsoleVariable<float> CVarAIRunDelay(TEXT("ai.RunDelay"), 0.7f,
	TEXT("적이 달리기 전에 걷는 시간(초). 0이면 바로 달린다 (서 있다 바로 달리면 달리기 시작 클립이 몸을 숙였다 편다)"));
static TAutoConsoleVariable<int32> CVarDebugBackwardMove(TEXT("ai.DebugBackwardMove"), 0,
	TEXT("1이면 적 몸이 이동 방향을 등지고(110도 넘게) 움직일 때 상태를 [BackMove] 로그로 남긴다 (적마다 0.5초에 한 번). 진단용"));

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
	DesiredGait = Gait;
	ApplyGait();
}

void UShooterAIDriver::ApplyGait()
{
	UShooterMoveComponent* Move = Me ? Me->GetMoveComp() : nullptr;
	if (!Move)
		return;
	// 이동을 막 시작했으면(걸음이 붙기 전) 걷기로 출발한다
	const bool bWalkStart = DesiredGait != EGait::Walk && MoveTime < CVarAIRunDelay.GetValueOnGameThread();
	const EGait Gait = bWalkStart ? EGait::Walk : DesiredGait;
	Move->bWalkToggled = Gait == EGait::Walk;
	Move->bSprintHeld = Gait == EGait::Sprint;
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
	if (UShooterWeaponComponent* Weapon = Me ? Me->GetWeaponComp() : nullptr)
	{
		// 반자동: 누른 한 발은 몸이 조준선에 들어올 때까지 대기열에 남는다
		Weapon->StartFire();
		Weapon->StopFire();
	}
}

void UShooterAIDriver::Reload()
{
	TakeControl();
	if (UShooterWeaponComponent* Weapon = Me ? Me->GetWeaponComp() : nullptr)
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
	bAimHold = false;
	// 다른 엄폐에 붙은 채로 새 엄폐를 고르면 먼저 떨어진다. 붙은 채면 FSM이 '이미 엄폐함'으로 보고
	// 옛 자리에서 숨기 단계로 건너뛰어, 몸은 옛 벽을 따라 미끄러지며 새 자리로 끌려간다.
	LeaveCover();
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
	if (UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr)
	{
		if (Cover->IsInCover())
			Cover->LeaveCover();
	}
}

bool UShooterAIDriver::IsInCover() const
{
	const UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr;
	return Cover && Cover->IsInCover();
}

bool UShooterAIDriver::IsBusy() const
{
	const UShooterCoverComponent* Cover = Me ? Me->GetCoverComp() : nullptr;
	return Cover && Cover->IsTransitioning();
}

void UShooterAIDriver::FeedMove(const FVector& WorldDir)
{
	UShooterMoveComponent* Move = Me->GetMoveComp();
	if (!Move)
		return;
	FVector Dir = WorldDir.GetSafeNormal2D();
	if (UShooterCoverComponent* Cover = Me->GetCoverComp(); Cover && Cover->IsInCover())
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
	// 길을 따라가는 중엔 벽 밀기 검사로 입력을 버리지 않는다: 문틀·패널·모서리처럼 미끄러질 방향도 막히면
	// 입력이 통째로 버려져 제자리에 서고, 1초 뒤 이동 실패 -> 다른 곳 고르기를 반복했다 (갈까 말까).
	// 충돌은 캐릭터 이동이 알아서 벽을 따라 미끄러뜨린다. 길이 끝나고 엄폐하려고 벽을 미는 중(이동 아님)엔 검사를 그대로 쓴다(붙기).
	if (!Input.IsNearlyZero())
		Move->MoveByInput(Input, bMoving);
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
	// 마지막 점은 도착 반경으로 끝낸다. 빨리 와서 지나쳤으면(반경 조금 밖) 돌아서지 말고 도착으로 친다.
	const int32 Next = FShooterAIMath::AdvancePathIndex(PathPoints, PathIndex, Loc, PathReachRadius);
	if (Next >= PathPoints.Num() && FVector::Dist2D(Loc, MoveGoal) <= MoveAcceptRadius * 3.f)
	{
		StopMove();
		bArrived = true;
		return;
	}
	PathIndex = FMath::Min(Next, PathPoints.Num() - 1);
	// 바로 다음 꼭짓점 대신 경로를 따라 조금 앞 점을 본다. 걷는 중엔 방향을 부드럽게 돌린다
	FVector Ahead = FShooterAIMath::PathLookAhead(PathPoints, PathIndex, Loc, PathLookAheadDist);
	// 앞보기 점이 모퉁이 너머라 가는 길이 내비 밖(벽)을 가로지르면, 모퉁이 점을 그대로 본다.
	// 가로지르면 몸이 벽을 정면으로 밀며 거의 못 움직이고 1초 뒤 이동 실패가 났다.
	if (!Ahead.Equals(PathPoints[PathIndex], 1.f))
	{
		FVector NavHit;
		if (UNavigationSystemV1::NavigationRaycast(Me, Loc, Ahead, NavHit, nullptr, Cast<AController>(Me->GetController())))
			Ahead = PathPoints[PathIndex];
	}
	FVector Want = (Ahead - Loc).GetSafeNormal2D();
	// 바로 앞에 몸이 걸릴 것(서 있는 다른 적, 내비가 모르는 기둥·소품)이 있으면 그 면을 따라 비켜 간다.
	// 그냥 밀면 캡슐이 정면으로 막혀 1초 뒤 이동 실패 -> 다른 곳 고르기를 반복했다.
	if (const UCapsuleComponent* Cap = Me->GetCapsuleComponent(); Cap && !Want.IsNearlyZero())
	{
		FCollisionQueryParams AP(SCENE_QUERY_STAT(AIAvoid), false, Me);
		FHitResult AH;
		const FVector S = Me->GetActorLocation();
		if (GetWorld()->SweepSingleByChannel(AH, S, S + Want * AvoidProbeDist, Me->GetActorQuat(), Cap->GetCollisionObjectType(),
			FCollisionShape::MakeCapsule(Cap->GetScaledCapsuleRadius(), Cap->GetScaledCapsuleHalfHeight() * 0.8f), AP)
			&& !AH.bStartPenetrating && !Me->GetCharacterMovement()->IsWalkable(AH)
			&& AH.Distance < FVector::Dist2D(Loc, Ahead) - 20.f)	// 가려는 점(엄폐 벽 앞 등)보다 앞에 있을 때만
		{
			const FVector Hint = (PathPoints[FMath::Min(PathIndex + 1, PathPoints.Num() - 1)] - Loc).GetSafeNormal2D();
			Want = FShooterAIMath::AvoidDir(Want, AH.ImpactNormal, Hint.IsNearlyZero() ? Want : Hint);
		}
	}
	const bool bRolling = Me->GetVelocity().Size2D() > 50.f;
	const FVector Dir = bRolling ? FShooterAIMath::SteerDir(LastMoveDir, Want, MoveTurnRate, DeltaTime) : Want;
	LastMoveDir = Dir;
	FeedMove(Dir);

	if (Me->GetVelocity().Size2D() < 20.f)
	{
		StuckTimer += DeltaTime;
		if (StuckTimer >= StuckTime)
		{
			// 진단: 왜 못 움직였나 (입력이 벽 밀기 검사에 막혔나, 가속이 없나, 속도 한도가 0인가)
			const UShooterMoveComponent* MoveC = Me->GetMoveComp();
			const UCharacterMovementComponent* CM = Me->GetCharacterMovement();
			const bool bWallBlocked = MoveC && GetWorld()->GetTimeSeconds() - MoveC->LastWallBlockTime < 0.3;
			// 가려는 쪽으로 몸(캡슐)을 쓸어 무엇에 걸렸는지 찾는다 (다른 적·소품 등 내비가 모르는 것)
			FString Blocker = TEXT("-");
			if (const UCapsuleComponent* Cap = Me->GetCapsuleComponent())
			{
				FCollisionQueryParams BP(SCENE_QUERY_STAT(AIStuckDiag), false, Me);
				FHitResult BH;
				const FVector S = Me->GetActorLocation();
				if (GetWorld()->SweepSingleByChannel(BH, S, S + Want * 60.f, Me->GetActorQuat(), Cap->GetCollisionObjectType(),
					FCollisionShape::MakeCapsule(Cap->GetScaledCapsuleRadius(), Cap->GetScaledCapsuleHalfHeight()), BP))
					Blocker = FString::Printf(TEXT("%s/%s 높이(발기준)=%.0f"), *GetNameSafe(BH.GetActor()), *GetNameSafe(BH.GetComponent()),
						BH.ImpactPoint.Z - (S.Z - Cap->GetScaledCapsuleHalfHeight()));
			}
			UE_LOG(LogTemp, Verbose, TEXT("[Stuck] %s 못 움직여 이동 실패: 앞을막은것=%s 벽막힘=%d(%s) 가속=%.0f 최대속도=%.0f 이동모드=%d 엄폐=%d 경로점=%d/%d 다음점까지=%.0f 원하는방향=%s 위치=%s 목적지=%s"),
				*Me->GetName(), *Blocker, bWallBlocked ? 1 : 0, bWallBlocked ? *MoveC->LastWallBlockWhat : TEXT("-"),
				CM ? CM->GetCurrentAcceleration().Size2D() : -1.f, CM ? CM->GetMaxSpeed() : -1.f, CM ? (int32)CM->MovementMode.GetValue() : -1,
				(Me->GetCoverComp() && Me->GetCoverComp()->IsInCover()) ? 1 : 0, PathIndex, PathPoints.Num(),
				FVector::Dist2D(Loc, PathPoints[PathIndex]), *Want.ToCompactString(), *Loc.ToCompactString(), *MoveGoal.ToCompactString());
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

	UShooterWeaponComponent* Weapon = Me->GetWeaponComp();
	const bool bAimNow = WantsAim();
	if (Weapon && bAimNow != bAimApplied && !IsBusy())
	{
		if (bAimNow)
			Weapon->PressAim();
		else
		{
			Weapon->ReleaseAim();
			// 짧게 눌렀다 떼면 플레이어 규칙상 정조준 토글(탭)이 된다. AI는 토글을 쓰지 않는다: 떼면 푼다
			if (Weapon->GetAimState() != EAimState::None)
				Weapon->SetAimState(EAimState::None);
		}
		bAimApplied = bAimNow;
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
	if (UShooterCoverComponent* Cover = Me->GetCoverComp())
		Cover->bAutoAttach = bCoverPending && !bMoving;

	// 서 있다 출발할 때만 걷기로 시작한다 (이미 걷고 있으면 시간을 이어 센다)
	if (bMoving && Me->GetVelocity().Size2D() > 50.f)
		MoveTime += DeltaTime;
	else if (!bMoving || Me->GetVelocity().Size2D() < 20.f)
		MoveTime = 0.f;
	ApplyGait();
	TickMove(DeltaTime);
	TickCover(DeltaTime);
	TickAim(DeltaTime);
	LogBackwardMove();
	LogApproach();
	CheckInWall(DeltaTime);
}

static TAutoConsoleVariable<int32> CVarDebugApproach(TEXT("ai.DebugApproach"), 0,
	TEXT("1이면 플레이어 20m 안에서 플레이어 쪽으로 오는 적의 몸·가속·메시 방향을 [Approach] 로그로 남긴다. 진단용"));

void UShooterAIDriver::LogApproach()
{
	if (CVarDebugApproach.GetValueOnGameThread() == 0 || !Me)
		return;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (!Player)
		return;
	const FVector Vel = Me->GetVelocity();
	const FVector ToPlayer = Player->GetActorLocation() - Me->GetActorLocation();
	if (Vel.Size2D() < 100.f || ToPlayer.Size2D() > 2000.f)
		return;
	auto Angle = [](const FVector& A, const FVector& B)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(A.GetSafeNormal2D(), B.GetSafeNormal2D()), -1.f, 1.f)));
	};
	if (Angle(Vel, ToPlayer) > 60.f)
		return;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastApproachLog < 0.5)
		return;
	LastApproachLog = Now;
	const UCharacterMovementComponent* CM = Me->GetCharacterMovement();
	const FVector Fwd = Me->GetActorForwardVector();
	const FVector Accel = CM->GetCurrentAcceleration();
	// 보이는 몸 방향: 메시 루트 뼈(컴포넌트 공간)를 월드로. 메시는 보통 -90도 돌려 붙어 있어 컴포넌트 +Y가 몸 앞이다
	FVector MeshFwd = FVector::ZeroVector;
	if (const USkeletalMeshComponent* Mesh = Me->GetMesh())
	{
		const TArray<FTransform>& Pose = Mesh->GetComponentSpaceTransforms();
		if (Pose.Num() > 0)
			MeshFwd = Mesh->GetComponentQuat().RotateVector(Pose[0].GetRotation().RotateVector(FVector::RightVector));
	}
	const UEnemyFSM* FSM = Me->FindComponentByClass<UEnemyFSM>();
	const UShooterWeaponComponent* Weapon = Me->GetWeaponComp();
	const UShooterMoveComponent* Move = Me->GetMoveComp();
	UE_LOG(LogTemp, Log, TEXT("[Approach] %s 상태=%d 엄폐단계=%d 거리=%.0f 속도=%.0f 이동-몸=%.0f 이동-가속=%.0f 이동-메시=%.0f 몸-메시=%.0f 조준=%d 스트레이프=%d 걸음=%d 루트모션=%d 회전속도=%.0f"),
		*Me->GetName(), FSM ? (int32)FSM->GetStateId() : -1, FSM ? (int32)FSM->GetCoverPhase() : -1, ToPlayer.Size2D(), Vel.Size2D(),
		Angle(Vel, Fwd), Accel.IsNearlyZero() ? -1.f : Angle(Vel, Accel), MeshFwd.IsNearlyZero() ? -1.f : Angle(Vel, MeshFwd), MeshFwd.IsNearlyZero() ? -1.f : Angle(Fwd, MeshFwd),
		Weapon ? (int32)Weapon->GetAimState() : -1, CM->bUseControllerDesiredRotation ? 1 : 0, Move ? (int32)Move->GetGait() : -1,
		Me->HasAnyRootMotion() ? 1 : 0, CM->RotationRate.Yaw);
}

static TAutoConsoleVariable<int32> CVarDebugInWall(TEXT("ai.DebugInWall"), 0,
	TEXT("1이면 적 몸이 벽 안에 들어가거나 한 프레임에 크게 튈 때 [InWall] 로그를 남긴다. 진단용"));

void UShooterAIDriver::CheckInWall(float DeltaTime)
{
	if (CVarDebugInWall.GetValueOnGameThread() == 0 || !Me)
		return;
	const FVector Loc = Me->GetActorLocation();
	const UShooterCoverComponent* Cover = Me->GetCoverComp();
	const UEnemyFSM* FSM = Me->FindComponentByClass<UEnemyFSM>();
	auto State = [&]()
	{
		return FString::Printf(TEXT("상태=%d 엄폐단계=%d 엄폐=%d 전환중=%d 내밀기=%d 이동중=%d 엄폐가는중=%d 위치=%s"),
			FSM ? (int32)FSM->GetStateId() : -1, FSM ? (int32)FSM->GetCoverPhase() : -1, Cover && Cover->IsInCover() ? 1 : 0,
			Cover && Cover->IsTransitioning() ? 1 : 0, Cover && Cover->IsPeeking() ? 1 : 0, bMoving ? 1 : 0, bCoverPending ? 1 : 0, *Loc.ToCompactString());
	};
	// 한 프레임 순간이동
	if (!LastCheckLocation.IsZero() && FVector::Dist2D(Loc, LastCheckLocation) > FMath::Max(80.f, 1200.f * DeltaTime))
		UE_LOG(LogTemp, Warning, TEXT("[InWall] %s 튐 %.0fcm %s"), *Me->GetName(), FVector::Dist2D(Loc, LastCheckLocation), *State());
	LastCheckLocation = Loc;

	InWallCheckTimer -= DeltaTime;
	if (InWallCheckTimer > 0.f)
		return;
	InWallCheckTimer = 0.2f;
	// 캡슐을 조금 줄여 벽(WorldStatic)과 겹치는지 본다
	const UCapsuleComponent* Capsule = Me->GetCapsuleComponent();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AIInWall), false, Me);
	const bool bInWall = GetWorld()->OverlapAnyTestByObjectType(Loc, Me->GetActorQuat(), FCollisionObjectQueryParams(ECC_WorldStatic),
		FCollisionShape::MakeCapsule(FMath::Max(Capsule->GetScaledCapsuleRadius() - 10.f, 5.f), FMath::Max(Capsule->GetScaledCapsuleHalfHeight() - 20.f, 10.f)), Params);
	if (bInWall != bWasInWall)
	{
		UE_LOG(LogTemp, Warning, TEXT("[InWall] %s %s %s"), *Me->GetName(), bInWall ? TEXT("벽 안에 들어감") : TEXT("벽에서 나옴"), *State());
	}
	bWasInWall = bInWall;
}

void UShooterAIDriver::LogBackwardMove()
{
	if (CVarDebugBackwardMove.GetValueOnGameThread() == 0)
		return;
	const FVector Vel = Me->GetVelocity();
	const float Speed = Vel.Size2D();
	if (Speed < 120.f)
		return;
	const FVector Fwd = Me->GetActorForwardVector().GetSafeNormal2D();
	const float MoveAngle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fwd, Vel.GetSafeNormal2D()), -1.f, 1.f)));
	if (MoveAngle < 110.f)
		return;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastBackwardLog < 0.5)
		return;
	LastBackwardLog = Now;
	const UCharacterMovementComponent* CM = Me->GetCharacterMovement();
	const UShooterCoverComponent* Cover = Me->GetCoverComp();
	const UShooterWeaponComponent* Weapon = Me->GetWeaponComp();
	const UShooterMoveComponent* Move = Me->GetMoveComp();
	const float CtrlYaw = Me->GetControlRotation().Yaw;
	const float CtrlToVel = FMath::Abs(FMath::FindDeltaAngleDegrees(CtrlYaw, Vel.Rotation().Yaw));
	const UEnemyFSM* FSM = Me->FindComponentByClass<UEnemyFSM>();
	// 플레이어 쪽으로 오는지, 몸이 플레이어를 보는지, 조준점이 어디인지
	const APawn* Player = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
	const FVector ToPlayer = Player ? (Player->GetActorLocation() - Me->GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
	const float VelToPlayer = Player ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Vel.GetSafeNormal2D(), ToPlayer), -1.f, 1.f))) : -1.f;
	const float FwdToPlayer = Player ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Fwd, ToPlayer), -1.f, 1.f))) : -1.f;
	const float AimToPlayer = Player && bHasAim ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct((AimLocation - Me->GetActorLocation()).GetSafeNormal2D(), ToPlayer), -1.f, 1.f))) : -1.f;
	UE_LOG(LogTemp, Log, TEXT("[BackMove] %s 상태=%d 엄폐단계=%d 이동-플레이어각=%.0f 몸-플레이어각=%.0f 조준점-플레이어각=%.0f 플레이어거리=%.0f"), *Me->GetName(),
		FSM ? (int32)FSM->GetStateId() : -1, FSM ? (int32)FSM->GetCoverPhase() : -1, VelToPlayer, FwdToPlayer, AimToPlayer,
		Player ? FVector::Dist2D(Player->GetActorLocation(), Me->GetActorLocation()) : -1.f);
	UE_LOG(LogTemp, Log, TEXT("[BackMove] %s 이동-몸각=%.0f 조준-이동각=%.0f 속도=%.0f 이동중=%d 엄폐가는중=%d 엄폐=%d 전환중=%d 조준원함=%d 조준상태=%d 스트레이프=%d 이동방향회전=%d 걸음=%d 웅크림=%d 조준점있음=%d 위치=%s"),
		*Me->GetName(), MoveAngle, CtrlToVel, Speed, bMoving ? 1 : 0, bCoverPending ? 1 : 0, Cover && Cover->IsInCover() ? 1 : 0, IsBusy() ? 1 : 0,
		bWantAim ? 1 : 0, Weapon ? (int32)Weapon->GetAimState() : -1, CM->bUseControllerDesiredRotation ? 1 : 0, CM->bOrientRotationToMovement ? 1 : 0,
		Move ? (int32)Move->GetGait() : -1, Me->bIsCrouched ? 1 : 0, bHasAim ? 1 : 0, *Me->GetActorLocation().ToCompactString());
}
