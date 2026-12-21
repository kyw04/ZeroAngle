// 플레이어 체력·죽음을 사람 입력 없이 확인하는 디버그 콘솔 명령. PIE 중에 쓴다. [PlayerHealth] 로그
// za.TestPlayerHealth <0 쏜 쪽 없는 피해와 회복|1 죽음(적은 쏘기를 멈춤)|2 게임 오버 화면과 다시 시작|3 적 이중 피해 없음|4 HUD 알림(오른쪽 적에게 30 피해, 화면 두 장)|5 낮은 체력 HUD(쏜 쪽 없이 80 피해, 화면 한 장)|6 죽을 때 래그돌 튐 측정(적·플레이어)>
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "Kismet/GameplayStatics.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/DamageType.h"
#include "Player/PlayerCharacter.h"
#include "AI/Enemy.h"
#include "AI/EnemyFSM.h"
#include "AI/EnemyWeaponComponent.h"
#include "Player/PlayerHealthComponent.h"
#include "Game/ZeroAngleGameMode.h"
#include "UI/GameOverWidget.h"
#include "Components/Button.h"
#include "Containers/Ticker.h"
#include "PhysicsEngine/BodySetup.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "GameFramework/PlayerController.h"

// EnemyTestCommands.cpp의 도우미
namespace EnemyTest
{
	UWorld* ResolveWorld(UWorld* World);
	APlayerCharacter* GetPlayer(UWorld* World);
	void ClearSpawned(UWorld* World);
	AEnemy* SpawnEnemy(UWorld* World, const FTransform& Where);
	void After(float Delay, TFunction<void()> Fn);
}

namespace PlayerHealthTest
{
	using namespace EnemyTest;

	void Hit(AShooterCharacter* P, float Amount, AController* Instigator, AActor* Causer)
	{
		FHitResult HitInfo;
		HitInfo.Location = P->GetActorLocation();
		UGameplayStatics::ApplyPointDamage(P, Amount, FVector::ForwardVector, HitInfo, Instigator, Causer, UDamageType::StaticClass());
	}

	void RunCase0(UWorld* World, APlayerCharacter* P)
	{
		UPlayerHealthComponent* H = P->GetPlayerHealthComp();
		TSharedRef<int32> Hits = MakeShared<int32>(0);
		TSharedRef<int32> NoSource = MakeShared<int32>(0);
		const FDelegateHandle Handle = P->OnBodyHit.AddLambda([Hits, NoSource](float, AActor* Source, FVector)
		{
			++*Hits;
			if (!Source)
				++*NoSource;
		});
		for (int32 i = 0; i < 3; ++i)
			Hit(P, 30.f, nullptr, nullptr);
		const float After3 = H ? H->GetHealth() : -1.f;
		TWeakObjectPtr<APlayerCharacter> WeakP(P);
		After(9.f, [WeakP, Hits, NoSource, After3, Handle]()
		{
			APlayerCharacter* P2 = WeakP.Get();
			if (!P2)
				return;
			P2->OnBodyHit.Remove(Handle);
			const float Later = P2->GetHealthComp() ? P2->GetHealthComp()->GetHealth() : -1.f;
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 0: 피해 뒤=%.0f 맞음알림=%d 쏜쪽없음=%d 9초 뒤=%.0f"), After3, *Hits, *NoSource, Later);
		});
	}

	void RunCase1(UWorld* World, APlayerCharacter* P)
	{
		const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
		AEnemy* E = SpawnEnemy(World, FTransform((-Fwd).Rotation(), P->GetActorLocation() + Fwd * 600.f));
		if (!E)
		{
			UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] 적을 못 띄움"));
			return;
		}
		TWeakObjectPtr<APlayerCharacter> WeakP(P);
		TWeakObjectPtr<AEnemy> WeakE(E);
		// 교전에 들어가게 플레이어가 먼저 1 피해를 준다
		After(0.3f, [WeakP, WeakE]()
		{
			if (WeakP.IsValid() && WeakE.IsValid())
				UGameplayStatics::ApplyDamage(WeakE.Get(), 1.f, WeakP->GetController(), WeakP.Get(), nullptr);
		});
		After(1.5f, [WeakP, WeakE]()
		{
			APlayerCharacter* P2 = WeakP.Get();
			AEnemy* E2 = WeakE.Get();
			if (!P2 || !E2)
				return;
			TSharedRef<int32> Deaths = MakeShared<int32>(0);
			P2->OnBodyDied.AddLambda([Deaths](AShooterCharacter*) { ++*Deaths; });
			// 같은 프레임에 3발: 죽음 처리는 한 번만
			Hit(P2, 100.f, E2->GetController(), E2);
			Hit(P2, 100.f, E2->GetController(), E2);
			Hit(P2, 100.f, E2->GetController(), E2);
			const int32 ShotsAtDeath = E2->Weapon->GetShotCount();
			const FString State = UEnum::GetValueAsString(E2->FSM->GetStateId());
			After(2.f, [WeakP, WeakE, Deaths, ShotsAtDeath, State]()
			{
				APlayerCharacter* P3 = WeakP.Get();
				AEnemy* E3 = WeakE.Get();
				if (!P3 || !E3)
					return;
				const USkeletalMeshComponent* Body = P3->GetMesh();
				UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 1: 죽음알림=%d 죽음=%d 래그돌=%d 캡슐충돌=%d 죽은뒤적발=%d (죽을 때 적 상태=%s 지금=%s)"),
					*Deaths, P3->IsBodyDead() ? 1 : 0, Body && Body->IsSimulatingPhysics() ? 1 : 0,
					(int32)P3->GetCapsuleComponent()->GetCollisionEnabled(), E3->Weapon->GetShotCount() - ShotsAtDeath,
					*State, *UEnum::GetValueAsString(E3->FSM->GetStateId()));
			});
		});
	}

	void RunCase2(UWorld* World, APlayerCharacter* P)
	{
		Hit(P, 100.f, nullptr, nullptr);
		TWeakObjectPtr<UWorld> WeakWorld(World);
		After(2.f, [WeakWorld]()
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
				return;
			TArray<UUserWidget*> Found;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(W, Found, UGameOverWidget::StaticClass(), true);
			const APlayerController* PC = W->GetFirstPlayerController();
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 2: 위젯=%d 커서=%d"), Found.Num(), PC && PC->bShowMouseCursor ? 1 : 0);
			// 실제 [다시 시작] 버튼의 클릭 알림을 보낸다 (버튼 → 위젯 → 게임 규칙 → 맵 다시 불러오기까지 확인)
			UGameOverWidget* GOW = Found.Num() > 0 ? Cast<UGameOverWidget>(Found[0]) : nullptr;
			UButton* Button = GOW ? Cast<UButton>(GOW->GetFocusTarget()) : nullptr;
			if (Button)
			{
				UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 다시 시작 버튼 누름"));
				Button->OnClicked.Broadcast();
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] 다시 시작 버튼을 못 찾음 (GameMode=%s)"), *GetNameSafe(W->GetAuthGameMode()));
			}
		});
	}

	void Shot(UWorld* World, const TCHAR* Label)
	{
		if (APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
		{
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 화면 %s"), Label);
			PC->ConsoleCommand(TEXT("shot showui"));
		}
	}

	// HUD 알림 화면 확인: 카메라 오른쪽 6m 적이 쏜 것으로 30 피해. 이후 적 탄은 막는다(화면이 바뀌지 않게).
	void RunCase4(UWorld* World, APlayerCharacter* P)
	{
		const FVector Right = FRotator(0.f, P->GetControlRotation().Yaw, 0.f).RotateVector(FVector::RightVector);
		AEnemy* E = SpawnEnemy(World, FTransform((-Right).Rotation(), P->GetActorLocation() + Right * 600.f));
		if (!E)
		{
			UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] 적을 못 띄움"));
			return;
		}
		TSharedRef<int32> WithSource = MakeShared<int32>(0);
		const FDelegateHandle Handle = P->OnBodyHit.AddLambda([WithSource](float, AActor* Source, FVector) { if (Source) ++*WithSource; });
		Hit(P, 30.f, E->GetController(), E);
		P->OnBodyHit.Remove(Handle);
		P->SetCanBeDamaged(false);
		const float Health = P->GetHealthComp() ? P->GetHealthComp()->GetHealth() : -1.f;
		UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] case 4 피해 뒤=%.0f 쏜쪽있음=%d"), Health, *WithSource);
		TWeakObjectPtr<UWorld> WeakWorld(World);
		After(0.2f, [WeakWorld]() { Shot(WeakWorld.Get(), TEXT("0.2초")); });
		After(1.2f, [WeakWorld]()
		{
			Shot(WeakWorld.Get(), TEXT("1.2초"));
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 4"));
		});
	}

	// 낮은 체력 화면: 쏜 쪽 없이 80 피해 → 체력 20, 방향 표시 없음. 2초 뒤(꼬리 끝, 번쩍임 끝) 한 장.
	void RunCase5(UWorld* World, APlayerCharacter* P)
	{
		Hit(P, 80.f, nullptr, nullptr);
		P->SetCanBeDamaged(false);
		UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] case 5 피해 뒤=%.0f"), P->GetHealthComp() ? P->GetHealthComp()->GetHealth() : -1.f);
		TWeakObjectPtr<UWorld> WeakWorld(World);
		After(2.f, [WeakWorld]()
		{
			Shot(WeakWorld.Get(), TEXT("2초"));
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 5"));
		});
	}

	// 래그돌 튐 측정: 몸의 모든 뼈 중 가장 빠른 속도, 골반이 처음보다 가장 높이 뜬 높이, 3초 뒤 골반 수평 이동
	struct FRagdollProbe
	{
		TWeakObjectPtr<AShooterCharacter> Body;
		FString Label;
		FVector PelvisStart = FVector::ZeroVector;
		float MaxSpeed = 0.f;
		FName MaxSpeedBone;
		float MaxSpeedAt = 0.f;
		float MaxRise = 0.f;
		float MaxHoriz = 0.f;
		float Time = 0.f;
	};

	void ProbeRagdoll(AShooterCharacter* Body, const FString& Label)
	{
		TSharedRef<FRagdollProbe> R = MakeShared<FRagdollProbe>();
		R->Body = Body;
		R->Label = Label;
		R->PelvisStart = Body->GetMesh()->GetBoneLocation(TEXT("pelvis"));
		const float AnimSpeed = Body->GetVelocity().Size();
		UE_LOG(LogTemp, Display, TEXT("[Ragdoll] %s 시작: 몸 속도=%.0f 골반=(%.0f,%.0f,%.0f) 바디수=%d"), *Label, AnimSpeed,
			R->PelvisStart.X, R->PelvisStart.Y, R->PelvisStart.Z, Body->GetMesh()->Bodies.Num());
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([R](float Dt)
		{
			AShooterCharacter* B = R->Body.Get();
			if (!B)
				return false;
			R->Time += Dt;
			USkeletalMeshComponent* M = B->GetMesh();
			for (const FBodyInstance* BI : M->Bodies)
			{
				if (!BI || !BI->IsValidBodyInstance())
					continue;
				const float S = BI->GetUnrealWorldVelocity().Size();
				if (S > R->MaxSpeed)
				{
					R->MaxSpeed = S;
					R->MaxSpeedAt = R->Time;
					R->MaxSpeedBone = BI->BodySetup.IsValid() ? BI->BodySetup->BoneName : NAME_None;
				}
			}
			const FVector Pel = M->GetBoneLocation(TEXT("pelvis"));
			R->MaxRise = FMath::Max(R->MaxRise, Pel.Z - R->PelvisStart.Z);
			R->MaxHoriz = FMath::Max(R->MaxHoriz, FVector::Dist2D(Pel, R->PelvisStart));
			if (R->Time < 3.f)
				return true;
			UE_LOG(LogTemp, Display, TEXT("[Ragdoll] 끝 %s: 뼈 최대 속도=%.0f(%s, t=%.2f) 골반 최대 상승=%.0f 골반 최대 수평 이동=%.0f 3초 뒤 수평=%.0f"),
				*R->Label, R->MaxSpeed, *R->MaxSpeedBone.ToString(), R->MaxSpeedAt, R->MaxRise, R->MaxHoriz, FVector::Dist2D(Pel, R->PelvisStart));
			return false;
		}));
	}

	// 적은 앞 6m에서 플레이어가 쏜 것으로 몸통에 큰 피해, 플레이어는 쏜 쪽 없이 큰 피해로 동시에 쓰러뜨려 잰다
	void RunCase6(UWorld* World, APlayerCharacter* P)
	{
		const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
		AEnemy* E = SpawnEnemy(World, FTransform((-Fwd).Rotation(), P->GetActorLocation() + Fwd * 600.f));
		TWeakObjectPtr<APlayerCharacter> WeakP(P);
		TWeakObjectPtr<AEnemy> WeakE(E);
		After(1.0f, [WeakP, WeakE]()
		{
			if (AEnemy* E2 = WeakE.Get())
			{
				ProbeRagdoll(E2, TEXT("적"));
				if (APlayerCharacter* P2 = WeakP.Get())
					Hit(E2, 1000.f, P2->GetController(), P2);
			}
			if (APlayerCharacter* P2 = WeakP.Get())
			{
				ProbeRagdoll(P2, TEXT("플레이어"));
				Hit(P2, 1000.f, nullptr, nullptr);
			}
		});
	}

	void RunCase3(UWorld* World, APlayerCharacter* P)
	{
		const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
		AEnemy* E = SpawnEnemy(World, FTransform((-Fwd).Rotation(), P->GetActorLocation() + Fwd * 600.f));
		if (!E)
			return;
		TWeakObjectPtr<APlayerCharacter> WeakP(P);
		TWeakObjectPtr<AEnemy> WeakE(E);
		After(0.3f, [WeakP, WeakE]()
		{
			APlayerCharacter* P2 = WeakP.Get();
			AEnemy* E2 = WeakE.Get();
			if (!P2 || !E2)
				return;
			const float Before = E2->GetHealthComp()->GetHealth();
			FHitResult HitInfo;
			HitInfo.Location = E2->GetActorLocation();
			UGameplayStatics::ApplyPointDamage(E2, 10.f, FVector::ForwardVector, HitInfo, P2->GetController(), P2, UDamageType::StaticClass());
			const float After = E2->GetHealthComp()->GetHealth();
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 3: PlayerHealth부품=%d 적체력 감소=%.0f"),
				E2->FindComponentByClass<UPlayerHealthComponent>() ? 1 : 0, Before - After);
		});
	}

	FAutoConsoleCommandWithWorldAndArgs TestPlayerHealthCmd(
		TEXT("za.TestPlayerHealth"),
		TEXT("za.TestPlayerHealth <0 쏜 쪽 없는 피해와 회복|1 죽음|2 게임 오버와 다시 시작|3 적 이중 피해 없음|4 HUD 알림|5 낮은 체력 HUD|6 래그돌 튐 측정>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			APlayerCharacter* P = GetPlayer(World);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!P)
			{
				UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] PIE 플레이어 없음"));
				return;
			}
			P->SetCanBeDamaged(true);	// GetPlayer는 적 테스트용으로 무적을 켠다
			ClearSpawned(World);
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 시작 case %d"), Case);
			switch (Case)
			{
			case 0: RunCase0(World, P); break;
			case 1: RunCase1(World, P); break;
			case 2: RunCase2(World, P); break;
			case 3: RunCase3(World, P); break;
			case 4: RunCase4(World, P); break;
			case 5: RunCase5(World, P); break;
			case 6: RunCase6(World, P); break;
			default: UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] 모르는 case %d"), Case); break;
			}
		}));
}
