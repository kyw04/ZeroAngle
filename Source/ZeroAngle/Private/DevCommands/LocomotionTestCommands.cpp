// PIE에서 이동 애니메이션을 사람 입력 없이 재현하는 디버그 콘솔 명령.
// za.TestAimMove <각도> <이동 초> [웅크림 0/1] : 견착 후 카메라 기준 각도(0=앞, 90=오른쪽, 180=뒤)로 이동하다 멈춘다.
// za.TestAimTurn <각도> [초] [웅크림 0/1]     : 견착 후 제자리에서 카메라 Yaw를 각도만큼 돌린다.
#include "CoreMinimal.h"
#include "DevCommands/PlayerTestIsolation.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/PlayerCharacter.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Weapon/WeaponTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/AnimSequence.h"
#include "Modules/ModuleManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/PlayerAnim.h"
#include "Weapon/Weapon.h"
#include "Camera/CameraComponent.h"
#include "Character/ShooterMoveComponent.h"
#include "AnimationRuntime.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	// 에디터 콘솔에서 실행하면 에디터 월드가 넘어올 수 있어, PIE/게임 월드를 우선 찾는다.
	UWorld* ResolveGameWorld(UWorld* World)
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
		return World;
	}

	APlayerCharacter* FindPlayer(UWorld*& World)
	{
		World = ResolveGameWorld(World);
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APlayerCharacter* P = PC ? Cast<APlayerCharacter>(PC->GetPawn()) : nullptr;
		PlayerTestIsolation::Isolate(P);	// 맵에 놓인 적이 쏘거나 길·카메라를 막지 않게
		return P;
	}

	void StartAim(APlayerCharacter* Player, bool bCrouch)
	{
		if (UShooterWeaponComponent* Weapon = Player->GetWeaponComp())
			Weapon->SetAimState(EAimState::Shoulder);
		if (bCrouch)
			Player->Crouch();
		else
			Player->UnCrouch();
	}

	// 디딘 발 미끄러짐 측정: 발(ball_l/r)이 서 있을 때 높이 + 2cm 안에 있으면 디딘 것으로 보고 수평 속도를 모은다.
	// 구간: 0=출발(입력 후 1초), 1=정속(그 뒤 입력 끝까지), 2=정지(입력 끝 후 1.2초). 결과는 구간별 중앙값(cm/s).
	struct FFootSlideSampler
	{
		static constexpr int32 NumFeet = 2;
		const FName Bones[NumFeet] = { TEXT("ball_l"), TEXT("ball_r") };
		float RestHeight[NumFeet] = { TNumericLimits<float>::Max(), TNumericLimits<float>::Max() };
		FVector LastPos[NumFeet];
		FVector LastLocalPos[NumFeet];
		bool bHasLast = false;
		TArray<float> Speeds[3];
		bool bInputEndLogged = false;

		void Sample(const APlayerCharacter* Player, float DeltaTime, int32 Phase)
		{
			const USkeletalMeshComponent* Mesh = Player->GetMesh();
			if (!Mesh || DeltaTime <= 0.0f)
				return;
			const float FloorZ = Player->GetActorLocation().Z - Player->GetSimpleCollisionHalfHeight();
			for (int32 i = 0; i < NumFeet; ++i)
			{
				const FVector Pos = Mesh->GetSocketLocation(Bones[i]);
				const float Height = Pos.Z - FloorZ;
				if (Phase == INDEX_NONE)
					RestHeight[i] = FMath::Min(RestHeight[i], Height);
				else if (bHasLast && Height < RestHeight[i] + 2.0f)
					Speeds[Phase].Add(FVector::Dist2D(Pos, LastPos[i]) / DeltaTime);
				// 정지 구간: 발이 마지막으로 움직인 시각(정착 시간)과 발을 든 횟수
				// 몸(루트 본) 기준 발 위치로 잰다: 카메라·몸이 돌아 발이 월드에서 움직이는 것은 빼고 발을 고쳐 딛는 것만 본다.
				const FTransform RootT = Mesh->GetSocketTransform(Mesh->GetBoneName(0), RTS_Component);
				const FVector LocalPos = RootT.InverseTransformPosition(Mesh->GetSocketTransform(Bones[i], RTS_Component).GetLocation());
				if (Phase == 2 && bHasLast)
				{
					const float FootSpeed = FVector::Dist(LocalPos, LastLocalPos[i]) / DeltaTime;
					if (FootSpeed > 5.0f)
						SettleTime = StopElapsed;
					const int32 Bucket = FMath::Min(FMath::FloorToInt(StopElapsed / 0.1f), 19);
					Travel[Bucket] += FVector::Dist(LocalPos, LastLocalPos[i]);
					const bool bLifted = Height > RestHeight[i] + 3.0f;
					if (bLifted && !bWasLifted[i])
						++StopLifts;
					bWasLifted[i] = bLifted;
				}
				LastPos[i] = Pos;
				LastLocalPos[i] = LocalPos;
			}
			if (Phase != INDEX_NONE)
				for (FBoneTrack& Track : BoneTracks)
					Track.Sample(Mesh, DeltaTime, Phase, StopElapsed);
			if (Phase == 2)
				StopElapsed += DeltaTime;
			bHasLast = true;
		}

		// 몸 튐 측정: 뼈의 (부모 기준) 각가속도·선가속도 최대값. 튀는 순간은 속도가 한 프레임에 크게 바뀌어 가속도가 솟는다.
		// 루트=몸 전체 회전(Offset Root Bone), 골반=루트 기준, 가슴=골반 기준(상체만), 머리=가슴 기준.
		struct FBoneTrack
		{
			const TCHAR* Label;
			FName Bone;
			FName Parent;	// None이면 컴포넌트 기준
			FVector LastP = FVector::ZeroVector, LastV = FVector::ZeroVector, LastW = FVector::ZeroVector;
			FQuat LastQ = FQuat::Identity;
			int32 N = 0;
			float MaxAng[3] = {}, MaxLin[3] = {};
			float MaxAngT = 0.0f, MaxLinT = 0.0f;

			void Sample(const USkeletalMeshComponent* Mesh, float Dt, int32 Phase, float StopT)
			{
				if (Mesh->GetBoneIndex(Bone) == INDEX_NONE)
					return;
				FTransform T = Mesh->GetSocketTransform(Bone, RTS_Component);
				if (!Parent.IsNone())
					T = T.GetRelativeTransform(Mesh->GetSocketTransform(Parent, RTS_Component));
				const FVector P = T.GetLocation();
				const FQuat Q = T.GetRotation();
				FVector Axis; float Angle;
				FQuat Delta = Q * LastQ.Inverse();
				Delta.EnforceShortestArcWith(FQuat::Identity);
				Delta.ToAxisAndAngle(Axis, Angle);
				const FVector W = Axis * FMath::RadiansToDegrees(Angle) / Dt;
				const FVector V = (P - LastP) / Dt;
				if (N >= 2)
				{
					const float Ang = (W - LastW).Size() / Dt;
					const float Lin = (V - LastV).Size() / Dt;
					if (Ang > MaxAng[Phase]) { MaxAng[Phase] = Ang; if (Phase == 2) MaxAngT = StopT; }
					if (Lin > MaxLin[Phase]) { MaxLin[Phase] = Lin; if (Phase == 2) MaxLinT = StopT; }
				}
				LastP = P; LastQ = Q; LastV = V; LastW = W;
				++N;
			}
		};
		FBoneTrack BoneTracks[4] = {
			{ TEXT("루트"), TEXT("root"), NAME_None },
			{ TEXT("골반"), TEXT("pelvis"), TEXT("root") },
			{ TEXT("가슴"), TEXT("spine_05"), TEXT("pelvis") },
			{ TEXT("머리"), TEXT("head"), TEXT("spine_05") },
		};
		float StopElapsed = 0.0f;
		float SettleTime = 0.0f;
		int32 StopLifts = 0;
		float Travel[20] = {};
		bool bWasLifted[NumFeet] = { false, false };

		static float Median(TArray<float> Values)
		{
			if (Values.IsEmpty())
				return -1.0f;
			Values.Sort();
			return Values[Values.Num() / 2];
		}

		void Report(float Angle) const
		{
			UE_LOG(LogTemp, Display, TEXT("[FootSlide] 각도=%.0f 출발=%.0f 정속=%.0f 정지=%.0f (샘플 %d/%d/%d, cm/s) 정착=%.2fs 발듦=%d"),
				Angle, Median(Speeds[0]), Median(Speeds[1]), Median(Speeds[2]), Speeds[0].Num(), Speeds[1].Num(), Speeds[2].Num(), SettleTime, StopLifts);
			FString Line;
			for (float V : Travel)
				Line += FString::Printf(TEXT("%.0f "), V);
			UE_LOG(LogTemp, Display, TEXT("[FootTravel] 0.1초별 두 발 이동(cm, 몸 기준): %s"), *Line);
			for (const FBoneTrack& Track : BoneTracks)
				UE_LOG(LogTemp, Display, TEXT("[BodyPop] %s 각가속 걷기=%.0f 정지=%.0f@%.2fs | 선가속 걷기=%.0f 정지=%.0f@%.2fs"),
					Track.Label, Track.MaxAng[1], Track.MaxAng[2], Track.MaxAngT, Track.MaxLin[1], Track.MaxLin[2], Track.MaxLinT);
		}
	};

	void TestAimMove(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		if (!Player || Args.Num() < 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법(PIE 중): za.TestAimMove <각도> <이동 초> [웅크림 0/1] [늦은 각도] [늦은 초]"));
			return;
		}
		const float Angle = FCString::Atof(*Args[0]);
		const float MainTime = FCString::Atof(*Args[1]);
		const bool bCrouch = Args.Num() > 2 && FCString::Atoi(*Args[2]) != 0;
		// 한 키를 늦게 떼는 경우: 이동 끝에 <늦은 각도>로 <늦은 초>만큼 더 누른다 (예: 45로 가다 0으로 0.05초).
		const bool bLate = Args.Num() > 4;
		const float LateAngle = bLate ? FCString::Atof(*Args[3]) : Angle;
		const float LateTime = bLate ? FCString::Atof(*Args[4]) : 0.0f;
		const float MoveTime = MainTime + LateTime;
		StartAim(Player, bCrouch);
		UE_LOG(LogTemp, Display, TEXT("[Test] AimMove 시작 각도=%.0f 이동=%.2fs 웅크림=%d 늦은각도=%.0f 늦은시간=%.2f"), Angle, MainTime, bCrouch, LateAngle, LateTime);

		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		// 견착 전환이 끝나도록 0.3초 기다린 뒤 이동. 입력이 끝난 뒤에도 정지 구간 측정을 위해 1.2초 더 돈다.
		TSharedRef<FFootSlideSampler> Sampler = MakeShared<FFootSlideSampler>();
		TSharedRef<float> Elapsed = MakeShared<float>(-0.3f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Angle, MoveTime, MainTime, LateAngle, Elapsed, Sampler](float DeltaTime)
		{
			APlayerCharacter* P = WeakPlayer.Get();
			if (!P)
				return false;
			*Elapsed += DeltaTime;
			const float T = *Elapsed;
			if (T < 0.0f)
			{
				Sampler->Sample(P, DeltaTime, INDEX_NONE); // 서 있는 동안 발 높이 기준만 잡는다
				return true;
			}
			if (T < MoveTime)
			{
				const float Yaw = P->GetControlRotation().Yaw + (T < MainTime ? Angle : LateAngle);
				P->AddMovementInput(FRotator(0.0f, Yaw, 0.0f).Vector(), 1.0f);
				Sampler->Sample(P, DeltaTime, T < 1.0f ? 0 : 1);
				return true;
			}
			if (!Sampler->bInputEndLogged)
			{
				Sampler->bInputEndLogged = true;
				UE_LOG(LogTemp, Display, TEXT("[Test] AimMove 입력 끝"));
			}
			if (T < MoveTime + 2.0f)
			{
				Sampler->Sample(P, DeltaTime, 2);
				return true;
			}
			Sampler->Report(Angle);
			return false;
		}));
	}

	void TestAimTurn(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!Player || !PC || Args.Num() < 1)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법(PIE 중): za.TestAimTurn <각도> [초] [웅크림 0/1]"));
			return;
		}
		const float Angle = FCString::Atof(*Args[0]);
		const float Duration = Args.Num() > 1 ? FMath::Max(FCString::Atof(*Args[1]), 0.01f) : 0.3f;
		const bool bCrouch = Args.Num() > 2 && FCString::Atoi(*Args[2]) != 0;
		StartAim(Player, bCrouch);
		UE_LOG(LogTemp, Display, TEXT("[Test] AimTurn 시작 각도=%.0f 시간=%.2fs"), Angle, Duration);

		TWeakObjectPtr<APlayerController> WeakPC(PC);
		TSharedRef<float> Elapsed = MakeShared<float>(-0.3f);
		TSharedRef<float> NextLog = MakeShared<float>(0.f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPC, Angle, Duration, Elapsed, NextLog](float DeltaTime)
		{
			APlayerController* C = WeakPC.Get();
			if (!C)
				return false;
			// 총열이 조준선에서 얼마나 벗어났는지 0.1초마다 남긴다 (돌리는 중 + 끝난 뒤 1초)
			if (*Elapsed >= *NextLog && *Elapsed < Duration + 2.0f)
			{
				*NextLog += 0.05f;
				const APlayerCharacter* P = Cast<APlayerCharacter>(C->GetPawn());
				const UPlayerAnim* Anim = P && P->GetMesh() ? Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance()) : nullptr;
				if (Anim)
				{
					// 보이는 몸 방향: 루트 본 Yaw (메시가 -90 돌아 붙어 있어 +90 보정)
					const float RootYaw = P->GetMesh()->GetBoneTransform(0).Rotator().Yaw + 90.f;
					// 총구·카메라 Yaw 변화 속도(도/초): 총구 속도가 0에 가까운데 카메라는 돌고 있으면 총이 멈춘 것
					const AWeapon* Gun = P->GetWeaponComp() ? P->GetWeaponComp()->GetCurrentWeapon() : nullptr;
					const float MuzzleYaw = Gun ? Gun->GetMuzzleTransform().Rotator().Yaw : 0.f;
					const float CamYaw = C->GetControlRotation().Yaw;
					static float LastMuzzleYaw = 0.f, LastCamYaw = 0.f, LastT = -1.f;
					const float DtLog = (LastT >= 0.f && *Elapsed > LastT) ? *Elapsed - LastT : 0.f;
					const float MuzzleRate = DtLog > 0.f ? FMath::FindDeltaAngleDegrees(LastMuzzleYaw, MuzzleYaw) / DtLog : 0.f;
					const float CamRate = DtLog > 0.f ? FMath::FindDeltaAngleDegrees(LastCamYaw, CamYaw) / DtLog : 0.f;
					LastMuzzleYaw = MuzzleYaw; LastCamYaw = CamYaw; LastT = *Elapsed;
					// 허리가 옆으로 기운 각도: 골반→목 벡터가 루트(보이는 몸) 기준 좌우로 기운 정도 (+ = 오른쪽)
					const FTransform RootTM = P->GetMesh()->GetBoneTransform(0);
					const FVector Spine = P->GetMesh()->GetBoneLocation(TEXT("neck_01")) - P->GetMesh()->GetBoneLocation(TEXT("pelvis"));
					const FVector BodyRight = FRotator(0.f, RootYaw, 0.f).RotateVector(FVector::RightVector);
					const float SideLean = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Spine, BodyRight), Spine.Z));
					(void)RootTM;
					// 어깨선 기울기(+ = 오른 어깨가 낮음)와 가슴이 골반보다 돌아간 각도
					const FVector Shoulders = P->GetMesh()->GetBoneLocation(TEXT("upperarm_r")) - P->GetMesh()->GetBoneLocation(TEXT("upperarm_l"));
					const float ShoulderRoll = FMath::RadiansToDegrees(FMath::Atan2(-Shoulders.Z, Shoulders.Size2D()));
					const FVector Hips = P->GetMesh()->GetBoneLocation(TEXT("thigh_r")) - P->GetMesh()->GetBoneLocation(TEXT("thigh_l"));
					const float ChestTwist = FMath::FindDeltaAngleDegrees(FMath::RadiansToDegrees(FMath::Atan2(Hips.Y, Hips.X)), FMath::RadiansToDegrees(FMath::Atan2(Shoulders.Y, Shoulders.X)));
					UE_LOG(LogTemp, Display, TEXT("[AimTurn] t=%.2f 오차 Yaw=%.1f Pitch=%.1f 척추총각=%.1f 옆기울기=%.1f 어깨기울기=%.1f 가슴비틀림=%.1f 알파=%.2f 속도=%.0f 한도=%.0f 캡슐-카메라=%.1f 루트-카메라=%.1f 클립=%s 총구Yaw속도=%.0f 카메라Yaw속도=%.0f"),
						*Elapsed, Anim->DebugAimError.X, Anim->DebugAimError.Y, FMath::RadiansToDegrees(Anim->AimSpineRotation.Quaternion().GetAngle()) * Anim->AimSpineBoneCount, SideLean, ShoulderRoll, ChestTwist,
						Anim->AimSpineAlpha, Anim->AimCorrectionSpeed, Anim->AimSpineMaxYaw,
						FMath::FindDeltaAngleDegrees(C->GetControlRotation().Yaw, P->GetActorRotation().Yaw),
						FMath::FindDeltaAngleDegrees(C->GetControlRotation().Yaw, RootYaw), *GetNameSafe(Anim->DebugSelectedAnim), MuzzleRate, CamRate);
				}
			}
			const float Prev = FMath::Clamp(*Elapsed / Duration, 0.0f, 1.0f);
			*Elapsed += DeltaTime;
			if (*Elapsed < 0.0f)
				return true;
			const float Now = FMath::Clamp(*Elapsed / Duration, 0.0f, 1.0f);
			FRotator Rot = C->GetControlRotation();
			Rot.Yaw += Angle * (Now - Prev);
			C->SetControlRotation(Rot);
			if (*Elapsed >= Duration + 2.0f)
			{
				UE_LOG(LogTemp, Display, TEXT("[Test] AimTurn 끝"));
				return false;
			}
			return true;
		}));
	}

	// 애님 블루프린트 클래스의 접힌(Fold) 노드 상수 중 이름에 필터가 들어간 것을 텍스트로 로그에 남긴다.
	void DumpAnimConstants(const TArray<FString>& Args)
	{
		const FString Filter = Args.Num() > 0 ? Args[0] : FString();
		UClass* AnimClass = LoadObject<UClass>(nullptr, TEXT("/Game/Blueprint/ABP_TPSPlayer.ABP_TPSPlayer_C"));
		if (!AnimClass)
			return;
		const UScriptStruct* SparseStruct = AnimClass->GetSparseClassDataStruct();
		const void* SparseData = AnimClass->GetSparseClassData(EGetSparseClassDataMethod::ReturnIfNull);
		if (!SparseStruct || !SparseData)
		{
			UE_LOG(LogTemp, Display, TEXT("[Dump] 스파스 데이터 없음"));
			return;
		}
		for (TFieldIterator<FProperty> It(SparseStruct); It; ++It)
		{
			if (!Filter.IsEmpty() && !It->GetName().Contains(Filter))
				continue;
			FString Text;
			It->ExportTextItem_Direct(Text, It->ContainerPtrToValuePtr<void>(SparseData), nullptr, nullptr, PPF_None);
			UE_LOG(LogTemp, Display, TEXT("[Dump] %s (%s) = %s"), *It->GetName(), *It->GetCPPType(), *Text.Left(3000));
			if (const FStructProperty* StructProp = CastField<FStructProperty>(*It))
			{
				FString Fields;
				for (TFieldIterator<FProperty> Inner(StructProp->Struct); Inner; ++Inner)
					Fields += Inner->GetName() + TEXT(" ");
				UE_LOG(LogTemp, Display, TEXT("[Dump]   필드: %s"), *Fields.Left(3000));
			}
		}
	}

	// 이름에 <필터>가 들어간 애니메이션 시퀀스의 루트 회전(Yaw)을 0.1초 간격 누적값으로 로그에 남긴다.
	void MeasureRootYaw(const TArray<FString>& Args)
	{
		const FString Filter = Args.Num() > 0 ? Args[0] : FString(TEXT("Turn"));
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> Assets;
		Registry.GetAssetsByClass(UAnimSequence::StaticClass()->GetClassPathName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			if (!Asset.AssetName.ToString().Contains(Filter))
				continue;
			const UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(Asset.GetAsset());
			if (!Seq)
				continue;
			FString Line;
			const float Length = Seq->GetPlayLength();
			for (float T = 0.1f; T < Length + 0.05f; T += 0.1f)
			{
				const float Yaw = Seq->ExtractRootMotionFromRange(0.0, FMath::Min(T, Length), FAnimExtractContext()).Rotator().Yaw;
				Line += FString::Printf(TEXT("%.0f "), Yaw);
			}
			UE_LOG(LogTemp, Display, TEXT("[RootYaw] %s (%.2fs): %s"), *Asset.AssetName.ToString(), Length, *Line);
		}
	}

	FAutoConsoleCommand MeasureRootYawCmd(
		TEXT("za.MeasureRootYaw"),
		TEXT("이름에 <필터>가 들어간 애니메이션의 누적 루트 Yaw를 0.1초 간격으로 로그에 남긴다."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&MeasureRootYaw));

	FAutoConsoleCommand DumpAnimConstantsCmd(
		TEXT("za.DumpAnimConstants"),
		TEXT("ABP_TPSPlayer의 접힌 노드 상수 중 이름에 <필터>가 들어간 것을 로그에 남긴다."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&DumpAnimConstants));

	// 8방향(0,45,...,315)을 차례로 za.TestAimMove 한다. 방향 사이에 1초 쉰다.
	void TestAimMoveAll(const TArray<FString>& Args, UWorld* World)
	{
		const FString MoveTime = Args.Num() > 0 ? Args[0] : FString(TEXT("3"));
		const FString Crouch = Args.Num() > 1 ? Args[1] : FString(TEXT("0"));
		const float Step = 0.3f + FCString::Atof(*MoveTime) + 1.2f + 1.0f;
		TWeakObjectPtr<UWorld> WeakWorld(ResolveGameWorld(World));
		for (int32 i = 0; i < 8; ++i)
		{
			const FString Angle = FString::FromInt(i * 45);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWorld, Angle, MoveTime, Crouch](float)
			{
				if (UWorld* W = WeakWorld.Get())
					TestAimMove({ Angle, MoveTime, Crouch }, W);
				return false;
			}), i * Step);
		}
	}

	// PIE: 플레이어 ABP의 애님 노드(구조체 이름에 <노드> 포함) 속성을 읽거나 바꾼다. za.AnimNodeProp <노드> <속성> [값]
	void AnimNodeProp(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		UAnimInstance* Anim = Player && Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;
		if (!Anim || Args.Num() < 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법(PIE 중): za.AnimNodeProp <노드 구조체 이름 일부> <속성> [값]"));
			return;
		}
		for (TFieldIterator<FStructProperty> It(Anim->GetClass()); It; ++It)
		{
			if (!It->Struct->GetName().Contains(Args[0]))
				continue;
			const FProperty* Prop = It->Struct->FindPropertyByName(FName(*Args[1]));
			if (!Prop)
			{
				UE_LOG(LogTemp, Warning, TEXT("[AnimNodeProp] %s에 %s 없음"), *It->Struct->GetName(), *Args[1]);
				continue;
			}
			void* Node = It->ContainerPtrToValuePtr<void>(Anim);
			void* Value = Prop->ContainerPtrToValuePtr<void>(Node);
			if (Args.Num() > 2)
				Prop->ImportText_Direct(*Args[2], Value, nullptr, PPF_None);
			FString Text;
			Prop->ExportTextItem_Direct(Text, Value, nullptr, nullptr, PPF_None);
			UE_LOG(LogTemp, Display, TEXT("[AnimNodeProp] %s.%s.%s = %s"), *It->GetName(), *It->Struct->GetName(), *Args[1], *Text);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs AnimNodePropCmd(
		TEXT("za.AnimNodeProp"),
		TEXT("PIE: 플레이어 ABP 애님 노드 속성 읽기/쓰기. <노드 구조체 이름 일부> <속성> [값]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AnimNodeProp));

	// 카메라를 돌리며 이동하다 멈추는 경우들을 <배속>마다 차례로 돌린다 (za.AimStopPlayRate 비교용).
	void TestAimStopBatch(const TArray<FString>& Args, UWorld* World)
	{
		TArray<FString> Rates = Args;
		if (Rates.IsEmpty())
			Rates.Add(TEXT("1"));
		struct FCase { const TCHAR* Angle; const TCHAR* Move; const TCHAR* Turn; const TCHAR* TurnTime; };
		static const FCase Cases[] = {
			{ TEXT("90"), TEXT("1.2"), TEXT("90"), TEXT("1.5") },
			{ TEXT("90"), TEXT("0.8"), TEXT("60"), TEXT("0.8") },
			{ TEXT("270"), TEXT("1.0"), TEXT("-90"), TEXT("1.3") },
			{ TEXT("270"), TEXT("0.7"), TEXT("-60"), TEXT("0.7") },
			{ TEXT("0"), TEXT("1.1"), TEXT("70"), TEXT("1.1") },
			{ TEXT("180"), TEXT("0.9"), TEXT("-70"), TEXT("0.9") },
		};
		TWeakObjectPtr<UWorld> WeakWorld(ResolveGameWorld(World));
		float Delay = 0.0f;
		for (const FString& Rate : Rates)
		{
			for (const FCase& Case : Cases)
			{
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWorld, Rate, Case](float)
				{
					UWorld* W = WeakWorld.Get();
					if (!W)
						return false;
					if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("za.AimStopPlayRate")))
						Var->Set(*Rate, ECVF_SetByConsole);
					UE_LOG(LogTemp, Display, TEXT("[Batch] 배속=%s"), *Rate);
					TestAimMove({ Case.Angle, Case.Move }, W);
					TestAimTurn({ Case.Turn, Case.TurnTime }, W);
					return false;
				}), Delay);
				Delay += 0.3f + FCString::Atof(Case.Move) + 2.0f + 1.0f;
			}
		}
	}

	// 견착 후 카메라 Pitch를 <각도>로 맞추고, 1.5초 동안 0.25초마다 총구-조준점 오차와 상체 보정을 로그에 남긴다.
	// za.TestAimPitch <Pitch> [모드: 0=견착, 1=정조준, 2=해제] [웅크림 0/1]
	void TestAimPitch(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		if (!PC)
			return;
		const float Pitch = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.0f;
		const int32 Mode = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 0;
		const bool bCrouch = Args.Num() > 2 && FCString::Atoi(*Args[2]) != 0;
		StartAim(Player, bCrouch);
		if (UShooterWeaponComponent* Weapon = Player->GetWeaponComp())
			Weapon->SetAimState(Mode == 1 ? EAimState::ADS : Mode == 2 ? EAimState::None : EAimState::Shoulder);
		FRotator Rot = PC->GetControlRotation();
		Rot.Pitch = Pitch;
		PC->SetControlRotation(Rot);
		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		for (int32 i = 1; i <= 6; ++i)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Pitch, i](float)
			{
				const APlayerCharacter* P = WeakPlayer.Get();
				const UPlayerAnim* Anim = P && P->GetMesh() ? Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance()) : nullptr;
				if (Anim)
				{
					UE_LOG(LogTemp, Display, TEXT("[AimPitch] 목표=%.0f t=%.2f 오차 Yaw=%.2f Pitch=%.2f 알파=%.2f 본회전=%s"),
						Pitch, i * 0.25f, Anim->DebugAimError.X, Anim->DebugAimError.Y, Anim->AimSpineAlpha,
						*Anim->AimSpineRotation.ToCompactString());
					// 카메라가 총열 연장선(조준선)에서 얼마나 벗어나 있는지: 총구→카메라 벡터를 카메라 좌우·위 축에 투영
					const UShooterWeaponComponent* WComp = P->GetWeaponComp();
					const AWeapon* Gun = WComp ? WComp->GetCurrentWeapon() : nullptr;
					if (Gun && P->GetCamera())
					{
						const FTransform Mz = Gun->GetMuzzleTransform();
						const UCameraComponent* Cam = P->GetCamera();
						const FVector ToCam = Cam->GetComponentLocation() - Mz.GetLocation();
						const FVector Bore = Mz.GetUnitAxis(EAxis::X);
						const float Behind = -FVector::DotProduct(ToCam, Bore);
						const FVector Perp = ToCam + Bore * Behind;
						UE_LOG(LogTemp, Display, TEXT("[AimCam] 총구 뒤로 %.1fcm, 조준선에서 벗어남 좌우=%.1f 위아래=%.1f (카메라 기준), FOV=%.0f"),
							Behind, FVector::DotProduct(Perp, Cam->GetRightVector()), FVector::DotProduct(Perp, Cam->GetUpVector()), Cam->FieldOfView);
					}
				}
				return false;
			}), i * 0.25f);
		}
	}

	// 허리 비틀림: 어깨선(clavicle_l→clavicle_r)의 Yaw가 하체(루트) 방향에서 벗어난 각도(도)
	float WaistTwist(const APlayerCharacter* P)
	{
		const USkeletalMeshComponent* M = P->GetMesh();
		const FVector Shoulders = M->GetBoneLocation(TEXT("clavicle_r")) - M->GetBoneLocation(TEXT("clavicle_l"));
		const float RootYaw = M->GetBoneTransform(0).Rotator().Yaw + 90.f;
		return FMath::FindDeltaAngleDegrees(RootYaw + 90.f, Shoulders.Rotation().Yaw);
	}

	// 견착을 켜는 즉시 카메라를 <도/초>로 <초> 동안 돌리고, 매 프레임 카메라·캡슐·보이는 몸(루트)·총구의 Yaw 회전 속도를 남긴다.
	// 어느 하나가 잠깐 0 가까이 떨어지면 그 순간 "멈췄다 이어 가는" 것이다. za.TestAimStartTurn <도/초> <초> [조준 0=이미 견착 중 1=지금 켬]
	void TestAimStartTurn(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		if (!PC || !Player->GetWeaponComp())
			return;
		const float Rate = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 90.f;
		const float Dur = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
		const bool bStartAimNow = Args.Num() < 3 || FCString::Atoi(*Args[2]) != 0;
		if (bStartAimNow)
			Player->GetWeaponComp()->SetAimState(EAimState::Shoulder);
		struct FPrev { bool bValid = false; float Cam = 0, Cap = 0, Root = 0, Muzzle = 0; float T = 0; FQuat Chest = FQuat::Identity, Head = FQuat::Identity; };
		TSharedRef<FPrev> Prev = MakeShared<FPrev>();
		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		UE_LOG(LogTemp, Display, TEXT("[StartTurn] 시작 속도=%.0f 시간=%.2f"), Rate, Dur);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Prev, Rate, Dur](float Dt)
		{
			APlayerCharacter* P = WeakPlayer.Get();
			APlayerController* C = P ? Cast<APlayerController>(P->GetController()) : nullptr;
			if (!C)
				return false;
			if (Prev->T < Dur)
			{
				FRotator R = C->GetControlRotation();
				R.Yaw += Rate * Dt;
				C->SetControlRotation(R);
			}
			const AWeapon* Gun = P->GetWeaponComp()->GetCurrentWeapon();
			const float Cam = C->GetControlRotation().Yaw;
			const float Cap = P->GetActorRotation().Yaw;
			const float Root = P->GetMesh()->GetBoneTransform(0).Rotator().Yaw + 90.f;
			const float Muzzle = Gun ? Gun->GetMuzzleTransform().Rotator().Yaw : 0.f;
			// 가슴·머리의 회전 속도(축 무관, 도/초). 카메라와 같은 속도로 고르면 상체가 흔들리지 않는 것
			const FQuat Chest = P->GetMesh()->GetBoneQuaternion(TEXT("spine_05"));
			const FQuat Head = P->GetMesh()->GetBoneQuaternion(TEXT("head"));
			const UPlayerAnim* Anim = Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance());
			const FVector Torso = P->GetMesh()->GetBoneLocation(TEXT("neck_01")) - P->GetMesh()->GetBoneLocation(TEXT("pelvis"));
			const float SideLean = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Torso, FRotator(0.f, Root, 0.f).RotateVector(FVector::RightVector)), Torso.Z));
			if (Prev->bValid && Dt > 0.f)
			{
				auto R = [Dt](float A, float B) { return FMath::FindDeltaAngleDegrees(A, B) / Dt; };
				UE_LOG(LogTemp, Display, TEXT("[StartTurn] t=%.3f 카메라=%.0f 캡슐=%.0f 몸=%.0f 총구=%.0f 가슴=%.0f 머리=%.0f (도/초) | 총열오차 Yaw=%.1f 알파=%.2f 몸지연=%.1f 옆꺾임=%.1f 비틀림=%.0f 클립=%s"),
					Prev->T, R(Prev->Cam, Cam), R(Prev->Cap, Cap), R(Prev->Root, Root), R(Prev->Muzzle, Muzzle),
					FMath::RadiansToDegrees(Prev->Chest.AngularDistance(Chest)) / Dt, FMath::RadiansToDegrees(Prev->Head.AngularDistance(Head)) / Dt,
					Anim ? Anim->DebugAimError.X : 0.f, Anim ? Anim->AimSpineAlpha : 0.f, FMath::FindDeltaAngleDegrees(Cam, Root), SideLean, WaistTwist(P),
					Anim ? *GetNameSafe(Anim->DebugSelectedAnim) : TEXT("-"));
			}
			Prev->bValid = true; Prev->Cam = Cam; Prev->Cap = Cap; Prev->Root = Root; Prev->Muzzle = Muzzle; Prev->Chest = Chest; Prev->Head = Head;
			Prev->T += Dt;
			return Prev->T < Dur + 0.6f;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs TestAimStartTurnCmd(
		TEXT("za.TestAimStartTurn"),
		TEXT("PIE: za.TestAimStartTurn <도/초> <초> [1=지금 견착 켬] — 매 프레임 카메라·캡슐·몸·총구 회전 속도를 기록한다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimStartTurn));

	// 조준 없이(지향) 카메라 Yaw를 <각도>만큼 돌린 뒤 한 발 쏜다. 0.05초마다 1.5초 동안 몸-카메라 Yaw 차이와 지향 자세 여부를 남긴다.
	// za.TestHipFire <각도> [Pitch]
	void TestHipFire(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		UShooterWeaponComponent* Weapon = Player ? Player->GetWeaponComp() : nullptr;
		if (!PC || !Weapon)
			return;
		Weapon->SetAimState(EAimState::None);
		FRotator Rot = PC->GetControlRotation();
		Rot.Yaw = Player->GetActorRotation().Yaw + (Args.Num() > 0 ? FCString::Atof(*Args[0]) : 90.f);
		if (Args.Num() > 1)
			Rot.Pitch = FCString::Atof(*Args[1]);
		PC->SetControlRotation(Rot);
		Weapon->StartFire();
		Weapon->StopFire();
		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		TSharedRef<float> Elapsed = MakeShared<float>(0.f);
		TSharedRef<float> NextLog = MakeShared<float>(0.f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Elapsed, NextLog](float Dt)
		{
			APlayerCharacter* P = WeakPlayer.Get();
			const APlayerController* C = P ? Cast<APlayerController>(P->GetController()) : nullptr;
			if (!C)
				return false;
			*Elapsed += Dt;
			if (*Elapsed >= *NextLog)
			{
				*NextLog += 0.05f;
				const UPlayerAnim* Anim = P->GetMesh() ? Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance()) : nullptr;
				UE_LOG(LogTemp, Display, TEXT("[HipFire] t=%.2f 비틀림=%.0f 옆꺾임=%.1f 몸-카메라 Yaw=%.1f 지향자세=%d 탄=%d 상체알파=%.2f 총열오차 Yaw=%.1f Pitch=%.1f 보이는몸-카메라=%.1f 클립=%s 카메라위치=(%.1f,%.1f,%.1f)"),
					*Elapsed, WaistTwist(P), FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(P->GetMesh()->GetBoneLocation(TEXT("neck_01")) - P->GetMesh()->GetBoneLocation(TEXT("pelvis")), FRotator(0.f, P->GetMesh()->GetBoneTransform(0).Rotator().Yaw + 90.f, 0.f).RotateVector(FVector::RightVector)), (P->GetMesh()->GetBoneLocation(TEXT("neck_01")) - P->GetMesh()->GetBoneLocation(TEXT("pelvis"))).Z)),
						FMath::FindDeltaAngleDegrees(C->GetControlRotation().Yaw, P->GetActorRotation().Yaw),
					P->GetWeaponComp()->IsHipAiming() ? 1 : 0, P->GetWeaponComp()->GetCurrentWeapon() ? P->GetWeaponComp()->GetCurrentWeapon()->AmmoInMag : -1,
					Anim ? Anim->AimSpineAlpha : -1.f, Anim ? Anim->DebugAimError.X : 0.f, Anim ? Anim->DebugAimError.Y : 0.f,
					FMath::FindDeltaAngleDegrees(C->GetControlRotation().Yaw, P->GetMesh()->GetBoneTransform(0).Rotator().Yaw + 90.f),
					Anim ? *GetNameSafe(Anim->DebugSelectedAnim) : TEXT("-"),
					P->GetCamera()->GetComponentLocation().X, P->GetCamera()->GetComponentLocation().Y, P->GetCamera()->GetComponentLocation().Z);
			}
			return *Elapsed < 1.5f;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs TestHipFireCmd(
		TEXT("za.TestHipFire"),
		TEXT("PIE: za.TestHipFire <각도> [Pitch] — 조준 없이 카메라를 돌리고 한 발 쏜 뒤 몸이 돌아오는지 기록한다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestHipFire));

	// 견착 상태로 카메라 Pitch를 <시작>부터 <끝>까지 <간격>씩 바꾸며, 각 각도에서 1.5초 머문 뒤 마지막 0.7초 동안
	// 매 프레임 총열 오차와 척추 보정의 평균·흔들림(최대-최소)을 로그에 남긴다. 흔들림이 크면 애니메이션이 떨린다.
	// za.TestPitchSweep [시작=-80] [끝=80] [간격=10] [모드 0=견착 1=ADS]
	void TestPitchSweep(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		if (!PC)
			return;
		const float From = Args.Num() > 0 ? FCString::Atof(*Args[0]) : -80.f;
		const float To = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 80.f;
		const float Step = Args.Num() > 2 ? FMath::Max(1.f, FMath::Abs(FCString::Atof(*Args[2]))) : 10.f;
		const int32 Mode = Args.Num() > 3 ? FCString::Atoi(*Args[3]) : 0;
		StartAim(Player, false);
		if (UShooterWeaponComponent* Weapon = Player->GetWeaponComp())
			Weapon->SetAimState(Mode == 1 ? EAimState::ADS : EAimState::Shoulder);
		struct FState { float Pitch; float T = 0.f; int32 N = 0; float MinP = 1e9f, MaxP = -1e9f, SumP = 0.f, MinY = 1e9f, MaxY = -1e9f, SumAbsY = 0.f, MinS = 1e9f, MaxS = -1e9f; };
		TSharedRef<FState> St = MakeShared<FState>();
		St->Pitch = From;
		TWeakObjectPtr<APlayerController> WeakPC(PC);
		const float Dir = To >= From ? 1.f : -1.f;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPC, St, To, Step, Dir](float Dt)
		{
			APlayerController* C = WeakPC.Get();
			const APlayerCharacter* P = C ? Cast<APlayerCharacter>(C->GetPawn()) : nullptr;
			const UPlayerAnim* Anim = P && P->GetMesh() ? Cast<UPlayerAnim>(P->GetMesh()->GetAnimInstance()) : nullptr;
			if (!Anim)
				return false;
			FRotator Rot = C->GetControlRotation();
			Rot.Pitch = St->Pitch;
			C->SetControlRotation(Rot);
			St->T += Dt;
			if (St->T > 0.8f)
			{
				const float EP = Anim->DebugAimError.Y, EY = Anim->DebugAimError.X;
				const float S = FMath::RadiansToDegrees(Anim->AimSpineRotation.Quaternion().GetAngle()) * Anim->AimSpineBoneCount;
				St->N++; St->SumP += EP; St->SumAbsY += FMath::Abs(EY);
				St->MinP = FMath::Min(St->MinP, EP); St->MaxP = FMath::Max(St->MaxP, EP);
				St->MinY = FMath::Min(St->MinY, EY); St->MaxY = FMath::Max(St->MaxY, EY);
				St->MinS = FMath::Min(St->MinS, S); St->MaxS = FMath::Max(St->MaxS, S);
			}
			if (St->T < 1.5f)
				return true;
			const float N = FMath::Max(1, St->N);
			UE_LOG(LogTemp, Display, TEXT("[PitchSweep] 카메라Pitch=%.0f 총열오차 Pitch평균=%.1f 흔들림=%.1f | Yaw평균=%.1f 흔들림=%.1f | 척추보정 %.0f~%.0f (흔들림 %.1f)"),
				St->Pitch, St->SumP / N, St->MaxP - St->MinP, St->SumAbsY / N, St->MaxY - St->MinY, St->MinS, St->MaxS, St->MaxS - St->MinS);
			const float Next = St->Pitch + Step * Dir;
			if ((Dir > 0.f && Next > To + 0.01f) || (Dir < 0.f && Next < To - 0.01f))
				return false;
			const float Keep = Next;
			*St = FState();
			St->Pitch = Keep;
			return true;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs TestPitchSweepCmd(
		TEXT("za.TestPitchSweep"),
		TEXT("PIE: za.TestPitchSweep [시작=-80] [끝=80] [간격=10] [모드 0=견착 1=ADS] — 각도별 총열 오차와 떨림을 잰다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestPitchSweep));

	// 이동하며 카메라를 돌릴 때 허리 비틀림을 0.1초마다 로그에 남긴다.
	// 골반→가슴(spine_05), 가슴→머리의 Yaw 차이(도, 컴포넌트 공간)와 척추 보정값. 비틀림이 크면 허리가 꺾여 보인다.
	// za.TestAimTwist <이동 각도> <이동 초> <카메라 회전 각도> <회전 초> [pitch]
	void TestAimTwist(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		if (!PC || Args.Num() < 4)
			return;
		if (Args.Num() > 4)
		{
			FRotator Rot = PC->GetControlRotation();
			Rot.Pitch = FCString::Atof(*Args[4]);
			PC->SetControlRotation(Rot);
		}
		// 출발 전 정지 자세에서 골반→가슴 상대 회전을 기준으로 잡고, 이후 그 기준에서 벗어난 각도(허리가 비틀린 양)를 잰다
		const USkeletalMeshComponent* Mesh0 = Player->GetMesh();
		auto Rel = [](const USkeletalMeshComponent* Mesh)
		{
			return Mesh->GetSocketTransform(TEXT("pelvis"), RTS_Component).GetRotation().Inverse()
				* Mesh->GetSocketTransform(TEXT("spine_05"), RTS_Component).GetRotation();
		};
		const FQuat Base = Rel(Mesh0);
		TestAimMove({ Args[0], Args[1] }, World);
		TestAimTurn({ Args[2], Args[3] }, World);
		const float Duration = FCString::Atof(*Args[1]) + 1.0f;
		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		auto Elapsed = MakeShared<float>(0.0f);
		auto Next = MakeShared<float>(0.0f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, Elapsed, Next, Duration, Base, Rel](float Dt)
		{
			const APlayerCharacter* P = WeakPlayer.Get();
			const USkeletalMeshComponent* Mesh = P ? P->GetMesh() : nullptr;
			const UPlayerAnim* Anim = Mesh ? Cast<UPlayerAnim>(Mesh->GetAnimInstance()) : nullptr;
			if (!Anim)
				return false;
			*Elapsed += Dt;
			if (*Elapsed >= *Next)
			{
				*Next += 0.1f;
				const FQuat Delta = Base.Inverse() * Rel(Mesh);
				FVector Axis; float Angle;
				Delta.ToAxisAndAngle(Axis, Angle);
				const float Deg = FMath::RadiansToDegrees(FMath::UnwindRadians(Angle));
				// 골반 본 기준 회전 성분: X=척추 길이 방향 축 돌림(비틀림), Y·Z=앞뒤·옆 꺾임
				const FRotator R = Delta.Rotator();
				UE_LOG(LogTemp, Display, TEXT("[Twist] t=%.1f 전체=%.1f 축돌림(X)=%.1f Y꺾임=%.1f Z꺾임=%.1f 루트지연=%.1f 보정=%s 총구오차 Yaw=%.1f Pitch=%.1f"),
					*Elapsed, Deg, R.Roll, R.Pitch, R.Yaw, Anim->RootBoneYawOffset, *Anim->AimSpineRotation.ToCompactString(),
					Anim->DebugAimError.X, Anim->DebugAimError.Y);
			}
			return *Elapsed < Duration;
		}), 0.0f);
	}

	FAutoConsoleCommandWithWorldAndArgs TestAimTwistCmd(
		TEXT("za.TestAimTwist"),
		TEXT("PIE: 이동하며 카메라를 돌릴 때 골반→가슴→머리 Yaw 비틀림을 기록한다. <이동 각도> <이동 초> <회전 각도> <회전 초> [pitch]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimTwist));

	// 이동하다 견착: <각도>로 <초> 동안 이동한 뒤 견착을 켜고 계속 [초2] 동안 이동한다. 견착 앞뒤 1초 동안 매 프레임
	// 오른손이 카메라 기준·가슴(spine_05) 기준으로 움직인 속도(cm/초)와 보정 알파, 클립을 남긴다. 손이 튀면 속도가 한 프레임 크게 뛴다.
	// za.TestMoveThenAim <각도> <견착 전 이동 초> [견착 후 이동 초=1]
	void TestMoveThenAim(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		if (!Player || !Player->GetWeaponComp())
			return;
		const float Angle = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.f;
		const float Before = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
		const float After = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 1.f;
		Player->GetWeaponComp()->SetAimState(EAimState::None);
		struct FState { float T = 0; bool bAimed = false; bool bValid = false; FVector HandCam, HandChest, HandActor; };
		TSharedRef<FState> S = MakeShared<FState>();
		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		UE_LOG(LogTemp, Display, TEXT("[MoveAim] 시작 각도=%.0f 견착전=%.2f 견착후=%.2f"), Angle, Before, After);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, S, Angle, Before, After](float Dt)
		{
			APlayerCharacter* P = WeakPlayer.Get();
			if (!P)
				return false;
			S->T += Dt;
			const float T = S->T - Before; // 견착 시점 기준 시간
			if (T < After)
				P->AddMovementInput(FRotator(0.f, P->GetControlRotation().Yaw + Angle, 0.f).Vector(), 1.f);
			if (T >= 0.f && !S->bAimed)
			{
				S->bAimed = true;
				P->GetWeaponComp()->SetAimState(EAimState::Shoulder);
				UE_LOG(LogTemp, Display, TEXT("[MoveAim] 견착 켬"));
			}
			const USkeletalMeshComponent* M = P->GetMesh();
			const FVector Hand = M->GetBoneLocation(TEXT("hand_r"));
			const FVector HandCam = P->GetCamera()->GetComponentTransform().InverseTransformPosition(Hand);
			const FVector HandChest = M->GetBoneTransform(M->GetBoneIndex(TEXT("spine_05"))).InverseTransformPosition(Hand);
			const FVector HandActor = P->GetActorTransform().InverseTransformPosition(Hand);
			const UPlayerAnim* Anim = Cast<UPlayerAnim>(M->GetAnimInstance());
			if (S->bValid && Dt > 0.f && T > -0.5f)
			{
				UE_LOG(LogTemp, Display, TEXT("[MoveAim] t=%.3f 손(카메라기준)=%.0f 손(가슴기준)=%.0f 손(캡슐기준)=%.0f cm/초 | 보정알파=%.2f 속도=%.0f 총열오차=%.1f/%.1f 클립=%s 시간=%.2f"),
					T, FVector::Dist(HandCam, S->HandCam) / Dt, FVector::Dist(HandChest, S->HandChest) / Dt, FVector::Dist(HandActor, S->HandActor) / Dt,
					Anim ? Anim->AimSpineAlpha : -1.f, P->GetVelocity().Size2D(),
					Anim ? Anim->DebugAimError.X : 0.f, Anim ? Anim->DebugAimError.Y : 0.f,
					Anim ? *GetNameSafe(Anim->DebugSelectedAnim) : TEXT("-"), Anim ? Anim->DebugSelectedTime : 0.f);
			}
			S->bValid = true; S->HandCam = HandCam; S->HandChest = HandChest; S->HandActor = HandActor;
			return T < After + 0.8f;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs TestMoveThenAimCmd(
		TEXT("za.TestMoveThenAim"),
		TEXT("PIE: za.TestMoveThenAim <각도> <견착 전 이동 초> [견착 후 이동 초] — 이동하다 견착할 때 손이 튀는지 기록한다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestMoveThenAim));

	// 움직임별 발사 제한 확인: <모드 0=달리기 1=전력질주 2=걷기 토글 3=앉아서 달리기 4=견착 이동> 으로 1.2초 앞으로 가며
	// 0.7초에 한 발 쏜다. 그때의 속도·쏠 수 있는지·쏘기 전후 탄 수를 남긴다.
	void TestRunFire(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		UShooterWeaponComponent* Weapon = Player ? Player->GetWeaponComp() : nullptr;
		UShooterMoveComponent* Move = Player ? Player->GetMoveComp() : nullptr;
		if (!Weapon || !Move || !Weapon->GetCurrentWeapon())
			return;
		const int32 Mode = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 0;
		Weapon->SetAimState(Mode == 4 ? EAimState::Shoulder : EAimState::None);
		Move->bWalkToggled = Mode == 2;
		Move->bSprintHeld = Mode == 1;
		if (Mode == 3) Player->Crouch(); else Player->UnCrouch();
		TSharedRef<float> T = MakeShared<float>(0.f);
		TSharedRef<int32> AmmoBefore = MakeShared<int32>(0);
		TWeakObjectPtr<APlayerCharacter> WeakPlayer(Player);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPlayer, T, AmmoBefore, Mode](float Dt)
		{
			APlayerCharacter* P = WeakPlayer.Get();
			if (!P)
				return false;
			const float Prev = *T;
			*T += Dt;
			if (*T < 1.2f)
				P->AddMovementInput(FRotator(0.f, P->GetControlRotation().Yaw, 0.f).Vector(), 1.f);
			UShooterWeaponComponent* W = P->GetWeaponComp();
			if (Prev < 0.7f && *T >= 0.7f)
			{
				*AmmoBefore = W->GetCurrentWeapon()->AmmoInMag;
				W->StartFire();
				W->StopFire();
			}
			if (Prev < 1.0f && *T >= 1.0f)
			{
				UE_LOG(LogTemp, Display, TEXT("[RunFire] 모드=%d 속도=%.0f 쏠수있음=%d 전력질주=%d 탄 %d -> %d"), Mode, P->GetVelocity().Size2D(),
					W->CanFireWhileMoving() ? 1 : 0, P->GetMoveComp()->bSprintHeld ? 1 : 0, *AmmoBefore, W->GetCurrentWeapon()->AmmoInMag);
			}
			if (*T < 2.5f)
				return true;
			P->GetMoveComp()->bWalkToggled = false;
			P->GetMoveComp()->bSprintHeld = false;
			P->UnCrouch();
			W->SetAimState(EAimState::None);
			return false;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs TestRunFireCmd(
		TEXT("za.TestRunFire"),
		TEXT("PIE: za.TestRunFire <0=달리기 1=전력질주 2=걷기 3=앉아 이동 4=견착 이동> — 이동 중 한 발 쏘고 실제로 나갔는지 기록한다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestRunFire));

	// 머리가 조준점을 보는지: [웅크림 0/1] 로 견착한 뒤 카메라 Pitch -40/-20/0/20/40 에서 1초씩 머물고,
	// 얼굴 정면(참조 자세에서 앞을 보던 축)이 머리→조준점 방향과 몇 도 다른지(Pitch, Yaw)를 남긴다. +Pitch면 머리가 조준보다 위를 본다.
	void TestHeadAim(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		APlayerController* PC = Player ? Cast<APlayerController>(Player->GetController()) : nullptr;
		if (!PC || !Player->GetWeaponComp())
			return;
		const bool bCrouch = Args.Num() > 0 && FCString::Atoi(*Args[0]) != 0;
		StartAim(Player, bCrouch);
		Player->GetWeaponComp()->SetAimState(EAimState::Shoulder);
		const USkeletalMeshComponent* Mesh = Player->GetMesh();
		const int32 HeadIndex = Mesh->GetBoneIndex(TEXT("head"));
		if (HeadIndex == INDEX_NONE || !Mesh->GetSkinnedAsset())
			return;
		const FTransform RefHead = FAnimationRuntime::GetComponentSpaceTransformRefPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), HeadIndex);
		const FVector LocalFwd = RefHead.GetRotation().UnrotateVector(FVector(0, 1, 0));
		struct FState { int32 Step = 0; float T = 0; int32 N = 0; float SumP = 0, SumY = 0; };
		TSharedRef<FState> St = MakeShared<FState>();
		TWeakObjectPtr<APlayerController> WeakPC(PC);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakPC, St, HeadIndex, LocalFwd, bCrouch](float Dt)
		{
			APlayerController* C = WeakPC.Get();
			APlayerCharacter* P = C ? Cast<APlayerCharacter>(C->GetPawn()) : nullptr;
			if (!P)
				return false;
			const float Pitch = -40.f + 20.f * St->Step;
			FRotator Rot = C->GetControlRotation();
			Rot.Pitch = Pitch;
			C->SetControlRotation(Rot);
			St->T += Dt;
			if (St->T > 0.6f)
			{
				const FTransform Head = P->GetMesh()->GetBoneTransform(HeadIndex);
				const FVector Fwd = Head.GetRotation().RotateVector(LocalFwd);
				const FVector CamLoc = P->GetCamera()->GetComponentLocation();
				const FVector Aim = CamLoc + P->GetCamera()->GetForwardVector() * 2000.f;
				const FVector Want = (Aim - Head.GetLocation()).GetSafeNormal();
				St->SumP += Fwd.Rotation().Pitch - Want.Rotation().Pitch;
				St->SumY += FMath::FindDeltaAngleDegrees(Want.Rotation().Yaw, Fwd.Rotation().Yaw);
				St->N++;
			}
			if (St->T < 1.0f)
				return true;
			UE_LOG(LogTemp, Display, TEXT("[HeadAim] 웅크림=%d 카메라Pitch=%.0f 머리-조준 Pitch=%.1f Yaw=%.1f"), bCrouch ? 1 : 0, Pitch,
				St->SumP / FMath::Max(1, St->N), St->SumY / FMath::Max(1, St->N));
			St->T = 0; St->N = 0; St->SumP = St->SumY = 0;
			return ++St->Step < 5;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs TestHeadAimCmd(
		TEXT("za.TestHeadAim"),
		TEXT("PIE: za.TestHeadAim [웅크림 0/1] — 견착 중 위아래 각도별로 머리(얼굴 정면)가 조준점에서 벗어난 각도를 기록한다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestHeadAim));

	// PIE: 재장전을 시작하고 0.25초마다 총 스켈레탈 메시와 캐릭터 몽타주 상태를 기록한다.
	void TestReload(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		UShooterWeaponComponent* Weapon = Player ? Player->GetWeaponComp() : nullptr;
		if (!Weapon)
			return;
		if (AWeapon* Gun = Weapon->GetCurrentWeapon())
		{
			Gun->AmmoInMag = FMath::Min(Gun->AmmoInMag, 5); // 가득 차 있으면 재장전이 무시된다
			Gun->RefreshAmmoVisuals();
		}
		Weapon->Reload();
		TSharedPtr<float> Elapsed = MakeShared<float>(0.f);
		TWeakObjectPtr<APlayerCharacter> WeakPlayer = Player;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Elapsed, WeakPlayer](float Dt)
		{
			*Elapsed += Dt;
			static float Next = 0.f;
			if (*Elapsed < Next)
				return true;
			Next = *Elapsed + 0.25f;
			const APlayerCharacter* P = WeakPlayer.Get();
			const UShooterWeaponComponent* W = P ? P->GetWeaponComp() : nullptr;
			if (!W)
				return false;
			UAnimInstance* Anim = P->GetMesh()->GetAnimInstance();
			UE_LOG(LogTemp, Display, TEXT("[Reload] t=%.2f 재장전중=%d 몽타주=%s"), *Elapsed, W->IsReloading(),
				Anim && Anim->GetCurrentActiveMontage() ? *Anim->GetCurrentActiveMontage()->GetName() : TEXT("없음"));
			// 총 스켈레탈 메시: 본별 컴포넌트 공간 스케일과 컴포넌트 스케일 (장전 중 총이 커지는 문제 추적용)
			if (const AWeapon* Gun = W->GetCurrentWeapon())
			{
				if (const USkeletalMeshComponent* GunMesh = Gun->FindComponentByClass<USkeletalMeshComponent>())
				{
					FString Scales;
					const TArray<FTransform>& Bones = GunMesh->GetComponentSpaceTransforms();
					for (int32 i = 0; i < Bones.Num(); ++i)
						Scales += FString::Printf(TEXT(" %s=(%.3f,%.3f,%.3f)"), *GunMesh->GetBoneName(i).ToString(),
							Bones[i].GetScale3D().X, Bones[i].GetScale3D().Y, Bones[i].GetScale3D().Z);
					UE_LOG(LogTemp, Display, TEXT("[Reload] 총 컴포넌트스케일=%s 본스케일:%s 재생=%.2f"),
						*GunMesh->GetComponentScale().ToString(), *Scales, GunMesh->GetPosition());
				}
			}
			if (*Elapsed > 3.f)
			{
				Next = 0.f;
				return false;
			}
			return true;
		}));
	}

	// 견착 이동(za.TestAimMove와 같은 인자)을 하며 이동 시작 0.8초부터 0.5초 간격으로 3발 쏜다. 발 미끄러짐 요약이 사격 영향을 포함한다.
	void TestMoveFire(const TArray<FString>& Args, UWorld* World)
	{
		TestAimMove(Args, World);
		APlayerCharacter* Player = FindPlayer(World);
		UShooterWeaponComponent* Weapon = Player ? Player->GetWeaponComp() : nullptr;
		if (!Weapon)
			return;
		TWeakObjectPtr<UShooterWeaponComponent> WeakWeapon(Weapon);
		for (int32 i = 0; i < 3; ++i)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWeapon](float)
			{
				if (UShooterWeaponComponent* W = WeakWeapon.Get())
				{
					W->StartFire();
					W->StopFire();
					UE_LOG(LogTemp, Display, TEXT("[Test] MoveFire 발사"));
				}
				return false;
			}), 1.1f + i * 0.5f);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs TestMoveFireCmd(
		TEXT("za.TestMoveFire"),
		TEXT("PIE: 견착 이동(za.TestAimMove 인자)을 하며 3발 쏜다. <각도> <이동 초> [웅크림 0/1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestMoveFire));

	// 탄을 <탄 수>(기본 1)로 줄이고 한 발 쏜 뒤, 총 슬라이드 본의 위치(총 컴포넌트 공간)와 현재 재생 클립을 0.1초마다 1.5초간 로그에 남긴다.
	void TestSlide(const TArray<FString>& Args, UWorld* World)
	{
		APlayerCharacter* Player = FindPlayer(World);
		UShooterWeaponComponent* Weapon = Player ? Player->GetWeaponComp() : nullptr;
		if (!Weapon || !Weapon->GetCurrentWeapon())
			return;
		AWeapon* Gun = Weapon->GetCurrentWeapon();
		Gun->AmmoInMag = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 1;
		Gun->RefreshAmmoVisuals();
		Weapon->StartFire();
		Weapon->StopFire();
		TWeakObjectPtr<AWeapon> WeakGun(Gun);
		TSharedRef<float> Elapsed = MakeShared<float>(0.f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakGun, Elapsed](float Dt)
		{
			const AWeapon* G = WeakGun.Get();
			const USkeletalMeshComponent* M = G ? G->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
			if (!M)
				return false;
			*Elapsed += Dt;
			const int32 SlideIdx = M->GetBoneIndex(TEXT("slide"));
			const FVector Loc = SlideIdx != INDEX_NONE ? M->GetComponentSpaceTransforms()[SlideIdx].GetLocation() : FVector::ZeroVector;
			UE_LOG(LogTemp, Display, TEXT("[Slide] t=%.2f 탄=%d 클립=%s 재생=%.2f 슬라이드본=(%.2f,%.2f,%.2f)"),
				*Elapsed, G->AmmoInMag, *GetNameSafe(M->AnimationData.AnimToPlay), M->GetPosition(), Loc.X, Loc.Y, Loc.Z);
			return *Elapsed < 1.5f;
		}), 0.1f);
	}

	FAutoConsoleCommandWithWorldAndArgs TestSlideCmd(
		TEXT("za.TestSlide"),
		TEXT("PIE: 탄을 <수>(기본 1)로 줄이고 한 발 쏜 뒤 총 슬라이드 본 위치와 재생 클립을 로그에 남긴다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestSlide));

	FAutoConsoleCommandWithWorldAndArgs TestReloadCmd(
		TEXT("za.TestReload"),
		TEXT("PIE: 재장전을 시작하고 상태를 로그에 남긴다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestReload));

	FAutoConsoleCommandWithWorldAndArgs TestAimPitchCmd(
		TEXT("za.TestAimPitch"),
		TEXT("PIE: 견착 후 카메라 Pitch를 맞추고 총구-조준점 오차를 로그에 남긴다. <Pitch> [0=견착 1=정조준 2=해제] [웅크림 0/1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimPitch));

	FAutoConsoleCommandWithWorldAndArgs TestAimStopBatchCmd(
		TEXT("za.TestAimStopBatch"),
		TEXT("PIE: 카메라를 돌리며 이동하다 멈추는 6가지 경우를 배속마다 돈다. [배속...]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimStopBatch));

	FAutoConsoleCommandWithWorldAndArgs TestAimMoveAllCmd(
		TEXT("za.TestAimMoveAll"),
		TEXT("PIE: 8방향 견착 이동을 차례로 하며 디딘 발 미끄러짐 중앙값을 로그에 남긴다. [이동 초=3] [웅크림 0/1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimMoveAll));

	FAutoConsoleCommandWithWorldAndArgs TestAimMoveCmd(
		TEXT("za.TestAimMove"),
		TEXT("PIE: 견착 후 카메라 기준 각도로 이동하다 멈춘다. <각도> <이동 초> [웅크림 0/1] [늦은 각도] [늦은 초] (한 키를 늦게 떼는 경우)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimMove));

	FAutoConsoleCommandWithWorldAndArgs TestAimTurnCmd(
		TEXT("za.TestAimTurn"),
		TEXT("PIE: 견착 후 제자리에서 카메라 Yaw를 돌린다. <각도> [초] [웅크림 0/1]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestAimTurn));
}
