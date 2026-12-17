// 적(AI 몸)을 사람 입력 없이 확인하는 디버그 콘솔 명령. PIE 중에 쓴다.
// za.TestEnemy <0 생성 확인> : 플레이어 앞 6m에 BP_Enemy를 띄우고 몸 구성(애님·무기·컨트롤러·카메라)을 [EnemyTest] 로그로 남긴다
// za.TestEnemyDrive <0 걷기|1 갈 수 없는 곳|2 조준·사격|3 낮은 엄폐 붙기 중 명령|4 높은 엄폐 끝 내밀기> : AI 조종 계층(UShooterAIDriver)만으로 몸을 움직인다.
//   적의 상태 머신은 끈다. [EnemyDrive] 로그
// za.TestEnemyCombat <0 열린 곳 교전|1 순찰 중 발견|2 엄폐·장전 중 사망> : 적 AI 전체(상태 머신 포함)를 돌린다. [EnemyCombat] 로그
// za.TestEnemyCover <0 낮은 벽 건너편|1 적 둘|2 목표가 같은 편|3 높은 벽 건너편> : 엄폐 자리 찾기(UEnemyCoverFinderComponent)만 확인. [EnemyCover] 로그
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Camera/CameraComponent.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Enemy.h"
#include "TPSPlayer.h"
#include "PlayerWeaponComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "ShooterAIDriver.h"
#include "PlayerCoverComponent.h"
#include "EnemyFSM.h"
#include "EnemyNavigatorComponent.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "EnemyWeaponComponent.h"
#include "EnemyHealthComponent.h"
#include "EnemyAwarenessComponent.h"
#include "EnemyCoverFinderComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PatrolRouteComponent.h"
#include "Engine/TargetPoint.h"
#include "Kismet/GameplayStatics.h"

namespace EnemyTest
{
	static const FName SpawnedTag(TEXT("EnemyTestSpawned"));

	UWorld* ResolveWorld(UWorld* World)
	{
		if (World && World->IsGameWorld())
			return World;
		if (GEngine)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				if (Context.World() && Context.World()->IsGameWorld())
					return Context.World();
			}
		}
		return nullptr;
	}

	ATPSPlayer* GetPlayer(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		return PC ? Cast<ATPSPlayer>(PC->GetPawn()) : nullptr;
	}

	// 지난 테스트가 띄운 적을 지운다
	void ClearSpawned(UWorld* World)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(SpawnedTag))
				It->Destroy();
		}
	}

	AEnemy* SpawnEnemy(UWorld* World, const FTransform& Where)
	{
		UClass* Class = LoadClass<AEnemy>(nullptr, TEXT("/Game/Blueprint/BP_Enemy.BP_Enemy_C"));
		if (!World || !Class)
			return nullptr;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		AEnemy* Enemy = World->SpawnActor<AEnemy>(Class, Where, Params);
		if (Enemy)
			Enemy->Tags.Add(SpawnedTag);
		return Enemy;
	}

	// Delay초 뒤 한 번 부른다
	void After(float Delay, TFunction<void()> Fn)
	{
		float* Left = new float(Delay);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Left, Fn](float Dt)
		{
			*Left -= Dt;
			if (*Left > 0.f)
				return true;
			Fn();
			delete Left;
			return false;
		}));
	}

	void LogBody(AActor* Actor)
	{
		ACharacter* Char = Cast<ACharacter>(Actor);
		if (!Char)
		{
			UE_LOG(LogTemp, Warning, TEXT("[EnemyTest] 적이 사라짐"));
			return;
		}
		const UAnimInstance* Anim = Char->GetMesh() ? Char->GetMesh()->GetAnimInstance() : nullptr;
		const ATPSPlayer* Body = Cast<ATPSPlayer>(Char);
		const UPlayerWeaponComponent* WC = Body ? Body->GetWeaponComp() : nullptr;
		const AWeapon* Gun = WC ? WC->GetCurrentWeapon() : nullptr;
		const UCameraComponent* Cam = Char->FindComponentByClass<UCameraComponent>();
		UE_LOG(LogTemp, Display, TEXT("[EnemyTest] 몸=%s 애님=%s 플레이어몸=%d 현재무기=%s 무기데이터=%s 컨트롤러=%s 카메라틱=%d 카메라활성=%d"),
			*Char->GetClass()->GetName(),
			Anim ? *Anim->GetClass()->GetName() : TEXT("None"),
			Body ? 1 : 0,
			Gun ? *Gun->GetName() : TEXT("None"),
			Gun && Gun->GetData() ? *Gun->GetData()->GetName() : TEXT("None"),
			Char->GetController() ? *Char->GetController()->GetClass()->GetName() : TEXT("None"),
			Cam && Cam->IsComponentTickEnabled() ? 1 : 0,
			Cam && Cam->IsActive() ? 1 : 0);
	}

	AActor* FindTagged(UWorld* World, FName Tag)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(Tag))
				return *It;
		}
		return nullptr;
	}

	// 상태 머신·길찾기 컴포넌트를 꺼서 드라이버만 몸을 조종하게 한다
	void IsolateDriver(AEnemy* Enemy)
	{
		if (!Enemy)
			return;
		if (Enemy->FSM)
			Enemy->FSM->SetComponentTickEnabled(false);
		if (Enemy->Navigator)
			Enemy->Navigator->SetComponentTickEnabled(false);
		if (AAIController* AI = Cast<AAIController>(Enemy->GetController()))
			AI->StopMovement();
	}

	// 매 프레임 Step(T)를 부른다. false를 돌려주거나 Timeout이 지나면 끝.
	void RunFrames(float Timeout, TFunction<bool(float)> Step)
	{
		float* T = new float(0.f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T, Timeout, Step](float Dt)
		{
			*T += Dt;
			const bool bGo = *T < Timeout && Step(*T);
			if (!bGo)
				delete T;
			return bGo;
		}));
	}

	// 엄폐물 앞면(-X) 한가운데에서 Y로 OffsetY, 앞면에서 Gap만큼 떨어진 곳 (캡슐 중심 높이)
	FVector CoverFront(AActor* Cover, float OffsetY, float Gap, float Z)
	{
		FVector Origin, Extent;
		Cover->GetActorBounds(true, Origin, Extent);
		return FVector(Origin.X - Extent.X - Gap, Origin.Y + OffsetY, Z);
	}

	struct FDriveStats
	{
		FVector Start = FVector::ZeroVector;
		float MaxSpeed = 0.f;
		bool bWasInCover = false;
		float CoverAt = -1.f;
		int32 CoverDrops = 0;
		float BusyFrom = -1.f;
		float BusyTo = -1.f;
		float AimAppliedAt = -1.f;
		float SettledAt = -1.f;
		int32 AmmoStart = 0;
		int32 Fired = 0;
		int32 Phase = 0;
		float PhaseAt = 0.f;
		bool bSawReturn = false;
		float PeekAt = -1.f;
		FVector Mark = FVector::ZeroVector;
	};

	void TrackCover(AEnemy* E, FDriveStats& S, float T)
	{
		const bool bIn = E->Driver->IsInCover();
		if (bIn && S.CoverAt < 0.f)
			S.CoverAt = T;
		if (S.bWasInCover && !bIn)
			++S.CoverDrops;
		S.bWasInCover = bIn;
		if (E->Driver->IsBusy())
		{
			if (S.BusyFrom < 0.f)
				S.BusyFrom = T;
			S.BusyTo = T;
		}
		const UPlayerWeaponComponent* W = E->GetWeaponComp();
		if (S.AimAppliedAt < 0.f && W && W->GetAimState() != EAimState::None)
			S.AimAppliedAt = T;
	}

	FAutoConsoleCommandWithWorldAndArgs TestEnemyDriveCmd(
		TEXT("za.TestEnemyDrive"),
		TEXT("za.TestEnemyDrive <0 걷기|1 갈 수 없는 곳|2 조준·사격|3 낮은 엄폐 붙기 중 명령|4 높은 엄폐 끝 내밀기>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			ATPSPlayer* Player = GetPlayer(World);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Player)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyDrive] PIE 플레이어 없음"));
				return;
			}
			ClearSpawned(World);
			const FVector Fwd = Player->GetActorForwardVector().GetSafeNormal2D();
			const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
			const float Z = Player->GetActorLocation().Z;
			AActor* Low = FindTagged(World, TEXT("CoverTest_Low"));
			AActor* High = FindTagged(World, TEXT("CoverTest_High"));

			FTransform Where((-Fwd).Rotation(), Player->GetActorLocation() + Fwd * 600.f);
			if (Case == 0)
				Where = FTransform(Fwd.Rotation(), Player->GetActorLocation() + Right * 300.f);
			else if (Case == 2)
				Where = FTransform(Fwd.Rotation(), Player->GetActorLocation() + Fwd * 800.f);	// 플레이어 반대쪽을 보고 시작
			else if (Case == 3 || Case == 4)
			{
				AActor* Cover = Case == 3 ? Low : High;
				if (!Cover)
				{
					UE_LOG(LogTemp, Warning, TEXT("[EnemyDrive] 엄폐물 태그 없음"));
					return;
				}
				FVector Origin, Extent;
				Cover->GetActorBounds(true, Origin, Extent);
				const float OffY = Case == 4 ? Extent.Y - 30.f : 0.f;
				Where = FTransform(FRotator(0.f, 180.f, 0.f), CoverFront(Cover, OffY, 260.f, Z));
				// 플레이어가 가리지 않게 멀리 둔다
				Player->SetActorLocation(CoverFront(Cover, 0.f, 900.f, Z));
			}
			AEnemy* Enemy = SpawnEnemy(World, Where);
			if (!Enemy || !Enemy->Driver)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyDrive] 적 생성 실패"));
				return;
			}
			TWeakObjectPtr<AEnemy> WeakE(Enemy);
			TWeakObjectPtr<ATPSPlayer> WeakP(Player);
			TSharedRef<FDriveStats> S = MakeShared<FDriveStats>();
			UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 시작 case %d 적=%s 위치=%s"), Case, *Enemy->GetName(), *Enemy->GetActorLocation().ToCompactString());

			// 붙고 한 프레임 뒤 시작 (컨트롤러 빙의·무기 생성 대기)
			After(0.3f, [WeakE, WeakP, S, Case, Low, High]()
			{
				AEnemy* E = WeakE.Get();
				ATPSPlayer* P = WeakP.Get();
				if (!E || !P)
					return;
				IsolateDriver(E);
				UShooterAIDriver* D = E->Driver;
				S->Start = E->GetActorLocation();
				switch (Case)
				{
				case 0:
				{
					const FVector Goal = S->Start + E->GetActorForwardVector() * 800.f;
					const bool bOk = D->MoveTo(Goal, 60.f);
					UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] MoveTo 8m = %d"), bOk ? 1 : 0);
					RunFrames(12.f, [WeakE, S, Goal](float T)
					{
						AEnemy* E = WeakE.Get();
						if (!E) return false;
						S->MaxSpeed = FMath::Max(S->MaxSpeed, (float)E->GetVelocity().Size2D());
						if (E->Driver->IsMoving())
							return true;
						UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 0: 도착=%d 실패=%d 시간=%.2f 도착 오차=%.0fcm 최대 속도=%.0f"),
							E->Driver->HasArrived() ? 1 : 0, E->Driver->MoveFailed() ? 1 : 0, T, FVector::Dist2D(E->GetActorLocation(), Goal), S->MaxSpeed);
						return false;
					});
					break;
				}
				case 1:
				{
					const bool bOk = D->MoveTo(S->Start + FVector(0.f, 0.f, 5000.f), 60.f);
					RunFrames(1.0f, [WeakE, S, bOk](float T)
					{
						AEnemy* E = WeakE.Get();
						if (!E) return false;
						if (T < 0.98f)
							return true;
						UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 1: MoveTo=%d 실패=%d 1초 이동=%.1fcm"),
							bOk ? 1 : 0, E->Driver->MoveFailed() ? 1 : 0, FVector::Dist2D(E->GetActorLocation(), S->Start));
						return false;
					});
					break;
				}
				case 2:
				{
					const AWeapon* Gun = E->GetWeaponComp() ? E->GetWeaponComp()->GetCurrentWeapon() : nullptr;
					S->AmmoStart = Gun ? Gun->AmmoInMag : 0;
					D->SetAimLocation(P->GetActorLocation() + FVector(0.f, 0.f, 40.f));
					D->SetAiming(true);
					RunFrames(6.f, [WeakE, WeakP, S](float T)
					{
						AEnemy* E = WeakE.Get();
						ATPSPlayer* P = WeakP.Get();
						if (!E || !P) return false;
						E->Driver->SetAimLocation(P->GetActorLocation() + FVector(0.f, 0.f, 40.f));
						if (S->SettledAt < 0.f && E->Driver->IsAimSettled(3.f))
						{
							S->SettledAt = T;
							UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 조준 안정 t=%.2f 조준상태=%s"), T, *UEnum::GetValueAsString(E->GetWeaponComp()->GetAimState()));
						}
						// 안정 뒤 0.4초마다 한 발씩 3발
						if (S->SettledAt >= 0.f && S->Fired < 3 && T >= S->SettledAt + 0.2f + 0.4f * S->Fired)
						{
							E->Driver->PullTrigger();
							++S->Fired;
						}
						const AWeapon* Gun = E->GetWeaponComp()->GetCurrentWeapon();
						const int32 Shot = Gun ? S->AmmoStart - Gun->AmmoInMag : 0;
						if (Shot < 3 && T < 5.5f)
							return true;
						UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 2: 조준 안정 시각=%.2f 누른 수=%d 나간 탄=%d 끝 시각=%.2f"), S->SettledAt, S->Fired, Shot, T);
						return false;
					});
					break;
				}
				case 3:
				case 4:
				{
					AActor* Cover = Case == 3 ? Low : High;
					FCoverInfo Info;
					FVector Origin, Extent;
					Cover->GetActorBounds(true, Origin, Extent);
					const float OffY = Case == 4 ? Extent.Y - 30.f : 0.f;
					const float Radius = E->GetCapsuleComponent()->GetScaledCapsuleRadius();
					const bool bProbe = E->GetCoverComp()->ProbeWall(CoverFront(Cover, OffY, Radius + 10.f, E->GetActorLocation().Z), FVector(-1.f, 0.f, 0.f), Info);
					const bool bOk = bProbe && D->EnterCoverAt(Info);
					UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 엄폐 찾기=%d 높이=%s EnterCoverAt=%d"), bProbe ? 1 : 0, *UEnum::GetValueAsString(Info.Height), bOk ? 1 : 0);
					// 조준점: 벽 너머 (4는 끝 바깥쪽 비스듬히)
					const FVector AimAt = Case == 3 ? Origin + FVector(800.f, 0.f, 0.f) : Origin + FVector(800.f, Extent.Y + 250.f, 0.f);
					// 벽 따라 120cm (벽 앞 선 위)
					const FVector WallGoal = CoverFront(Cover, OffY + 120.f, Radius + 10.f, E->GetActorLocation().Z);
					RunFrames(Case == 3 ? 9.f : 11.f, [WeakE, S, Case, AimAt, Origin, WallGoal](float T)
					{
						AEnemy* E = WeakE.Get();
						if (!E) return false;
						UShooterAIDriver* D = E->Driver;
						TrackCover(E, *S, T);
						const UPlayerCoverComponent* C = E->GetCoverComp();
						if (Case == 3)
						{
							// 붙기 전환 중에 조준·벽 따라 이동 명령을 넣는다: 전환이 끝난 뒤에 적용돼야 한다
							if (S->Phase == 0 && D->IsBusy())
							{
								S->Phase = 1;
								S->Mark = E->GetActorLocation();
								const bool bMove = D->MoveTo(WallGoal, 40.f);
								D->SetAimLocation(AimAt);
								D->SetAiming(true);
								UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 전환 중 명령 t=%.2f 벽 따라 이동=%d"), T, bMove ? 1 : 0);
							}
							if (S->Phase == 1 && S->AimAppliedAt >= 0.f)
							{
								S->Phase = 2;
								S->PhaseAt = T;
								UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 조준 적용 t=%.2f (전환 %.2f~%.2f) 엄폐=%d 내밀기=%d"), T, S->BusyFrom, S->BusyTo, D->IsInCover() ? 1 : 0, C->IsPeeking() ? 1 : 0);
							}
							if (S->Phase == 2 && T > S->PhaseAt + 2.0f)
							{
								S->Phase = 3;
								S->PhaseAt = T;
								D->SetAiming(false);
								D->ClearAimLocation();
							}
							if (S->Phase == 3 && T > S->PhaseAt + 2.5f)
							{
								UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 3: 붙은 시각=%.2f 엄폐 끊김=%d 조준 적용=%.2f 전환 끝=%.2f 마지막 엄폐=%d 벽 따라 이동=%.0fcm"),
									S->CoverAt, S->CoverDrops, S->AimAppliedAt, S->BusyTo, D->IsInCover() ? 1 : 0, E->GetActorLocation().Y - S->Mark.Y);
								return false;
							}
							return true;
						}
						// case 4: 높은 엄폐 끝에서 내밀어 조준했다 푼다
						if (S->Phase == 0 && D->IsInCover() && !D->IsBusy())
						{
							S->Phase = 1;
							S->PhaseAt = T;
							D->SetAimLocation(AimAt);
							D->SetAiming(true);
							UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 붙음 t=%.2f 위치Y=%.0f 끝 L%d R%d 바라봄=%s 조준가능=%d"), T, E->GetActorLocation().Y - Origin.Y,
								C->GetCoverInfo().bAtLeftEdge ? 1 : 0, C->GetCoverInfo().bAtRightEdge ? 1 : 0, *UEnum::GetValueAsString(C->GetFacingSide()), C->CanAimNow() ? 1 : 0);
						}
						if (S->Phase == 1 && S->Fired == 0 && T > S->PhaseAt + 0.5f)
						{
							S->Fired = 1;
							UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 조준 0.5초 뒤 조준상태=%s 내밀기=%d"), *UEnum::GetValueAsString(E->GetWeaponComp()->GetAimState()), C->IsPeeking() ? 1 : 0);
						}
						if (S->Phase >= 1 && C->IsPeeking() && S->PeekAt < 0.f)
							S->PeekAt = T;
						if (S->Phase == 1 && T > S->PhaseAt + 2.0f)
						{
							S->Phase = 2;
							S->PhaseAt = T;
							S->BusyFrom = -1.f;
							UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 조준 풀기 t=%.2f 내밀기=%d 엄폐=%d"), T, C->IsPeeking() ? 1 : 0, D->IsInCover() ? 1 : 0);
							D->SetAiming(false);
							D->ClearAimLocation();
						}
						if (S->Phase == 2 && D->IsBusy())
							S->bSawReturn = true;
						if (S->Phase == 2 && T > S->PhaseAt + 2.5f)
						{
							UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 4: 붙은 시각=%.2f 내민 시각=%.2f 돌아오기 전환=%d 엄폐 끊김=%d 마지막 엄폐=%d"),
								S->CoverAt, S->PeekAt, S->bSawReturn ? 1 : 0, S->CoverDrops, D->IsInCover() ? 1 : 0);
							return false;
						}
						if (T > 10.5f)
							UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 4: 시간 초과 단계=%d 붙은 시각=%.2f 엄폐=%d"), S->Phase, S->CoverAt, D->IsInCover() ? 1 : 0);
						return true;
					});
					break;
				}
				default:
					break;
				}
			});
		}));

	struct FCombatStats
	{
		EEnemyStateId LastState = EEnemyStateId::Idle;
		float CombatAt = -1.f;
		float FirstShotAt = -1.f;
		float TriggerAt = -1.f;
		int32 LastShots = 0;
		float LastShotAt = -10.f;
		int32 Bursts = 0;
		int32 AimedShots = 0;
		float MaxFacingErr = 0.f;
		int32 Phase = 0;
		float PhaseAt = 0.f;
		FVector DeadLoc = FVector::ZeroVector;
		float MaxCapsuleMoveAfterDeath = 0.f;
		FString States;
	};

	// 엄폐 자리 하나를 로그로 남긴다. Wall이 있으면 그 벽의 어느 면(앞=-X, 뒤=+X)인지도.
	void LogCoverSpot(const TCHAR* Label, AEnemy* E, const AActor* Target, AActor* Wall, bool bFound, const FEnemyCoverSpot& Spot)
	{
		const FCoverSearchStats& St = E->CoverFinder->GetLastStats();
		FString Where = TEXT("-");
		if (bFound && Wall)
		{
			FVector O, X;
			Wall->GetActorBounds(true, O, X);
			const bool bOnWall = FMath::Abs(Spot.StandPoint.Y - O.Y) < X.Y + 100.f && FMath::Abs(Spot.StandPoint.X - O.X) < X.X + 100.f;
			Where = !bOnWall ? TEXT("다른 곳") : Spot.StandPoint.X < O.X ? TEXT("앞면(-X)") : TEXT("뒷면(+X)");
		}
		bool bHides = false, bPeek = false;
		if (bFound)
			E->CoverFinder->EvaluateSpot(Target, Spot, bHides, bPeek);
		UE_LOG(LogTemp, Display, TEXT("[EnemyCover] %s 찾음=%d 벽=%s 높이=%s 숨김=%d 내밀기=%d 서는곳=%s 내미는곳=%s 이동=%.0f 목표거리=%.0f 점수=%.0f | 샘플=%d 벽=%d 끝없음=%d 안숨김=%d 안보임=%d 예약=%d 후보=%d"),
			Label, bFound ? 1 : 0, *Where, bFound ? (Spot.bHigh ? TEXT("High") : TEXT("Low")) : TEXT("-"), bHides ? 1 : 0, bPeek ? 1 : 0,
			*Spot.StandPoint.ToCompactString(), *Spot.PeekPoint.ToCompactString(),
			bFound ? FVector::Dist2D(E->GetActorLocation(), Spot.StandPoint) : -1.f, bFound ? FVector::Dist2D(Spot.StandPoint, Target->GetActorLocation()) : -1.f, Spot.Score,
			St.Samples, St.Walls, St.NoEdge, St.NotHidden, St.NoPeek, St.Reserved, St.Candidates);
	}

	FAutoConsoleCommandWithWorldAndArgs TestEnemyCoverCmd(
		TEXT("za.TestEnemyCover"),
		TEXT("za.TestEnemyCover <0 낮은 벽 건너편 목표|1 적 둘 같은 자리|2 목표가 벽과 같은 편|3 높은 벽 건너편 목표> : 엄폐 자리 찾기만 확인 (상태 머신 끔)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			ATPSPlayer* Player = GetPlayer(World);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			AActor* Wall = World ? FindTagged(World, Case == 3 ? TEXT("CoverTest_High") : TEXT("CoverTest_Low")) : nullptr;
			if (!Player || !Wall)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyCover] PIE 플레이어나 엄폐물 태그 없음"));
				return;
			}
			ClearSpawned(World);
			const float Z = Player->GetActorLocation().Z;
			FVector O, X;
			Wall->GetActorBounds(true, O, X);
			// 적은 벽 앞(-X) 6m, 목표는 벽 뒤(+X) 8m. case 2는 목표도 앞쪽 12m.
			const FVector EnemyAt = CoverFront(Wall, 0.f, 600.f, Z);
			const FVector PlayerAt = Case == 2 ? CoverFront(Wall, 0.f, 1200.f, Z) : FVector(O.X + X.X + 800.f, O.Y, Z);
			Player->SetActorLocation(PlayerAt);
			TArray<TWeakObjectPtr<AEnemy>> Enemies;
			for (int32 i = 0; i < (Case == 1 ? 2 : 1); ++i)
			{
				AEnemy* E = SpawnEnemy(World, FTransform(FRotator::ZeroRotator, EnemyAt + FVector(0.f, i * 80.f, 0.f)));
				IsolateDriver(E);
				if (E)
					Enemies.Add(E);
			}
			UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 시작 case %d 벽=%s 앞면X=%.0f 뒷면X=%.0f 적=%s 목표=%s"), Case, *Wall->GetName(), O.X - X.X, O.X + X.X,
				*EnemyAt.ToCompactString(), *PlayerAt.ToCompactString());
			TWeakObjectPtr<ATPSPlayer> WeakP(Player);
			TWeakObjectPtr<AActor> WeakWall(Wall);
			After(0.5f, [Enemies, WeakP, WeakWall, Case]()
			{
				ATPSPlayer* P = WeakP.Get();
				if (!P)
					return;
				TArray<FEnemyCoverSpot> Spots;
				for (int32 i = 0; i < Enemies.Num(); ++i)
				{
					AEnemy* E = Enemies[i].Get();
					if (!E || !E->CoverFinder)
						continue;
					const double T0 = FPlatformTime::Seconds();
					FEnemyCoverSpot Spot;
					const bool bFound = E->CoverFinder->FindCover(P, Spot);
					const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
					LogCoverSpot(*FString::Printf(TEXT("적%d (%.2fms)"), i, Ms), E, P, WeakWall.Get(), bFound, Spot);
					if (bFound)
						Spots.Add(Spot);
				}
				if (Case == 1)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 case 1: 찾은 수=%d 두 자리 거리=%.0f"), Spots.Num(),
						Spots.Num() == 2 ? FVector::Dist2D(Spots[0].StandPoint, Spots[1].StandPoint) : -1.f);
				}
				else
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 case %d"), Case);
				}
			});
		}));

	FAutoConsoleCommandWithWorldAndArgs TestEnemyCombatCmd(
		TEXT("za.TestEnemyCombat"),
		TEXT("za.TestEnemyCombat <0 열린 곳 교전|1 순찰 중 발견|2 엄폐·장전 중 사망>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			ATPSPlayer* Player = GetPlayer(World);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Player)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyCombat] PIE 플레이어 없음"));
				return;
			}
			ClearSpawned(World);
			const FVector Fwd = Player->GetActorForwardVector().GetSafeNormal2D();
			const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
			AEnemy* Enemy = nullptr;
			if (Case == 0 || Case == 2)
			{
				Enemy = SpawnEnemy(World, FTransform((-Fwd).Rotation(), Player->GetActorLocation() + Fwd * 1000.f));
			}
			else
			{
				// 플레이어 앞 22m(시야 15m 밖)에서 플레이어 쪽으로 걸어오는 순찰 (22m ↔ 10m 왕복)
				const FVector Base = Player->GetActorLocation() + Fwd * 2200.f;
				UClass* Class = LoadClass<AEnemy>(nullptr, TEXT("/Game/Blueprint/BP_Enemy.BP_Enemy_C"));
				const FTransform Start((-Fwd).Rotation(), Base);
				Enemy = Class ? World->SpawnActorDeferred<AEnemy>(Class, Start, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn) : nullptr;
				if (Enemy)
				{
					Enemy->Tags.Add(SpawnedTag);
					for (int32 i = 0; i < 2; ++i)
					{
						ATargetPoint* Pt = World->SpawnActor<ATargetPoint>(ATargetPoint::StaticClass(), FTransform(i == 0 ? Base - Fwd * 1200.f : Base));
						if (Pt)
						{
							Pt->Tags.Add(SpawnedTag);
							Enemy->PatrolRoute->PatrolPoints.Add(Pt);
						}
					}
					Enemy->PatrolRoute->bPingPong = true;
					Enemy->FinishSpawning(Start);
				}
			}
			if (!Enemy)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyCombat] 적 생성 실패"));
				return;
			}
			UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 시작 case %d 적=%s 거리=%.0f"), Case, *Enemy->GetName(), FVector::Dist2D(Enemy->GetActorLocation(), Player->GetActorLocation()));
			TWeakObjectPtr<AEnemy> WeakE(Enemy);
			TWeakObjectPtr<ATPSPlayer> WeakP(Player);
			TSharedRef<FCombatStats> S = MakeShared<FCombatStats>();
			const float Duration = Case == 2 ? 14.f : 15.f;
			RunFrames(Duration + 0.1f, [WeakE, WeakP, S, Case, Duration](float T)
			{
				AEnemy* E = WeakE.Get();
				ATPSPlayer* P = WeakP.Get();
				if (!E || !P)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 끝 case %d: 적 사라짐 t=%.2f"), Case, T);
					return false;
				}
				const EEnemyStateId State = E->FSM->GetStateId();
				if (State != S->LastState || S->States.IsEmpty())
				{
					S->States += FString::Printf(TEXT("%s(%.1f) "), *UEnum::GetValueAsString(State).RightChop(15), T);
					S->LastState = State;
					if (State == EEnemyStateId::Combat && S->CombatAt < 0.f)
						S->CombatAt = T;
				}
				// 1초마다: 몸·조준이 목표에서 몇 도 벗어났는지, 의심 수치, 보이는지
				if (FMath::FloorToInt(T) != FMath::FloorToInt(T - E->GetWorld()->GetDeltaSeconds()))
				{
					const float ToPYaw = (P->GetActorLocation() - E->GetActorLocation()).GetSafeNormal2D().Rotation().Yaw;
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat]   t=%.1f %s 몸-목표=%.0f 조준-목표=%.0f 의심=%.2f 보임=%d 속도=%.0f 조준=%d"),
						T, *UEnum::GetValueAsString(State).RightChop(15),
						FMath::FindDeltaAngleDegrees(E->GetActorRotation().Yaw, ToPYaw), FMath::FindDeltaAngleDegrees(E->GetControlRotation().Yaw, ToPYaw),
						E->Awareness->GetSuspicionRatio(), E->Awareness->CanSeeTarget() ? 1 : 0, E->GetVelocity().Size2D(),
						E->GetWeaponComp() && E->GetWeaponComp()->GetAimState() != EAimState::None ? 1 : 0);
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat]     거리=%.0f 길찾기 이동=%d 도착=%d 실패=%d 조종 이동=%d 조종 도착=%d 조종 실패=%d 조사 지점 거리=%.0f"),
						FVector::Dist2D(E->GetActorLocation(), P->GetActorLocation()),
						E->Navigator->IsMoving() ? 1 : 0, E->Navigator->HasArrived() ? 1 : 0, E->Navigator->MoveFailed() ? 1 : 0,
						E->Driver->IsMoving() ? 1 : 0, E->Driver->HasArrived() ? 1 : 0, E->Driver->MoveFailed() ? 1 : 0,
						FVector::Dist2D(E->GetActorLocation(), E->FSM->GetInvestigateLocation()));
					const UCharacterMovementComponent* CM = E->GetCharacterMovement();
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat]     엄폐=%d 전환중=%d 앉음=%d 최대속도=%.0f 이동모드=%d 입력=%s 위치=%s"),
						E->GetCoverComp()->IsInCover() ? 1 : 0, E->GetCoverComp()->IsTransitioning() ? 1 : 0, E->bIsCrouched ? 1 : 0,
						CM->GetMaxSpeed(), (int32)CM->MovementMode.GetValue(), *CM->GetLastInputVector().ToCompactString(), *E->GetActorLocation().ToCompactString());
				}
				if (S->TriggerAt < 0.f && E->Weapon->IsTriggerHeld())
					S->TriggerAt = T;
				const int32 Shots = E->Weapon->GetShotCount();
				if (Shots > S->LastShots)
				{
					if (S->FirstShotAt < 0.f)
						S->FirstShotAt = T;
					if (T - S->LastShotAt > 0.5f)
						++S->Bursts;
					S->LastShotAt = T;
					if (E->GetWeaponComp() && E->GetWeaponComp()->GetAimState() != EAimState::None)
						S->AimedShots += Shots - S->LastShots;
					S->LastShots = Shots;
				}
				// 몸이 목표 쪽을 얼마나 못 따라가나 (교전 2초 뒤부터)
				if (State == EEnemyStateId::Combat && T > S->CombatAt + 2.f)
				{
					const FVector ToP = (P->GetActorLocation() - E->GetActorLocation()).GetSafeNormal2D();
					S->MaxFacingErr = FMath::Max(S->MaxFacingErr, FMath::Abs(FMath::FindDeltaAngleDegrees(E->GetActorRotation().Yaw, ToP.Rotation().Yaw)));
				}
				if (Case == 2)
				{
					// 교전 4초 뒤 탄을 비워 장전하게 하고, 장전 중 죽인다
					if (S->Phase == 0 && S->CombatAt >= 0.f && T > S->CombatAt + 4.f)
					{
						S->Phase = 1;
						S->PhaseAt = T;
						if (AWeapon* Gun = E->GetWeaponComp() ? E->GetWeaponComp()->GetCurrentWeapon() : nullptr)
							Gun->AmmoInMag = 0;
					}
					const bool bReloading = (E->GetWeaponComp() && E->GetWeaponComp()->IsReloading()) || E->Weapon->IsReloading();
					if (S->Phase == 1 && (bReloading || T > S->PhaseAt + 2.f))
					{
						S->Phase = 2;
						S->PhaseAt = T;
						UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 사망 데미지 t=%.2f 장전중=%d 엄폐=%d 전환중=%d"), T, bReloading ? 1 : 0,
							E->GetCoverComp()->IsInCover() ? 1 : 0, E->GetCoverComp()->IsTransitioning() ? 1 : 0);
						UGameplayStatics::ApplyDamage(E, 10000.f, P->GetController(), P, nullptr);
						S->DeadLoc = E->GetActorLocation();
					}
					if (S->Phase == 2)
					{
						S->MaxCapsuleMoveAfterDeath = FMath::Max(S->MaxCapsuleMoveAfterDeath, (float)FVector::Dist2D(E->GetActorLocation(), S->DeadLoc));
						if (T > S->PhaseAt + 2.f)
						{
							const USkeletalMeshComponent* Mesh = E->GetMesh();
							UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 끝 case 2: 상태=%s 래그돌=%d 캡슐충돌=%d 엄폐=%d 전환중=%d 장전중=%d 캡슐 수평이동=%.1fcm 상태들=%s"),
								*UEnum::GetValueAsString(State), Mesh && Mesh->IsSimulatingPhysics() ? 1 : 0,
								E->GetCapsuleComponent()->GetCollisionEnabled() != ECollisionEnabled::NoCollision ? 1 : 0,
								E->GetCoverComp()->IsInCover() ? 1 : 0, E->GetCoverComp()->IsTransitioning() ? 1 : 0,
								E->GetWeaponComp() && E->GetWeaponComp()->IsReloading() ? 1 : 0, S->MaxCapsuleMoveAfterDeath, *S->States);
							return false;
						}
					}
					return true;
				}
				if (T < Duration)
					return true;
				UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 끝 case %d: 교전 진입=%.2f 방아쇠=%.2f 첫 발=%.2f(교전 뒤 %.2f) 발 수=%d 점사=%d 조준 자세 발=%d 몸-목표 최대 각도=%.0f 상태들=%s"),
					Case, S->CombatAt, S->TriggerAt, S->FirstShotAt, S->FirstShotAt >= 0.f && S->CombatAt >= 0.f ? S->FirstShotAt - S->CombatAt : -1.f,
					S->LastShots, S->Bursts, S->AimedShots, S->MaxFacingErr, *S->States);
				return false;
			});
		}));

	FAutoConsoleCommandWithWorldAndArgs TestEnemyCmd(
		TEXT("za.TestEnemy"),
		TEXT("za.TestEnemy <0 생성 확인>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			ATPSPlayer* Player = GetPlayer(World);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Player)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyTest] PIE 플레이어 없음"));
				return;
			}
			ClearSpawned(World);
			const FVector Fwd = Player->GetActorForwardVector().GetSafeNormal2D();
			const FVector At = Player->GetActorLocation() + Fwd * 600.f;
			const FTransform Where((-Fwd).Rotation(), At);
			if (Case == 0)
			{
				AEnemy* Enemy = SpawnEnemy(World, Where);
				UE_LOG(LogTemp, Display, TEXT("[EnemyTest] case 0 생성=%s"), *GetNameSafe(Enemy));
				TWeakObjectPtr<AEnemy> Weak(Enemy);
				After(1.0f, [Weak]() { LogBody(Weak.Get()); UE_LOG(LogTemp, Display, TEXT("[EnemyTest] 끝 case 0")); });
			}
		}));
}
