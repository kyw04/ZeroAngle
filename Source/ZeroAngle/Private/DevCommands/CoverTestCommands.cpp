// 엄폐를 사람 입력 없이 재현하는 디버그 콘솔 명령. 테스트맵에 태그 붙은 엄폐물(CoverTest_*)이 있어야 한다.
// 엄폐물 앞면은 -X 쪽을 향하게 둔다. 플레이어를 앞면 앞으로 옮긴 뒤 카메라를 +X로 두고 입력을 흘려 보낸다.
// za.TestCover <0 low|1 high|2 box|3 step|4 parallel> : 붙기·벽 따라 이동·끝 멈춤·떠나기·모서리 돌기, [Cover] 로그
// za.TestCoverPeek <0 low|1 high-edge|2 high-mid>     : 붙은 뒤 숨은 채 좌클릭, 표적을 보고 조준·발사, [CoverPeek] 로그
// za.TestCoverTransition <0~5>                          : 엄폐 전환 클립(붙기·떼기) 재생·조작 막기·도착 오차, [Trans] 로그
// za.TestHighReady <0 서기|1 걷기|2 웅크리기|3 낮은 엄폐|4 벽 앞> [카메라 Yaw 오프셋] : 하이 레디 자세와 팔 뻗기 수치, [Ready] 로그
#include "CoreMinimal.h"
#include "DevCommands/PlayerTestIsolation.h"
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
#include "Player/PlayerCharacter.h"
#include "Character/ShooterMoveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Cover/ShooterCoverComponent.h"
#include "Weapon/Weapon.h"
#include "Animation/PlayerAnim.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimInstance.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"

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

	float ShoulderOffsetOf(APlayerCharacter* P);

	struct FCoverPhase
	{
		float Duration = 0.f;
		FVector2D Input = FVector2D::ZeroVector;	// 카메라 기준 (X 앞, Y 오른쪽)
		TFunction<void(APlayerCharacter*)> OnStart;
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
	bool PlaceInFront(APlayerCharacter* Player, AActor* Cover, float OffsetY, float Gap, float OffsetYFromMin = -1.f)
	{
		FVector Origin, Extent;
		Cover->GetActorBounds(true, Origin, Extent);
		const float Y = OffsetYFromMin >= 0.f ? Origin.Y - Extent.Y + OffsetYFromMin : Origin.Y + OffsetY;
		const float HalfHeight = Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Pos(Origin.X - Extent.X - Gap, Y, Origin.Z - Extent.Z + HalfHeight + 2.f);
		if (UShooterCoverComponent* CoverComp = Player->GetCoverComp())
			CoverComp->LeaveCover();
		Player->UnCrouch();
		Player->TeleportTo(Pos, FRotator::ZeroRotator);
		Player->GetCharacterMovement()->StopMovementImmediately();
		if (AController* PC = Player->GetController())
			PC->SetControlRotation(FRotator::ZeroRotator);
		return true;
	}

	void RunCoverPhases(APlayerCharacter* Player, TSharedRef<FCoverRun> Run, const TCHAR* LogTag, bool bAutoCover = true)
	{
		UShooterMoveComponent* Move = Player->GetMoveComp();
		Move->bDebugDrive = true;
		Move->DebugGait = EGait::Run;
		Move->bDebugCrouch = false;
		Move->DebugMoveInput = FVector2D::ZeroVector;
		// 이 테스트들은 벽을 밀어 붙이는 방식이라 테스트 동안만 자동 엄폐를 켠다 (엄폐 키는 za.TestCoverKey)
		Player->GetCoverComp()->bAutoAttach = bAutoCover;
		Run->LastPos = Player->GetActorLocation();
		const FString Tag = LogTag;

		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Run, Tag](float Dt)
		{
			APlayerCharacter* P = WeakPlayer.Get();
			if (!P)
				return false;
			UShooterMoveComponent* M = P->GetMoveComp();
			UShooterCoverComponent* C = P->GetCoverComp();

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
					C->bAutoAttach = false;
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

			// 매 프레임: 모션 매칭이 고른 클립·시간과 발 위치 (발 미끄러짐·클립 갈아타기 확인)
			if (const UPlayerAnim* A = Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance()))
			{
				const FVector FL = P->GetMesh()->GetSocketLocation(TEXT("ball_l")), FR = P->GetMesh()->GetSocketLocation(TEXT("ball_r"));
				const FVector Pel = P->GetMesh()->GetSocketLocation(TEXT("pelvis"));
				UE_LOG(LogTemp, Display, TEXT("[CoverAnim] t=%.3f ph=%d %s %.2f FL=(%.1f,%.1f,%.1f) FR=(%.1f,%.1f,%.1f) Pel=(%.1f,%.1f,%.1f) Pos=(%.1f,%.1f)"),
					Run->Total, Run->Phase, *GetNameSafe(A->DebugSelectedAnim), A->DebugSelectedTime,
					FL.X, FL.Y, FL.Z, FR.X, FR.Y, FR.Z, Pel.X, Pel.Y, Pel.Z, Pos.X, Pos.Y);
			}
			if ((Run->Frame++ % 3) == 0 || Step > 5.f)
			{
				const FCoverInfo& I = C->GetCoverInfo();
				UE_LOG(LogTemp, Display, TEXT("[%s] t=%.2f ph=%d In=%d H=%s Edge L%d R%d Corner L%d R%d Face=%s Peek=%d Crouch=%d Blend=%d Pos=(%.0f,%.0f,%.0f) Spd=%.0f Step=%.1f Yaw=%.0f N=(%.2f,%.2f) Aim=%s Shoulder=%.0f Cam=%.0f"),
					*Tag, Run->Total, Run->Phase, bIn ? 1 : 0, *UEnum::GetDisplayValueAsText(I.Height).ToString(),
					I.bAtLeftEdge, I.bAtRightEdge, I.bLeftCorner, I.bRightCorner,
					C->GetFacingSide() == ECoverSide::Left ? TEXT("L") : TEXT("R"), C->IsPeeking() ? 1 : 0, P->bIsCrouched ? 1 : 0, C->IsBlending() ? 1 : 0,
					Pos.X, Pos.Y, Pos.Z, P->GetVelocity().Size2D(), Step, P->GetActorRotation().Yaw, I.WallNormal.X, I.WallNormal.Y,
					P->GetWeaponComp() ? *UEnum::GetValueAsString(P->GetWeaponComp()->GetAimState()) : TEXT("-"),
					ShoulderOffsetOf(P), P->GetControlRotation().Yaw);
			}
			return true;
		}));
	}

	// 스프링암 축이 카메라 오른쪽으로 얼마나 나가 있는지(cm). +면 오른쪽 어깨, -면 왼쪽 어깨.
	float ShoulderOffsetOf(APlayerCharacter* P)
	{
		const FVector CamRight = FRotationMatrix(FRotator(0.f, P->GetControlRotation().Yaw, 0.f)).GetUnitAxis(EAxis::Y);
		return FVector::DotProduct(P->GetSpringArm()->GetComponentLocation() - P->GetActorLocation(), CamRight);
	}

	void LogAmmo(APlayerCharacter* P, const TCHAR* What)
	{
		const AWeapon* W = P->GetWeaponComp() ? P->GetWeaponComp()->GetCurrentWeapon() : nullptr;
		UE_LOG(LogTemp, Display, TEXT("[CoverPeek] %s 탄=%d 조준=%s 내밀기=%d InCover=%d"), What, W ? W->AmmoInMag : -1,
			*UEnum::GetValueAsString(P->GetWeaponComp()->GetAimState()), P->GetCoverComp()->IsPeeking() ? 1 : 0, P->GetCoverComp()->IsInCover() ? 1 : 0);
	}

	void LookAtTarget(APlayerCharacter* P, FName TargetTag)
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
			APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
			PlayerTestIsolation::Isolate(Player);	// 맵에 놓인 적이 쏘거나 길·카메라를 막지 않게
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
					{ 1.0f, FVector2D(-1, 0), [](APlayerCharacter* P)	// 벽에서 떨어지기: S는 카메라 기준이므로 카메라를 벽(+X) 쪽으로 다시 맞춘다
						{ if (AController* C = P->GetController()) C->SetControlRotation(FRotator::ZeroRotator); } },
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
			APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
			PlayerTestIsolation::Isolate(Player);	// 맵에 놓인 적이 쏘거나 길·카메라를 막지 않게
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
			Run->Phases.Add({ 0.4f, FVector2D(0, 0), [](APlayerCharacter* P)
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
				Run->Phases.Add({ 0.1f, FVector2D(0, 0), [TargetTag](APlayerCharacter* P)
				{
					LookAtTarget(P, TargetTag);
					P->GetWeaponComp()->PressAim();
				} });
				Run->Phases.Add({ 0.6f, FVector2D(0, 0), [](APlayerCharacter* P)
				{
					P->GetWeaponComp()->ReleaseAim();
					LogAmmo(P, TEXT("탭 뒤"));
				} });
				Run->Phases.Add({ 1.0f, FVector2D(-1, 0), [](APlayerCharacter* P)
				{
					if (AController* C = P->GetController())
						C->SetControlRotation(FRotator::ZeroRotator);	// S는 카메라 기준: 카메라를 벽 쪽으로
					LogAmmo(P, TEXT("떨어지기 시작"));
				} });
				Run->Phases.Add({ 0.3f, FVector2D(0, 0), [](APlayerCharacter* P) { LogAmmo(P, TEXT("떨어진 뒤")); } });
				Run->Phases.Add({ 0.1f, FVector2D(0, 0), [](APlayerCharacter* P)
				{
					LogAmmo(P, TEXT("끝"));
					P->GetWeaponComp()->SetAimState(EAimState::None);
				} });
				RunCoverPhases(Player, Run, TEXT("CoverPeek"));
				return;
			}
			Run->Phases.Add({ 0.6f, FVector2D(0, 0), [TargetTag](APlayerCharacter* P)
			{
				LookAtTarget(P, TargetTag);
				P->GetWeaponComp()->PressAim();
				LogAmmo(P, TEXT("우클릭 누름"));
			} });
			Run->Phases.Add({ 0.4f, FVector2D(0, 0), [TargetTag](APlayerCharacter* P)
			{
				LookAtTarget(P, TargetTag);
				LogAmmo(P, TEXT("발사 전"));
				P->GetWeaponComp()->StartFire();
				P->GetWeaponComp()->StopFire();
				LogAmmo(P, TEXT("발사 후 (맞은 액터는 [Shot] 로그)"));
			} });
			Run->Phases.Add({ 0.8f, FVector2D(0, 0), [](APlayerCharacter* P)
			{
				P->GetWeaponComp()->ReleaseAim();
				LogAmmo(P, TEXT("우클릭 뗌"));
			} });
			Run->Phases.Add({ 0.1f, FVector2D(0, 0), [](APlayerCharacter* P)
			{
				LogAmmo(P, TEXT("끝"));
			} });
			RunCoverPhases(Player, Run, TEXT("CoverPeek"));
		}));

	// ---- 하이 레디 ----
	struct FReadyRun
	{
		TArray<FCoverPhase> Phases;
		int32 Phase = -1;
		float PhaseTime = 0.f;
		float Total = 0.f;
		int32 Frame = 0;
		int32 Case = 0;
		float AimPressedAt = -1.f;
		float ExtendedAt = -1.f;
		float MinHandHead = 1000.f;
		float MinPitch = 1000.f, MaxPitch = -1000.f;
		float MinMuzzleWall = 1000.f;
		float WallFaceX = 0.f;
		FVector LastHand = FVector::ZeroVector;
		float MaxHandStep = 0.f;
		float MaxStepAt = -1.f;
	};

	FAutoConsoleCommandWithWorldAndArgs TestHighReadyCmd(
		TEXT("za.TestHighReady"),
		TEXT("하이 레디 자세와 팔 뻗기 확인. za.TestHighReady <0 서기|1 걷기|2 웅크리기|3 낮은 엄폐|4 벽 앞|5 조준 후 장전|6 낮은 엄폐에서 장전|7 높은 엄폐에서 장전|8 앉는 도중 장전|9 낮은 엄폐에 붙자마자 장전|10/11 낮은 엄폐에서 D/A로 걷다 멈춤|12/13 높은 엄폐에서 D/A로 걷다 멈춤> [카메라 Yaw 오프셋]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			World = CoverResolveWorld(World);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
			PlayerTestIsolation::Isolate(Player);	// 맵에 놓인 적이 쏘거나 길·카메라를 막지 않게
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			const float ViewYaw = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f;
			if (!Player || Case < 0 || Case > 13)
			{
				UE_LOG(LogTemp, Warning, TEXT("[Ready] PIE 플레이어가 없거나 케이스가 잘못됨"));
				return;
			}
			TSharedRef<FReadyRun> Run = MakeShared<FReadyRun>();
			Run->Case = Case;
			UShooterMoveComponent* Move = Player->GetMoveComp();
			Move->bDebugDrive = true;
			Player->GetCoverComp()->bAutoAttach = true;	// 벽을 밀어 붙이는 테스트
			Move->DebugGait = Case == 1 ? EGait::Walk : EGait::Run;
			Move->bDebugCrouch = Case == 2;
			Move->DebugMoveInput = FVector2D::ZeroVector;
			if (Case == 3 || Case == 6 || Case == 7)
			{
				if (AActor* Wall = FindTagged(World, Case == 7 ? TEXT("CoverTest_High") : TEXT("CoverTest_Low")))
					PlaceInFront(Player, Wall, 0.f, 60.f);
				Run->Phases.Add({ 1.2f, FVector2D(1, 0) });	// 벽으로 밀어 붙기
			}
			else if (Case == 4)
			{
				if (AActor* High = FindTagged(World, TEXT("CoverTest_High")))
				{
					PlaceInFront(Player, High, 0.f, 55.f);
					FVector Origin, Extent;
					High->GetActorBounds(true, Origin, Extent);
					Run->WallFaceX = Origin.X - Extent.X;
				}
			}
			if (Case >= 10)
			{
				// 엄폐에서 한쪽으로 걷다 멈춰 그쪽을 보는 대기 자세 (오른쪽을 보면 좌우 반전 클립)
				if (AActor* Wall = FindTagged(World, Case >= 12 ? TEXT("CoverTest_High") : TEXT("CoverTest_Low")))
					PlaceInFront(Player, Wall, 0.f, 60.f);
				const float Side = (Case % 2 == 0) ? 1.f : -1.f;
				Run->Phases.Add({ 1.2f, FVector2D(1, 0) });
				Run->Phases.Add({ 0.3f, FVector2D::ZeroVector });
				Run->Phases.Add({ 0.8f, FVector2D(0, Side) });
				Run->Phases.Add({ 4.0f, FVector2D::ZeroVector, [](APlayerCharacter* P)
				{
					UE_LOG(LogTemp, Display, TEXT("[Ready] 멈춤 위치=%s Yaw=%.0f"), *P->GetActorLocation().ToString(), P->GetActorRotation().Yaw);
				} });
			}
			else if (Case == 9)
			{
				// 낮은 엄폐에 붙자마자(다 앉기 전) 장전
				if (AActor* Wall = FindTagged(World, TEXT("CoverTest_Low")))
					PlaceInFront(Player, Wall, 0.f, 60.f);
				Run->Phases.Add({ 0.75f, FVector2D(1, 0) });
				Run->Phases.Add({ 3.0f, FVector2D::ZeroVector, [](APlayerCharacter* P)
				{
					if (AWeapon* W = P->GetWeaponComp()->GetCurrentWeapon())
						W->AmmoInMag = FMath::Max(0, W->AmmoInMag - 1);
					P->GetWeaponComp()->Reload();
				} });
			}
			else if (Case == 8)
			{
				// 서 있다가 앉기 시작한 직후(다 앉기 전)에 장전
				Move->bDebugCrouch = false;
				Run->Phases.Add({ 0.8f, FVector2D::ZeroVector });
				Run->Phases.Add({ 0.15f, FVector2D::ZeroVector, [](APlayerCharacter* P) { P->GetMoveComp()->bDebugCrouch = true; } });
				Run->Phases.Add({ 3.0f, FVector2D::ZeroVector, [](APlayerCharacter* P)
				{
					if (AWeapon* W = P->GetWeaponComp()->GetCurrentWeapon())
						W->AmmoInMag = FMath::Max(0, W->AmmoInMag - 1);
					P->GetWeaponComp()->Reload();
				} });
			}
			else
			Run->Phases.Add({ 0.6f, FVector2D(Case == 1 ? 1.f : 0.f, 0.f), [ViewYaw](APlayerCharacter* P)
			{
				if (ViewYaw != 0.f)
					if (AController* C = P->GetController())
						C->SetControlRotation(FRotator(0.f, P->GetActorRotation().Yaw + ViewYaw, 0.f));
			} });
			if (Case < 8)
			Run->Phases.Add({ 1.0f, FVector2D(Case == 1 ? 1.f : 0.f, 0.f) });	// 하이 레디 측정
			if (Case < 8)
			Run->Phases.Add({ 0.8f, FVector2D(Case == 1 ? 1.f : 0.f, 0.f), [Run](APlayerCharacter* P)
			{
				Run->AimPressedAt = Run->Total;
				P->GetWeaponComp()->PressAim();
			} });
			if (Case < 8)
			Run->Phases.Add({ 0.8f, FVector2D(Case == 1 ? 1.f : 0.f, 0.f), [](APlayerCharacter* P) { P->GetWeaponComp()->ReleaseAim(); } });
			if (Case >= 5 && Case <= 7)
				Run->Phases.Add({ 3.0f, FVector2D::ZeroVector, [](APlayerCharacter* P)
				{
					if (AWeapon* W = P->GetWeaponComp()->GetCurrentWeapon())
						W->AmmoInMag = FMath::Max(0, W->AmmoInMag - 1);
					P->GetWeaponComp()->Reload();
				} });

			TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Run](float Dt)
			{
				APlayerCharacter* P = WeakPlayer.Get();
				if (!P)
					return false;
				UShooterMoveComponent* M = P->GetMoveComp();
				const UPlayerAnim* A = Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance());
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
						M->bDebugCrouch = false;
						P->GetCoverComp()->bAutoAttach = false;
						UE_LOG(LogTemp, Display, TEXT("[Ready] 끝 case %d: 손 프레임당 최대 이동=%.1fcm (t=%.2f)"), Run->Case, Run->MaxHandStep, Run->MaxStepAt);
						UE_LOG(LogTemp, Display, TEXT("[Ready] 끝 case %d: 손-머리 최소=%.1fcm 하이레디 총구Pitch=%.0f~%.0f 다 뻗기까지=%.2f초 총구-벽 최소=%.1fcm"),
							Run->Case, Run->MinHandHead, Run->MinPitch, Run->MaxPitch,
							Run->ExtendedAt >= 0.f ? Run->ExtendedAt - Run->AimPressedAt : -1.f, Run->Case == 4 ? Run->MinMuzzleWall : -1.f);
						return false;
					}
					const FCoverPhase& Ph = Run->Phases[Run->Phase];
					M->DebugMoveInput = Ph.Input;
					if (Ph.OnStart)
						Ph.OnStart(P);
					UE_LOG(LogTemp, Display, TEXT("[Ready] 단계 %d 시작 t=%.2f"), Run->Phase, Run->Total);
				}
				if (!A)
					return true;
				if (Run->Case >= 8)
				{
					float MontageW = 0.f;
					FString MontageName;
					for (const FAnimMontageInstance* I : A->MontageInstances)
						if (I && I->Montage && I->GetWeight() > MontageW)
						{
							MontageW = I->GetWeight();
							MontageName = I->Montage->GetName();
						}
					UE_LOG(LogTemp, Display, TEXT("[Stance] t=%.3f ph=%d Crouched=%d %s %.2f Pelvis=%.1f Montage=%s %.2f"),
						Run->Total, Run->Phase, P->bIsCrouched ? 1 : 0, *GetNameSafe(A->DebugSelectedAnim), A->DebugSelectedTime,
						P->GetMesh()->GetSocketLocation(TEXT("pelvis")).Z - P->GetActorLocation().Z + P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(),
						*MontageName, MontageW);
				}
				// 손이 몸 기준으로 한 프레임에 얼마나 움직였나 (부드러움 확인). 60fps로 환산해 1.5cm 넘으면 튐으로 본다.
				{
					const FVector Hand = P->GetActorTransform().InverseTransformPosition(P->GetMesh()->GetSocketLocation(TEXT("hand_r")));
					const float HandStep = Run->Frame > 0 ? FVector::Dist(Hand, Run->LastHand) * (1.f / 60.f) / FMath::Max(Dt, 1e-3f) : 0.f;
					Run->LastHand = Hand;
					float MontageW = 0.f;
					for (const FAnimMontageInstance* MI : A->MontageInstances)
						if (MI && MI->IsActive())
							MontageW = FMath::Max(MontageW, MI->GetWeight());
					if (Run->Phase >= 2 && HandStep > Run->MaxHandStep)
					{
						Run->MaxHandStep = HandStep;
						Run->MaxStepAt = Run->Total;
					}
					if (HandStep > 1.5f)
						UE_LOG(LogTemp, Display, TEXT("[Ready] 튐 t=%.3f ph=%d 손이동=%.1fcm(60fps 환산) Extend=%.2f Ready=%.2f 몽타주=%.2f AimSpine=%.2f 조준=%d"),
							Run->Total, Run->Phase, HandStep, A->ExtendAlpha, A->ReadyAlpha, MontageW, A->AimSpineAlpha, A->bIsAiming ? 1 : 0);
				}
				const AWeapon* W = P->GetWeaponComp()->GetCurrentWeapon();
				const FVector Muzzle = W ? W->GetMuzzleTransform().GetLocation() : FVector::ZeroVector;
				const bool bReadyPhase = A->ExtendAlpha < 0.05f && A->ExtendTarget <= 0.f && A->ReadyAlpha > 0.5f;
				if (bReadyPhase && Run->PhaseTime > 0.3f)
				{
					Run->MinHandHead = FMath::Min(Run->MinHandHead, A->DebugHandHeadDist);
					Run->MinPitch = FMath::Min(Run->MinPitch, A->DebugMuzzlePitch);
					Run->MaxPitch = FMath::Max(Run->MaxPitch, A->DebugMuzzlePitch);
				}
				if (Run->AimPressedAt >= 0.f && Run->ExtendedAt < 0.f && A->ExtendTarget > 0.f && A->IsArmExtended())
					Run->ExtendedAt = Run->Total;
				if (Run->Case == 4 && W)
					Run->MinMuzzleWall = FMath::Min(Run->MinMuzzleWall, float(Run->WallFaceX - Muzzle.X));
				if ((Run->Frame++ % 5) == 0)
				{
					UE_LOG(LogTemp, Display, TEXT("[Ready] t=%.2f ph=%d Extend=%.2f Target=%.2f Allowed=%.2f Ready=%.2f 손(어깨기준)=(%.0f,%.0f,%.0f) 총구Pitch=%.0f 손-머리=%.1f 총구-벽=%.1f 다뻗음=%d 조준=%s Crouch=%d Cover=%d"),
						Run->Total, Run->Phase, A->ExtendAlpha, A->ExtendTarget, A->AllowedExtend, A->ReadyAlpha,
						A->DebugReadyHandInShoulder.X, A->DebugReadyHandInShoulder.Y, A->DebugReadyHandInShoulder.Z, A->DebugMuzzlePitch, A->DebugHandHeadDist,
						Run->Case == 4 ? float(Run->WallFaceX - Muzzle.X) : -1.f, A->IsArmExtended() ? 1 : 0,
						*UEnum::GetValueAsString(P->GetWeaponComp()->GetAimState()), P->bIsCrouched ? 1 : 0, P->GetCoverComp()->IsInCover() ? 1 : 0);
				}
				return true;
			}));
		}));

	// 전환 클립 확인용 기록. 전환 중 속도(입력이 들어가면 커진다), 끝나는 프레임의 목표 오차와 머리 이동량을 잰다.
	struct FTransRun
	{
		float Total = 0.f;
		float Duration = 0.f;
		ECoverTransition Prev = ECoverTransition::None;
		FVector PrevTarget = FVector::ZeroVector;
		FVector PrevHead = FVector::ZeroVector;
		float MaxSpeedInTrans = 0.f;
		float MaxHeadStepInTrans = 0.f;
		float TransStart = 0.f;
		TArray<FString> Results;
		TWeakObjectPtr<AActor> TempBox;
		// 카메라: 매 프레임 이동량. 캐릭터 이동량을 빼고 남는 튐을 본다.
		FVector PrevCam = FVector::ZeroVector;
		FVector PrevActor = FVector::ZeroVector;
		float MaxCamJump = 0.f;
		float MaxCamJumpAt = 0.f;
		float PrevSpeed = 0.f;
		float LastTransAt = -10.f;
		// 장전 중 가슴(spine_05) 회전이 캡슐 기준으로 얼마나 흔들리는지 (첫 프레임 기준 최대 각도, 프레임당 최대 변화)
		bool bChestRef = false;
		FQuat ChestRef = FQuat::Identity;
		FQuat PrevChest = FQuat::Identity;
		float ChestMaxDev = 0.f;
		float ChestMaxStep = 0.f;
		float PelvisMaxDev = 0.f;
		// 발 미끄러짐: 바닥에 닿은 발(볼이 바닥에서 3cm 아래. 앉아 딛는 걸음은 4~6cm만 든다)이 프레임마다 수평으로 움직인 양. 조준을 푼 뒤부터 센다.
		FVector PrevFoot[2] = { FVector::ZeroVector, FVector::ZeroVector };
		bool bPrevFootDown[2] = { false, false };
		float FootSlideSum = 0.f;
		float FootSlideMax = 0.f;
		bool bPrevPeek = false;
		bool bAimReleased = false;
		FQuat PelvisRef = FQuat::Identity;
		float SpeedBeforeTrans = 0.f;
		int32 Case = 0;
	};

	FAutoConsoleCommandWithWorldAndArgs TestCoverTransitionCmd(
		TEXT("za.TestCoverTransition"),
		TEXT("엄폐 전환 클립 확인. za.TestCoverTransition <0 낮은 붙기|1 높은 붙기|2 낮은 떼기|3 높은 떼기|4 벽 앞 10cm 붙기|5 뒤에 상자 두고 떼기|6 낮은 엄폐 D로 걷고 멈춘 뒤 A(좌우 전환)|7 낮은 엄폐 A 뒤 D|8 높은 엄폐 D 뒤 A|9 낮은 엄폐 -Y 끝에서 A 2.5초(옆 벽으로 건너감)|10 같은 끝에서 A 0.2초(안 건너감)|11 옆 벽 없이 같은 끝에서 A 2.5초(안 건너감)|12 낮은 엄폐에서 D로 걸으며 장전|13 엄폐 밖에서 옆으로 걸으며 장전|14 13과 같은데 장전 없이(비교용)|15 낮은 엄폐 6m 앞에서 W로 달려가 붙기(속도 줄이기)|16 높은 엄폐에서 D로 걸으며 장전|17 낮은 엄폐에서 조준했다 풀기|18 높은 엄폐 끝에서 조준했다 풀기|19 18인데 푼 뒤 0.15초에 다시 조준|20 17인데 푼 뒤 0.15초에 다시 조준|21 낮은 엄폐 좌우 전환 시작 0.25초에 우클릭(75%에 조준돼야)|22 좌우 전환 0.8초에 우클릭(바로 조준)|23 높은 엄폐 끝에서 벽 쪽으로 45도 비스듬히 조준|24 반대쪽으로 45도|25 반대쪽으로 30도>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = CoverResolveWorld(InWorld);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
			PlayerTestIsolation::Isolate(Player);	// 맵에 놓인 적이 쏘거나 길·카메라를 막지 않게
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			if (!Player || Case < 0 || Case > 25)
			{
				UE_LOG(LogTemp, Warning, TEXT("[Trans] PIE 플레이어가 없거나 케이스가 잘못됨"));
				return;
			}
			const bool bHigh = Case == 1 || Case == 3 || Case == 8 || Case == 16 || Case == 18 || Case == 19 || Case == 23 || Case == 24 || Case == 25;
			AActor* Wall = FindTagged(World, bHigh ? TEXT("CoverTest_High") : TEXT("CoverTest_Low"));
			if (!Wall)
			{
				UE_LOG(LogTemp, Warning, TEXT("[Trans] 엄폐물 없음"));
				return;
			}
			TSharedRef<FCoverRun> Run = MakeShared<FCoverRun>();
			TSharedRef<FTransRun> T = MakeShared<FTransRun>();
			T->Case = Case;
			Run->Tag = FString::Printf(TEXT("case %d"), Case);
			const float Radius = Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
			if (Case <= 1)
			{
				// 멀리서 걸어와 붙고, 붙는 동안 D를 눌러 무시되는지 본다
				PlaceInFront(Player, Wall, 0.f, 150.f);
				Run->Phases = { { 1.2f, FVector2D(1, 0) }, { 2.5f, FVector2D(0, 1) }, { 0.5f, FVector2D(0, 0) } };
			}
			else if ((Case >= 17 && Case <= 20) || Case >= 23)
			{
				const float AimYaw = Case == 23 ? 45.f : Case == 24 ? -45.f : Case == 25 ? -30.f : 0.f;
				// 붙고, 우클릭으로 조준(벽 쪽으로 돈다)했다가 떼고 돌아오는 동안 발이 미끄러지는지 본다
				FVector Origin, Extent;
				Wall->GetActorBounds(true, Origin, Extent);
				PlaceInFront(Player, Wall, bHigh ? Extent.Y - 30.f : 0.f, 60.f);
				Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.0f, FVector2D(0, 0) },
					{ 1.2f, FVector2D(0, 0), [AimYaw](APlayerCharacter* P) { if (AController* Ctl = P->GetController()) Ctl->SetControlRotation(FRotator(0.f, P->GetActorRotation().Yaw + 180.f + AimYaw, 0.f)); P->GetWeaponComp()->PressAim(); } },
					{ 2.0f, FVector2D(0, 0), [](APlayerCharacter* P) { P->GetWeaponComp()->ReleaseAim(); } } };
				// 돌아오는 도중 다시 조준: 돌기를 끊고 바로 조준해야 하고 엄폐가 풀리면 안 된다
				if (Case == 19 || Case == 20)
				{
					Run->Phases[3].Duration = 0.15f;
					Run->Phases.Add({ 1.0f, FVector2D(0, 0), [](APlayerCharacter* P) { P->GetWeaponComp()->PressAim(); } });
					Run->Phases.Add({ 2.0f, FVector2D(0, 0), [](APlayerCharacter* P) { P->GetWeaponComp()->ReleaseAim(); } });
				}
			}
			else if (Case == 21 || Case == 22)
			{
				// 붙고 D로 걸어 오른쪽을 보게 한 뒤 A로 좌우 전환(0.94초). 전환 중 우클릭: 75% 전엔 기다렸다 조준, 뒤엔 바로 조준.
				PlaceInFront(Player, Wall, 0.f, 60.f);
				auto Press = [](APlayerCharacter* P) { P->GetWeaponComp()->PressAim(); };
				auto Release = [](APlayerCharacter* P) { P->GetWeaponComp()->ReleaseAim(); };
				if (Case == 21)
					Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.2f, FVector2D(0, 0) }, { 0.5f, FVector2D(0, 1) }, { 0.6f, FVector2D(0, 0) },
						{ 0.15f, FVector2D(0, -1) }, { 0.1f, FVector2D(0, 0) }, { 1.5f, FVector2D(0, 0), Press }, { 1.0f, FVector2D(0, 0), Release } };
				else
					Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.2f, FVector2D(0, 0) }, { 0.5f, FVector2D(0, 1) }, { 0.6f, FVector2D(0, 0) },
						{ 0.15f, FVector2D(0, -1) }, { 0.65f, FVector2D(0, 0) }, { 1.5f, FVector2D(0, 0), Press }, { 1.0f, FVector2D(0, 0), Release } };
			}
			else if (Case == 15)
			{
				PlaceInFront(Player, Wall, 0.f, 600.f);
				Run->Phases = { { 3.5f, FVector2D(1, 0) }, { 1.5f, FVector2D(0, 0) } };
			}
			else if (Case >= 12 && Case != 15)
			{
				// 탄을 줄여 두고 걷기 시작할 때 장전한다. [CoverAnim] 로그로 고른 클립을 본다.
				auto StartReload = [](APlayerCharacter* P)
				{
					if (UShooterWeaponComponent* W = P->GetWeaponComp())
					{
						if (AWeapon* Gun = W->GetCurrentWeapon())
							Gun->AmmoInMag = 1;
						W->Reload();
						UE_LOG(LogTemp, Display, TEXT("[Trans] 장전 시작 Reloading=%d"), W->IsReloading() ? 1 : 0);
					}
				};
				if (Case == 12 || Case == 16)
				{
					PlaceInFront(Player, Wall, 0.f, 60.f);
					Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.2f, FVector2D(0, 0) }, { 2.5f, FVector2D(0, 1), StartReload }, { 0.5f, FVector2D(0, 0) } };
				}
				else
				{
					PlaceInFront(Player, Wall, 0.f, 300.f);
					Run->Phases = { { 0.3f, FVector2D(0, 0) }, { 2.5f, FVector2D(0, 1), Case == 13 ? TFunction<void(APlayerCharacter*)>(StartReload) : nullptr }, { 0.5f, FVector2D(0, 0) } };
				}
			}
			else if (Case >= 9)
			{
				// 낮은 벽의 -Y 끝에서 200cm 떨어진 곳에 같은 벽을 하나 더 세운다 (테스트가 끝나면 지운다). +Y 쪽엔 높은 엄폐물이 있다.
				FVector Origin, Extent;
				Wall->GetActorBounds(true, Origin, Extent);
				const UStaticMeshComponent* WallMesh = Wall->FindComponentByClass<UStaticMeshComponent>();
				AStaticMeshActor* Gap = WallMesh && Case != 11 ? World->SpawnActor<AStaticMeshActor>(WallMesh->GetComponentLocation() - FVector(0.f, Extent.Y * 2.f + 200.f, 0.f), WallMesh->GetComponentRotation()) : nullptr;
				if (Gap)
				{
					Gap->SetMobility(EComponentMobility::Movable);
					Gap->GetStaticMeshComponent()->SetStaticMesh(WallMesh->GetStaticMesh());
					Gap->GetStaticMeshComponent()->SetWorldScale3D(WallMesh->GetComponentScale());
					FVector GapOrigin, GapExtent;
					Gap->GetActorBounds(true, GapOrigin, GapExtent);
					UE_LOG(LogTemp, Display, TEXT("[Trans] 옆 벽: 원래 벽 중심=(%.0f,%.0f,%.0f) 크기=(%.0f,%.0f,%.0f), 새 벽 중심=(%.0f,%.0f,%.0f) 크기=(%.0f,%.0f,%.0f)"),
						Origin.X, Origin.Y, Origin.Z, Extent.X, Extent.Y, Extent.Z, GapOrigin.X, GapOrigin.Y, GapOrigin.Z, GapExtent.X, GapExtent.Y, GapExtent.Z);
					Gap->GetStaticMeshComponent()->SetCollisionProfileName(WallMesh->GetCollisionProfileName());
					T->TempBox = Gap;
				}
				// -Y 끝에서 20cm 안쪽에 붙는다. 붙으면 +Y 쪽을 보므로 A를 처음 누르면 좌우 전환(0.94초)부터 하고, 계속 밀면 건너간다.
				PlaceInFront(Player, Wall, -(Extent.Y - 20.f), 60.f);
				const float Push = Case == 10 ? 0.2f : 2.5f;
				Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.2f, FVector2D(0, 0) }, { Push, FVector2D(0, -1) }, { 2.2f, FVector2D(0, 0) } };
			}
			else if (Case >= 6 && Case <= 8)
			{
				// 붙고, 한쪽으로 걷다 멈춰 보는 쪽을 정한 뒤, 반대 키를 새로 눌러 좌우 전환. 전환 뒤에도 누르고 있으면 그쪽으로 걷는다.
				const float First = Case == 7 ? -1.f : 1.f;
				PlaceInFront(Player, Wall, 0.f, 60.f);
				Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.2f, FVector2D(0, 0) }, { 0.5f, FVector2D(0, First) }, { 0.6f, FVector2D(0, 0) },
					{ 2.0f, FVector2D(0, -First) }, { 0.5f, FVector2D(0, 0) } };
			}
			else if (Case == 4)
			{
				PlaceInFront(Player, Wall, 0.f, Radius + 10.f);
				Run->Phases = { { 0.6f, FVector2D(1, 0) }, { 2.0f, FVector2D(0, 0) } };
			}
			else
			{
				// 붙고 기다렸다가 S로 떼기
				PlaceInFront(Player, Wall, 0.f, 60.f);
				Run->Phases = { { 0.8f, FVector2D(1, 0) }, { 2.2f, FVector2D(0, 0) },
					{ 2.5f, FVector2D(-1, 0), [](APlayerCharacter* P) { if (AController* C = P->GetController()) C->SetControlRotation(FRotator::ZeroRotator); } },
					{ 0.5f, FVector2D(0, 0) } };
				if (Case == 5)
				{
					// 붙을 자리에서 벽 반대쪽(-X)으로 약 70cm 떨어진 곳에 상자를 둔다 (떼기 클립은 87cm 간다)
					FVector Origin, Extent;
					Wall->GetActorBounds(true, Origin, Extent);
					const FVector BoxPos(Origin.X - Extent.X - Radius - 2.f - 70.f - Radius - 50.f, Player->GetActorLocation().Y, Origin.Z - Extent.Z + 50.f);
					AStaticMeshActor* Box = World->SpawnActor<AStaticMeshActor>(BoxPos, FRotator::ZeroRotator);
					if (Box)
					{
						Box->SetMobility(EComponentMobility::Movable);
						Box->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
						Box->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
						T->TempBox = Box;
					}
				}
			}
			for (const FCoverPhase& Ph : Run->Phases)
				T->Duration += Ph.Duration;
			RunCoverPhases(Player, Run, TEXT("Cover"));

			TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, T](float Dt)
			{
				APlayerCharacter* P = WeakPlayer.Get();
				if (!P)
					return false;
				UShooterCoverComponent* C = P->GetCoverComp();
				T->Total += Dt;
				const ECoverTransition Kind = C->GetTransition();
				const FVector Head = P->GetMesh()->GetSocketLocation(TEXT("head"));
				const float HeadStep = T->Prev != ECoverTransition::None || Kind != ECoverTransition::None ? FVector::Dist(Head, T->PrevHead) : 0.f;
				if (Kind != ECoverTransition::None || T->Total - T->LastTransAt < 0.4f)
				{
					// 머리가 크게 움직인 프레임엔 그때 재생 중인 몽타주와 장전 상태를 남긴다
					if (Kind != ECoverTransition::None)
						T->LastTransAt = T->Total;
					if (HeadStep > 8.f)
					{
						FString Montages;
						if (const UAnimInstance* Anim = P->GetMesh()->GetAnimInstance())
							for (const FAnimMontageInstance* Inst : Anim->MontageInstances)
								if (Inst && Inst->Montage)
									Montages += FString::Printf(TEXT(" %s(%.2f@%.2f)"), *Inst->Montage->GetName(), Inst->GetWeight(), Inst->GetPosition());
						const UShooterWeaponComponent* W = P->GetWeaponComp();
						UE_LOG(LogTemp, Display, TEXT("[Trans] 머리 튐 t=%.2f %.1fcm %s Reloading=%d 몽타주:%s"), T->Total, HeadStep, *UEnum::GetValueAsString(Kind),
							W && W->IsReloading() ? 1 : 0, *Montages);
					}
				}
				if (Kind != ECoverTransition::None)
				{
					if (T->Prev == ECoverTransition::None)
					{
						T->TransStart = T->Total;
						T->SpeedBeforeTrans = T->PrevSpeed;
						T->MaxSpeedInTrans = 0.f;
						T->MaxHeadStepInTrans = 0.f;
					}
					else
					{
						T->MaxHeadStepInTrans = FMath::Max(T->MaxHeadStepInTrans, HeadStep);
					}
					T->MaxSpeedInTrans = FMath::Max(T->MaxSpeedInTrans, P->GetVelocity().Size2D());
					T->PrevTarget = C->GetTransitionTarget();
					FString Mont;
					if (const UAnimInstance* Anim = P->GetMesh()->GetAnimInstance())
						for (const FAnimMontageInstance* Inst : Anim->MontageInstances)
							if (Inst && Inst->Montage)
								Mont += FString::Printf(TEXT(" %s(%.2f@%.2f%s)"), *Inst->Montage->GetName(), Inst->GetWeight(), Inst->GetPosition(), Inst->IsPlaying() ? TEXT("") : TEXT(" 멈춤"));
					// 루트 본이 메시 안에서 돈 각도와 몸(허벅지 선) 방향. 클립 루트 회전이 캡슐과 메시 양쪽에 들어가면 여기서 보인다.
					const float RootYaw = P->GetMesh()->GetBoneQuaternion(TEXT("root"), EBoneSpaces::ComponentSpace).Rotator().Yaw;
					const FVector ThighSide = (P->GetMesh()->GetSocketLocation(TEXT("thigh_r")) - P->GetMesh()->GetSocketLocation(TEXT("thigh_l"))).GetSafeNormal2D();
					const float BodyYaw = FVector::CrossProduct(FVector::UpVector, ThighSide).Rotation().Yaw;
					const FVector BL = P->GetMesh()->GetSocketLocation(TEXT("ball_l"));
					const FVector BR = P->GetMesh()->GetSocketLocation(TEXT("ball_r"));
					UE_LOG(LogTemp, Display, TEXT("[Trans] t=%.2f %s 위치=(%.0f,%.0f) 목표까지=%.1f 머리=(%.0f,%.0f,%.0f) Yaw=%.0f 몸=%.0f 루트본=%.0f 왼발=(%.0f,%.0f,%.0f) 오른발=(%.0f,%.0f,%.0f) 속도=%.0f 몽타주:%s"),
						T->Total, *UEnum::GetValueAsString(Kind), P->GetActorLocation().X, P->GetActorLocation().Y, FVector::Dist2D(P->GetActorLocation(), T->PrevTarget),
						Head.X, Head.Y, Head.Z, P->GetActorRotation().Yaw, BodyYaw, RootYaw, BL.X, BL.Y, BL.Z - (P->GetActorLocation().Z - P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()),
						BR.X, BR.Y, BR.Z - (P->GetActorLocation().Z - P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()), P->GetVelocity().Size2D(), *Mont);
				}
				else if (T->Prev != ECoverTransition::None)
				{
					const FString R = FString::Printf(TEXT("%s 시작 직전 속도=%.0f 길이=%.2f초 목표 오차=%.1fcm 끝프레임 머리 이동=%.1fcm(전환 중 최대 %.1f) 전환 중 최대 속도=%.0f InCover=%d Face=%s"),
						*UEnum::GetValueAsString(T->Prev), T->SpeedBeforeTrans, T->Total - T->TransStart, FVector::Dist2D(P->GetActorLocation(), T->PrevTarget), HeadStep, T->MaxHeadStepInTrans,
						T->MaxSpeedInTrans, C->IsInCover() ? 1 : 0, C->GetFacingSide() == ECoverSide::Left ? TEXT("L") : TEXT("R"));
					UE_LOG(LogTemp, Display, TEXT("[Trans] 전환 끝: %s"), *R);
					T->Results.Add(R);
				}
				const FVector Cam = P->GetCamera()->GetComponentLocation();
				if (T->Total > 0.1f)
				{
					// 카메라가 캐릭터보다 더 움직인 양 (캐릭터를 따라가는 건 튐이 아니다)
					// 캡슐 높이 변화(웅크리기)는 빼지 않는다: 카메라가 그만큼 같이 떨어지면 화면이 튄 것이다
					FVector ActorMove = P->GetActorLocation() - T->PrevActor;
					ActorMove.Z = 0.f;
					const float Jump = ((Cam - T->PrevCam) - ActorMove).Size();
					if (Jump > 5.f)
					{
						const USpringArmComponent* Arm = P->GetSpringArm();
						UE_LOG(LogTemp, Display, TEXT("[Trans] 카메라 튐 t=%.2f %.1fcm Cam=(%.0f,%.0f,%.0f) Unfixed=(%.0f,%.0f,%.0f) ArmRel=(%.0f,%.0f,%.0f) Yaw=%.0f Ctrl=%.0f Half=%.0f Trans=%s"),
							T->Total, Jump, Cam.X, Cam.Y, Cam.Z, Arm->GetUnfixedCameraPosition().X, Arm->GetUnfixedCameraPosition().Y, Arm->GetUnfixedCameraPosition().Z,
							Arm->GetRelativeLocation().X, Arm->GetRelativeLocation().Y, Arm->GetRelativeLocation().Z, P->GetActorRotation().Yaw, P->GetControlRotation().Yaw,
							P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), *UEnum::GetValueAsString(Kind));
						// 카메라가 당겨졌으면 무엇에 걸렸는지 (스프링암과 같은 채널·반지름으로 쓸어 본다)
						if (Arm && Arm->bDoCollisionTest && !Cam.Equals(Arm->GetUnfixedCameraPosition(), 1.f))
						{
							FHitResult ArmHit;
							FCollisionQueryParams ArmParams(SCENE_QUERY_STAT(TransArmProbe), false, P);
							if (P->GetWorld()->SweepSingleByChannel(ArmHit, Arm->GetComponentLocation(), Arm->GetUnfixedCameraPosition(), FQuat::Identity, Arm->ProbeChannel,
								FCollisionShape::MakeSphere(Arm->ProbeSize), ArmParams))
							{
								UE_LOG(LogTemp, Display, TEXT("[Trans]   카메라 걸림: %s / %s 위치=(%.0f,%.0f,%.0f)"), *GetNameSafe(ArmHit.GetActor()), *GetNameSafe(ArmHit.GetComponent()),
									ArmHit.ImpactPoint.X, ArmHit.ImpactPoint.Y, ArmHit.ImpactPoint.Z);
							}
						}
					}
					if (Jump > T->MaxCamJump)
					{
						T->MaxCamJump = Jump;
						T->MaxCamJumpAt = T->Total;
					}
				}
				T->PrevCam = Cam;
				{
					const float FloorZ = P->GetActorLocation().Z - P->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
					const TCHAR* FootNames[2] = { TEXT("ball_l"), TEXT("ball_r") };
					// 조준을 푼 뒤부터 끝까지 센다 (그 뒤엔 가만히 있으므로 돌아오는 동작만 잡힌다)
					if (T->bPrevPeek && !C->IsPeeking())
						T->bAimReleased = true;
					const bool bWatch = T->bAimReleased;
					for (int32 i = 0; i < 2; ++i)
					{
						const FVector Foot = P->GetMesh()->GetSocketLocation(FootNames[i]);
						const bool bDown = Foot.Z - FloorZ < 3.f;
						if (bWatch && bDown && T->bPrevFootDown[i])
						{
							const float Slide = FVector::Dist2D(Foot, T->PrevFoot[i]);
							T->FootSlideSum += Slide;
							T->FootSlideMax = FMath::Max(T->FootSlideMax, Slide);
							if (Slide > 1.5f)
								UE_LOG(LogTemp, Display, TEXT("[Trans] 발 미끄러짐 t=%.2f %s %.1fcm %s Yaw=%.0f"), T->Total, FootNames[i], Slide, *UEnum::GetValueAsString(Kind), P->GetActorRotation().Yaw);
						}
						T->PrevFoot[i] = Foot;
						T->bPrevFootDown[i] = bDown;
					}
					T->bPrevPeek = C->IsPeeking();
				}
				if (const UShooterWeaponComponent* RW = P->GetWeaponComp(); RW && RW->IsReloading() && C->IsInCover() && P->GetVelocity().Size2D() > 50.f)
				{
					const FQuat Chest = P->GetMesh()->GetSocketTransform(TEXT("spine_05"), RTS_Component).GetRotation();
					const FQuat Pelvis = P->GetMesh()->GetSocketTransform(TEXT("pelvis"), RTS_Component).GetRotation();
					if (!T->bChestRef)
					{
						T->bChestRef = true;
						T->ChestRef = Chest;
						T->PelvisRef = Pelvis;
						T->PrevChest = Chest;
					}
					T->ChestMaxDev = FMath::Max(T->ChestMaxDev, FMath::RadiansToDegrees(Chest.AngularDistance(T->ChestRef)));
					T->PelvisMaxDev = FMath::Max(T->PelvisMaxDev, FMath::RadiansToDegrees(Pelvis.AngularDistance(T->PelvisRef)));
					T->ChestMaxStep = FMath::Max(T->ChestMaxStep, FMath::RadiansToDegrees(Chest.AngularDistance(T->PrevChest)));
					T->PrevChest = Chest;
				}
				T->PrevSpeed = P->GetVelocity().Size2D();
				T->PrevActor = P->GetActorLocation();
				T->Prev = Kind;
				T->PrevHead = Head;
				if (T->Total < T->Duration + 0.1f)
					return true;
				if (AActor* Box = T->TempBox.Get())
					Box->Destroy();
				UE_LOG(LogTemp, Display, TEXT("[Trans] 끝 case %d: 전환 %d번, 카메라 최대 튐=%.1fcm (t=%.2f)"), T->Case, T->Results.Num(), T->MaxCamJump, T->MaxCamJumpAt);
				if (T->Case >= 17 && T->Case <= 20)
					UE_LOG(LogTemp, Display, TEXT("[Trans] 조준 풀고 돌아오기: 디딘 발 미끄러짐 합계 %.1fcm, 프레임당 최대 %.1fcm"), T->FootSlideSum, T->FootSlideMax);
				if (T->bChestRef)
					UE_LOG(LogTemp, Display, TEXT("[Trans] 걸으며 장전: 가슴 흔들림 최대 %.1f도(프레임당 최대 %.1f도), 골반 흔들림 최대 %.1f도"), T->ChestMaxDev, T->ChestMaxStep, T->PelvisMaxDev);
				for (const FString& R : T->Results)
					UE_LOG(LogTemp, Display, TEXT("[Trans]   %s"), *R);
				return false;
			}));
		}));

	// za.TestCoverKey: 엄폐 키(E) 동작. 자동 엄폐는 끈 채로 돌린다. 끝 로그 [CoverKey] case N 결과 ...
	void PressCoverKey(APlayerCharacter* P)
	{
		P->GetCoverComp()->HandleCoverKey();
		UE_LOG(LogTemp, Display, TEXT("[CoverKey] E 누름 InCover=%d Approach=%d Trans=%s"), P->GetCoverComp()->IsInCover() ? 1 : 0,
			P->GetCoverComp()->IsKeyApproaching() ? 1 : 0, *UEnum::GetValueAsString(P->GetCoverComp()->GetTransition()));
	}

	FAutoConsoleCommandWithWorldAndArgs TestCoverKeyCmd(
		TEXT("za.TestCoverKey"),
		TEXT("엄폐 키 확인. za.TestCoverKey <0 150cm 앞에서 E(붙어야)|1 E 없이 벽으로 걷기(안 붙어야)|2 220cm에서 E 후 뒤로 걷기(취소)|3 붙은 뒤 조준 중 E(유지)|4 붙은 뒤 E(떼기)|5 오른쪽 끝에서 E(건너가기 또는 떼기)|6 300cm에서 E(범위 밖, 아무 일 없음)>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* InWorld)
		{
			UWorld* World = CoverResolveWorld(InWorld);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
			PlayerTestIsolation::Isolate(Player);
			const int32 Case = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
			AActor* Wall = World ? FindTagged(World, TEXT("CoverTest_Low")) : nullptr;
			if (!Player || !Wall || Case < 0 || Case > 6)
			{
				UE_LOG(LogTemp, Warning, TEXT("[CoverKey] PIE 플레이어·CoverTest_Low가 없거나 케이스가 잘못됨"));
				return;
			}
			TSharedRef<FCoverRun> Run = MakeShared<FCoverRun>();
			Run->Tag = FString::Printf(TEXT("case %d"), Case);
			const float Gap = Case == 2 ? 220.f : Case == 6 ? 300.f : 150.f;
			PlaceInFront(Player, Wall, 0.f, Gap);
			auto Press = [](APlayerCharacter* P) { PressCoverKey(P); };
			// 순간이동 직후엔 바닥에서 2cm 떠 있어 공중으로 판정되므로 E를 누르기 전에 잠깐 선다
			Run->Phases.Add({ 0.3f, FVector2D::ZeroVector });
			auto Result = [Case](APlayerCharacter* P)
			{
				UShooterCoverComponent* C = P->GetCoverComp();
				UE_LOG(LogTemp, Display, TEXT("[CoverKey] case %d 결과 InCover=%d Approach=%d Trans=%s Pos=%s"), Case, C->IsInCover() ? 1 : 0,
					C->IsKeyApproaching() ? 1 : 0, *UEnum::GetValueAsString(C->GetTransition()), *P->GetActorLocation().ToCompactString());
			};
			switch (Case)
			{
			case 0:
			case 6:
				Run->Phases.Append({ { 0.1f, FVector2D::ZeroVector, Press }, { 3.0f, FVector2D::ZeroVector }, { 0.05f, FVector2D::ZeroVector, Result } });
				break;
			case 1:
				Run->Phases.Append({ { 1.5f, FVector2D(1, 0) }, { 0.3f, FVector2D::ZeroVector }, { 0.05f, FVector2D::ZeroVector, Result } });
				break;
			case 2:
				Run->Phases.Append({ { 0.2f, FVector2D::ZeroVector, Press }, { 1.5f, FVector2D(-1, 0) }, { 0.05f, FVector2D::ZeroVector, Result } });
				break;
			case 3:
				Run->Phases.Append({ { 0.1f, FVector2D::ZeroVector, Press }, { 3.0f, FVector2D::ZeroVector },
					{ 1.0f, FVector2D::ZeroVector, [](APlayerCharacter* P) { P->GetWeaponComp()->PressAim(); } },
					{ 0.5f, FVector2D::ZeroVector, Press },
					{ 0.05f, FVector2D::ZeroVector, Result },
					{ 1.5f, FVector2D::ZeroVector, [](APlayerCharacter* P) { P->GetWeaponComp()->ReleaseAim(); } } });
				break;
			case 4:
				Run->Phases.Append({ { 0.1f, FVector2D::ZeroVector, Press }, { 3.0f, FVector2D::ZeroVector },
					{ 2.5f, FVector2D::ZeroVector, Press }, { 0.05f, FVector2D::ZeroVector, Result } });
				break;
			case 5:
				Run->Phases.Append({ { 0.1f, FVector2D::ZeroVector, Press }, { 3.0f, FVector2D::ZeroVector },
					{ 4.0f, FVector2D(0, 1) }, { 0.3f, FVector2D::ZeroVector },
					{ 3.0f, FVector2D::ZeroVector, Press }, { 0.05f, FVector2D::ZeroVector, Result } });
				break;
			}
			RunCoverPhases(Player, Run, TEXT("CoverKey"), false);
		}));

	// za.LogGrip: 지금 PIE 플레이어의 왼손이 오른손 기준으로 어디 있는지 (양손 파지 확인용)
	FAutoConsoleCommandWithWorldAndArgs LogGripCmd(
		TEXT("za.LogGrip"),
		TEXT("왼손(hand_l)의 오른손(hand_r) 기준 위치·회전을 로그로 남긴다"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			World = CoverResolveWorld(World);
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
			PlayerTestIsolation::Isolate(Player);	// 맵에 놓인 적이 쏘거나 길·카메라를 막지 않게
			if (!Player)
				return;
			const USkeletalMeshComponent* Mesh = Player->GetMesh();
			const FTransform Rel = Mesh->GetSocketTransform(TEXT("hand_l")).GetRelativeTransform(Mesh->GetSocketTransform(TEXT("hand_r")));
			const FQuat Q = Rel.GetRotation();
			UE_LOG(LogTemp, Display, TEXT("[Grip] L in R: loc=(%.2f, %.2f, %.2f) quat=(%.4f, %.4f, %.4f, %.4f) dist=%.1f"),
				Rel.GetLocation().X, Rel.GetLocation().Y, Rel.GetLocation().Z, Q.X, Q.Y, Q.Z, Q.W, Rel.GetLocation().Size());
		}));
}
