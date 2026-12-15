// 적(AI 몸)을 사람 입력 없이 확인하는 디버그 콘솔 명령. PIE 중에 쓴다.
// za.TestEnemy <0 생성 확인> : 플레이어 앞 6m에 BP_Enemy를 띄우고 몸 구성(애님·무기·컨트롤러·카메라)을 [EnemyTest] 로그로 남긴다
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
