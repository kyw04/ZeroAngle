// 엄폐를 사람 입력 없이 재현하는 디버그 콘솔 명령. 테스트맵에 태그 붙은 엄폐물(CoverTest_*)이 있어야 한다.
// 엄폐물 앞면은 -X 쪽을 향하게 둔다. 플레이어를 앞면 앞으로 옮긴 뒤 카메라를 +X로 두고 입력을 흘려 보낸다.
// za.TestCover <0 low|1 high|2 box|3 step|4 parallel> : 붙기·벽 따라 이동·끝 멈춤·떠나기·모서리 돌기, [Cover] 로그
// za.TestCoverPeek <0 low|1 high-edge|2 high-mid>     : 붙은 뒤 숨은 채 좌클릭, 표적을 보고 조준·발사, [CoverPeek] 로그
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "TPSPlayer.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "PlayerCoverComponent.h"
#include "Weapon.h"

namespace
{
	UWorld* CoverResolveWorld(UWorld* World)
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

	AActor* FindTagged(UWorld* World, FName Tag)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->ActorHasTag(Tag))
				return *It;
		}
		return nullptr;
	}

	float ShoulderOffsetOf(ATPSPlayer* P);

	struct FCoverPhase
	{
		float Duration = 0.f;
		FVector2D Input = FVector2D::ZeroVector;	// 카메라 기준 (X 앞, Y 오른쪽)
		TFunction<void(ATPSPlayer*)> OnStart;
	};

	struct FCoverRun
	{
		TArray<FCoverPhase> Phases;
		int32 Phase = -1;
		float PhaseTime = 0.f;
		float Total = 0.f;
		FVector LastPos = FVector::ZeroVector;
		bool bWasInCover = false;
		float AttachAt = -1.f;
		int32 CoverDrops = 0;
		float MaxStepInCover = 0.f;
		int32 Frame = 0;
		FString Tag;
	};

	// 엄폐물 앞(-X쪽)에 플레이어를 세운다. OffsetY는 엄폐물 Y 중심에서의 거리, Gap은 앞면에서 캡슐 중심까지.
	bool PlaceInFront(ATPSPlayer* Player, AActor* Cover, float OffsetY, float Gap, float OffsetYFromMin = -1.f)
	{
		FVector Origin, Extent;
		Cover->GetActorBounds(true, Origin, Extent);
		const float Y = OffsetYFromMin >= 0.f ? Origin.Y - Extent.Y + OffsetYFromMin : Origin.Y + OffsetY;
		const float HalfHeight = Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Pos(Origin.X - Extent.X - Gap, Y, Origin.Z - Extent.Z + HalfHeight + 2.f);
		if (UPlayerCoverComponent* CoverComp = Player->GetCoverComp())
			CoverComp->LeaveCover();
		Player->UnCrouch();
		Player->TeleportTo(Pos, FRotator::ZeroRotator);
		Player->GetCharacterMovement()->StopMovementImmediately();
		if (AController* PC = Player->GetController())
			PC->SetControlRotation(FRotator::ZeroRotator);
		return true;
	}

	void RunCoverPhases(ATPSPlayer* Player, TSharedRef<FCoverRun> Run, const TCHAR* LogTag)
	{
		UPlayerMoveComponent* Move = Player->GetMoveComp();
		Move->bDebugDrive = true;
		Move->DebugGait = EGait::Run;
		Move->bDebugCrouch = false;
		Move->DebugMoveInput = FVector2D::ZeroVector;
		Run->LastPos = Player->GetActorLocation();
		const FString Tag = LogTag;

		TWeakObjectPtr<ATPSPlayer> WeakPlayer(Player);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Run, Tag](float Dt)
		{
			ATPSPlayer* P = WeakPlayer.Get();
			if (!P)
				return false;
			UPlayerMoveComponent* M = P->GetMoveComp();
			UPlayerCoverComponent* C = P->GetCoverComp();

			Run->Total += Dt;
			Run->PhaseTime += Dt;
			if (Run->Phase < 0 || Run->PhaseTime >= Run->Phases[Run->Phase].Duration)
			{
				++Run->Phase;
				Run->PhaseTime = 0.f;
				if (!Run->Phases.IsValidIndex(Run->Phase))
				{
					M->DebugMoveInput = FVector2D::ZeroVector;
					M->bDebugDrive = false;
					UE_LOG(LogTemp, Display, TEXT("[%s] 끝 %s: 붙은 시각=%.2f 엄폐 끊김=%d 엄폐 중 최대 프레임 이동=%.1fcm 마지막 InCover=%d"),
						*Tag, *Run->Tag, Run->AttachAt, Run->CoverDrops, Run->MaxStepInCover, C->IsInCover() ? 1 : 0);
					return false;
				}
				const FCoverPhase& Ph = Run->Phases[Run->Phase];
				M->DebugMoveInput = Ph.Input;
				if (Ph.OnStart)
					Ph.OnStart(P);
				UE_LOG(LogTemp, Display, TEXT("[%s] 단계 %d 시작 t=%.2f 입력=(%.1f,%.1f)"), *Tag, Run->Phase, Run->Total, Ph.Input.X, Ph.Input.Y);
			}

			const FVector Pos = P->GetActorLocation();
			const float Step = FVector::Dist2D(Pos, Run->LastPos);
			Run->LastPos = Pos;
			const bool bIn = C->IsInCover();
			if (bIn && Run->AttachAt < 0.f)
				Run->AttachAt = Run->Total;
			if (Run->bWasInCover && !bIn)
				++Run->CoverDrops;
			Run->bWasInCover = bIn;
			if (bIn)
				Run->MaxStepInCover = FMath::Max(Run->MaxStepInCover, Step);

			if ((Run->Frame++ % 3) == 0 || Step > 5.f)
			{
				const FCoverInfo& I = C->GetCoverInfo();
				UE_LOG(LogTemp, Display, TEXT("[%s] t=%.2f ph=%d In=%d H=%s Edge L%d R%d Corner L%d R%d Face=%s Peek=%d Crouch=%d Blend=%d Pos=(%.0f,%.0f,%.0f) Spd=%.0f Step=%.1f Yaw=%.0f N=(%.2f,%.2f) Aim=%s Shoulder=%.0f"),
					*Tag, Run->Total, Run->Phase, bIn ? 1 : 0, *UEnum::GetDisplayValueAsText(I.Height).ToString(),
					I.bAtLeftEdge, I.bAtRightEdge, I.bLeftCorner, I.bRightCorner,
					C->GetFacingSide() == ECoverSide::Left ? TEXT("L") : TEXT("R"), C->IsPeeking() ? 1 : 0, P->bIsCrouched ? 1 : 0, C->IsBlending() ? 1 : 0,
					Pos.X, Pos.Y, Pos.Z, P->GetVelocity().Size2D(), Step, P->GetActorRotation().Yaw, I.WallNormal.X, I.WallNormal.Y,
					P->GetWeaponComp() ? *UEnum::GetValueAsString(P->GetWeaponComp()->GetAimState()) : TEXT("-"),
					ShoulderOffsetOf(P));
			}
			return true;
		}));
	}

	// 스프링암 축이 카메라 오른쪽으로 얼마나 나가 있는지(cm). +면 오른쪽 어깨, -면 왼쪽 어깨.
	float ShoulderOffsetOf(ATPSPlayer* P)
	{
		const FVector CamRight = FRotationMatrix(FRotator(0.f, P->GetControlRotation().Yaw, 0.f)).GetUnitAxis(EAxis::Y);
		return FVector::DotProduct(P->GetSpringArm()->GetComponentLocation() - P->GetActorLocation(), CamRight);
	}

	void LogAmmo(ATPSPlayer* P, const TCHAR* What)
	{
		const AWeapon* W = P->GetWeaponComp() ? P->GetWeaponComp()->GetCurrentWeapon() : nullptr;
		UE_LOG(LogTemp, Display, TEXT("[CoverPeek] %s 탄=%d 조준=%s 내밀기=%d InCover=%d"), What, W ? W->AmmoInMag : -1,
			*UEnum::GetValueAsString(P->GetWeaponComp()->GetAimState()), P->GetCoverComp()->IsPeeking() ? 1 : 0, P->GetCoverComp()->IsInCover() ? 1 : 0);
	}

	void LookAtTarget(ATPSPlayer* P, FName TargetTag)
	{
		AActor* Target = FindTagged(P->GetWorld(), TargetTag);
		AController* PC = P->GetController();
		if (!Target || !PC)
		{
			UE_LOG(LogTemp, Warning, TEXT("[CoverPeek] 표적 %s 없음"), *TargetTag.ToString());
			return;
		}
		FVector Origin, Extent;
		Target->GetActorBounds(true, Origin, Extent);
		const FVector From = P->GetCamera()->GetComponentLocation();
		PC->SetControlRotation((Origin - From).Rotation());
	}

	FAutoConsoleCommandWithWorldAndArgs TestCoverCmd(
		TEXT("za.TestCover"),
		TEXT("za.TestCover <0 low|1 high|2 box|3 step|4 parallel>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = CoverResolveWorld(InWorld);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ATPSPlayer* Player = PC ? Cast<ATPSPlayer>(PC->GetPawn()) : nullptr;
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			static const TCHAR* Tags[] = { TEXT("CoverTest_Low"), TEXT("CoverTest_High"), TEXT("CoverTest_Box"), TEXT("CoverTest_Step"), TEXT("CoverTest_Low") };
			if (!Player || Case < 0 || Case > 4)
			{
				UE_LOG(LogTemp, Warning, TEXT("[Cover] PIE 플레이어 없음 또는 잘못된 번호"));
				return;
			}
			AActor* Cover = FindTagged(World, Tags[Case]);
			if (!Cover)
			{
				UE_LOG(LogTemp, Warning, TEXT("[Cover] 태그 %s 엄폐물 없음"), Tags[Case]);
				return;
			}

			TSharedRef<FCoverRun> Run = MakeShared<FCoverRun>();
			Run->Tag = FString::Printf(TEXT("case %d (%s)"), Case, Tags[Case]);
			switch (Case)
			{
			case 0:
			case 1:
				PlaceInFront(Player, Cover, 0.f, 150.f);
				Run->Phases = {
					{ 1.2f, FVector2D(1, 0) },	// 벽으로 걸어가 붙기
					{ 0.5f, FVector2D(0, 0) },
					{ 3.0f, FVector2D(0, 1) },	// 오른쪽 끝까지
					{ 0.5f, FVector2D(0, 0) },
					{ 5.0f, FVector2D(0, -1) },	// 왼쪽 끝까지
					{ 0.5f, FVector2D(0, 0) },
					{ 1.0f, FVector2D(-1, 0) },	// 벽에서 떨어지기
					{ 0.5f, FVector2D(0, 0) },
				};
				break;
			case 2:
				PlaceInFront(Player, Cover, 0.f, 150.f);
				Run->Phases = {
					{ 1.2f, FVector2D(1, 0) },
					{ 0.3f, FVector2D(0, 0) },
					{ 14.0f, FVector2D(0, 1) },	// 같은 키를 계속 눌러 상자를 돈다
					{ 0.5f, FVector2D(0, 0) },
				};
				break;
			case 3:
				// 높은 구간 앞에서 붙어 낮은 구간 쪽(+Y)으로 간다
				PlaceInFront(Player, Cover, 0.f, 150.f, 80.f);
				Run->Phases = {
					{ 1.2f, FVector2D(1, 0) },
					{ 0.3f, FVector2D(0, 0) },
					{ 6.0f, FVector2D(0, 1) },
					{ 0.5f, FVector2D(0, 0) },
				};
				break;
			case 4:
				// 낮은 벽 옆(캡슐 표면에서 약 25cm)을 나란히 지나간다: 붙으면 안 된다
				PlaceInFront(Player, Cover, 0.f, 60.f, 0.f);
				Player->TeleportTo(Player->GetActorLocation() - FVector(0, 150, 0), FRotator::ZeroRotator);
				Run->Phases = {
					{ 4.0f, FVector2D(0, 1) },
					{ 0.3f, FVector2D(0, 0) },
				};
				break;
			}
			RunCoverPhases(Player, Run, TEXT("Cover"));
		}));

	FAutoConsoleCommandWithWorldAndArgs TestCoverPeekCmd(
		TEXT("za.TestCoverPeek"),
		TEXT("za.TestCoverPeek <0 low|1 high-edge|2 high-mid|3 high-edge ADS 후 벽에서 떨어지기>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = CoverResolveWorld(InWorld);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			ATPSPlayer* Player = PC ? Cast<ATPSPlayer>(PC->GetPawn()) : nullptr;
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Player || Case < 0 || Case > 3)
			{
				UE_LOG(LogTemp, Warning, TEXT("[CoverPeek] PIE 플레이어 없음 또는 잘못된 번호"));
				return;
			}
			const FName CoverTag = Case == 0 ? FName(TEXT("CoverTest_Low")) : FName(TEXT("CoverTest_High"));
			const FName TargetTag = Case == 0 ? FName(TEXT("CoverTest_Target_Low")) : FName(TEXT("CoverTest_Target_High"));
			AActor* Cover = FindTagged(World, CoverTag);
			if (!Cover)
			{
				UE_LOG(LogTemp, Warning, TEXT("[CoverPeek] 엄폐물 없음"));
				return;
			}
			if (AWeapon* W = Player->GetWeaponComp()->GetCurrentWeapon())
				W->AmmoInMag = FMath::Max(W->AmmoInMag, 5);

			PlaceInFront(Player, Cover, 0.f, 150.f);
			TSharedRef<FCoverRun> Run = MakeShared<FCoverRun>();
			Run->Tag = FString::Printf(TEXT("peek %d"), Case);
			Run->Phases.Add({ 1.2f, FVector2D(1, 0) });
			Run->Phases.Add({ 0.4f, FVector2D(0, 0), [](ATPSPlayer* P)
			{
				LogAmmo(P, TEXT("숨은 채 좌클릭 전"));
				P->GetWeaponComp()->StartFire();
				P->GetWeaponComp()->StopFire();
				LogAmmo(P, TEXT("숨은 채 좌클릭 후"));
			} });
			if (Case == 1 || Case == 3)
				Run->Phases.Add({ 3.0f, FVector2D(0, 1) });	// 오른쪽 끝까지
			if (Case == 3)
			{
				// 우클릭 탭(정조준)으로 내민 뒤 벽에서 떨어진다: 엄폐는 풀리고 정조준은 유지, 내밀기 자리로 되돌아가지 않아야 한다
				Run->Phases.Add({ 0.1f, FVector2D(0, 0), [TargetTag](ATPSPlayer* P)
				{
					LookAtTarget(P, TargetTag);
					P->GetWeaponComp()->PressAim();
				} });
				Run->Phases.Add({ 0.6f, FVector2D(0, 0), [](ATPSPlayer* P)
				{
					P->GetWeaponComp()->ReleaseAim();
					LogAmmo(P, TEXT("탭 뒤"));
				} });
				Run->Phases.Add({ 1.0f, FVector2D(-1, 0), [](ATPSPlayer* P) { LogAmmo(P, TEXT("떨어지기 시작")); } });
				Run->Phases.Add({ 0.3f, FVector2D(0, 0), [](ATPSPlayer* P) { LogAmmo(P, TEXT("떨어진 뒤")); } });
				Run->Phases.Add({ 0.1f, FVector2D(0, 0), [](ATPSPlayer* P)
				{
					LogAmmo(P, TEXT("끝"));
					P->GetWeaponComp()->SetAimState(EAimState::None);
				} });
				RunCoverPhases(Player, Run, TEXT("CoverPeek"));
				return;
			}
			Run->Phases.Add({ 0.6f, FVector2D(0, 0), [TargetTag](ATPSPlayer* P)
			{
				LookAtTarget(P, TargetTag);
				P->GetWeaponComp()->PressAim();
				LogAmmo(P, TEXT("우클릭 누름"));
			} });
			Run->Phases.Add({ 0.4f, FVector2D(0, 0), [TargetTag](ATPSPlayer* P)
			{
				LookAtTarget(P, TargetTag);
				LogAmmo(P, TEXT("발사 전"));
				P->GetWeaponComp()->StartFire();
				P->GetWeaponComp()->StopFire();
				LogAmmo(P, TEXT("발사 후 (맞은 액터는 [Shot] 로그)"));
			} });
			Run->Phases.Add({ 0.8f, FVector2D(0, 0), [](ATPSPlayer* P)
			{
				P->GetWeaponComp()->ReleaseAim();
				LogAmmo(P, TEXT("우클릭 뗌"));
			} });
			Run->Phases.Add({ 0.1f, FVector2D(0, 0), [](ATPSPlayer* P)
			{
				LogAmmo(P, TEXT("끝"));
			} });
			RunCoverPhases(Player, Run, TEXT("CoverPeek"));
		}));
}
