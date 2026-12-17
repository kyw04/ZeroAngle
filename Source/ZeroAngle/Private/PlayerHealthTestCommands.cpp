// 플레이어 체력·죽음을 사람 입력 없이 확인하는 디버그 콘솔 명령. PIE 중에 쓴다. [PlayerHealth] 로그
// za.TestPlayerHealth <0 쏜 쪽 없는 피해와 회복|1 죽음(적은 쏘기를 멈춤)|2 게임 오버 화면과 다시 시작|3 적 이중 피해 없음>
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "Engine/DamageEvents.h"
#include "Kismet/GameplayStatics.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/DamageType.h"
#include "TPSPlayer.h"
#include "Enemy.h"
#include "EnemyFSM.h"
#include "EnemyWeaponComponent.h"
#include "EnemyHealthComponent.h"
#include "PlayerHealthComponent.h"
#include "ZeroAngleGameMode.h"
#include "GameOverWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "GameFramework/PlayerController.h"

// EnemyTestCommands.cpp의 도우미
namespace EnemyTest
{
	UWorld* ResolveWorld(UWorld* World);
	ATPSPlayer* GetPlayer(UWorld* World);
	void ClearSpawned(UWorld* World);
	AEnemy* SpawnEnemy(UWorld* World, const FTransform& Where);
	void After(float Delay, TFunction<void()> Fn);
}

namespace PlayerHealthTest
{
	using namespace EnemyTest;

	void Hit(ATPSPlayer* P, float Amount, AController* Instigator, AActor* Causer)
	{
		FHitResult HitInfo;
		HitInfo.Location = P->GetActorLocation();
		UGameplayStatics::ApplyPointDamage(P, Amount, FVector::ForwardVector, HitInfo, Instigator, Causer, UDamageType::StaticClass());
	}

	void RunCase0(UWorld* World, ATPSPlayer* P)
	{
		UPlayerHealthComponent* H = P->GetHealthComp();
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
		TWeakObjectPtr<ATPSPlayer> WeakP(P);
		After(9.f, [WeakP, Hits, NoSource, After3, Handle]()
		{
			ATPSPlayer* P2 = WeakP.Get();
			if (!P2)
				return;
			P2->OnBodyHit.Remove(Handle);
			const float Later = P2->GetHealthComp() ? P2->GetHealthComp()->GetHealth() : -1.f;
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 0: 피해 뒤=%.0f 맞음알림=%d 쏜쪽없음=%d 9초 뒤=%.0f"), After3, *Hits, *NoSource, Later);
		});
	}

	void RunCase1(UWorld* World, ATPSPlayer* P)
	{
		const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
		AEnemy* E = SpawnEnemy(World, FTransform((-Fwd).Rotation(), P->GetActorLocation() + Fwd * 600.f));
		if (!E)
		{
			UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] 적을 못 띄움"));
			return;
		}
		TWeakObjectPtr<ATPSPlayer> WeakP(P);
		TWeakObjectPtr<AEnemy> WeakE(E);
		// 교전에 들어가게 플레이어가 먼저 1 피해를 준다
		After(0.3f, [WeakP, WeakE]()
		{
			if (WeakP.IsValid() && WeakE.IsValid())
				UGameplayStatics::ApplyDamage(WeakE.Get(), 1.f, WeakP->GetController(), WeakP.Get(), nullptr);
		});
		After(1.5f, [WeakP, WeakE]()
		{
			ATPSPlayer* P2 = WeakP.Get();
			AEnemy* E2 = WeakE.Get();
			if (!P2 || !E2)
				return;
			TSharedRef<int32> Deaths = MakeShared<int32>(0);
			P2->OnBodyDied.AddLambda([Deaths](ATPSPlayer*) { ++*Deaths; });
			// 같은 프레임에 3발: 죽음 처리는 한 번만
			Hit(P2, 100.f, E2->GetController(), E2);
			Hit(P2, 100.f, E2->GetController(), E2);
			Hit(P2, 100.f, E2->GetController(), E2);
			const int32 ShotsAtDeath = E2->Weapon->GetShotCount();
			const FString State = UEnum::GetValueAsString(E2->FSM->GetStateId());
			After(2.f, [WeakP, WeakE, Deaths, ShotsAtDeath, State]()
			{
				ATPSPlayer* P3 = WeakP.Get();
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

	void RunCase2(UWorld* World, ATPSPlayer* P)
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
			if (AZeroAngleGameMode* GM = W->GetAuthGameMode<AZeroAngleGameMode>())
			{
				UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 다시 시작 요청"));
				GM->RestartLevel();
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] GameMode가 AZeroAngleGameMode가 아님: %s"), *GetNameSafe(W->GetAuthGameMode()));
			}
		});
	}

	void RunCase3(UWorld* World, ATPSPlayer* P)
	{
		const FVector Fwd = P->GetActorForwardVector().GetSafeNormal2D();
		AEnemy* E = SpawnEnemy(World, FTransform((-Fwd).Rotation(), P->GetActorLocation() + Fwd * 600.f));
		if (!E)
			return;
		TWeakObjectPtr<ATPSPlayer> WeakP(P);
		TWeakObjectPtr<AEnemy> WeakE(E);
		After(0.3f, [WeakP, WeakE]()
		{
			ATPSPlayer* P2 = WeakP.Get();
			AEnemy* E2 = WeakE.Get();
			if (!P2 || !E2)
				return;
			const float Before = E2->Health->GetHealthRatio() * E2->Health->MaxHealth;
			FHitResult HitInfo;
			HitInfo.Location = E2->GetActorLocation();
			UGameplayStatics::ApplyPointDamage(E2, 10.f, FVector::ForwardVector, HitInfo, P2->GetController(), P2, UDamageType::StaticClass());
			const float After = E2->Health->GetHealthRatio() * E2->Health->MaxHealth;
			UE_LOG(LogTemp, Display, TEXT("[PlayerHealth] 끝 case 3: PlayerHealth부품=%d 적체력 감소=%.0f"),
				E2->FindComponentByClass<UPlayerHealthComponent>() ? 1 : 0, Before - After);
		});
	}

	FAutoConsoleCommandWithWorldAndArgs TestPlayerHealthCmd(
		TEXT("za.TestPlayerHealth"),
		TEXT("za.TestPlayerHealth <0 쏜 쪽 없는 피해와 회복|1 죽음|2 게임 오버와 다시 시작|3 적 이중 피해 없음>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = ResolveWorld(InWorld);
			ATPSPlayer* P = GetPlayer(World);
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
			default: UE_LOG(LogTemp, Warning, TEXT("[PlayerHealth] 모르는 case %d"), Case); break;
			}
		}));
}
