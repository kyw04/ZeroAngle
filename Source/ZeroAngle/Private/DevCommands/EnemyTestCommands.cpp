// 적(AI 몸)을 사람 입력 없이 확인하는 디버그 콘솔 명령. PIE 중에 쓴다.
// za.TestEnemy <0 생성 확인> : 플레이어 앞 6m에 BP_Enemy를 띄우고 몸 구성(애님·무기·컨트롤러·카메라)을 [EnemyTest] 로그로 남긴다
// za.TestEnemyDrive <0 걷기|1 갈 수 없는 곳|2 조준·사격|3 낮은 엄폐 붙기 중 명령|4 높은 엄폐 끝 내밀기> : AI 조종 계층(UShooterAIDriver)만으로 몸을 움직인다.
//   적의 상태 머신은 끈다. [EnemyDrive] 로그
// za.TestEnemyCombat <0 열린 곳 교전|1 순찰 중 발견|2 엄폐·장전 중 사망> : 적 AI 전체(상태 머신 포함)를 돌린다. [EnemyCombat] 로그
// za.TestEnemyCover <0 낮은 벽 건너편|1 적 둘|2 목표가 같은 편> : 엄폐 자리 찾기(UEnemyCoverFinderComponent)만 확인.
//   <3 낮은 벽 교전 20초|4 내밀 때 맞음|5 탄 1발|6 측면 뚫림|7 높은 벽 끝 교전|8 플레이어가 숨었다 6초 뒤 나옴|9 플레이어가 계속 숨음|10 플레이어가 붙은 벽은 안 고름>
//   : 상태 머신까지 켠 교전 엄폐 단계. [EnemyCover] 로그
// za.TestEnemyPerf <N> [0|1] : 적 N명 교전 중 평균 프레임·스레드 시간. 둘째 인자로 za.EnemyAnimLOD를 끄고 켜서 비교. [EnemyPerf] 로그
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
#include "AI/Enemy.h"
#include "Player/PlayerCharacter.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "AI/ShooterAIDriver.h"
#include "Cover/ShooterCoverComponent.h"
#include "Character/ShooterMoveComponent.h"
#include "AI/EnemyFSM.h"
#include "AI/EnemyNavigatorComponent.h"
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "AI/EnemyWeaponComponent.h"
#include "Weapon/HitscanLibrary.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "AI/EnemyAwarenessComponent.h"
#include "AI/EnemyCoverFinderComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AI/PatrolRouteComponent.h"
#include "Engine/TargetPoint.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "DynamicRHI.h"
#include "Misc/App.h"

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

	// 적 테스트는 적의 행동을 보는 것이라 플레이어가 맞아 죽지 않게 한다 (플레이어 체력 테스트는 다시 켠다)
	APlayerCharacter* GetPlayer(UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APlayerCharacter* P = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
		if (P)
			P->SetCanBeDamaged(false);
		return P;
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
		const AShooterCharacter* Body = Cast<AShooterCharacter>(Char);
		const UShooterWeaponComponent* WC = Body ? Body->GetWeaponComp() : nullptr;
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
		int32 MaxEvalRate = 1;	// 애니메이션 평가 빈도 최대 (1=매 프레임, 4=4프레임에 한 번)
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
		const UShooterWeaponComponent* W = E->GetWeaponComp();
		if (S.AimAppliedAt < 0.f && W && W->GetAimState() != EAimState::None)
			S.AimAppliedAt = T;
		const USkeletalMeshComponent* M = E->GetMesh();
		if (M && M->ShouldUseUpdateRateOptimizations() && M->AnimUpdateRateParams)
			S.MaxEvalRate = FMath::Max(S.MaxEvalRate, M->AnimUpdateRateParams->EvaluationRate);
	}

	FAutoConsoleCommandWithWorldAndArgs TestEnemyDriveCmd(
		TEXT("za.TestEnemyDrive"),
		TEXT("za.TestEnemyDrive <0 걷기|1 갈 수 없는 곳|2 조준·사격|3 낮은 엄폐 붙기 중 명령|4 높은 엄폐 끝 내밀기> [3·4: 플레이어(카메라)와 벽 거리 m, 기본 9]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			AShooterCharacter* Player = GetPlayer(World);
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
				// 플레이어가 가리지 않게 멀리 둔다. 둘째 인자로 거리를 바꾸면 먼 적(애니메이션 갱신을 줄인 몸)의 전환을 본다
				const float PlayerDist = Args.Num() > 1 ? FMath::Max(3.f, FCString::Atof(*Args[1])) * 100.f : 900.f;
				Player->SetActorLocation(CoverFront(Cover, 0.f, PlayerDist, Z));
				if (AController* PC = Player->GetController())
					PC->SetControlRotation(FRotator(0.f, 0.f, 0.f));	// 벽(+X) 쪽을 본다: 적이 화면 안에 작게 보인다
			}
			AEnemy* Enemy = SpawnEnemy(World, Where);
			if (!Enemy || !Enemy->Driver)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyDrive] 적 생성 실패"));
				return;
			}
			TWeakObjectPtr<AEnemy> WeakE(Enemy);
			TWeakObjectPtr<AShooterCharacter> WeakP(Player);
			TSharedRef<FDriveStats> S = MakeShared<FDriveStats>();
			UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 시작 case %d 적=%s 위치=%s"), Case, *Enemy->GetName(), *Enemy->GetActorLocation().ToCompactString());

			// 붙고 한 프레임 뒤 시작 (컨트롤러 빙의·무기 생성 대기)
			After(0.3f, [WeakE, WeakP, S, Case, Low, High]()
			{
				AEnemy* E = WeakE.Get();
				AShooterCharacter* P = WeakP.Get();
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
						AShooterCharacter* P = WeakP.Get();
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
					const float WallFaceX = Origin.X - Extent.X;	// 적 쪽(-X) 벽 면
					RunFrames(Case == 3 ? 9.f : 11.f, [WeakE, S, Case, AimAt, Origin, WallGoal, WallFaceX](float T)
					{
						AEnemy* E = WeakE.Get();
						if (!E) return false;
						UShooterAIDriver* D = E->Driver;
						TrackCover(E, *S, T);
						const UShooterCoverComponent* C = E->GetCoverComp();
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
								UE_LOG(LogTemp, Display, TEXT("[EnemyDrive] 끝 case 3: 붙은 시각=%.2f 엄폐 끊김=%d 조준 적용=%.2f 전환 끝=%.2f 마지막 엄폐=%d 벽 따라 이동=%.0fcm 벽과 거리=%.1fcm 평가 빈도 최대=%d"),
									S->CoverAt, S->CoverDrops, S->AimAppliedAt, S->BusyTo, D->IsInCover() ? 1 : 0, E->GetActorLocation().Y - S->Mark.Y,
									WallFaceX - E->GetActorLocation().X, S->MaxEvalRate);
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

	const TCHAR* PhaseName(ECoverPhase P)
	{
		switch (P)
		{
		case ECoverPhase::None:			return TEXT("None");
		case ECoverPhase::MoveToCover:	return TEXT("MoveToCover");
		case ECoverPhase::Attach:		return TEXT("Attach");
		case ECoverPhase::Hide:			return TEXT("Hide");
		case ECoverPhase::Peek:			return TEXT("Peek");
		case ECoverPhase::Fire:			return TEXT("Fire");
		case ECoverPhase::Relocate:		return TEXT("Relocate");
		}
		return TEXT("?");
	}

	struct FCoverCombatStats
	{
		float Start = 0.f;
		FString Phases;
		ECoverPhase Phase = ECoverPhase::None;
		float PhaseAt = 0.f;
		int32 Cycles = 0;			// Fire → Hide 횟수
		int32 PeekCount = 0;
		int32 LastShots = 0;
		int32 Shots = 0;
		int32 ShotsOutsideFire = 0;	// Fire 아닌 단계에서 나간 탄
		ECoverPhase PrevPhase = ECoverPhase::None;	// 지난 프레임 단계
		int32 CoverDrops = 0;		// Hide·Peek·Fire 중 엄폐가 끊김
		bool bWasInCover = false;
		int32 PeekWhileEmpty = 0;	// 탄 0·장전 중에 내밀기 시작
		float ReloadStartAt = -1.f;
		float ReloadEndAt = -1.f;
		float EventAt = -1.f;		// case 4 맞힘·case 6 순간이동 시각
		float EventPhaseAt = -1.f;	// 그 뒤 기대 단계에 들어간 시각
		float AimOffAt = -1.f;
		int32 Step = 0;
		// case 8·9: 플레이어가 숨은 동안
		int32 Relocates = 0, Drops = 0;		// 단계 Relocate·None 들어간 수 (전체)
		int32 RelocatesAtEvent = 0, DropsAtEvent = 0;
		int32 PhasesLenAtEvent = 0;
		float LeftCombatAt = -1.f;		// 숨은 뒤 처음 교전을 벗어난 시각
		FString LeftTo;
		float ReappearAt = -1.f;
		int32 ShotsAtReappear = 0;
		float FirstShotAfter = -1.f;
	};

	// 상태 머신까지 다 켠 적이 엄폐에서 숨었다 내밀어 쏘는지 본다
	void RunCoverCombat(UWorld* World, AShooterCharacter* Player, int32 Case)
	{
		AActor* Low = FindTagged(World, TEXT("CoverTest_Low"));
		AActor* High = FindTagged(World, TEXT("CoverTest_High"));
		AActor* Wall = Case == 7 ? High : Low;
		if (!Wall)
		{
			UE_LOG(LogTemp, Warning, TEXT("[EnemyCover] 엄폐물 태그 없음"));
			return;
		}
		// 높은 엄폐 확인은 옆 낮은 벽을 치워 높은 벽만 쓰게 한다 (PIE 월드 안에서만)
		if (Case == 7 && Low)
			Low->SetActorEnableCollision(false);
		const float Z = Player->GetActorLocation().Z;
		FVector O, X;
		Wall->GetActorBounds(true, O, X);
		const FVector EnemyAt = CoverFront(Wall, 0.f, 600.f, Z);
		// 높은 벽은 가운데로는 안 보이니 목표를 옆으로 비켜 둔다
		const FVector PlayerAt(O.X + X.X + 800.f, O.Y + (Case == 7 ? X.Y + 400.f : 0.f), Z);
		Player->SetActorLocation(PlayerAt);
		Player->SetActorRotation(FRotator(0.f, 180.f, 0.f));
		AEnemy* Enemy = SpawnEnemy(World, FTransform((PlayerAt - EnemyAt).GetSafeNormal2D().Rotation(), EnemyAt));
		if (!Enemy || !Enemy->FSM)
		{
			UE_LOG(LogTemp, Warning, TEXT("[EnemyCover] 적 생성 실패"));
			return;
		}
		UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 시작 교전 case %d 벽=%s 벽범위 X=%.0f~%.0f Y=%.0f~%.0f Z위=%.0f 적=%s 목표=%s"), Case, *Wall->GetName(), O.X - X.X, O.X + X.X, O.Y - X.Y, O.Y + X.Y, O.Z + X.Z, *EnemyAt.ToCompactString(), *PlayerAt.ToCompactString());

		TSharedRef<FCoverCombatStats> S = MakeShared<FCoverCombatStats>();
		S->Start = World->GetTimeSeconds();
		TWeakObjectPtr<AEnemy> WeakE(Enemy);
		TWeakObjectPtr<AShooterCharacter> WeakP(Player);
		Enemy->FSM->OnCoverPhaseChanged.AddLambda([S, WeakE](ECoverPhase Old, ECoverPhase New)
		{
			AEnemy* E = WeakE.Get();
			if (!E)
				return;
			const float T = E->GetWorld()->GetTimeSeconds() - S->Start;
			S->Phases += FString::Printf(TEXT("%s(%.1f) "), PhaseName(New), T);
			if (Old == ECoverPhase::Fire && New == ECoverPhase::Hide)
				++S->Cycles;
			if (New == ECoverPhase::Peek)
			{
				++S->PeekCount;
				const AWeapon* Gun = E->GetWeaponComp() ? E->GetWeaponComp()->GetCurrentWeapon() : nullptr;
				if ((Gun && Gun->AmmoInMag <= 0) || E->Weapon->IsReloading())
					++S->PeekWhileEmpty;
			}
			if (New == ECoverPhase::Relocate)
				++S->Relocates;
			if (New == ECoverPhase::None)
				++S->Drops;
			S->Phase = New;
			S->PhaseAt = T;
		});

		const float Duration = Case == 3 || Case == 7 ? 20.f : (Case >= 8 ? 30.f : 14.f);
		// case 8·9: 플레이어가 숨을 곳 = 높은 벽 뒤(+X). 적이 쓰는 엄폐와 같은 벽 반대편이라 어디서 내밀어도 안 보인다
		FVector HideAt = PlayerAt;
		if (High)
		{
			FVector HO, HX;
			High->GetActorBounds(true, HO, HX);
			HideAt = FVector(HO.X + HX.X + 60.f, HO.Y, Z);
		}
		RunFrames(Duration + 0.1f, [WeakE, WeakP, S, Case, Duration, O, X, PlayerAt, HideAt](float T)
		{
			AEnemy* E = WeakE.Get();
			AShooterCharacter* P = WeakP.Get();
			if (!E || !P)
			{
				UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 교전 case %d: 적 사라짐 t=%.2f"), Case, T);
				return false;
			}
			// 멀리서 낮은 벽 너머로는 발견이 들쭉날쭉하다: 살짝 맞혀 바로 교전에 넣는다
			if (T > 0.3f && E->FSM->GetStateId() != EEnemyStateId::Combat && E->FSM->GetDamageCount() == 0)
				UGameplayStatics::ApplyDamage(E, 1.f, P->GetController(), P, nullptr);
			const ECoverPhase Phase = E->FSM->GetCoverPhase();
			const bool bInCover = E->GetCoverComp()->IsInCover();
			const bool bHolding = Phase == ECoverPhase::Hide || Phase == ECoverPhase::Peek || Phase == ECoverPhase::Fire;
			if (S->bWasInCover && !bInCover && bHolding)
				++S->CoverDrops;
			S->bWasInCover = bInCover;

			const int32 Shots = E->Weapon->GetShotCount();
			if (Shots > S->LastShots)
			{
				// 점사 마지막 발이 맞는 프레임에 단계가 Hide로 바뀐다: 지난 프레임 단계도 Fire가 아니어야 Fire 밖으로 센다
				if (Phase != ECoverPhase::Fire && S->PrevPhase != ECoverPhase::Fire)
					S->ShotsOutsideFire += Shots - S->LastShots;
				UE_LOG(LogTemp, Display, TEXT("[EnemyCover]     발사 t=%.2f 단계=%s 조준상태=%d 엄폐=%d 탄=%d"), T, PhaseName(Phase),
					E->GetWeaponComp() ? (int32)E->GetWeaponComp()->GetAimState() : -1, E->GetCoverComp()->IsInCover() ? 1 : 0,
					E->GetWeaponComp() && E->GetWeaponComp()->GetCurrentWeapon() ? E->GetWeaponComp()->GetCurrentWeapon()->AmmoInMag : -1);
				S->Shots += Shots - S->LastShots;
				S->LastShots = Shots;
			}
			S->PrevPhase = Phase;
			const bool bReloading = E->Weapon->IsReloading();
			if (bReloading && S->ReloadStartAt < 0.f)
				S->ReloadStartAt = T;
			if (!bReloading && S->ReloadStartAt >= 0.f && S->ReloadEndAt < 0.f)
				S->ReloadEndAt = T;
			const bool bAimed = E->GetWeaponComp() && E->GetWeaponComp()->GetAimState() != EAimState::None;

			// 1초마다 한 줄
			if (FMath::FloorToInt(T) != FMath::FloorToInt(T - E->GetWorld()->GetDeltaSeconds()))
			{
				const AWeapon* Gun = E->GetWeaponComp() ? E->GetWeaponComp()->GetCurrentWeapon() : nullptr;
				UE_LOG(LogTemp, Display, TEXT("[EnemyCover]   t=%.1f %s 보임=%d 단계=%s 엄폐=%d 전환중=%d 조준=%d 탄=%d 장전=%d 발=%d 위치=%s"),
					T, *UEnum::GetValueAsString(E->FSM->GetStateId()).RightChop(15), E->Awareness->CanSeeTarget() ? 1 : 0, PhaseName(Phase), bInCover ? 1 : 0,
					E->GetCoverComp()->IsTransitioning() ? 1 : 0, bAimed ? 1 : 0, Gun ? Gun->AmmoInMag : -1, bReloading ? 1 : 0, Shots,
					*E->GetActorLocation().ToCompactString());
			}

			if (Case == 4)
			{
				// 내밀기(또는 사격) 중 맞힌다 → 숨기·조준 해제까지 걸린 시간
				if (S->Step == 0 && (Phase == ECoverPhase::Peek || Phase == ECoverPhase::Fire) && T - S->PhaseAt > 0.1f)
				{
					S->Step = 1;
					S->EventAt = T;
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 맞힘 t=%.2f 단계=%s"), T, PhaseName(Phase));
					UGameplayStatics::ApplyDamage(E, 5.f, P->GetController(), P, nullptr);
				}
				if (S->Step == 1 && Phase == ECoverPhase::Hide && S->EventPhaseAt < 0.f)
					S->EventPhaseAt = T;
				if (S->Step == 1 && !bAimed && S->AimOffAt < 0.f)
					S->AimOffAt = T;
				if (S->Step == 1 && S->EventPhaseAt >= 0.f && S->AimOffAt >= 0.f && T > S->EventAt + 1.f)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 교전 case 4: 맞은 뒤 Hide=%.2f초 조준 해제=%.2f초 상태=%s 단계들=%s"),
						S->EventPhaseAt - S->EventAt, S->AimOffAt - S->EventAt, *UEnum::GetValueAsString(E->FSM->GetStateId()).RightChop(15), *S->Phases);
					return false;
				}
			}
			else if (Case == 5)
			{
				// 처음 내밀어 쏘기 시작할 때 탄을 1발로 (처음부터 1발이면 가는 길에 미리 장전해 버린다)
				if (S->Step == 0 && Phase == ECoverPhase::Fire)
				{
					if (AWeapon* Gun = E->GetWeaponComp() ? E->GetWeaponComp()->GetCurrentWeapon() : nullptr)
					{
						Gun->AmmoInMag = 1;
						S->Step = 1;
						S->ReloadStartAt = S->ReloadEndAt = -1.f;
						S->EventAt = T;
						UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 탄 1발로 t=%.2f"), T);
					}
				}
				if (S->Step == 1 && S->ReloadEndAt >= 0.f && T > S->ReloadEndAt + 3.f)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 교전 case 5: 발=%d 장전 시작=%.2f 끝=%.2f 탄0·장전 중 내밀기=%d 단계들=%s"),
						S->Shots, S->ReloadStartAt, S->ReloadEndAt, S->PeekWhileEmpty, *S->Phases);
					return false;
				}
			}
			else if (Case == 6)
			{
				// 한 바퀴 쏘고 숨으면 플레이어를 벽 옆(적과 같은 편)으로 옮긴다
				if (S->Step == 0 && S->Cycles >= 1 && Phase == ECoverPhase::Hide)
				{
					S->Step = 1;
					S->EventAt = T;
					const FVector Flank(O.X - X.X - 150.f, O.Y + X.Y + 700.f, P->GetActorLocation().Z);
					P->SetActorLocation(Flank);
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 측면 이동 t=%.2f 목표=%s"), T, *Flank.ToCompactString());
				}
				if (S->Step == 1 && S->EventPhaseAt < 0.f && (Phase == ECoverPhase::Relocate || Phase == ECoverPhase::MoveToCover || Phase == ECoverPhase::None))
					S->EventPhaseAt = T;
				if (S->Step == 1 && T > S->EventAt + 4.f)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 교전 case 6: 측면 뒤 옮기기=%.2f초 지금 단계=%s 엄폐=%d 적 위치=%s 단계들=%s"),
						S->EventPhaseAt >= 0.f ? S->EventPhaseAt - S->EventAt : -1.f, PhaseName(Phase), bInCover ? 1 : 0,
						*E->GetActorLocation().ToCompactString(), *S->Phases);
					return false;
				}
			}

			else if (Case == 8 || Case == 9)
			{
				// 한 바퀴 쏘고 숨으면 플레이어가 높은 벽 뒤로 숨는다. 8은 6초 뒤 원래 자리로 다시 나오고, 9는 계속 숨어 있다
				if (S->Step == 0 && S->Cycles >= 1 && Phase == ECoverPhase::Hide)
				{
					S->Step = 1;
					S->EventAt = T;
					S->RelocatesAtEvent = S->Relocates;
					S->DropsAtEvent = S->Drops;
					S->PhasesLenAtEvent = S->Phases.Len();
					P->SetActorLocation(HideAt);
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 플레이어 숨음 t=%.2f 위치=%s"), T, *HideAt.ToCompactString());
				}
				if (S->Step >= 1 && S->LeftCombatAt < 0.f && E->FSM->GetStateId() != EEnemyStateId::Combat)
				{
					S->LeftCombatAt = T;
					S->LeftTo = UEnum::GetValueAsString(E->FSM->GetStateId()).RightChop(15);
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 교전 벗어남 t=%.2f(숨은 뒤 %.2f초) -> %s"), T, T - S->EventAt, *S->LeftTo);
				}
				if (Case == 8 && S->Step == 1 && T > S->EventAt + 6.f)
				{
					S->Step = 2;
					S->ReappearAt = T;
					S->ShotsAtReappear = S->Shots;
					P->SetActorLocation(PlayerAt);
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 플레이어 다시 나옴 t=%.2f"), T);
				}
				if (S->Step == 2 && S->FirstShotAfter < 0.f && S->Shots > S->ShotsAtReappear)
					S->FirstShotAfter = T;
				const bool bDone = Case == 8 ? (S->Step == 2 && (S->FirstShotAfter >= 0.f || T > S->ReappearAt + 8.f))
					: (S->Step == 1 && (T > S->EventAt + 14.f || (S->LeftCombatAt >= 0.f && T > S->LeftCombatAt + 1.f)));
				if (bDone)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 교전 case %d: 숨은 뒤 교전 벗어남=%.2f초(%s) 숨은 동안 옮기기=%d 엄폐 버림=%d 다시 나온 뒤 첫 발=%.2f초 지금 상태=%s 단계=%s 엄폐=%d 숨은 뒤 단계들=%s"),
						Case, S->LeftCombatAt >= 0.f ? S->LeftCombatAt - S->EventAt : -1.f, *S->LeftTo,
						S->Relocates - S->RelocatesAtEvent, S->Drops - S->DropsAtEvent,
						S->FirstShotAfter >= 0.f ? S->FirstShotAfter - S->ReappearAt : -1.f,
						*UEnum::GetValueAsString(E->FSM->GetStateId()).RightChop(15), PhaseName(Phase), bInCover ? 1 : 0,
						*S->Phases.Mid(S->PhasesLenAtEvent));
					return false;
				}
			}

			if (T < Duration)
				return true;
			UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 교전 case %d: 바퀴(Fire→Hide)=%d 내밀기=%d 발=%d Fire밖 발=%d 엄폐 끊김=%d 탄0·장전 중 내밀기=%d 단계들=%s"),
				Case, S->Cycles, S->PeekCount, S->Shots, S->ShotsOutsideFire, S->CoverDrops, S->PeekWhileEmpty, *S->Phases);
			return false;
		});
	}

	// case 10: 플레이어가 낮은 벽 뒤편(+X)에 엄폐로 붙은 뒤 반대편(-X) 6m에 적을 만든다 → 적이 같은 벽에 붙지 않아야 한다
	void RunTargetWallCover(UWorld* World, AShooterCharacter* Player, bool bRule)
	{
		AActor* Low = FindTagged(World, TEXT("CoverTest_Low"));
		if (!Low)
		{
			UE_LOG(LogTemp, Warning, TEXT("[EnemyCover] 엄폐물 태그 없음"));
			return;
		}
		FVector O, X;
		Low->GetActorBounds(true, O, X);
		const float Z = Player->GetActorLocation().Z;
		Player->SetActorLocation(FVector(O.X + X.X + 60.f, O.Y, Z));
		Player->SetActorRotation(FRotator(0.f, 180.f, 0.f));
		if (AController* C = Player->GetController())
			C->SetControlRotation(FRotator(0.f, 180.f, 0.f));
		Player->GetMoveComp()->bDebugDrive = true;
		Player->GetMoveComp()->DebugGait = EGait::Run;
		Player->GetMoveComp()->DebugMoveInput = FVector2D(1.f, 0.f);	// 벽 쪽으로 밀어 엄폐에 붙인다
		Player->GetCoverComp()->bAutoAttach = true;
		UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 시작 case 10 벽 X=%.0f~%.0f Y=%.0f~%.0f"), O.X - X.X, O.X + X.X, O.Y - X.Y, O.Y + X.Y);

		struct FState { TWeakObjectPtr<AEnemy> Enemy; float SpawnAt = -1.f; FString Phases; };
		TSharedRef<FState> S = MakeShared<FState>();
		TWeakObjectPtr<AShooterCharacter> WeakP(Player);
		TWeakObjectPtr<UWorld> WeakW(World);
		RunFrames(14.f, [S, WeakP, WeakW, O, X, bRule](float T)
		{
			AShooterCharacter* P = WeakP.Get();
			UWorld* W = WeakW.Get();
			if (!P || !W)
				return false;
			UShooterCoverComponent* PC = P->GetCoverComp();
			if (!S->Enemy.IsValid() && S->SpawnAt < 0.f)
			{
				if (PC->IsInCover())
				{
					P->GetMoveComp()->DebugMoveInput = FVector2D::ZeroVector;
					const FVector At(O.X - X.X - 600.f, O.Y, P->GetActorLocation().Z);
					AEnemy* E = SpawnEnemy(W, FTransform(FRotator::ZeroRotator, At));
					S->Enemy = E;
					S->SpawnAt = T;
					if (E && !bRule)
						E->CoverFinder->TargetWallExcludeRadius = 0.f;	// 비교용: 규칙 끔
					UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 플레이어 엄폐 붙음 t=%.2f 위치=%s 벽법선=%s → 적 생성=%s"), T, *P->GetActorLocation().ToCompactString(),
						*PC->GetCoverInfo().WallNormal.ToCompactString(), *At.ToCompactString());
					if (E && E->FSM)
					{
						TWeakObjectPtr<AEnemy> WeakE(E);
						E->FSM->OnCoverPhaseChanged.AddLambda([S, WeakE](ECoverPhase, ECoverPhase New)
						{
							if (AEnemy* EE = WeakE.Get())
								S->Phases += FString::Printf(TEXT("%s(%s) "), PhaseName(New), *EE->GetActorLocation().ToCompactString());
						});
					}
				}
				else if (T > 4.f)
				{
					UE_LOG(LogTemp, Warning, TEXT("[EnemyCover] 끝 case 10: 플레이어가 엄폐에 못 붙음 위치=%s"), *P->GetActorLocation().ToCompactString());
					P->GetMoveComp()->DebugMoveInput = FVector2D::ZeroVector;
					P->GetMoveComp()->bDebugDrive = false;
					P->GetCoverComp()->bAutoAttach = false;
					return false;
				}
				return true;
			}
			AEnemy* E = S->Enemy.Get();
			if (!E)
				return false;
			if (T > S->SpawnAt + 0.3f && E->FSM->GetStateId() != EEnemyStateId::Combat && E->FSM->GetDamageCount() == 0)
				UGameplayStatics::ApplyDamage(E, 1.f, P->GetController(), P, nullptr);
			if (T < S->SpawnAt + 10.f)
				return true;
			// 같은 벽 반대편(-X 면)에 붙었나
			const FVector L = E->GetActorLocation();
			const bool bSameWall = E->GetCoverComp()->IsInCover() && L.X < O.X - X.X && L.X > O.X - X.X - 120.f && L.Y > O.Y - X.Y - 60.f && L.Y < O.Y + X.Y + 60.f;
			UE_LOG(LogTemp, Display, TEXT("[EnemyCover] 끝 case 10: 플레이어 엄폐=%d 적 상태=%s 단계=%s 적 엄폐=%d 적 위치=%s 같은 벽에 붙음=%d 단계들=%s"),
				PC->IsInCover() ? 1 : 0, *UEnum::GetValueAsString(E->FSM->GetStateId()).RightChop(15), PhaseName(E->FSM->GetCoverPhase()),
				E->GetCoverComp()->IsInCover() ? 1 : 0, *L.ToCompactString(), bSameWall ? 1 : 0, *S->Phases);
			P->GetMoveComp()->bDebugDrive = false;
			P->GetCoverComp()->bAutoAttach = false;
			return false;
		});
	}

	FAutoConsoleCommandWithWorldAndArgs TestEnemyCoverCmd(
		TEXT("za.TestEnemyCover"),
		TEXT("za.TestEnemyCover <0 낮은 벽 건너편 목표|1 적 둘 같은 자리|2 목표가 벽과 같은 편> : 엄폐 자리 찾기만 (상태 머신 끔). <3 낮은 벽 교전 20초|4 내밀 때 맞음|5 탄 1발|6 측면 뚫림|7 높은 벽 끝 교전|8 플레이어가 숨었다 6초 뒤 나옴|9 플레이어가 계속 숨음|10 플레이어가 붙은 벽은 안 고름> : 상태 머신까지 켠 교전"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			AShooterCharacter* Player = GetPlayer(World);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (Player && Case == 10)
			{
				ClearSpawned(World);
				RunTargetWallCover(World, Player, !(Args.Num() > 1 && FCString::Atoi(*Args[1]) == 0));
				return;
			}
			if (Player && Case >= 3)
			{
				ClearSpawned(World);
				RunCoverCombat(World, Player, Case);
				return;
			}
			AActor* Wall = World ? FindTagged(World, TEXT("CoverTest_Low")) : nullptr;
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
			TWeakObjectPtr<AShooterCharacter> WeakP(Player);
			TWeakObjectPtr<AActor> WeakWall(Wall);
			After(0.5f, [Enemies, WeakP, WeakWall, Case]()
			{
				AShooterCharacter* P = WeakP.Get();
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
		TEXT("za.TestEnemyCombat <0 열린 곳 교전|1 순찰 중 발견|2 엄폐·장전 중 사망|3 앉은 플레이어 조준 높이>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			AShooterCharacter* Player = GetPlayer(World);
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
			// case 3: 플레이어를 앉혀 두고 적 조준선이 플레이어 자리에서 몇 cm 높이를 지나는지 본다
			// za.TestEnemyCombat 3 0 = 서서 같은 측정 (비교용)
			const bool bCrouchTest = Case == 3 && !(Args.Num() > 1 && FCString::Atoi(*Args[1]) == 0);
			if (bCrouchTest)
			{
				Player->GetMoveComp()->bDebugCrouch = true;
				Player->Crouch();
			}
			if (Case == 3)
			{
				// 적 몸의 [Shot] 로그(맞은 것)는 Verbose라 이 측정 동안만 켠다
				GEngine->Exec(World, TEXT("log LogTemp Verbose"));
				// 탄(Visibility 채널)을 막는 플레이어 몸 부품
				TArray<UPrimitiveComponent*> Prims;
				Player->GetComponents<UPrimitiveComponent>(Prims);
				for (const UPrimitiveComponent* Prim : Prims)
				{
					if (Prim->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
						continue;
					const USkeletalMeshComponent* Skel = Cast<USkeletalMeshComponent>(Prim);
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 플레이어 부품 %s(%s) 프로필=%s 충돌=%d Visibility=%d Bullet=%d 피직스에셋=%s 바디=%d"), *Prim->GetName(), *Prim->GetClass()->GetName(),
						*Prim->GetCollisionProfileName().ToString(), (int32)Prim->GetCollisionEnabled(), (int32)Prim->GetCollisionResponseToChannel(ECC_Visibility),
						(int32)Prim->GetCollisionResponseToChannel(ECC_Bullet), Skel ? *GetNameSafe(Skel->GetPhysicsAsset()) : TEXT("-"), Skel ? Skel->Bodies.Num() : -1);
				}
			}
			if (Case == 0 || Case == 2 || Case == 3)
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
			TWeakObjectPtr<AShooterCharacter> WeakP(Player);
			TSharedRef<FCombatStats> S = MakeShared<FCombatStats>();
			const float Duration = Case == 2 ? 14.f : 15.f;
			RunFrames(Duration + 0.1f, [WeakE, WeakP, S, Case, Duration](float T)
			{
				AEnemy* E = WeakE.Get();
				AShooterCharacter* P = WeakP.Get();
				if (!E || !P)
				{
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 끝 case %d: 적 사라짐 t=%.2f"), Case, T);
					return false;
				}
				// case 2·3: 발견 경합(처음 순찰이 돌아서기 전에 의심이 차는지)과 상관없이 보려는 것만 보게 살짝 맞혀 바로 교전에 넣는다
				if ((Case == 2 || Case == 3) && T > 0.3f && E->FSM->GetStateId() != EEnemyStateId::Combat && E->FSM->GetDamageCount() == 0)
					UGameplayStatics::ApplyDamage(E, 1.f, P->GetController(), P, nullptr);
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
					if (Case == 3)
					{
						FVector Eye, Dir;
						E->GetAimView(Eye, Dir);
						const FVector Want = P->GetActorLocation() + FVector(0.f, 0.f, P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() * 0.3f);
						const FRotator WantRot = (Want - Eye).Rotation();
						UE_LOG(LogTemp, Display, TEXT("[EnemyCombat]     조준 Pitch=%.1f 원하는 Pitch=%.1f Yaw 차=%.1f 조준 맞음(%.0f도)=%d 사선 열림=%d 방아쇠=%d 플레이어 앉음=%d 눈 높이=%.0f"),
							E->GetControlRotation().GetNormalized().Pitch, WantRot.Pitch, FMath::FindDeltaAngleDegrees(E->GetControlRotation().Yaw, WantRot.Yaw),
							E->Weapon->FireAimTolerance, E->Driver->IsAimSettled(E->Weapon->FireAimTolerance) ? 1 : 0, E->Weapon->HasClearShot() ? 1 : 0,
							E->Weapon->IsTriggerHeld() ? 1 : 0, P->bIsCrouched ? 1 : 0, Eye.Z - (E->GetActorLocation().Z - E->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
					}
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
					if (Case == 3)
					{
						// 눈(머리 소켓)→컨트롤 방향 선이 플레이어 수평 위치에서 지나는 높이 (플레이어 발 기준)
						FVector Eye, Dir;
						E->GetAimView(Eye, Dir);
						const FVector2D D2(Dir.X, Dir.Y);
						const FVector2D ToP(P->GetActorLocation().X - Eye.X, P->GetActorLocation().Y - Eye.Y);
						const float Along = D2.SizeSquared() > KINDA_SMALL_NUMBER ? FVector2D::DotProduct(ToP, D2) / D2.SizeSquared() : 0.f;
						const float HH = P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
						const float Foot = P->GetActorLocation().Z - HH;
						const float RayZ = Eye.Z + Dir.Z * Along - Foot;
						const float Side = FVector2D::CrossProduct(D2.GetSafeNormal(), ToP.GetSafeNormal()) * ToP.Size();
						const float AimZ = HH * 1.3f;	// UEnemyWeaponComponent::GetTargetCenter와 같은 식 (액터 위치 + 반높이 0.3)
						const float HeadZ = P->GetMesh()->GetSocketLocation(TEXT("head")).Z - Foot;
						const float PelvisZ = P->GetMesh()->GetSocketLocation(TEXT("pelvis")).Z - Foot;
						FHitResult Hit;
						FCollisionQueryParams Params(NAME_None, false, E);
						Params.AddIgnoredActor(E->GetWeaponComp()->GetCurrentWeapon());
						const bool bHit = E->GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * 5000.f, ECC_Visibility, Params);
						UE_LOG(LogTemp, Display, TEXT("[EnemyCombat]     발 t=%.2f 앉음=%d 캡슐 반높이=%.0f 조준점 높이=%.0f 조준선 높이=%.0f 옆=%.0f 머리=%.0f 골반=%.0f 눈 높이=%.0f 거리=%.0f 맞음=%s(%s)"),
							T, P->bIsCrouched ? 1 : 0, HH, AimZ, RayZ, Side, HeadZ, PelvisZ, Eye.Z - Foot, ToP.Size(),
							bHit ? *GetNameSafe(Hit.GetActor()) : TEXT("없음"), bHit ? *GetNameSafe(Hit.GetComponent()) : TEXT("-"));
					}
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
				if (Case == 3)
				{
					P->GetMoveComp()->bDebugCrouch = false;
					GEngine->Exec(P->GetWorld(), TEXT("log LogTemp Log"));
					UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] case 3 발 수=%d (맞은 것은 [Shot] %s ... 맞음= 로그)"), S->LastShots, *E->GetName());
					// 반대로: 플레이어 눈에서 적 가슴으로 탄 채널을 쏘면 적 몸(메시)에 맞나
					{
						FVector PEye, PDir;
						P->GetAimView(PEye, PDir);
						const FVector Chest = E->GetMesh()->GetSocketLocation(TEXT("spine_03"));
						FHitResult Hit;
						FCollisionQueryParams Params(NAME_None, true, P);
						Params.AddIgnoredActor(P->GetWeaponComp()->GetCurrentWeapon());
						const bool bHit = P->GetWorld()->LineTraceSingleByChannel(Hit, PEye, PEye + (Chest - PEye).GetSafeNormal() * 5000.f, ECC_Bullet, Params);
						UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] case 3 플레이어→적 가슴 탄 채널: 맞음=%s(%s) 뼈=%s"), bHit ? *GetNameSafe(Hit.GetActor()) : TEXT("없음"),
							bHit ? *GetNameSafe(Hit.GetComponent()) : TEXT("-"), *Hit.BoneName.ToString());
					}
				}
				UE_LOG(LogTemp, Display, TEXT("[EnemyCombat] 끝 case %d: 교전 진입=%.2f 방아쇠=%.2f 첫 발=%.2f(교전 뒤 %.2f) 발 수=%d 점사=%d 조준 자세 발=%d 몸-목표 최대 각도=%.0f 상태들=%s"),
					Case, S->CombatAt, S->TriggerAt, S->FirstShotAt, S->FirstShotAt >= 0.f && S->CombatAt >= 0.f ? S->FirstShotAt - S->CombatAt : -1.f,
					S->LastShots, S->Bursts, S->AimedShots, S->MaxFacingErr, *S->States);
				return false;
			});
		}));

	struct FPerfStats
	{
		int32 Frames = 0;
		double FrameMs = 0.0, GameMs = 0.0, RenderMs = 0.0, GpuMs = 0.0, MaxFrameMs = 0.0;
		// 거리 구간(가까이 <10m, 중간 <25m, 멀리)별: 적 수 합, 평가 빈도 합, LOD 합 (프레임마다 더함)
		int32 BandCount[3] = { 0, 0, 0 };
		double BandEvalRate[3] = { 0.0, 0.0, 0.0 };
		double BandLOD[3] = { 0.0, 0.0, 0.0 };
		double BandScreen[3] = { 0.0, 0.0, 0.0 };
		int32 CombatSamples = 0, EnemySamples = 0;
		bool bPoked = false;
	};

	FAutoConsoleCommandWithWorldAndArgs TestEnemyPerfCmd(
		TEXT("za.TestEnemyPerf"),
		TEXT("za.TestEnemyPerf <적 수 N> [za.EnemyAnimLOD 값 0|1] : 플레이어 주변 5~40m(모든 방향)에 N명 띄워 교전시키고 3초 뒤 10초 동안 평균 프레임·게임/렌더 스레드·GPU 시간을 [EnemyPerf]로 남긴다"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			AShooterCharacter* Player = GetPlayer(World);
			const int32 N = Args.Num() > 0 ? FMath::Max(0, FCString::Atoi(*Args[0])) : 12;
			if (!Player)
			{
				UE_LOG(LogTemp, Warning, TEXT("[EnemyPerf] PIE 플레이어 없음"));
				return;
			}
			ClearSpawned(World);
			// 두 번째 인자가 있으면 za.EnemyAnimLOD를 그 값으로 바꾸고 잰다 (PIE 한 번에 명령 하나만 넣을 수 있을 때)
			IConsoleVariable* LODVar = IConsoleManager::Get().FindConsoleVariable(TEXT("za.EnemyAnimLOD"));
			if (Args.Num() > 1 && LODVar)
				LODVar->Set(FCString::Atoi(*Args[1]), ECVF_SetByConsole);
			UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			const FVector Origin = Player->GetActorLocation();
			TArray<TWeakObjectPtr<AEnemy>> Enemies;
			for (int32 i = 0; i < N; ++i)
			{
				// 거리는 5~40m 고르게, 방향은 황금각으로 흩뿌린다 (일부는 카메라 뒤 = 화면 밖)
				const float Dist = N > 1 ? FMath::Lerp(500.f, 4000.f, float(i) / float(N - 1)) : 1500.f;
				const float Yaw = Player->GetActorRotation().Yaw + i * 137.5f;
				FVector At = Origin + FRotator(0.f, Yaw, 0.f).Vector() * Dist;
				FNavLocation OnNav;
				if (Nav && Nav->ProjectPointToNavigation(At, OnNav, FVector(500.f, 500.f, 500.f)))
					At = OnNav.Location + FVector(0.f, 0.f, 90.f);
				const FRotator Face = (Origin - At).GetSafeNormal2D().Rotation();
				if (AEnemy* E = SpawnEnemy(World, FTransform(Face, At)))
					Enemies.Add(E);
			}
			UE_LOG(LogTemp, Display, TEXT("[EnemyPerf] 시작 N=%d 띄움=%d za.EnemyAnimLOD=%d"), N, Enemies.Num(), LODVar ? LODVar->GetInt() : -1);
			TWeakObjectPtr<AShooterCharacter> WeakP(Player);
			TSharedRef<FPerfStats> S = MakeShared<FPerfStats>();
			const float Warmup = 3.f, Measure = 10.f;
			RunFrames(Warmup + Measure + 0.1f, [Enemies, WeakP, S, N, Warmup, Measure](float T)
			{
				AShooterCharacter* P = WeakP.Get();
				if (!P)
					return false;
				// 모두 교전으로 (맞은 적은 쏜 쪽을 목표로 잡는다)
				if (T > 0.3f && !S->bPoked)
				{
					S->bPoked = true;
					for (const TWeakObjectPtr<AEnemy>& W : Enemies)
						if (AEnemy* E = W.Get())
							UGameplayStatics::ApplyDamage(E, 1.f, P->GetController(), P, nullptr);
				}
				if (T < Warmup)
					return true;
				if (T >= Warmup + Measure)
				{
					const double F = FMath::Max(1, S->Frames);
					UE_LOG(LogTemp, Display, TEXT("[EnemyPerf] 끝 N=%d: 프레임 %d개 평균 프레임=%.2fms(%.0ffps) 최대=%.2fms 게임 스레드=%.2fms 렌더 스레드=%.2fms GPU=%.2fms 교전 비율=%.0f%%"),
						N, S->Frames, S->FrameMs / F, 1000.0 / FMath::Max(0.001, S->FrameMs / F), S->MaxFrameMs, S->GameMs / F, S->RenderMs / F, S->GpuMs / F,
						S->EnemySamples > 0 ? 100.0 * S->CombatSamples / S->EnemySamples : 0.0);
					static const TCHAR* BandName[3] = { TEXT("가까이(<10m)"), TEXT("중간(<25m)"), TEXT("멀리") };
					for (int32 b = 0; b < 3; ++b)
					{
						if (S->BandCount[b] == 0)
							continue;
						const double C = S->BandCount[b];
						UE_LOG(LogTemp, Display, TEXT("[EnemyPerf]   %s: 평균 적 %.1f명 평가 빈도=%.2f(1=매 프레임) LOD=%.2f 화면 크기=%.3f"),
							BandName[b], C / F, S->BandEvalRate[b] / C, S->BandLOD[b] / C, S->BandScreen[b] / C);
					}
					// 적마다 마지막 값 (거리 구간 기준값을 맞출 때 본다)
					for (const TWeakObjectPtr<AEnemy>& W : Enemies)
					{
						const AEnemy* E = W.Get();
						const USkeletalMeshComponent* M = E ? E->GetMesh() : nullptr;
						if (!M)
							continue;
						UE_LOG(LogTemp, Display, TEXT("[EnemyPerf]     %s 거리=%.0fm 화면=%d LOD=%d/%d 화면 크기=%.4f 평가 빈도=%d"),
							*E->GetName(), FVector::Dist2D(E->GetActorLocation(), P->GetActorLocation()) / 100.f, M->WasRecentlyRendered(0.1f) ? 1 : 0,
							M->GetPredictedLODLevel(), M->GetNumLODs(), M->MaxDistanceFactor,
							(M->ShouldUseUpdateRateOptimizations() && M->AnimUpdateRateParams) ? M->AnimUpdateRateParams->EvaluationRate : 1);
					}
					return false;
				}
				S->Frames++;
				const double Frame = FApp::GetDeltaTime() * 1000.0;
				S->FrameMs += Frame;
				S->MaxFrameMs = FMath::Max(S->MaxFrameMs, Frame);
				S->GameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
				S->RenderMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
				S->GpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
				for (const TWeakObjectPtr<AEnemy>& W : Enemies)
				{
					AEnemy* E = W.Get();
					if (!E || !E->GetMesh())
						continue;
					S->EnemySamples++;
					if (E->FSM && E->FSM->GetStateId() == EEnemyStateId::Combat)
						S->CombatSamples++;
					const float D = FVector::Dist2D(E->GetActorLocation(), P->GetActorLocation());
					const int32 b = D < 1000.f ? 0 : (D < 2500.f ? 1 : 2);
					const USkeletalMeshComponent* M = E->GetMesh();
					S->BandCount[b]++;
					S->BandEvalRate[b] += (M->ShouldUseUpdateRateOptimizations() && M->AnimUpdateRateParams) ? M->AnimUpdateRateParams->EvaluationRate : 1;
					S->BandLOD[b] += M->GetPredictedLODLevel();
					S->BandScreen[b] += M->MaxDistanceFactor;
				}
				return true;
			});
		}));

	FAutoConsoleCommandWithWorldAndArgs TestEnemyCmd(
		TEXT("za.TestEnemy"),
		TEXT("za.TestEnemy <0 생성 확인>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			AShooterCharacter* Player = GetPlayer(World);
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
