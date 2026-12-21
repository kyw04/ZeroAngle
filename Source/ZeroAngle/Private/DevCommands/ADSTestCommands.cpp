// 줌(정조준) 총 고정 확인 명령
// za.TestADSView <Pitch> [이동 0=정지 1=앞 2=옆] [초=3] [스크린샷 0/1]
//   줌으로 카메라 Pitch를 맞추고 (이동하며) 매 프레임 잰다:
//   총구의 화면 위치(카메라 기준 오른쪽·위, cm), 프레임 사이 최대 이동, 오른손이 IK 목표에 못 미친 거리, 팔꿈치 튐.

#include "CoreMinimal.h"
#include "DevCommands/PlayerTestIsolation.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Player/PlayerCharacter.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Animation/PlayerAnim.h"
#include "Weapon/Weapon.h"

namespace
{
	UWorld* FindGameWorld()
	{
		if (GEngine)
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
				if (Context.World() && Context.World()->IsGameWorld())
					return Context.World();
		return nullptr;
	}

	struct FADSViewState
	{
		float T = 0.0f;
		int32 N = 0;
		FVector2D Min = FVector2D(1e9), Max = FVector2D(-1e9), Sum = FVector2D::ZeroVector;
		FVector2D Last = FVector2D::ZeroVector;
		float MaxStep = 0.0f;
		float MaxReach = 0.0f, SumReach = 0.0f;
		FVector LastElbow = FVector::ZeroVector;
		float MaxElbowStep = 0.0f;
		FVector LastShoulder = FVector::ZeroVector, LastChest = FVector::ZeroVector;
		float MaxShoulderStep = 0.0f, MaxChestStep = 0.0f;
		int32 BigSteps = 0;
		FVector SumHead = FVector::ZeroVector, SumShoulder = FVector::ZeroVector, SumCam = FVector::ZeroVector, SumHand = FVector::ZeroVector;
		bool bHasLast = false;
		bool bShot = false;
	};

	void TestADSView(const TArray<FString>& Args)
	{
		UWorld* World = FindGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APlayerCharacter* Player = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!Player || !Player->GetWeaponComp())
			return;
		PlayerTestIsolation::Isolate(Player);
		const float Pitch = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.0f;
		const int32 Move = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0;
		const float Duration = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 3.0f;
		const bool bShot = Args.Num() > 3 && FCString::Atoi(*Args[3]) != 0;
		Player->UnCrouch();
		Player->GetWeaponComp()->SetAimState(EAimState::ADS);
		FRotator Rot = PC->GetControlRotation();
		Rot.Pitch = Pitch;
		PC->SetControlRotation(Rot);

		TSharedRef<FADSViewState> St = MakeShared<FADSViewState>();
		TWeakObjectPtr<APlayerController> WeakPC(PC);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPC, St, Pitch, Move, Duration, bShot](float Dt)
		{
			APlayerController* C = WeakPC.Get();
			APlayerCharacter* P = C ? Cast<APlayerCharacter>(C->GetPawn()) : nullptr;
			const UPlayerAnim* Anim = P && P->GetMesh() ? Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance()) : nullptr;
			const AWeapon* Gun = P && P->GetWeaponComp() ? P->GetWeaponComp()->GetCurrentWeapon() : nullptr;
			if (!Anim || !Gun || !P->GetCamera())
				return false;
			St->T += Dt;
			FRotator R = C->GetControlRotation();
			R.Pitch = Pitch;
			C->SetControlRotation(R);
			const float MoveTime = Duration - 1.0f;
			if (Move != 0 && St->T > 0.5f && St->T < 0.5f + MoveTime)
				P->AddMovementInput(FRotator(0.0f, R.Yaw + (Move == 2 ? 90.0f : 0.0f), 0.0f).Vector(), 1.0f);

			// 줌이 다 켜진 뒤부터 잰다
			if (St->T > 0.5f && Anim->ADSLockAlpha >= 1.0f)
			{
				const UCameraComponent* Cam = P->GetCamera();
				const FTransform CamTM(C->GetControlRotation(), Cam->GetComponentLocation());
				const FVector MzCam = CamTM.InverseTransformPosition(Gun->GetMuzzleTransform().GetLocation());
				const FVector2D Screen(MzCam.Y, MzCam.Z);
				St->Min = FVector2D::Min(St->Min, Screen);
				St->Max = FVector2D::Max(St->Max, Screen);
				St->Sum += Screen;
				const USkeletalMeshComponent* Mesh = P->GetMesh();
				const FVector Hand = Mesh->GetSocketLocation(TEXT("hand_r"));
				const FVector Target = Mesh->GetComponentTransform().TransformPosition(Anim->ADSHandTargetCS.GetLocation());
				const float Reach = FVector::Dist(Hand, Target);
				St->MaxReach = FMath::Max(St->MaxReach, Reach);
				St->SumReach += Reach;
				// 팔꿈치는 캡슐 기준으로 잰다 (이동 자체는 빼고 팔의 튐만)
				const FVector Elbow = P->GetActorTransform().InverseTransformPosition(Mesh->GetSocketLocation(TEXT("lowerarm_r")));
				const FVector Shoulder = P->GetActorTransform().InverseTransformPosition(Mesh->GetSocketLocation(TEXT("upperarm_r")));
				const FVector Chest = P->GetActorTransform().InverseTransformPosition(Mesh->GetSocketLocation(TEXT("spine_05")));
				if (St->bHasLast)
				{
					St->MaxStep = FMath::Max(St->MaxStep, float(FVector2D::Distance(Screen, St->Last)));
					const float ElbowStep = FVector::Dist(Elbow, St->LastElbow);
					St->MaxElbowStep = FMath::Max(St->MaxElbowStep, ElbowStep);
					St->MaxShoulderStep = FMath::Max(St->MaxShoulderStep, float(FVector::Dist(Shoulder, St->LastShoulder)));
					St->MaxChestStep = FMath::Max(St->MaxChestStep, float(FVector::Dist(Chest, St->LastChest)));
					if (ElbowStep > 3.0f)
					{
						St->BigSteps++;
						const FTransform CompTM = Mesh->GetComponentTransform();
						UE_LOG(LogTemp, Display, TEXT("[ADSView] 팔꿈치 튐 t=%.2f %.1fcm 어깨이동=%.1f 속도=%.0f | 컴포넌트공간 어깨=%s 손목표=%s 팔꿈치=%s 손=%s | 메시Yaw(캡슐기준)=%.1f"),
							St->T, ElbowStep, FVector::Dist(Shoulder, St->LastShoulder), P->GetVelocity().Size2D(),
							*CompTM.InverseTransformPosition(Mesh->GetSocketLocation(TEXT("upperarm_r"))).ToCompactString(),
							*Anim->ADSHandTargetCS.GetLocation().ToCompactString(),
							*CompTM.InverseTransformPosition(Mesh->GetSocketLocation(TEXT("lowerarm_r"))).ToCompactString(),
							*CompTM.InverseTransformPosition(Hand).ToCompactString(),
							FRotator::NormalizeAxis(Mesh->GetComponentRotation().Yaw - P->GetActorRotation().Yaw));
					}
				}
				St->Last = Screen;
				St->LastElbow = Elbow;
				St->LastShoulder = Shoulder;
				St->SumShoulder += Shoulder;
				St->SumHead += P->GetActorTransform().InverseTransformPosition(Mesh->GetSocketLocation(TEXT("head")));
				St->SumCam += P->GetActorTransform().InverseTransformPosition(Cam->GetComponentLocation());
				St->SumHand += P->GetActorTransform().InverseTransformPosition(Hand);
				St->LastChest = Chest;
				St->bHasLast = true;
				St->N++;
			}
			if (bShot && !St->bShot && St->T > 0.5f + MoveTime * 0.6f)
			{
				St->bShot = true;
				C->ConsoleCommand(TEXT("shot showui"));
			}
			if (St->T < Duration)
				return true;
			const float N = FMath::Max(1, St->N);
			UE_LOG(LogTemp, Display, TEXT("[ADSView] Pitch=%.0f 이동=%d 프레임=%d | 총구 화면(오른쪽,위cm) 평균=(%.1f,%.1f) 범위 오른쪽 %.1f~%.1f 위 %.1f~%.1f 프레임최대이동=%.2f | 손 목표 못미침 평균=%.2f 최대=%.2f | 팔꿈치 프레임최대이동=%.2f (3cm 넘게 튄 프레임 %d) 어깨 %.2f 가슴 %.2f"),
				Pitch, Move, St->N, St->Sum.X / N, St->Sum.Y / N, St->Min.X, St->Max.X, St->Min.Y, St->Max.Y, St->MaxStep,
				St->SumReach / N, St->MaxReach, St->MaxElbowStep, St->BigSteps, St->MaxShoulderStep, St->MaxChestStep);
			UE_LOG(LogTemp, Display, TEXT("[ADSView] 캡슐 기준 평균(앞,오른쪽,위) 카메라=%s 머리=%s 오른어깨=%s 오른손=%s"),
				*(St->SumCam / N).ToCompactString(), *(St->SumHead / N).ToCompactString(), *(St->SumShoulder / N).ToCompactString(), *(St->SumHand / N).ToCompactString());
			P->GetWeaponComp()->SetAimState(EAimState::None);
			return false;
		}));
	}

	FAutoConsoleCommand TestADSViewCmd(
		TEXT("za.TestADSView"),
		TEXT("PIE: za.TestADSView <Pitch> [이동 0=정지 1=앞 2=옆] [초=3] [스크린샷 0/1] — 줌 총 화면 위치·튐·손 도달을 잰다."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&TestADSView));
}
