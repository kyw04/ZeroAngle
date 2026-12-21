// Fill out your copyright notice in the Description page of Project Settings.


#include "Animation/PlayerAnim.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Character/ShooterMoveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "Player/PlayerCharacter.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Chooser.h"
#include "ChooserFunctionLibrary.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Cover/ShooterCoverComponent.h"
#include "Animation/ReadyPoseMath.h"
#include "Cover/CoverMath.h"
#include "TwoBoneIK.h"
#include "PoseSearch/AnimNode_MotionMatching.h"
#include "PoseSearch/MotionMatchingAnimNodeLibrary.h"
#include "GameFramework/PlayerController.h"
#include "Animation/AnimSequenceBase.h"
#include "Camera/CameraComponent.h"
#include "AnimationRuntime.h"
#include "BonePose.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimationPoseData.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "Components/CapsuleComponent.h"

static TAutoConsoleVariable<float> CVarLocomotionLogInterval(
	TEXT("za.LocoLogInterval"),
	0.0f,
	TEXT("bLogLocomotion이 켜져 있을 때, 0보다 크면 클립이 바뀌지 않아도 이 간격(초)마다 [Loco] 로그를 남긴다."));

static TAutoConsoleVariable<float> CVarAimTurnSearchThrottle(
	TEXT("za.AimTurnThrottle"),
	0.8f,
	TEXT("조준 중 카메라를 계속 돌려 제자리 회전 클립을 재생하는 동안 모션 매칭 재검색 간격(초). 돌기 클립 한 걸음이 끝나는 길이."));

static TAutoConsoleVariable<float> CVarAimTurnUpgradeMargin(
	TEXT("za.AimTurnUpgradeMargin"),
	5.0f,
	TEXT("조준 중 제자리 회전에서 몸 지연이 (재생 중인 돌기 클립의 남은 회전량 + 이 값)을 넘으면 재검색 간격을 무시하고 큰 돌기 클립으로 넘어간다."));

namespace
{
	// ABP의 Offset Root Bone 노드는 회전 모드가 핀으로 노출되지 않은 접힌(Fold) 상수라, 클래스 상수 데이터에서 직접 바꾼다.
	// 접힌 상수는 이름 없는 속성(__EnumProperty_N)에 들어가고 값이 같은 상수끼리 하나로 합쳐진다.
	// 그래서 EOffsetRootBoneMode 타입 속성을 찾아 바꾸며, 이동 모드(TranslationMode)도 같은 값을 공유해 함께 바뀐다
	// (제자리 회전 중엔 이동량이 거의 없어 영향 없음). 플레이어 ABP 하나만 쓰므로 클래스 공유 데이터를 바꿔도 된다.
	// 값: Accumulate=0, Interpolate=1, LockOffsetIncreaseAndConsumeAnimation=3
	uint8* FindOffsetRootRotationMode(UClass* AnimClass)
	{
		const UScriptStruct* SparseStruct = AnimClass ? AnimClass->GetSparseClassDataStruct() : nullptr;
		const void* SparseData = AnimClass ? AnimClass->GetSparseClassData(EGetSparseClassDataMethod::ReturnIfNull) : nullptr;
		if (!SparseStruct || !SparseData)
			return nullptr;
		for (TFieldIterator<FEnumProperty> It(SparseStruct); It; ++It)
		{
			if (It->GetEnum() && It->GetEnum()->GetFName() == TEXT("EOffsetRootBoneMode") && It->GetSize() == 1)
				return It->ContainerPtrToValuePtr<uint8>(const_cast<void*>(SparseData));
		}
		return nullptr;
	}

	// Offset Root Bone 노드의 MaxRotationError(보이는 몸이 캡슐보다 늦을 수 있는 최대 각도)도 접힌 상수다.
	// ABP에 넣은 값(70)을 가진 float 상수를 처음 한 번 찾아 이름을 기억해 두고, 그 뒤엔 이름으로 찾는다
	// (값을 바꾼 뒤엔 값으로 다시 찾을 수 없으므로).
	float* FindOffsetRootMaxRotationError(UClass* AnimClass, float AuthoredValue)
	{
		static FName CachedName;
		const UScriptStruct* SparseStruct = AnimClass ? AnimClass->GetSparseClassDataStruct() : nullptr;
		const void* SparseData = AnimClass ? AnimClass->GetSparseClassData(EGetSparseClassDataMethod::ReturnIfNull) : nullptr;
		if (!SparseStruct || !SparseData)
			return nullptr;
		for (TFieldIterator<FFloatProperty> It(SparseStruct); It; ++It)
		{
			float* Value = It->ContainerPtrToValuePtr<float>(const_cast<void*>(SparseData));
			if (CachedName.IsNone() ? FMath::IsNearlyEqual(*Value, AuthoredValue) : It->GetFName() == CachedName)
			{
				CachedName = It->GetFName();
				return Value;
			}
		}
		return nullptr;
	}

	// za.DumpAnimConstants <ABP 클래스 경로>: ABP의 접힌 상수(클래스 상수 데이터)를 이름과 값으로 로그에 남긴다
	FAutoConsoleCommand GDumpAnimConstants(
		TEXT("za.DumpAnimConstants"),
		TEXT("ABP의 접힌 상수를 로그로 남긴다"),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			UClass* AnimClass = Args.Num() > 0 ? LoadObject<UClass>(nullptr, *Args[0]) : nullptr;
			const UScriptStruct* SparseStruct = AnimClass ? AnimClass->GetSparseClassDataStruct() : nullptr;
			const void* SparseData = AnimClass ? AnimClass->GetSparseClassData(EGetSparseClassDataMethod::ReturnIfNull) : nullptr;
			if (!SparseStruct || !SparseData)
				return;
			for (TFieldIterator<FProperty> It(SparseStruct); It; ++It)
			{
				FString Value;
				It->ExportTextItem_Direct(Value, It->ContainerPtrToValuePtr<void>(SparseData), nullptr, nullptr, PPF_None);
				UE_LOG(LogTemp, Display, TEXT("[AnimConst] %s (%s) = %s"), *It->GetName(), *It->GetCPPType(), *Value.Left(120));
			}
		}));
}

static TAutoConsoleVariable<int32> CVarAimTurnLockRoot(
	TEXT("za.AimTurnLockRoot"),
	1,
	TEXT("1이면 조준 중 제자리 회전 클립 재생 동안 Offset Root Bone 회전을 애니메이션으로만 따라가게 한다 (발 미끄러짐 방지)."));

static TAutoConsoleVariable<float> CVarAimStopSearchThrottle(
	TEXT("za.AimStopThrottle"),
	0.4f,
	TEXT("조준 중 정지 클립을 재생하는 동안 모션 매칭 재검색 간격(초). 왼발/오른발 정지 클립끼리 갈아타는 것을 막는다."));
static TAutoConsoleVariable<float> CVarAimTurnLatchYawRate(
	TEXT("za.AimTurnLatchYawRate"),
	30.0f,
	TEXT("조준 중 멈춘 뒤 카메라가 이 속도(도/초)보다 빠르게 돌 때만 제자리 돌기 DB로 넘어간다."));
static TAutoConsoleVariable<float> CVarAimTurnStillMargin(
	TEXT("za.AimTurnStillMargin"),
	20.0f,
	TEXT("카메라가 멈춘 상태에서 몸 지연이 재생 중인 돌기 클립의 남은 회전보다 이만큼(도) 넘게 클 때만 더 큰 클립으로 바꾼다."));
static TAutoConsoleVariable<float> CVarAimTurnUpgradeInterval(
	TEXT("za.AimTurnUpgradeInterval"),
	0.25f,
	TEXT("돌기 클립을 고른 뒤 이 시간(초)이 지나야 더 큰 돌기 클립으로 바꿀 수 있다."));
static TAutoConsoleVariable<float> CVarAimTurnMaxFutureYaw(
	TEXT("za.AimTurnMaxFutureYaw"),
	150.0f,
	TEXT("제자리 돌기 중 경로의 미래 방향을 보이는 몸 기준 이 각도(도) 안으로 묶는다. 180°를 넘으면 반대 방향 돌기가 골라진다."));
static TAutoConsoleVariable<float> CVarAimStopBlendTime(
	TEXT("za.AimStopBlendTime"),
	0.4f,
	TEXT("조준 중 멈출 때 정지 클립으로 넘어가는 블렌드 시간(초)."));
static float DefaultMotionMatchingBlendTime = -1.0f;
static TAutoConsoleVariable<int32> CVarAimTurnSmoothWhileTurning(
	TEXT("za.AimTurnSmoothWhileTurning"),
	1,
	TEXT("1이면 조준 중 카메라가 도는 동안 돌기 클립 재생 중에도 몸이 캡슐을 부드럽게 따라간다(클립 시작 때 멈칫 방지). 0이면 클립 회전만 받는다."));
static TAutoConsoleVariable<float> CVarAimStopPlayRate(
	TEXT("za.AimStopPlayRate"),
	2.0f,
	TEXT("조준 중 멈출 때 정지 클립 재생 배속. 캡슐은 0.2초 만에 서는데 정지 클립은 그 뒤 발을 0.7초 더 고쳐 디뎌 투둑거린다."));
static TAutoConsoleVariable<float> CVarAimStopPlayRateTime(
	TEXT("za.AimStopPlayRateTime"),
	0.6f,
	TEXT("입력을 놓은 뒤 이 시간(초) 동안만 za.AimStopPlayRate를 쓴다. 그 뒤 대기 구간은 원래 속도로 재생한다."));
static TAutoConsoleVariable<float> CVarMaxRotationError(
	TEXT("za.MaxRotationError"),
	70.0f,
	TEXT("보이는 몸이 캡슐보다 늦을 수 있는 최대 각도(도). ABP의 Offset Root Bone 값과 같아야 한다."));
static TAutoConsoleVariable<float> CVarAimMoveMaxRotationError(
	TEXT("za.AimMoveMaxRotationError"),
	30.0f,
	TEXT("조준 이동 중 몸 지연 최대 각도(도). 몸이 크게 늦으면 이동 방향이 보이는 몸 기준으로 대각선이 되어 정지 클립이 맞지 않아 다리가 튄다. ")
	TEXT("AimTurnStartYaw(25)보다 커야 멈춘 뒤 남은 지연을 제자리 돌기가 메운다(같으면 몸이 비틀린 채 남는다)."));
static TAutoConsoleVariable<float> CVarAimMoveRotationErrorRate(
	TEXT("za.AimMoveRotationErrorRate"),
	180.0f,
	TEXT("조준 이동을 시작했을 때 몸 지연 한도를 줄이는 속도(도/초). 한 번에 줄이면 몸이 툭 돈다."));
static TAutoConsoleVariable<float> CVarAimTurnFastRateLag(
	TEXT("za.AimTurnFastRateLag"),
	20.0f,
	TEXT("조준 중 제자리 돌기 클립 재생 중 몸 지연이 이 각도(도)를 넘으면 클립을 빠르게 재생해 발을 디디며 빨리 따라오게 한다 (허리 비틀림 감소)."));
static TAutoConsoleVariable<float> CVarAimTurnFastRateMax(
	TEXT("za.AimTurnFastRateMax"),
	1.8f,
	TEXT("제자리 돌기 클립 최대 재생 배속. 지연이 za.AimTurnFastRateLag + 40°일 때 이 값에 닿는다."));
static TAutoConsoleVariable<float> CVarHipAimTurnRate(
	TEXT("za.HipAimTurnRate"),
	2.7f,
	TEXT("지향 사격 자세로 돌 때 돌기 스텝 최소 재생 배속. 견착보다 빨리 돌아 첫 발이 빨리 나가게 한다."));
static TAutoConsoleVariable<float> CVarHipAimBlendRate(
	TEXT("za.HipAimBlendRate"),
	5.0f,
	TEXT("지향 사격 자세를 잡을 때 상체 조준 보정이 켜지는 속도(1/초, 일정 속도)."));
static TAutoConsoleVariable<float> CVarAimBlendTime(
	TEXT("za.AimBlendTime"),
	0.2f,
	TEXT("견착 상체 보정·상체 고정이 켜지고 꺼지는 시간(초). 천천히 시작해 천천히 멈춘다(SmoothStep)."));
static TAutoConsoleVariable<float> CVarHipAimTurnSpeed(
	TEXT("za.HipAimTurnSpeed"),
	600.0f,
	TEXT("지향 사격 때 상체(총)가 카메라 방향으로 도는 최대 속도(도/초). 작을수록 천천히 돌고 첫 발이 늦게 나간다."));
static TAutoConsoleVariable<float> CVarAimStopAlignRate(
	TEXT("za.AimStopAlignRate"),
	150.0f,
	TEXT("조준 중 멈추는 걸음 동안 몸을 카메라 방향으로 돌리는 속도(도/초). 0이면 돌리지 않고 멈춘 뒤 돌기 클립이 메운다."));
static TAutoConsoleVariable<float> CVarFootPlantApart(
	TEXT("za.FootPlantApart"),
	4.0f,
	TEXT("두 발 높이 차가 이 값(cm)보다 커지면 한 발이 들린 것으로 본다."));
static TAutoConsoleVariable<float> CVarFootPlantTogether(
	TEXT("za.FootPlantTogether"),
	2.0f,
	TEXT("들린 발이 내려와 두 발 높이 차가 이 값(cm)보다 작아지면 발이 땅에 닿은 것으로 본다."));
static TAutoConsoleVariable<float> CVarAimStopSettleTime(
	TEXT("za.AimStopSettleTime"),
	0.6f,
	TEXT("조준 중 입력을 놓고 이 시간(초)이 지나면 정지 걸음이 끝난 것으로 보고, 남은 몸 지연이 크면 제자리 돌기 클립으로 메운다."));

static TAutoConsoleVariable<float> CVarAimTurnMaxAccumLag(
	TEXT("za.AimTurnMaxAccumLag"),
	60.0f,
	TEXT("조준 중 제자리 회전에서 몸 지연이 이 각도를 넘으면 애니메이션만으로 돌지 않고 Interpolate로 따라잡는다."));

static TAutoConsoleVariable<float> CVarAimTurnUpgradeMinLag(
	TEXT("za.AimTurnUpgradeMinLag"),
	35.0f,
	TEXT("조준 중 제자리 회전에서 재검색 간격을 무시하고 큰 돌기 클립으로 넘어가려면 몸 지연이 최소 이 각도는 넘어야 한다."));

static TAutoConsoleVariable<float> CVarCoverMoveStartSpeed(TEXT("za.CoverMoveStartSpeed"), 145.0f,
	TEXT("엄폐 중 벽을 따라 이 속도(cm/s)를 넘게 움직여야 걷기 클립을 튼다. 엄폐 최고 속도의 95%를 넘으면 95%로 낮춘다"));

// 엄폐 걷기 클립을 트는 속도. 낮은 엄폐 최고 속도는 146cm/s이고 벽 쪽으로 미는 입력 때문에 벽을 따라선 그보다 조금 느려,
// 145를 그대로 쓰면 낮은 엄폐에서 걷기 클립이 아예 안 나온다. 최고 속도의 95%를 넘지 않게 한다.
static float CoverMoveStartSpeed(float ClipSpeed)
{
	static const IConsoleVariable* Scale = IConsoleManager::Get().FindConsoleVariable(TEXT("za.CoverMoveSpeedScale"));
	const float MaxSpeed = ClipSpeed * (Scale ? FMath::Max(Scale->GetFloat(), 0.1f) : 1.0f);
	return FMath::Min(CVarCoverMoveStartSpeed.GetValueOnAnyThread(), MaxSpeed * 0.95f);
}

void UPlayerAnim::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	// 지난 PIE가 돌기 도중 끝났으면 클래스 상수의 회전 모드가 Accumulate로 남아 있을 수 있어 기본값(Interpolate)으로 되돌린다.
	if (uint8* RotationMode = FindOffsetRootRotationMode(GetClass()))
		*RotationMode = 1;

	Character = Cast<ACharacter>(TryGetPawnOwner());
	PlayerMove = Character ? Character->FindComponentByClass<UShooterMoveComponent>() : nullptr;
	CharMove = Character ? Character->GetCharacterMovement() : nullptr;

	UpperPoseStand = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Fab/UEFN_Mannequin/Animations/_FixedPistol/Idle/M_Neutral_Stand_Idle_Loop_Pistol.M_Neutral_Stand_Idle_Loop_Pistol"));
	UpperPoseCrouch = LoadObject<UAnimSequenceBase>(nullptr, TEXT("/Game/Fab/UEFN_Mannequin/Animations/_FixedPistol/Idle/M_Neutral_Crouch_Idle_Loop_Pistol.M_Neutral_Crouch_Idle_Loop_Pistol"));

	// 방향별 조준 이동 데이터베이스
	static const TCHAR* DirNames[8] = { TEXT("F"), TEXT("FR"), TEXT("R"), TEXT("BR"), TEXT("B"), TEXT("BL"), TEXT("L"), TEXT("FL") };
	AimIdleStandDatabase = LoadObject<UPoseSearchDatabase>(nullptr, TEXT("/Game/Animation/MotionMatching/PSD_Aim_Idle_Stand.PSD_Aim_Idle_Stand"));
	AimIdleCrouchDatabase = LoadObject<UPoseSearchDatabase>(nullptr, TEXT("/Game/Animation/MotionMatching/PSD_Aim_Idle_Crouch.PSD_Aim_Idle_Crouch"));
	AimTurnStandDatabases.Reset();
	AimTurnCrouchDatabases.Reset();
	for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
	{
		const FString Stand = FString::Printf(TEXT("PSD_Aim_Turn_Stand_%s"), Side);
		const FString Crouch = FString::Printf(TEXT("PSD_Aim_Turn_Crouch_%s"), Side);
		AimTurnStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/%s.%s"), *Stand, *Stand)));
		AimTurnCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/%s.%s"), *Crouch, *Crouch)));
	}
	AimStandDatabases.Reset();
	AimCrouchDatabases.Reset();
	AimStopStandDatabases.Reset();
	AimStopCrouchDatabases.Reset();
	for (const TCHAR* Dir : DirNames)
	{
		AimStopStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stop_Stand_%s.PSD_Aim_Stop_Stand_%s"), Dir, Dir)));
		AimStopCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stop_Crouch_%s.PSD_Aim_Stop_Crouch_%s"), Dir, Dir)));
		AimStandDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Stand_%s.PSD_Aim_Stand_%s"), Dir, Dir)));
		AimCrouchDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/PSD_Aim_Crouch_%s.PSD_Aim_Crouch_%s"), Dir, Dir)));
	}

	// 엄폐 대기·이동 데이터베이스 (za.BuildCoverDatabases)
	CoverDatabases.Reset();
	for (const TCHAR* Height : { TEXT("Low"), TEXT("High") })
		for (const TCHAR* State : { TEXT("Idle"), TEXT("Move") })
			for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
			{
				const FString Name = FString::Printf(TEXT("PSD_Cover_%s_%s_%s"), Height, State, Side);
				CoverDatabases.Add(LoadObject<UPoseSearchDatabase>(nullptr, *FString::Printf(TEXT("/Game/Animation/MotionMatching/%s.%s"), *Name, *Name)));
			}

	// 디버그용: ABP 클래스에서 모션 매칭 노드를 담은 프로퍼티를 찾아 둔다.
	MotionMatchingNodeProperty = nullptr;
	for (TFieldIterator<FStructProperty> It(GetClass()); It; ++It)
	{
		// FAnimNode_MotionMatching::StaticStruct()는 PoseSearch 모듈 밖으로 export되지 않아 이름으로 찾는다.
		if (It->Struct && It->Struct->GetFName() == TEXT("AnimNode_MotionMatching"))
		{
			MotionMatchingNodeProperty = *It;
			break;
		}
	}
}

static TAutoConsoleVariable<int32> CVarLogLoco(TEXT("za.LogLoco"), 0,
	TEXT("1이면 플레이어와 플레이어 20m 안 적의 이동 DB·클립이 바뀔 때 [Loco] 로그를 남긴다. 진단용"));

void UPlayerAnim::LogLocomotionChange(const FPoseSearchBlueprintResult& MMResult)
{
	if (CVarLogLoco.GetValueOnAnyThread() == 0 || !Character || !CharMove)
		return;
	const APlayerController* PC = Character->GetWorld()->GetFirstPlayerController();
	const APawn* Player = PC ? PC->GetPawn() : nullptr;
	if (Character != Player && (!Player || FVector::Dist2D(Player->GetActorLocation(), Character->GetActorLocation()) > 2000.f))
		return;
	const UObject* Clip = MMResult.SelectedAnim;
	const bool bDbChanged = LastLoggedDb.Get() != CurrentDatabase.Get();
	const bool bClipChanged = LastLoggedClip.Get() != Clip;
	if (!bDbChanged && !bClipChanged)
		return;
	LastLoggedDb = CurrentDatabase.Get();
	LastLoggedClip = Clip;
	const FVector Accel = CharMove->GetCurrentAcceleration();
	const FVector Vel = CharMove->Velocity;
	const float AccelVsVel = (Accel.IsNearlyZero() || Vel.IsNearlyZero()) ? -1.f
		: FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Accel.GetSafeNormal2D(), Vel.GetSafeNormal2D()), -1.f, 1.f)));
	UE_LOG(LogTemp, Log, TEXT("[Loco] %s %s DB=%s 클립=%s t=%.2f 걸음=%d 가속=%d 속도=%.0f 가속-속도각=%.0f 조준=%d 멈춤=%d"),
		*Character->GetName(), bDbChanged ? TEXT("DB바뀜") : TEXT("클립바뀜"), *GetNameSafe(CurrentDatabase), *GetNameSafe(Clip), MMResult.SelectedTime,
		(int32)Gait, bHasAcceleration ? 1 : 0, Speed, AccelVsVel, bIsAiming ? 1 : 0, bIsStopped ? 1 : 0);
}

void UPlayerAnim::UpdateMotionMatching(const FAnimUpdateContext& Context, const FAnimNodeReference& Node)
{
	EAnimNodeReferenceConversionResult Result;
	const FMotionMatchingAnimNodeReference MotionMatchingNode =
		UMotionMatchingAnimNodeLibrary::ConvertToMotionMatchingNode(Node, Result);
	if (Result != EAnimNodeReferenceConversionResult::Succeeded || !CurrentDatabase)
		return;

	// 기본값(DoNotInterrupt)이면 DB가 바뀌어도 이전 DB의 클립(예: 끝난 Stop 클립)을 계속 이어 간다.
	UMotionMatchingAnimNodeLibrary::SetDatabaseToSearch(
		MotionMatchingNode, CurrentDatabase, EPoseSearchInterruptMode::InterruptOnDatabaseChange);
	{
		FPoseSearchBlueprintResult LogResult;
		bool bLogValid = false;
		UMotionMatchingAnimNodeLibrary::GetMotionMatchingSearchResult(MotionMatchingNode, LogResult, bLogValid);
		if (bLogValid)
			LogLocomotionChange(LogResult);
	}

	// 제자리 회전 중 카메라를 같은 방향으로 계속 돌리면, 돌기 클립(45~180°)의 첫 걸음끼리만 계속 갈아타 움찔거린다.
	// 회전 중엔 재검색 간격을 둬서 한 걸음이 끝까지 재생되게 한다. 이동을 시작하면 DB가 바뀌어 바로 다시 검색한다.
	// 돌기 클립이 이미 골라진 뒤에만 적용한다 (대기 클립 중에 걸면 돌기 시작이 늦어진다).
	if (MotionMatchingNodeProperty)
	{
		// SearchThrottleTime은 private UPROPERTY라 리플렉션으로 쓴다.
		static const FFloatProperty* ThrottleProperty = CastField<FFloatProperty>(
			MotionMatchingNodeProperty->Struct->FindPropertyByName(TEXT("SearchThrottleTime")));
		if (ThrottleProperty)
		{
			FAnimNode_MotionMatching* MMNode = MotionMatchingNodeProperty->ContainerPtrToValuePtr<FAnimNode_MotionMatching>(this);
			// 재생 중인 돌기 클립이 지금부터 끝까지 더 돌 수 있는 각도 (루트 모션 기준).
			const FPoseSearchBlueprintResult& MMResult = MMNode->GetMotionMatchingState().SearchResult;
			const UAnimSequenceBase* SelectedSequence = Cast<UAnimSequenceBase>(MMResult.SelectedAnim);
			const bool bPlayingTurnClip = SelectedSequence && SelectedSequence->GetName().Contains(TEXT("Turn"));
			float ClipRemainingYaw = 0.0f;
			if (bPlayingTurnClip)
			{
				const FTransform Remaining = SelectedSequence->ExtractRootMotionFromRange(
					MMResult.SelectedTime, SelectedSequence->GetPlayLength(), FAnimExtractContext());
				ClipRemainingYaw = FMath::Abs(Remaining.Rotator().Yaw);
			}

			// 몸 지연이 지금 클립이 남은 동안 돌 수 있는 각도를 넘으면 바로 재검색해 더 큰 돌기 클립으로 넘어간다.
			// (작은 클립으로 끝까지 가면 모자란 회전을 Offset Root Bone이 메워 발이 미끄러지고, 다 돈 뒤에도 클립의 남은 걸음이 재생된다.)
			// 그 외엔 간격을 둬 한 걸음을 끝까지 딛게 한다 (매 프레임 검색하면 클립끼리 갈아타며 움찔거린다).
			// 지연이 작을 땐(계속 돌 때 20° 안팎) 다시 고르지 않는다. 클립 중간에서 시작하면 남은 회전이 작아 매번 "모자람"이 되어 갈아타기 때문.
			// 카메라가 멈췄으면 지연이 더 늘지 않으니, 조금 모자란 정도(< AimTurnStillMargin)는 클립을 바꾸지 않고 끝에 Interpolate로 메운다.
			bool bCameraTurning = false;
			const FTransformTrajectorySample* FirstFuture = Trajectory.Samples.FindByPredicate([](const FTransformTrajectorySample& Sample)
			{
				return Sample.TimeInSeconds > 0.0f;
			});
			if (FirstFuture)
				bCameraTurning = FMath::RadiansToDegrees(FirstFuture->Facing.AngularDistance(Trajectory.Samples.Last().Facing)) > 5.0f;
			const float UpgradeMargin = bCameraTurning ? CVarAimTurnUpgradeMargin.GetValueOnAnyThread() : CVarAimTurnStillMargin.GetValueOnAnyThread();
			// 돌기 클립은 회전이 앞 0.3초에 몰려 있어 남은 회전이 금방 줄어든다. 카메라가 계속 돌면 지연은 그대로라
			// 고르자마자 "모자람"이 되어 045→090→135로 매 프레임 갈아탄다(다리가 이리저리 딛는다).
			// 마지막 검색 뒤 AimTurnUpgradeInterval 동안은 바꾸지 않고 한 걸음은 딛게 한다.
			const bool bClipTooSmall = FMath::Abs(RootBoneYawOffset) > FMath::Max(
				ClipRemainingYaw + UpgradeMargin, CVarAimTurnUpgradeMinLag.GetValueOnAnyThread())
				&& MMNode->GetMotionMatchingState().ElapsedPoseSearchTime >= CVarAimTurnUpgradeInterval.GetValueOnAnyThread();
			float Throttle = (bAimTurnActive && bPlayingTurnClip && !bClipTooSmall) ? CVarAimTurnSearchThrottle.GetValueOnAnyThread() : 0.0f;

			// 조준 중 정지 클립이 골라졌으면 한동안 다시 고르지 않는다. 멈추는 도중 왼발/오른발 정지 클립끼리 갈아타면
			// 발이 순간이동하듯 튄다. 다시 입력하면 DB가 바뀌어(InterruptOnDatabaseChange) 바로 이동 클립을 고른다.
			const bool bPlayingStopClip = SelectedSequence && SelectedSequence->GetName().Contains(TEXT("_Stop_"));
			// 입력을 놓은 직후(AimStopHoldTime 안)엔 카메라를 돌리고 있어도 정지 클립을 유지해 발을 다 디디게 한다.
			// 돌기 DB로 넘어가기 전(정지 DB)에는 정지 클립을 계속 유지한다.
			// 정지 걸음을 다 디딜 때까지(AimStopSettleTime)는 아예 다시 고르지 않는다. 몸 지연이 크면 정지 DB 안의
			// 돌기 클립이 중간부터 골라져 정지 걸음과 돌기 걸음이 뒤섞인다. 그 뒤 돌기가 필요하면 돌기 DB로 넘어가며 새로 고른다.
			if (bIsAiming && !bHasAcceleration && bPlayingStopClip && !bAimTurnDbLatched)
				Throttle = FMath::Max(Throttle, AimStopElapsed < CVarAimStopSettleTime.GetValueOnAnyThread()
					? 10.0f : CVarAimStopSearchThrottle.GetValueOnAnyThread());
			// 엄폐 DB는 대기·이동 클립이 하나씩이라 다시 고를 이유가 없다. 계속 검색하면 같은 클립 안에서 시간이 앞뒤로 튀어
			// 같은 반걸음을 되풀이하며 발이 미끄러진다. DB가 바뀔 때(대기↔이동, 방향 전환)만 새로 고르고(InterruptOnDatabaseChange) 그대로 돌린다.
			if (bUsingCoverDatabase && MMResult.SelectedDatabase == CurrentDatabase)
				Throttle = 1000.0f;
			ThrottleProperty->SetPropertyValue_InContainer(MMNode, Throttle);

			// 조준 중 멈출 때(정지 DB)는 블렌드를 길게 해, 걷던 다리가 정지 클립 자세로 "탁" 붙지 않고 넘어가게 한다.
			// 돌기 DB와 이동은 ABP에 넣은 값(처음 읽은 값)을 쓴다.
			static const FFloatProperty* BlendTimeProperty = CastField<FFloatProperty>(
				MotionMatchingNodeProperty->Struct->FindPropertyByName(TEXT("BlendTime")));
			if (BlendTimeProperty)
			{
				if (DefaultMotionMatchingBlendTime < 0.0f)
					DefaultMotionMatchingBlendTime = BlendTimeProperty->GetPropertyValue_InContainer(MMNode);
				const bool bAimStopping = bIsAiming && !bHasAcceleration && !bAimTurnDbLatched;
				BlendTimeProperty->SetPropertyValue_InContainer(MMNode,
					bAimStopping ? CVarAimStopBlendTime.GetValueOnAnyThread() : DefaultMotionMatchingBlendTime);
			}
			static const FFloatProperty* PlayRateMultiplierProperty = CastField<FFloatProperty>(
				MotionMatchingNodeProperty->Struct->FindPropertyByName(TEXT("PlayRateMultiplier")));
			if (PlayRateMultiplierProperty)
			{
				const bool bFastStop = bIsAiming && !bHasAcceleration && !bAimTurnDbLatched
					&& AimStopElapsed < CVarAimStopPlayRateTime.GetValueOnAnyThread();
				float Rate = bFastStop ? CVarAimStopPlayRate.GetValueOnAnyThread() : 1.0f;
				// 조준 중 제자리 돌기: 몸이 많이 늦으면 돌기 클립을 빠르게 재생한다. 발을 디디며 빨리 따라오므로
				// 상체가 덜 비틀려도 총열이 조준선에 맞는다.
				if (bAimTurnInPlace && bPlayingTurnClip)
				{
					const float Over = FMath::Abs(RootBoneYawOffset) - CVarAimTurnFastRateLag.GetValueOnAnyThread();
					Rate = FMath::Lerp(1.0f, CVarAimTurnFastRateMax.GetValueOnAnyThread(), FMath::Clamp(Over / 40.0f, 0.0f, 1.0f));
					if (bHipAimAligning)
						Rate = FMath::Max(Rate, CVarHipAimTurnRate.GetValueOnAnyThread());
				}
				// 엄폐 이동: 클립을 실제 이동 속도에 맞춰 재생한다 (최고 속도면 za.CoverMoveSpeedScale배).
				// 고정 배율로 돌리면 방향을 바꾸며 멈췄다 다시 가속하는 동안에도 다리가 최고 속도로 걸어 발이 미끄러진다.
				if (bUsingCoverDatabase && bHasAcceleration && Speed > CoverMoveStartSpeed(CoverClipSpeed))
					Rate = FMath::Clamp(Speed / CoverClipSpeed, 0.25f, 3.0f);
				PlayRateMultiplierProperty->SetPropertyValue_InContainer(MMNode, Rate);
			}
			// 돌기 클립 재생 중엔 Offset Root Bone이 몸을 캡슐 쪽으로 스스로 되돌리지 않게 한다 (기본 Interpolate는 반감기 0.2초로
			// 애니메이션과 상관없이 몸을 돌려 발이 미끄러진다). 몸은 클립의 루트 회전만큼만 돈다.
			// 몸이 다 돌았고 카메라도 멈췄으면, 클립이 남은 회전을 더 하지 않도록 지연이 줄어드는 회전만 받는다.
			// ABP를 다시 컴파일하면 상수 데이터가 새로 만들어지니 캐시하지 않고 매번 찾는다.
			uint8* RotationMode = FindOffsetRootRotationMode(GetClass());
			if (RotationMode)
			{
				uint8 Mode = 1; // Interpolate
				if (bAimTurnInPlace && bPlayingTurnClip && CVarAimTurnLockRoot.GetValueOnAnyThread())
				{
					const bool bTurnRight = SelectedSequence->GetName().Contains(TEXT("_R_"));
					const float NeededYaw = bTurnRight ? -RootBoneYawOffset : RootBoneYawOffset;


					// 돌기 클립의 회전은 앞 0.3~0.5초에 몰려 있고 나머지는 발 정리 동작이다.
					// 회전이 끝났으면(남은 회전 < 1°) 남은 작은 지연은 Interpolate로 부드럽게 메운다.
					// 지연이 너무 커지거나(빠르게 크게 돌 때) 반대 방향 클립이면 Interpolate로 지연을 줄인다.
					// (지연이 90°를 넘어가면 검색이 반대 방향 클립을 고르기 시작한다.)
					if (ClipRemainingYaw < 1.0f
						|| FMath::Abs(RootBoneYawOffset) > CVarAimTurnMaxAccumLag.GetValueOnAnyThread()
						|| NeededYaw < -5.0f)
						Mode = 1; // Interpolate
					else if (bCameraTurning && CVarAimTurnSmoothWhileTurning.GetValueOnAnyThread())
						// 카메라가 도는 동안엔 몸이 캡슐을 계속 부드럽게 따라간다. 클립 회전만 받으면(Accumulate) 돌기 클립은
						// 처음에 천천히 돌기 시작해 클립이 바뀔 때마다 몸과 총이 한 번 멈췄다 이어 간다.
						Mode = 1; // Interpolate
					else if (NeededYaw > 1.0f || bCameraTurning)
						Mode = 0; // Accumulate: 몸은 클립 회전만큼만 돈다
					else
						Mode = 3; // LockOffsetIncreaseAndConsumeAnimation: 다 돌았으니 클립이 더 돌아도 넘치지 않게

				}
				// 조준 중 정지 클립을 디디는 동안엔 몸을 캡슐 쪽으로 돌리지 않는다. Interpolate로 돌리면 딛은 발 위에서
				// 몸이 돌아 다리가 비틀리고 미끄러진다(이동하며 돌다 멈출 때 지연 30° 안팎). 남은 지연은 정지 걸음을 다 디딘 뒤
				// 제자리 돌기 클립으로 메운다(돌기 DB 전환). 지연이 너무 크면 예전처럼 Interpolate로 줄인다.
				else if (bAimTurnInPlace && bPlayingStopClip && !bAimTurnDbLatched
					&& FMath::Abs(RootBoneYawOffset) < CVarAimTurnMaxAccumLag.GetValueOnAnyThread())
				{
					Mode = 0; // Accumulate
				}
				*RotationMode = Mode;
			}
		}
	}
}

void UPlayerAnim::UpdateLocomotionDebug()
{
	if (!MotionMatchingNodeProperty)
		return;

	const FAnimNode_MotionMatching* Node = MotionMatchingNodeProperty->ContainerPtrToValuePtr<FAnimNode_MotionMatching>(this);
	const FPoseSearchBlueprintResult& Result = Node->GetMotionMatchingState().SearchResult;

	const bool bChanged = Result.SelectedAnim != DebugSelectedAnim || Result.SelectedDatabase != DebugSelectedDatabase;
	DebugSelectedAnim = Result.SelectedAnim;
	DebugSelectedTime = Result.SelectedTime;
	if (const USkeletalMeshComponent* DebugMesh = GetSkelMeshComponent())
	{
		if (DebugMesh->GetComponentSpaceTransforms().Num() > 0)
			DebugRootOffset = DebugMesh->GetComponentSpaceTransforms()[0].GetLocation();
	}
	DebugSelectedDatabase = Result.SelectedDatabase;

	if (!bLogLocomotion)
		return;

	// 간격이 0보다 크면 클립이 바뀌지 않아도 그 간격마다 기록한다 (턴 도중 회전 추적용).
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	const float Interval = CVarLocomotionLogInterval.GetValueOnGameThread();
	const bool bPeriodic = Interval > 0.0f
		&& FMath::FloorToInt(Now / Interval) != FMath::FloorToInt((Now - GetDeltaSeconds()) / Interval);
	if (!bChanged && !bPeriodic)
		return;

	// 컴포넌트 공간의 루트 본 회전 = Offset Root Bone이 캡슐 대비 남겨 둔 회전 오프셋
	float RootOffsetYaw = 0.0f;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	if (Mesh && Mesh->GetComponentSpaceTransforms().Num() > 0)
		RootOffsetYaw = Mesh->GetComponentSpaceTransforms()[0].Rotator().Yaw;

	const float ActorYaw = Character->GetActorRotation().Yaw;
	const float VelocityYaw = Velocity2D.IsNearlyZero() ? ActorYaw : Velocity2D.Rotation().Yaw;

	// 경로 예측의 방향(facing): 현재(0초)와 0.35초·0.7초 뒤 Yaw (제자리 회전 검색 확인용)
	float TrajYaw[3] = { 0.0f, 0.0f, 0.0f };
	{
		const float Times[3] = { 0.0f, 0.35f, 0.7f };
		for (int32 k = 0; k < 3; ++k)
		{
			float Best = TNumericLimits<float>::Max();
			for (const FTransformTrajectorySample& Sample : Trajectory.Samples)
			{
				const float Diff = FMath::Abs(Sample.TimeInSeconds - Times[k]);
				if (Diff < Best)
				{
					Best = Diff;
					TrajYaw[k] = Sample.Facing.Rotator().Yaw;
				}
			}
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[Loco] t=%.2f%s Speed=%.0f Accel=%d Stopped=%d Crouch=%d Gait=%s Aim=%d ActorYaw=%.0f VelYaw=%.0f RootOffsetYaw=%.0f RM=%d Warp=%.0f Traj=%.0f/%.0f/%.0f Chooser=%s MM_DB=%s Anim=%s AnimTime=%.2f/%.2f Cost=%.3f FootGap=%.1f Plant=%d"),
		Now,
		bChanged ? TEXT(" *") : TEXT(""),
		Speed, bHasAcceleration, bIsStopped, bIsCrouching,
		*UEnum::GetValueAsString(Gait), bIsAiming,
		ActorYaw, VelocityYaw, RootOffsetYaw, FindOffsetRootRotationMode(GetClass()) ? (int32)*FindOffsetRootRotationMode(GetClass()) : -1, LocalVelocityDirectionAngle, TrajYaw[0], TrajYaw[1], TrajYaw[2],
		*GetNameSafe(CurrentDatabase),
		*GetNameSafe(DebugSelectedDatabase),
		*GetNameSafe(DebugSelectedAnim),
		Result.SelectedTime,
		Cast<UAnimSequenceBase>(Result.SelectedAnim) ? Cast<UAnimSequenceBase>(Result.SelectedAnim)->GetPlayLength() : 0.0f,
		Result.SearchCost, FootHeightGap, FootPlantCount);
}

static TAutoConsoleVariable<float> CVarAimDepthSmooth(
	TEXT("za.AimDepthSmooth"),
	10.0f,
	TEXT("총이 겨누는 조준점 거리 변화를 부드럽게 따라가는 속도(1/초). 클수록 빨리 바뀐다."));

void UPlayerAnim::UpdateAimSpine(float DeltaSeconds)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(Character);
	const UShooterWeaponComponent* WeaponComp = Player ? Player->GetWeaponComp() : nullptr;
	const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const bool bActive = bIsAiming && Weapon && Mesh && Player && !WeaponComp->IsSwitching();

	// 지향 사격으로 자세를 잡을 땐 상체가 한 번에 휙 돌지 않도록 일정한 속도로 올린다(za.HipAimBlendRate, 1/초)
	if (bActive && bHipAimAligning)
		AimSpineAlpha = FMath::FInterpConstantTo(AimSpineAlpha, 1.0f, DeltaSeconds, CVarHipAimBlendRate.GetValueOnGameThread());
	else
		// 일정 속도로 바꾸고 프록시에서 SmoothStep을 건다. 지수 보간(FInterpTo)은 첫 프레임에 가장 크게 움직여
		// 이동하다 견착하면 손·총이 한 프레임에 20cm 넘게 튄다.
		AimSpineAlpha = FMath::FInterpConstantTo(AimSpineAlpha, bActive ? 1.0f : 0.0f, DeltaSeconds,
			1.0f / FMath::Max(0.01f, CVarAimBlendTime.GetValueOnGameThread()));
	// 척추 보정은 프록시(FPlayerAnimProxy)가 같은 프레임 자세로 직접 건다. 그래프의 Modify Bone 노드엔 0을 넘긴다.
	AimSpineRotation = FRotator::ZeroRotator;
	if (!bActive || !bHipAimAligning)
		bHipAimYawValid = false;
	if (!bActive)
	{
		if (AimSpineAlpha < 0.01f)
			AimSpineAlpha = 0.0f;
		// 풀리는 동안엔 마지막 조준점을 그대로 쓴다 (Alpha만 줄어든다)
		bAimSolveActive = AimSpineAlpha > 0.0f;
		return;
	}

	// 조준점: 카메라에서 정면으로 쏜 트레이스가 닿는 곳 (사격 판정과 같은 기준)
	FVector CamLoc, CamDir;
	Player->GetAimView(CamLoc, CamDir);
	const float Range = Weapon->GetData() ? Weapon->GetData()->Range : 10000.0f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AimSpine), false, Player);
	Params.AddIgnoredActor(Weapon);
	FHitResult Hit;
	FVector AimPoint = CamLoc + CamDir * Range;
	if (GetWorld()->LineTraceSingleByChannel(Hit, CamLoc, AimPoint, ECC_Visibility, Params))
		AimPoint = Hit.ImpactPoint;

	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	const FVector MuzzleLoc = Muzzle.GetLocation();
	// 벽에 붙어 조준점이 너무 가까우면 상체가 크게 꺾이므로 카메라 정면으로 일정 거리 밀어 둔다
	const float MinFromCamera = FVector::Dist(CamLoc, MuzzleLoc) + AimMinDistance;
	if (FVector::Dist(CamLoc, AimPoint) < MinFromCamera)
		AimPoint = CamLoc + CamDir * MinFromCamera;

	// 컴포넌트 공간에서 총구 방향(지난 포즈)과 원하는 방향을 비교한다
	const FQuat CompQuat = Mesh->GetComponentQuat();
	const FVector Barrel = CompQuat.UnrotateVector(Muzzle.GetUnitAxis(EAxis::X));
	const FVector Desired = CompQuat.UnrotateVector((AimPoint - MuzzleLoc).GetSafeNormal());
	const float YawError = FMath::FindDeltaAngleDegrees(
		FMath::RadiansToDegrees(FMath::Atan2(Barrel.Y, Barrel.X)),
		FMath::RadiansToDegrees(FMath::Atan2(Desired.Y, Desired.X)));
	const float PitchError = FMath::RadiansToDegrees(
		FMath::Asin(FMath::Clamp(Desired.Z, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Barrel.Z, -1.0, 1.0)));
	DebugAimError = FVector2D(YawError, PitchError);

	// 프록시로 넘길 값: 조준점, 총구의 손 기준 위치, 척추 본 로컬 축
	const int32 HandIndex = Mesh->GetBoneIndex(FName(TEXT("hand_r")));
	const int32 RefIndex = Mesh->GetBoneIndex(FName(TEXT("spine_03")));
	if (HandIndex == INDEX_NONE || RefIndex == INDEX_NONE || !Mesh->GetSkinnedAsset())
	{
		bAimSolveActive = false;
		return;
	}
	// 조준점 거리는 부드럽게 바꾼다. 화면 가운데가 가까운 물체 모서리를 넘어 먼 곳으로 가면 조준점이 한 번에 멀어지고,
	// 총구와 카메라 위치가 달라 총이 한 프레임에 몇 도씩 튄다. (탄 판정은 카메라에서 하므로 명중엔 영향 없다)
	// 화면을 크게 돌렸으면(이전 조준점이 카메라 정면에서 10° 넘게 벗어남) 이전 거리는 의미가 없으니 바로 맞춘다
	const bool bViewJumped = FVector::DotProduct((AimPointWorld - CamLoc).GetSafeNormal(), CamDir) < FMath::Cos(FMath::DegreesToRadians(10.0f));
	if (bAimSolveActive && !bViewJumped)
	{
		const float PrevDist = FMath::Max(1.0f, float(FVector::Dist(CamLoc, AimPointWorld)));
		const float NewDist = FMath::Max(1.0f, float(FVector::Dist(CamLoc, AimPoint)));
		const float LogDist = FMath::Lerp(FMath::Loge(PrevDist), FMath::Loge(NewDist), 1.0f - FMath::Exp(-CVarAimDepthSmooth.GetValueOnGameThread() * DeltaSeconds));
		AimPoint = CamLoc + CamDir * FMath::Max(FMath::Exp(LogDist), MinFromCamera);
	}
	// 지향 사격: 총이 겨누는 방향을 지금 총열 방향에서 카메라 조준점 쪽으로 일정 속도(za.HipAimTurnSpeed)로 돌린다.
	// 바로 조준점에 고정하면 상체가 한 프레임에 크게 돌아 순간이동처럼 보인다. 첫 발은 총열이 진짜 조준점에 맞을 때 나간다(DebugAimError).
	if (bHipAimAligning)
	{
		const FVector Pivot = Player->GetActorLocation();
		const float TargetYaw = (AimPoint - Pivot).Rotation().Yaw;
		if (!bHipAimYawValid)
		{
			HipAimYaw = AimSpineAlpha < 0.9f ? Muzzle.Rotator().Yaw : TargetYaw;
			bHipAimYawValid = true;
		}
		const float MaxStep = CVarHipAimTurnSpeed.GetValueOnGameThread() * DeltaSeconds;
		HipAimYaw = FRotator::NormalizeAxis(HipAimYaw + FMath::Clamp(FMath::FindDeltaAngleDegrees(HipAimYaw, TargetYaw), -MaxStep, MaxStep));
		AimPoint = Pivot + FRotator(0.0f, FMath::FindDeltaAngleDegrees(TargetYaw, HipAimYaw), 0.0f).RotateVector(AimPoint - Pivot);
	}
	AimPointWorld = AimPoint;
	MuzzleInHand = Muzzle.GetRelativeTransform(Mesh->GetBoneTransform(HandIndex));
	MuzzleInHand.SetScale3D(FVector::OneVector);

	// 숙이기/젖히기는 척추 본의 '옆' 축(본 공간), 좌우는 척추 길이 방향 축(몸통 비틀기)으로 돌린다.
	// 컴포넌트 공간의 고정 축으로 걸면 상체가 비틀려 있을 때 축이 비스듬해져 허리가 옆으로 꺾인다.
	const FTransform RefTM = FAnimationRuntime::GetComponentSpaceTransformRefPose(Mesh->GetSkinnedAsset()->GetRefSkeleton(), RefIndex);
	const FVector CompForward = CompQuat.UnrotateVector(Player->GetActorForwardVector()).GetSafeNormal2D();
	const FVector Local = RefTM.GetRotation().UnrotateVector(FVector::CrossProduct(CompForward, FVector::UpVector));
	const FVector LocalUp = RefTM.GetRotation().UnrotateVector(FVector::UpVector);
	const auto SnapAxis = [](const FVector& V)
	{
		const FVector A = V.GetAbs();
		if (A.X >= A.Y && A.X >= A.Z)	return FVector(FMath::Sign(V.X), 0, 0);
		if (A.Y >= A.Z)					return FVector(0, FMath::Sign(V.Y), 0);
		return FVector(0, 0, FMath::Sign(V.Z));
	};
	AimLateralAxis = SnapAxis(Local);
	AimTwistAxis = SnapAxis(LocalUp);
	bAimSolveActive = true;
}

static TAutoConsoleVariable<int32> CVarAimUpperBodyLock(
	TEXT("za.AimUpperBodyLock"),
	1,
	TEXT("1이면 견착 중 상체를 하체 클립 대신 조준 대기 자세로 둔다(하체 돌기 스텝이 상체를 흔들지 않음). 0이면 끈다."));

void UPlayerAnim::UpdateUpperBodyLock(float DeltaSeconds)
{
	// 장전·발사 등 몽타주가 재생되는 동안엔 그 상체 동작이 보이도록 고정을 그만큼 푼다
	float MontageWeight = 0.0f;
	for (const FAnimMontageInstance* Instance : MontageInstances)
		if (Instance && Instance->IsActive())
			MontageWeight = FMath::Max(MontageWeight, Instance->GetWeight());
	const bool bWant = CVarAimUpperBodyLock.GetValueOnGameThread() != 0 && bIsAiming && bAimSolveActive;
	const float Target = bWant ? 1.0f - MontageWeight : 0.0f;
	UpperBodyAlpha = FMath::FInterpConstantTo(UpperBodyAlpha, Target, DeltaSeconds,
		1.0f / FMath::Max(0.01f, CVarAimBlendTime.GetValueOnGameThread()));
	if (UpperBodyAlpha < 0.01f && Target <= 0.0f)
		UpperBodyAlpha = 0.0f;
	if (const UAnimSequenceBase* Pose = bIsCrouching ? UpperPoseCrouch : UpperPoseStand)
	{
		const float Length = Pose->GetPlayLength();
		UpperPoseTime = Length > 0.0f ? FMath::Fmod(UpperPoseTime + DeltaSeconds, Length) : 0.0f;
	}
}

static TAutoConsoleVariable<int32> CVarAimYawAxisMode(
	TEXT("za.AimYawAxisMode"),
	2,
	TEXT("척추 좌우 보정 축. 0=수직축, 1=상체 축(골반→목), 2=앉았을 때만 상체 축. 서 있을 땐 수직축이, 앉아서(상체를 많이 숙임)는 상체 축이 허리가 덜 옆으로 꺾인다."));
static TAutoConsoleVariable<int32> CVarAimPitchAxisMode(
	TEXT("za.AimPitchAxisMode"),
	2,
	TEXT("척추 숙이기/젖히기 축. 0=척추 본 옆축(몸통이 비틀리면 옆으로 숙여짐), 1=하체(루트) 기준 옆축, 2=총열 방향에 수직인 수평축."));
static TAutoConsoleVariable<int32> CVarAimSolvePasses(
	TEXT("za.AimSolvePasses"),
	3,
	TEXT("같은 프레임 척추 보정 반복 횟수. 척추 본마다 남은 오차를 다시 재서 나눠 돌린다."));

// 하이 레디 자세 (총을 오른쪽 어깨 앞에 세움). 몸 기준 프레임: X=정면, Y=오른쪽, Z=위, 원점=가슴(spine_05)
// 줌(정조준) 상체·흔들림 (FPlayerAnimProxy::ApplyADSLock)
static TAutoConsoleVariable<float> CVarADSSpineMaxPitch(TEXT("za.ADSSpineMaxPitch"), 20.0f, TEXT("줌 중 상체를 숙이거나 젖히는 최대 각도(도). 나머지는 팔이 맞춘다"));
static TAutoConsoleVariable<float> CVarADSSway(TEXT("za.ADSSway"), 0.5f, TEXT("줌 중 걸음 흔들림을 총에 남기는 비율. 0이면 총이 화면에 완전히 고정"));
static TAutoConsoleVariable<float> CVarADSSwaySmooth(TEXT("za.ADSSwaySmooth"), 0.25f, TEXT("줌 흔들림: 이보다 느린 손 움직임(초)은 빼고 빠른 흔들림만 남긴다"));
static TAutoConsoleVariable<float> CVarADSSwayMax(TEXT("za.ADSSwayMax"), 4.0f, TEXT("줌 흔들림 최대 크기(cm)"));
static TAutoConsoleVariable<float> CVarADSSwayFullSpeed(TEXT("za.ADSSwayFullSpeed"), 250.0f, TEXT("줌 흔들림이 다 걸리는 이동 속도(cm/s). 느릴수록 줄고 멈추면 0"));
static TAutoConsoleVariable<float> CVarADSPoleOut(TEXT("za.ADSPoleOut"), 40.0f, TEXT("줌 팔꿈치 방향: 어깨에서 바깥(cm)"));
static TAutoConsoleVariable<float> CVarADSPoleDown(TEXT("za.ADSPoleDown"), 20.0f, TEXT("줌 팔꿈치 방향: 어깨에서 아래(cm)"));

static TAutoConsoleVariable<int32> CVarHighReady(TEXT("za.HighReady"), 1, TEXT("조준하지 않을 때 하이 레디 자세. 0이면 끈다."));
static TAutoConsoleVariable<float> CVarReadyExtendTime(TEXT("za.ReadyExtendTime"), 0.18f, TEXT("하이 레디에서 조준 자세로 팔을 뻗는 시간(초)"));
static TAutoConsoleVariable<float> CVarReadyFwd(TEXT("za.ReadyFwd"), 30.0f, TEXT("하이 레디 총구 위치: 가슴에서 앞(cm). 너무 작으면 총을 잡은 왼팔이 가슴을 파고든다"));
static TAutoConsoleVariable<float> CVarReadyRight(TEXT("za.ReadyRight"), 12.0f, TEXT("하이 레디 총구 위치: 가슴에서 오른쪽(cm)"));
static TAutoConsoleVariable<float> CVarReadyUp(TEXT("za.ReadyUp"), 25.0f, TEXT("하이 레디 총구 위치: 가슴에서 위(cm)"));
static TAutoConsoleVariable<float> CVarReadyPitch(TEXT("za.ReadyPitch"), 80.0f, TEXT("하이 레디 총구 각도: 수평에서 위로(도, 90=수직)"));
static TAutoConsoleVariable<float> CVarReadyYaw(TEXT("za.ReadyYaw"), 0.0f, TEXT("하이 레디 총구 좌우 각도(도)"));
static TAutoConsoleVariable<float> CVarReadyRoll(TEXT("za.ReadyRoll"), 0.0f, TEXT("하이 레디 총 롤(도)"));
static TAutoConsoleVariable<float> CVarReadyPoleOut(TEXT("za.ReadyPoleOut"), 30.0f, TEXT("하이 레디 팔꿈치 방향: 어깨에서 바깥(cm)"));
static TAutoConsoleVariable<float> CVarReadyFollowChest(TEXT("za.ReadyFollowChest"), 0.6f, TEXT("하이 레디 손 위치가 상체(가슴) 기울기를 따라가는 정도. 0=몸 정면 방향만, 1=가슴 본을 그대로"));
static TAutoConsoleVariable<float> CVarReadyWallMargin(TEXT("za.ReadyWallMargin"), 10.0f, TEXT("벽 앞 하이 레디: 총구와 벽 사이 여유(cm, 손·총 두께)"));
static TAutoConsoleVariable<float> CVarReadyWallMinFwd(TEXT("za.ReadyWallMinFwd"), 18.0f, TEXT("벽 앞 하이 레디: 총을 당길 수 있는 최소 앞 거리(cm). 더 당기면 왼팔이 가슴을 파고든다"));
static TAutoConsoleVariable<float> CVarReadyWallReturnSpeed(TEXT("za.ReadyWallReturnSpeed"), 150.0f, TEXT("벽에서 멀어질 때 하이 레디 총이 원래 자리로 돌아가는 속도(cm/s)"));
static TAutoConsoleVariable<float> CVarReadyPoleDown(TEXT("za.ReadyPoleDown"), 40.0f, TEXT("하이 레디 팔꿈치 방향: 어깨에서 아래(cm)"));

static TAutoConsoleVariable<float> CVarCoverLowPelvisHeight(TEXT("za.CoverLowPelvisHeight"), 55.0f,
	TEXT("낮은 엄폐에서 골반을 이 높이(cm)까지 내린다. 대기 클립 53, 이동 클립 65~68"));
static TAutoConsoleVariable<float> CVarCoverLowPelvisDrop(TEXT("za.CoverLowPelvisDrop"), 1.0f,
	TEXT("낮은 엄폐에서 골반이 목표보다 높은 만큼 내리는 정도(0~1). 0이면 끈다"));

static TAutoConsoleVariable<float> CVarCoverReloadUpperFollow(TEXT("za.CoverReloadUpperFollow"), 0.0f,
	TEXT("낮은 엄폐(앉은 자세)에서 걸으며 장전할 때 상체가 골반(엄폐 걸음)의 흔들림을 따라가는 정도. 0=캐릭터 기준으로 고정, 1=골반을 그대로 따라감. 서 있을 땐 1."));

void FPlayerAnimProxy::PreEvaluateAnimation(UAnimInstance* InAnimInstance)
{
	FAnimInstanceProxy::PreEvaluateAnimation(InAnimInstance);
	const UPlayerAnim* Anim = Cast<UPlayerAnim>(InAnimInstance);
	if (!Anim)
	{
		bAimActive = false;
		return;
	}
	bAimActive = Anim->bAimSolveActive && Anim->AimSpineAlpha > 0.0f;
	AimAlpha = FMath::SmoothStep(0.0f, 1.0f, Anim->AimSpineAlpha);
	AimPointWorld = Anim->AimPointWorld;
	MuzzleInHand = Anim->MuzzleInHand;
	LateralAxis = Anim->AimLateralAxis;
	TwistAxis = Anim->AimTwistAxis;
	MaxYaw = Anim->AimSpineMaxYaw;
	MaxPitch = Anim->AimSpineMaxPitch;
	NumBones = FMath::Clamp(Anim->AimSpineBoneCount, 1, 5);
	UpperPoseAnim = Anim->bIsCrouching ? Anim->UpperPoseCrouch.Get() : Anim->UpperPoseStand.Get();
	UpperPoseTime = Anim->UpperPoseTime;
	bCrouching = Anim->bIsCrouching;
	UpperAlpha = UpperPoseAnim ? FMath::SmoothStep(0.0f, 1.0f, Anim->UpperBodyAlpha) : 0.0f;
	ReadyAlpha = Anim->ReadyAlpha;
	ExtendAlpha = FMath::SmoothStep(0.0f, 1.0f, Anim->ExtendAlpha);
	ReadyOffset = FVector(Anim->ReadyFwdNow, CVarReadyRight.GetValueOnGameThread(), CVarReadyUp.GetValueOnGameThread());
	{
		// 벽 앞에서 총을 당긴 만큼 세운다 (세우면 총이 앞으로 덜 나온다)
		const float Fwd = CVarReadyFwd.GetValueOnGameThread();
		const float Pull = FMath::Clamp((Fwd - Anim->ReadyFwdNow) / FMath::Max(Fwd - CVarReadyWallMinFwd.GetValueOnGameThread(), 1.0f), 0.0f, 1.0f);
		ReadyMuzzleRot = FRotator(FMath::Lerp(CVarReadyPitch.GetValueOnGameThread(), 90.0f, Pull), CVarReadyYaw.GetValueOnGameThread(), CVarReadyRoll.GetValueOnGameThread());
	}
	ReadyPoleOut = CVarReadyPoleOut.GetValueOnGameThread();
	ReadyPoleDown = CVarReadyPoleDown.GetValueOnGameThread();
	bReadyMuzzleValid = Anim->bReadyMuzzleValid;
	bReadyInCover = Anim->bInCover;
	ADSLockAlpha = Anim->bADSLockValid ? FMath::SmoothStep(0.0f, 1.0f, Anim->ADSLockAlpha) : 0.0f;
	ADSHandTargetCS = Anim->ADSHandTargetCS;
	ADSForwardCS = Anim->ADSForwardCS;
	ADSPoleOut = CVarADSPoleOut.GetValueOnGameThread();
	ADSPoleDown = CVarADSPoleDown.GetValueOnGameThread();
	ADSSwaySpeedScale = FMath::Clamp(Anim->Speed / FMath::Max(1.0f, CVarADSSwayFullSpeed.GetValueOnGameThread()), 0.0f, 1.0f);
	// 줌에선 팔이 총을 맞추므로 상체는 덜 숙인다. 다 숙이면 어깨가 카메라 앞·아래로 나와 내려다볼 때 등이 보인다.
	MaxPitch = FMath::Lerp(MaxPitch, FMath::Min(MaxPitch, CVarADSSpineMaxPitch.GetValueOnGameThread()), ADSLockAlpha);
	ADSSwayWeight = FMath::Max(0.0f, CVarADSSway.GetValueOnGameThread());
	ADSSwaySmoothTime = FMath::Max(0.01f, CVarADSSwaySmooth.GetValueOnGameThread());
	ADSSwayMax = FMath::Max(0.0f, CVarADSSwayMax.GetValueOnGameThread());
	CoverPelvisAlpha = FMath::SmoothStep(0.0f, 1.0f, Anim->LowCoverPelvisAlpha);
	{
		const USkeletalMeshComponent* Mesh = Anim->GetSkelMeshComponent();
		const float ScaleZ = Mesh ? FMath::Max(Mesh->GetComponentScale().Z, 0.01f) : 1.0f;
		FootIKOffset[0] = Anim->FootIKOffset[0] / ScaleZ;
		FootIKOffset[1] = Anim->FootIKOffset[1] / ScaleZ;
		FootIKPelvis = Anim->FootIKPelvis / ScaleZ;
	}
	CoverPelvisTarget = CVarCoverLowPelvisHeight.GetValueOnGameThread();
	CoverPelvisStrength = CVarCoverLowPelvisDrop.GetValueOnGameThread();
	bCaptureTransitionPose = Anim->bCoverTransitioning;
	CoverReloadAlpha = UpperPoseAnim ? FMath::SmoothStep(0.0f, 1.0f, Anim->CoverReloadUpperAlpha) : 0.0f;
	ReloadAdditiveAnim = Anim->ReloadAdditiveSeq.Get();
	ReloadAdditiveTime = Anim->ReloadAdditiveTime;
	ReloadAdditiveWeight = Anim->ReloadAdditiveWeight;
	// 앉은 엄폐 걸음은 골반이 좌우로 크게 기울어 상체가 같이 흔들린다. 서서 걷는 건 따라가도 자연스럽다.
	CoverReloadFollow = Anim->bIsCrouching ? FMath::Clamp(CVarCoverReloadUpperFollow.GetValueOnGameThread(), 0.0f, 1.0f) : 1.0f;
	FreezeSerial = Anim->PoseFreezeSerial;
	FreezeYaw = Anim->PoseFreezeYaw;
	FreezeAlpha = Anim->PoseFreezeAlpha;
	const USkeletalMeshComponent* Comp = Anim->GetSkelMeshComponent();
	bCheapPost = Anim->bAllowCheapPostProcess && Comp && Comp->GetPredictedLODLevel() >= Anim->CheapPostProcessLOD;
}

void FPlayerAnimProxy::ApplyUpperBodyPose(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 MeshIndex = Bones.GetReferenceSkeleton().FindBoneIndex(TEXT("spine_02"));
	if (MeshIndex == INDEX_NONE)
		return;
	const FCompactPoseBoneIndex UpperRoot = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	if (UpperRoot == INDEX_NONE)
		return;

	FCompactPose UpperPose;
	UpperPose.SetBoneContainer(&Bones);
	FBlendedCurve Curve;
	Curve.InitFrom(Output.Curve);
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(UpperPose, Curve, Attributes);
	UpperPoseAnim->GetAnimationPose(PoseData, FAnimExtractContext(double(UpperPoseTime), false));

	// spine_02와 그 자식(가슴·팔·머리) 로컬 회전만 바꾼다. 위치는 원래 포즈 그대로 둔다(본 길이 유지).
	// 컴팩트 포즈는 부모가 자식보다 앞에 있으므로 한 번 훑으며 상체 여부를 물려준다.
	TArray<bool, TInlineAllocator<128>> bUpper;
	bUpper.SetNumZeroed(Output.Pose.GetNumBones());
	for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index);
		bUpper[Index.GetInt()] = Index == UpperRoot || (Parent != INDEX_NONE && bUpper[Parent.GetInt()]);
		if (!bUpper[Index.GetInt()])
			continue;
		FTransform& Bone = Output.Pose[Index];
		Bone.SetRotation(FQuat::Slerp(Bone.GetRotation(), UpperPose[Index].GetRotation(), UpperAlpha).GetNormalized());
	}
}

void FPlayerAnimProxy::ApplyCoverReloadUpperBody(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const int32 MeshIndex = Bones.GetReferenceSkeleton().FindBoneIndex(TEXT("spine_01"));
	if (MeshIndex == INDEX_NONE)
		return;
	const FCompactPoseBoneIndex UpperRoot = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	if (UpperRoot == INDEX_NONE)
		return;

	// 상체 바탕: 평소 권총 대기 자세(서기/앉기)
	FCompactPose UpperPose;
	UpperPose.SetBoneContainer(&Bones);
	FBlendedCurve Curve;
	Curve.InitFrom(Output.Curve);
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(UpperPose, Curve, Attributes);
	UpperPoseAnim->GetAnimationPose(PoseData, FAnimExtractContext(double(UpperPoseTime), false));

	// 그 위에 장전 가산을 몽타주와 같은 위치·무게로 얹는다 (몽타주는 엄폐 클립 위에 얹혀 있어 상체가 낮게 나온다)
	if (ReloadAdditiveAnim && ReloadAdditiveWeight > 0.0f)
	{
		FCompactPose AddPose;
		AddPose.SetBoneContainer(&Bones);
		AddPose.ResetToAdditiveIdentity();
		FBlendedCurve AddCurve;
		AddCurve.InitFrom(Output.Curve);
		UE::Anim::FStackAttributeContainer AddAttributes;
		FAnimationPoseData AddData(AddPose, AddCurve, AddAttributes);
		ReloadAdditiveAnim->GetAnimationPose(AddData, FAnimExtractContext(double(ReloadAdditiveTime), false));
		FAnimationRuntime::AccumulateAdditivePose(PoseData, AddData, ReloadAdditiveWeight, AAT_LocalSpaceBase);
		UpperPose.NormalizeRotations();
	}

	// 앉은 엄폐 걸음은 골반이 크게 흔들려, 로컬 회전만 바꾸면 상체가 골반을 따라 같이 흔들린다.
	// spine_01의 캐릭터 기준 회전을 대기 자세의 것으로 맞춰(골반 흔들림 상쇄) CoverReloadFollow만큼만 따라가게 한다.
	FQuat SpineLocal = UpperPose[UpperRoot].GetRotation();
	{
		const FCompactPoseBoneIndex Pelvis = Bones.GetParentBoneIndex(UpperRoot);
		if (Pelvis != INDEX_NONE)
		{
			// 골반까지의 캐릭터 기준 회전 (루트부터 차례로 곱한다)
			FQuat OutParent = FQuat::Identity;
			FQuat IdleParent = FQuat::Identity;
			TArray<FCompactPoseBoneIndex, TInlineAllocator<8>> Chain;
			for (FCompactPoseBoneIndex I = Pelvis; I != INDEX_NONE; I = Bones.GetParentBoneIndex(I))
				Chain.Add(I);
			for (int32 i = Chain.Num() - 1; i >= 0; --i)
			{
				OutParent = OutParent * Output.Pose[Chain[i]].GetRotation();
				IdleParent = IdleParent * UpperPose[Chain[i]].GetRotation();
			}
			const FQuat Fixed = (OutParent.Inverse() * IdleParent * SpineLocal).GetNormalized();
			SpineLocal = FQuat::Slerp(Fixed, SpineLocal, CoverReloadFollow).GetNormalized();
		}
	}

	// spine_01과 그 자식(허리 위·팔·머리) 로컬 회전만 바꾼다. 하체(골반·다리)는 엄폐 클립 그대로.
	TArray<bool, TInlineAllocator<128>> bUpper;
	bUpper.SetNumZeroed(Output.Pose.GetNumBones());
	for (const FCompactPoseBoneIndex Index : Output.Pose.ForEachBoneIndex())
	{
		const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Index);
		bUpper[Index.GetInt()] = Index == UpperRoot || (Parent != INDEX_NONE && bUpper[Parent.GetInt()]);
		if (!bUpper[Index.GetInt()])
			continue;
		FTransform& Bone = Output.Pose[Index];
		const FQuat Want = Index == UpperRoot ? SpineLocal : UpperPose[Index].GetRotation();
		Bone.SetRotation(FQuat::Slerp(Bone.GetRotation(), Want, CoverReloadAlpha).GetNormalized());
	}
}

static TAutoConsoleVariable<float> CVarAimHeadFollow(
	TEXT("za.AimHeadFollow"),
	1.0f,
	TEXT("조준 중 머리(얼굴 정면)가 조준점을 보게 하는 정도(0~1). 0이면 상체 자세 그대로 둔다."));
static TAutoConsoleVariable<float> CVarAimHeadMaxAngle(
	TEXT("za.AimHeadMaxAngle"),
	45.0f,
	TEXT("머리를 조준점 쪽으로 돌리는 최대 각도(도)."));
static TAutoConsoleVariable<float> CVarAimHeadPitchOffset(
	TEXT("za.AimHeadPitchOffset"),
	-10.0f,
	TEXT("머리가 조준점보다 아래를 보는 각도(도, 음수=아래)."));

// 척추 보정 뒤 목·머리를 돌려 얼굴 정면이 조준점을 보게 한다. 앉아서 숙여 쏘면 상체 자세의 머리가 조준보다 위를 본다.
// 얼굴 정면 = 참조 자세에서 캐릭터 앞(+Y)을 보던 머리 축.
static void AimHeadAtPoint(FCompactPose& Pose, const FVector& AimCS, float Alpha)
{
	const float Follow = FMath::Clamp(CVarAimHeadFollow.GetValueOnAnyThread(), 0.0f, 1.0f) * Alpha;
	if (Follow <= 0.0f)
		return;
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const int32 HeadMesh = RefSkel.FindBoneIndex(TEXT("head"));
	const int32 NeckMesh = RefSkel.FindBoneIndex(TEXT("neck_01"));
	if (HeadMesh == INDEX_NONE || NeckMesh == INDEX_NONE)
		return;
	const FCompactPoseBoneIndex Head = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(HeadMesh));
	const FCompactPoseBoneIndex Neck = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(NeckMesh));
	if (Head == INDEX_NONE || Neck == INDEX_NONE)
		return;
	const FVector LocalFwd = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkel, HeadMesh).GetRotation().UnrotateVector(FVector(0, 1, 0));
	const float MaxAngle = FMath::DegreesToRadians(CVarAimHeadMaxAngle.GetValueOnAnyThread());

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Pose);
	// 목이 40%, 머리가 남은 만큼을 맡는다
	const FCompactPoseBoneIndex Chain[2] = { Neck, Head };
	const float Shares[2] = { 0.4f, 1.0f };
	for (int32 i = 0; i < 2; ++i)
	{
		const FTransform HeadCS = CSPose.GetComponentSpaceTransform(Head);
		const FVector Fwd = HeadCS.GetRotation().RotateVector(LocalFwd).GetSafeNormal();
		// 조준점보다 조금 아래를 본다(가늠자를 내려다보는 자세). 정확히 조준점을 보면 고개를 든 것처럼 보인다.
		FRotator WantRot = (AimCS - HeadCS.GetLocation()).Rotation();
		WantRot.Pitch += CVarAimHeadPitchOffset.GetValueOnAnyThread();
		const FVector Want = WantRot.Vector();
		FQuat Delta = FQuat::FindBetweenNormals(Fwd, Want);
		FVector Axis; float Angle;
		Delta.ToAxisAndAngle(Axis, Angle);
		Angle = FMath::Min(Angle, MaxAngle) * Shares[i] * Follow;
		if (Angle < 1.e-4f)
			continue;
		Delta = FQuat(Axis, Angle);
		FTransform BoneCS = CSPose.GetComponentSpaceTransform(Chain[i]);
		BoneCS.SetRotation((Delta * BoneCS.GetRotation()).GetNormalized());
		TArray<FBoneTransform> One;
		One.Emplace(Chain[i], BoneCS);
		CSPose.SafeSetCSBoneTransforms(One);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CSPose), Pose);
}

bool FPlayerAnimProxy::Evaluate_WithRoot(FPoseContext& Output, FAnimNode_Base* InRootNode)
{
	if (!Evaluate(Output))
		EvaluateAnimationNode_WithRoot(Output, InRootNode);
	if (InRootNode == GetRootNode() && CoverPelvisAlpha > 0.0f && CoverPelvisStrength > 0.0f)
		ApplyCoverPelvisDrop(Output);
	if (InRootNode == GetRootNode() && (FMath::Abs(FootIKOffset[0]) > 0.1f || FMath::Abs(FootIKOffset[1]) > 0.1f || FootIKPelvis < -0.1f))
		ApplyFootIK(Output);
	// 먼 몸은 아래 무거운 후처리를 건너뛴다 (자세 붙잡기는 전환 끝 몸 돌기를 가리므로 그대로 둔다)
	const bool bFull = !bCheapPost;
	if (bFull && InRootNode == GetRootNode() && CoverReloadAlpha > 0.0f && UpperPoseAnim)
		ApplyCoverReloadUpperBody(Output);
	if (bFull && InRootNode == GetRootNode() && UpperAlpha > 0.0f && UpperPoseAnim)
		ApplyUpperBodyPose(Output);
	if (bFull && InRootNode == GetRootNode() && bAimActive)
	{
		SolveAimSpine(Output);
		AimHeadAtPoint(Output.Pose, GetComponentTransform().InverseTransformPosition(AimPointWorld), AimAlpha);
	}
	if (bFull && InRootNode == GetRootNode() && ReadyAlpha > 0.0f && ExtendAlpha < 1.0f && bReadyMuzzleValid)
		ApplyReadyPose(Output);
	if (bFull && InRootNode == GetRootNode() && ADSLockAlpha > 0.0f)
		ApplyADSLock(Output);
	else if (InRootNode == GetRootNode())
		bADSSwayValid = false;
	if (InRootNode == GetRootNode())
		ApplyPoseFreeze(Output);
	return true;
}

void FPlayerAnimProxy::ApplyPoseFreeze(FPoseContext& Output)
{
	FCompactPose& Pose = Output.Pose;
	const int32 Num = Pose.GetNumBones();
	if (FreezeSerial != FreezeSerialSeen)
	{
		FreezeSerialSeen = FreezeSerial;
		FrozenPose = CapturedPose;
		// 캡슐이 FreezeYaw만큼 돌았으니 붙잡은 자세를 루트 바로 아래 본에서 그만큼 되돌린다. 루트에서 돌리면
		// 새 자세와 섞을 때 루트가 180도를 돌며 몸이 한 바퀴 도는 것처럼 보인다.
		if (FrozenPose.Num() == Num && Num > 0)
		{
			const FTransform Root = FrozenPose[0];
			const FTransform Undo(FQuat(FVector::UpVector, FMath::DegreesToRadians(-FreezeYaw)));
			const FBoneContainer& Bones = Pose.GetBoneContainer();
			for (int32 I = 1; I < Num; ++I)
				if (Bones.GetParentBoneIndex(FCompactPoseBoneIndex(I)) == FCompactPoseBoneIndex(0))
					FrozenPose[I] = FrozenPose[I] * Root * Undo * Root.Inverse();
		}
	}
	if (FreezeAlpha > 0.0f && FrozenPose.Num() == Num)
	{
		for (int32 I = 0; I < Num; ++I)
		{
			FTransform& Bone = Pose[FCompactPoseBoneIndex(I)];
			FTransform Out;
			Out.Blend(Bone, FrozenPose[I], FreezeAlpha);
			Bone = Out;
		}
	}
	if (bCaptureTransitionPose)
	{
		CapturedPose.SetNum(Num, EAllowShrinking::No);
		for (int32 I = 0; I < Num; ++I)
			CapturedPose[I] = Pose[FCompactPoseBoneIndex(I)];
	}
}

void FPlayerAnimProxy::SolveAimSpine(FPoseContext& Output)
{
	static const FName SpineNames[] = { TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") };
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](FName Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex Hand = ToCompact(TEXT("hand_r"));
	if (Hand == INDEX_NONE)
		return;
	// 위쪽 척추가 더 많이 맡는다. 고르게 나누면 허리(spine_01)가 크게 비틀려 몸이 허리에서 옆으로 꺾여 보인다.
	static const float SpineWeights[] = { 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
	TArray<FCompactPoseBoneIndex, TInlineAllocator<5>> Spine;
	TArray<float, TInlineAllocator<5>> Weights;
	for (int32 i = 5 - NumBones; i < 5; ++i)
	{
		const FCompactPoseBoneIndex Index = ToCompact(SpineNames[i]);
		if (Index != INDEX_NONE)
		{
			Spine.Add(Index);
			Weights.Add(SpineWeights[i]);
		}
	}
	if (Spine.Num() == 0)
		return;

	// 끝까지 맞춘 자세를 구한 뒤 척추 로컬 회전을 원래 자세와 AimAlpha로 한 번만 섞는다.
	// 반복마다 AimAlpha를 곱하면 (1-(1-a)^반복)처럼 커져 켜지는 첫 프레임에 상체가 크게 튄다.
	TArray<FQuat, TInlineAllocator<5>> Original;
	for (const FCompactPoseBoneIndex Index : Spine)
		Original.Add(Output.Pose[Index].GetRotation());

	FCSPose<FCompactPose> CSPose;
	CSPose.InitPose(Output.Pose);
	// 좌우 보정 축: 상체 축(골반→목). 수직축으로 돌리면 앞으로 숙인 상체(특히 앉은 자세)가 골반 위에서 옆으로 휘어
	// 허리가 옆으로 꺾여 보인다. 상체 축으로 돌리면 목이 골반 위 제자리에서 몸통만 돈다.
	FVector YawAxis = FVector::UpVector;
	{
		const FCompactPoseBoneIndex Pelvis = ToCompact(TEXT("pelvis"));
		const FCompactPoseBoneIndex Neck = ToCompact(TEXT("neck_01"));
		const int32 YawMode = CVarAimYawAxisMode.GetValueOnAnyThread();
		if ((YawMode == 1 || (YawMode == 2 && bCrouching)) && Pelvis != INDEX_NONE && Neck != INDEX_NONE)
		{
			const FVector Torso = CSPose.GetComponentSpaceTransform(Neck).GetLocation() - CSPose.GetComponentSpaceTransform(Pelvis).GetLocation();
			if (Torso.Z > 1.0f)
				YawAxis = Torso.GetSafeNormal();
		}
	}
	// 숙이기/젖히기 축: 하체(루트 본) 기준 옆축(컴포넌트 공간). 비틀린 몸통의 옆축으로 숙이면 다리 기준으로는 옆으로 숙여
	// 허리가 옆으로 꺾인다(앉은 자세처럼 많이 숙일수록 심하다).
	FVector PitchAxisCS = FVector::ZeroVector;
	if (CVarAimPitchAxisMode.GetValueOnAnyThread() == 1)
	{
		const FVector RootFwd = CSPose.GetComponentSpaceTransform(FCompactPoseBoneIndex(0)).GetRotation().RotateVector(FVector(0, 1, 0)).GetSafeNormal2D();
		PitchAxisCS = FVector::CrossProduct(RootFwd, FVector::UpVector).GetSafeNormal();
	}
	const FVector AimCS = GetComponentTransform().InverseTransformPosition(AimPointWorld);

	// 총열(이번 프레임 자세)과 조준점 방향의 차이 (Yaw, Pitch, 도)
	const auto MeasureError = [&](float& OutCosPitch)
	{
		const FTransform MuzzleCS = MuzzleInHand * CSPose.GetComponentSpaceTransform(Hand);
		const FVector Barrel = MuzzleCS.GetUnitAxis(EAxis::X);
		const FVector Desired = (AimCS - MuzzleCS.GetLocation()).GetSafeNormal();
		OutCosPitch = FMath::Max(0.25f, FMath::Sqrt(FMath::Max(0.0, 1.0 - Desired.Z * Desired.Z)));
		return FVector2D(
			FMath::FindDeltaAngleDegrees(FMath::RadiansToDegrees(FMath::Atan2(Barrel.Y, Barrel.X)), FMath::RadiansToDegrees(FMath::Atan2(Desired.Y, Desired.X))),
			FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Desired.Z, -1.0, 1.0)) - FMath::Asin(FMath::Clamp(Barrel.Z, -1.0, 1.0))));
	};

	float CosPitch = 1.0f;
	SolvedError = MeasureError(CosPitch);
	FVector2D Total = FVector2D::ZeroVector;
	const int32 Passes = FMath::Clamp(CVarAimSolvePasses.GetValueOnAnyThread(), 1, 8);
	for (int32 Pass = 0; Pass < Passes; ++Pass)
	{
		for (int32 i = 0; i < Spine.Num(); ++i)
		{
			const FVector2D Err = MeasureError(CosPitch);
			// 남은 오차를 남은 본들의 가중치 비율로 나눠 이 본이 맡는다. 좌우는 수직축으로 돌리므로 돌린 만큼 총열 Yaw가 정확히 바뀐다.
			float RemainingWeight = 0.0f;
			for (int32 j = i; j < Spine.Num(); ++j)
				RemainingWeight += Weights[j];
			const float Share = Weights[i] / RemainingWeight;
			float YawStep = Err.X * Share;
			float PitchStep = Err.Y * Share;
			YawStep = FMath::Clamp(Total.X + YawStep, -MaxYaw, MaxYaw) - Total.X;
			PitchStep = FMath::Clamp(Total.Y + PitchStep, -MaxPitch, MaxPitch) - Total.Y;
			Total += FVector2D(YawStep, PitchStep);
			if (FMath::IsNearlyZero(YawStep, 1.e-3f) && FMath::IsNearlyZero(PitchStep, 1.e-3f))
				continue;
			// 좌우: 컴포넌트 수직축으로 돌린다. 척추 길이 축으로 비틀면 앞으로 기운 조준 자세에선 비튼 만큼 Yaw가 안 바뀌고 몸이 구른다.
			// 숙이기/젖히기: 본의 옆 축(본 공간)으로 건다. 고정 축으로 걸면 상체가 돌아 있을 때 허리가 옆으로 꺾인다.
			FTransform BoneCS = CSPose.GetComponentSpaceTransform(Spine[i]);
			const FQuat YawQuat(YawAxis, FMath::DegreesToRadians(YawStep / FMath::Max(0.5f, float(YawAxis.Z))));
			if (CVarAimPitchAxisMode.GetValueOnAnyThread() == 2)
			{
				// 총열 방향에 수직인 수평축: 숙이면 총열이 위아래로만 움직이고 좌우는 그대로다
				const FVector Heading = (MuzzleInHand * CSPose.GetComponentSpaceTransform(Hand)).GetUnitAxis(EAxis::X).GetSafeNormal2D();
				const FQuat PitchCS(FVector::CrossProduct(Heading, FVector::UpVector).GetSafeNormal(), FMath::DegreesToRadians(PitchStep));
				BoneCS.SetRotation((PitchCS * YawQuat * BoneCS.GetRotation()).GetNormalized());
			}
			else if (!PitchAxisCS.IsZero())
			{
				const FQuat PitchCS(PitchAxisCS, FMath::DegreesToRadians(PitchStep));
				BoneCS.SetRotation((PitchCS * YawQuat * BoneCS.GetRotation()).GetNormalized());
			}
			else
			{
				const FQuat PitchQuat(LateralAxis, FMath::DegreesToRadians(PitchStep));
				BoneCS.SetRotation((YawQuat * BoneCS.GetRotation() * PitchQuat).GetNormalized());
			}
			TArray<FBoneTransform> One;
			One.Emplace(Spine[i], BoneCS);
			CSPose.SafeSetCSBoneTransforms(One);
		}
	}
	SolvedTotal = Total;
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CSPose), Output.Pose);
	if (AimAlpha < 1.0f)
		for (int32 i = 0; i < Spine.Num(); ++i)
			Output.Pose[Spine[i]].SetRotation(FQuat::Slerp(Original[i], Output.Pose[Spine[i]].GetRotation(), AimAlpha).GetNormalized());
}

void UPlayerAnim::StartPoseFreeze(float YawDelta, float BlendTime)
{
	++PoseFreezeSerial;
	PoseFreezeYaw = YawDelta;
	PoseFreezeTime = 0.0f;
	PoseFreezeDuration = FMath::Max(BlendTime, 0.01f);
}

void UPlayerAnim::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	// 붙잡은 자세 비율: 첫 프레임은 1(지난 프레임 그대로), BlendTime 동안 0으로
	if (PoseFreezeDuration > 0.0f)
	{
		PoseFreezeAlpha = 1.0f - FMath::SmoothStep(0.0f, 1.0f, PoseFreezeTime / PoseFreezeDuration);
		PoseFreezeTime += DeltaSeconds;
		if (PoseFreezeAlpha <= 0.0f)
			PoseFreezeDuration = 0.0f;
	}
	if (!CharMove)
		return;
	
	const FVector Acceleration = CharMove->GetCurrentAcceleration();
	Speed = CharMove->Velocity.Size2D();
	bHasAcceleration = Acceleration.SizeSquared() > 0.0f;
	bIsFalling = CharMove->IsFalling();
	bIsStopped = !bHasAcceleration && Speed < StoppedSpeedThreshold;
	bIsCrouching = Character->bIsCrouched;

	if (bIsCrouching != bWasCrouching)
		TimeSinceStanceChange = 0.0f;
	else
		TimeSinceStanceChange += DeltaSeconds;
	// 전환 클립은 제자리용이다. 움직이는 중에 자세를 바꾸거나 전환 도중 움직이면 전환 구간을 끝낸다.
	if (!bIsStopped)
		TimeSinceStanceChange = StanceTransitionTime;
	// 조준 중 전환 도중 카메라를 돌리면 캡슐만 돌고 전환 클립엔 회전 동작이 없어 몸이 미끄러진다.
	// 몸(루트 본)이 캡슐보다 충분히 뒤처지면 전환을 끝내고 정지 DB의 제자리 회전 클립을 쓰게 한다.
	// (RootBoneYawOffset은 지난 프레임 값)
	constexpr float StanceTurnBreakYaw = 15.0f;
	if (bIsAiming && FMath::Abs(RootBoneYawOffset) > StanceTurnBreakYaw)
		TimeSinceStanceChange = StanceTransitionTime;
	// 엄폐 중 앉기·일어서기는 엄폐 클립이 맡는다. 전환 구간을 남겨 두면 엄폐 중 장전·조준으로 평소 DB로 바뀔 때
	// 서기→앉기 전환 클립이 처음(서 있는 자세)부터 골라져 일어났다 다시 앉는다. (bInCover는 지난 프레임 값)
	if (bInCover)
		TimeSinceStanceChange = StanceTransitionTime;
	bWasCrouching = bIsCrouching;
	bIsChangingStance = TimeSinceStanceChange < StanceTransitionTime;

	if (PlayerMove)
		Gait = PlayerMove->GetGait();

	bIsAiming = PlayerMove && PlayerMove->IsAiming();
	// 조준하지 않는 동안엔 "조준 이동을 멈춘 직후"가 아니다. 이 값이 0으로 남아 있으면 제자리에서 조준을 시작할 때
	// 정지 걸음 처리(몸을 카메라 쪽으로 빠르게 당김)가 잘못 켜져 몸이 툭 돌고 총이 멈칫한다.
	if (!bIsAiming)
		AimStopElapsed = 100.0f;
	// 지향 사격 자세: 몸은 견착과 같이 돌기 스텝으로 돌되 스텝을 더 빠르게 재생한다(za.HipAimTurnRate). 첫 발은 총열이 맞을 때 나간다.
	const UShooterWeaponComponent* AimWeaponComp = Cast<AShooterCharacter>(Character) ? Cast<AShooterCharacter>(Character)->GetWeaponComp() : nullptr;
	bHipAimAligning = bIsAiming && AimWeaponComp && AimWeaponComp->IsHipAiming();
	if (const AShooterCharacter* Player = Cast<AShooterCharacter>(Character))
	{
		const UShooterWeaponComponent* WeaponComp = Player->GetWeaponComp();
		const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
		if (Weapon && Weapon->GetData())
			WeaponAnimSet = Weapon->GetData()->AnimSet;
	}
	UpdateAimSpine(DeltaSeconds);
	UpdateADSLock(DeltaSeconds);
	UpdateUpperBodyLock(DeltaSeconds);
	UpdateReadyPose(DeltaSeconds);

	if (LocomotionChooser)
	{
		UObject* Chosen = UChooserFunctionLibrary::EvaluateChooser(this, LocomotionChooser, UPoseSearchDatabase::StaticClass());
		if (UPoseSearchDatabase* Database = Cast<UPoseSearchDatabase>(Chosen))
			CurrentDatabase = Database;
	}

	// 조준 중 이동은 입력(가속) 방향에 맞는 스트레이프 클립 데이터베이스로 바꾼다.
	// 입력을 놓으면 감속 중에도 바로 마지막 이동 방향의 정지 DB(대기 루프 + 그 방향 정지 클립)로 넘겨,
	// 걷기 루프가 감속 내내 발을 내딛다가 멈춘 뒤 대기 자세로 튀는 것을 막는다.
	// 정지 클립을 한 DB에 섞으면 다른 방향 정지(예: 오른쪽 이동 후 BR)가 골라져 발이 튀므로 방향별로 나눈다.
	// 공중·자세 전환은 기존 Chooser 결과를 쓴다.
	const bool bWasInAimLocomotion = bInAimLocomotion;
	bInAimLocomotion = bIsAiming && !bIsFalling && !bIsChangingStance && bHasAcceleration;
	if (bIsAiming && !bInAimLocomotion && !bIsFalling && !bIsChangingStance)
	{
		// 정지 방향은 보통 걷던 방향(걷기 DB 방향)을 그대로 쓴다. 재생 중이던 걷기 클립과 같은 방향의 정지 클립이어야
		// 다리 자세가 이어진다. 속도 방향으로 다시 재면 카메라를 돌리던 중엔 몸 기준 각도에 워핑이 섞여 대각선(옆인데 FL)이 된다.
		// 방향을 바꾸던 중(대각선 이동 중 한 키를 늦게 뗌 등)이었을 때만 실제 속도 방향으로 정한다.
		const FVector Velocity2DNow(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f);
		if (bWasInAimLocomotion && AimDirectionPendingTime > 0.0f && Velocity2DNow.SizeSquared() > FMath::Square(50.0f))
		{
			const FVector LocalVel = FRotator(0.0f, Character->GetActorRotation().Yaw, 0.0f).UnrotateVector(Velocity2DNow.GetSafeNormal());
			const float VelAngle = FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(LocalVel.Y, LocalVel.X)) + 360.0f, 360.0f);
			AimDirectionIndex = FMath::RoundToInt(VelAngle / 45.0f) % 8;
		}
		AimDirectionPendingTime = 0.0f;
		AimStopElapsed = bWasInAimLocomotion ? 0.0f : AimStopElapsed + DeltaSeconds;
		if (bWasInAimLocomotion)
			bAimTurnDbLatched = false;

		const TArray<TObjectPtr<UPoseSearchDatabase>>& StopDbs = bIsCrouching ? AimStopCrouchDatabases : AimStopStandDatabases;
		UPoseSearchDatabase* StopDb = StopDbs.IsValidIndex(AimDirectionIndex) ? StopDbs[AimDirectionIndex].Get() : nullptr;
		if (!StopDb)
			StopDb = bIsCrouching ? AimIdleCrouchDatabase.Get() : AimIdleStandDatabase.Get();

		// 정지 클립을 다 디딘 뒤 카메라가 돌고 있으면 돌기 전용 DB로 바꾼다 (bAimTurnActive는 지난 프레임 값).
		// 몸이 캡슐보다 왼쪽으로 뒤처졌으면(지연 음수) 오른쪽으로 돈다. 작은 지연에선 방향을 바꾸지 않는다.
		if (RootBoneYawOffset < -10.0f)
			AimTurnSide = 1;
		else if (RootBoneYawOffset > 10.0f)
			AimTurnSide = 0;
		const TArray<TObjectPtr<UPoseSearchDatabase>>& TurnDbs = bIsCrouching ? AimTurnCrouchDatabases : AimTurnStandDatabases;
		UPoseSearchDatabase* TurnDb = TurnDbs.IsValidIndex(AimTurnSide) ? TurnDbs[AimTurnSide].Get() : nullptr;
		// 이동과 카메라를 함께 멈췄으면(카메라가 안 돌면) 남은 지연은 정지 클립 동안 Interpolate로 메운다.
		// 이때 돌기 클립으로 넘어가면 정지 걸음 뒤에 돌기 걸음이 또 나와 발이 투둑거린다.
		const float ControlYawRate = DeltaSeconds > 0.0f
			? FMath::Abs(FMath::FindDeltaAngleDegrees(DesiredControllerYawLastUpdate, Character->GetControlRotation().Yaw)) / DeltaSeconds
			: 0.0f;
		// 카메라가 멈췄어도 정지 걸음을 다 디딘 뒤(AimStopSettleTime) 지연이 크면 돌기 클립을 처음부터 재생해 한 번에 돈다.
		const bool bCameraTurningNow = ControlYawRate > CVarAimTurnLatchYawRate.GetValueOnGameThread();
		if (TurnDb && bAimTurnActive
			&& ((AimStopElapsed >= AimStopHoldTime && bCameraTurningNow) || AimStopElapsed >= CVarAimStopSettleTime.GetValueOnGameThread()))
			bAimTurnDbLatched = true;
		if (TurnDb && bAimTurnDbLatched)
			StopDb = TurnDb;

		if (StopDb)
			CurrentDatabase = StopDb;
	}
	else
	{
		bAimTurnDbLatched = false;
	}

	if (bInAimLocomotion)
	{
		const FRotator Facing(0.0f, Character->GetActorRotation().Yaw, 0.0f);
		const FVector Local = Facing.UnrotateVector(Acceleration.GetSafeNormal2D());
		const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));	// 0=정면, +90=오른쪽, 180=뒤
		const float Sector = FMath::Fmod(Angle + 360.0f, 360.0f) / 45.0f;
		const int32 Wanted = FMath::RoundToInt(Sector) % 8;
		// 현재 구간 중심에서 충분히 벗어난 상태가 AimDirectionChangeDelay 넘게 이어질 때만 구간을 바꾼다
		const float CurrentCenter = AimDirectionIndex * 45.0f;
		const float Away = FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentCenter, FMath::Fmod(Angle + 360.0f, 360.0f)));
		if (Wanted != AimDirectionIndex && Away > 22.5f + AimDirectionHysteresis)
		{
			// 출발 첫 프레임(정지 상태에서 입력)은 바로 바꾼다
			AimDirectionPendingTime += bWasInAimLocomotion ? DeltaSeconds : AimDirectionChangeDelay;
			if (AimDirectionPendingTime >= AimDirectionChangeDelay)
			{
				AimDirectionIndex = Wanted;
				AimDirectionPendingTime = 0.0f;
			}
		}
		else
		{
			AimDirectionPendingTime = 0.0f;
		}

		const TArray<TObjectPtr<UPoseSearchDatabase>>& Dbs = bIsCrouching ? AimCrouchDatabases : AimStandDatabases;
		if (Dbs.IsValidIndex(AimDirectionIndex) && Dbs[AimDirectionIndex])
			CurrentDatabase = Dbs[AimDirectionIndex];
	}

	// 엄폐 중(내밀지 않을 때)엔 엄폐 DB를 쓴다. 내밀면 bIsAiming이 참이 되어 위의 조준 경로가 그대로 쓰인다.
	// 몸은 벽을 등진다. 엄폐 오른쪽(벽을 마주 볼 때 오른쪽)은 몸 기준 왼쪽이라 클립 방향 L을 쓴다.
	bInCover = false;
	bCoverPeeking = false;
	bCoverTransitioning = false;
	ECoverSide CoverMoveSide = CoverFacing;	// 엄폐 이동 클립 방향: 실제 이동 방향(벽 기준). 거의 멈춰 있으면 CoverFacing
	float CoverAlongSpeed = 0.0f;			// 벽을 따라 실제로 움직이는 속도(cm/s)
	if (const AShooterCharacter* CoverPlayer = Cast<AShooterCharacter>(Character))
	{
		if (const UShooterCoverComponent* Cover = CoverPlayer->GetCoverComp())
		{
			bInCover = Cover->IsInCover();
			bCoverPeeking = Cover->IsPeeking();
			bCoverTransitioning = Cover->IsTransitioning();
			CoverHeight = Cover->GetCoverInfo().Height;
			CoverClipSpeed = FMath::Max(Cover->GetClipSpeed(), 1.0f);
			CoverFacing = Cover->GetFacingSide();
			// 이동 클립 방향은 입력이 아니라 실제로 움직이는 방향으로 정한다. 반대 키를 누르면 입력(Facing)은 바로 바뀌지만
			// 캡슐은 감속했다 다시 가속하므로, 그동안 반대쪽 걷기 클립을 틀면 다리는 걷는데 몸은 거꾸로 가거나 서 있다(문워크).
			CoverMoveSide = CoverFacing;
			if (const UCharacterMovementComponent* CoverMove = CoverPlayer->GetCharacterMovement())
			{
				const float Along = FVector::DotProduct(CoverMove->Velocity, FCoverMath::WallRight(Cover->GetCoverInfo().WallNormal));
				CoverAlongSpeed = FMath::Abs(Along);
				if (FMath::Abs(Along) > 10.0f)
					CoverMoveSide = Along > 0.0f ? ECoverSide::Right : ECoverSide::Left;
			}
		}
	}
	// 엄폐 중 장전(장전 몽타주가 빠져나가는 동안 포함): 하체는 엄폐 클립을 그대로 쓰고, 상체만 평소 권총 자세 위에 장전 동작을 얹는다.
	// 엄폐 클립은 한 손으로 총을 낮게 들어 그 위에 장전 동작을 얹으면 손이 허리 아래로 내려간다 (FPlayerAnimProxy::ApplyCoverReloadUpperBody).
	bool bCoverReloading = false;
	ReloadAdditiveSeq = nullptr;
	ReloadAdditiveWeight = 0.0f;
	if (bInCover)
	{
		const AShooterCharacter* ReloadPlayer = Cast<AShooterCharacter>(Character);
		const UShooterWeaponComponent* ReloadWeapons = ReloadPlayer ? ReloadPlayer->GetWeaponComp() : nullptr;
		const AWeapon* ReloadWeapon = ReloadWeapons ? ReloadWeapons->GetCurrentWeapon() : nullptr;
		const UWeaponData* ReloadData = ReloadWeapon ? ReloadWeapon->GetData() : nullptr;
		bCoverReloading = ReloadWeapons && ReloadWeapons->IsReloading();
		if (ReloadData && ReloadData->ReloadMontage)
			for (const FAnimMontageInstance* Instance : MontageInstances)
				if (Instance && Instance->Montage == ReloadData->ReloadMontage)
				{
					if (Instance->GetWeight() > 0.05f)
						bCoverReloading = true;
					// 몽타주의 가산 시퀀스와 재생 위치. 상체를 따로 만들 때 직접 얹는다.
					const FSlotAnimationTrack* Track = Instance->Montage->SlotAnimTracks.Num() > 0 ? &Instance->Montage->SlotAnimTracks[0] : nullptr;
					const FAnimSegment* Segment = Track && Track->AnimTrack.AnimSegments.Num() > 0 ? &Track->AnimTrack.AnimSegments[0] : nullptr;
					if (Segment && Segment->GetAnimReference())
					{
						ReloadAdditiveSeq = Segment->GetAnimReference();
						ReloadAdditiveTime = FMath::Clamp(Instance->GetPosition() - Segment->StartPos + Segment->AnimStartTime, 0.0f, ReloadAdditiveSeq->GetPlayLength());
						ReloadAdditiveWeight = Instance->GetWeight();
					}
				}
	}
	bUsingCoverDatabase = bInCover && !bCoverPeeking && !bIsAiming && !bIsFalling;
	{
		const bool bSplit = bUsingCoverDatabase && bCoverReloading && !bCoverTransitioning;
		CoverReloadUpperAlpha = FMath::FInterpConstantTo(CoverReloadUpperAlpha, bSplit ? 1.0f : 0.0f, DeltaSeconds, 1.0f / 0.2f);
	}
	UpdateFootIK(DeltaSeconds);
	// 낮은 엄폐에서 걸을 때 몸이 올라오지 않게 골반을 내린다 (FPlayerAnimProxy::ApplyCoverPelvisDrop). 내다보기·조준 중에는 끈다.
	{
		const bool bWantPelvisDrop = bInCover && CoverHeight == ECoverHeight::Low && !bCoverPeeking && !bIsAiming && !bIsFalling && !bCoverTransitioning;
		LowCoverPelvisAlpha = FMath::FInterpConstantTo(LowCoverPelvisAlpha, bWantPelvisDrop ? 1.0f : 0.0f, DeltaSeconds, 5.0f);
	}
	if (bUsingCoverDatabase)
	{
		const int32 HeightIndex = CoverHeight == ECoverHeight::High ? 1 : 0;
		// 걷기 클립은 키를 누른 순간이 아니라 캡슐이 실제로 움직이기 시작할 때 튼다. 키를 누르자마자 틀면 다리가 먼저
		// 한 걸음 딛고 몸이 뒤따라 움직인다. 반대 키로 바꿀 때도 멈출 때까지는 하던 걷기를 이어 가다가 반대로 움직이면 바꾼다.
		const bool bMovingAlong = bHasAcceleration && CoverAlongSpeed > CoverMoveStartSpeed(CoverClipSpeed);
		const int32 CurrentIndex = CoverDatabases.IndexOfByKey(CurrentDatabase);
		const bool bPlayingCoverMove = CurrentIndex != INDEX_NONE && (CurrentIndex / 2) % 2 == 1 && CurrentIndex / 4 == HeightIndex;
		if (!(bHasAcceleration && !bMovingAlong && bPlayingCoverMove))
		{
			const int32 SideIndex = (bMovingAlong ? CoverMoveSide : CoverFacing) == ECoverSide::Right ? 0 : 1;
			const int32 Index = HeightIndex * 4 + (bMovingAlong ? 2 : 0) + SideIndex;
			if (CoverDatabases.IsValidIndex(Index) && CoverDatabases[Index])
				CurrentDatabase = CoverDatabases[Index];
		}
	}

	if (const USkeletalMeshComponent* FootMesh = GetSkelMeshComponent())
	{
		DebugFootL = FootMesh->GetSocketLocation(TEXT("foot_l"));
		DebugFootR = FootMesh->GetSocketLocation(TEXT("foot_r"));

		// 발 디딤 감지: 걸을 땐 한 발이 들려 두 발 높이가 벌어졌다가, 그 발이 땅에 닿으면 다시 같아진다.
		// 컴포넌트 공간 높이를 써서 캡슐이 오르내려도 영향이 없게 한다.
		const float ZL = FootMesh->GetSocketTransform(TEXT("foot_l"), RTS_Component).GetLocation().Z;
		const float ZR = FootMesh->GetSocketTransform(TEXT("foot_r"), RTS_Component).GetLocation().Z;
		FootHeightGap = FMath::Abs(ZL - ZR);
		if (FootHeightGap > CVarFootPlantApart.GetValueOnGameThread())
		{
			bFeetApart = true;
		}
		else if (bFeetApart && FootHeightGap < CVarFootPlantTogether.GetValueOnGameThread())
		{
			bFeetApart = false;
			++FootPlantCount;
		}
	}

	Velocity2D = FVector(CharMove->Velocity.X, CharMove->Velocity.Y, 0.0f);
	UpdateLocomotionDebug();

	// 메시는 Yaw -90 오프셋이 있으므로 메시 컴포넌트가 아니라 액터 회전 기준으로 계산한다.
	// Offset Root Bone 때문에 눈에 보이는 몸(루트 본)은 캡슐보다 늦게 돈다. 오리엔테이션 워핑이
	// 몸을 캡슐 쪽으로 끌어당기지 않도록, 지난 프레임의 루트 본 Yaw 오프셋을 더한 방향을 기준으로 삼는다.
	FRotator VisualRotation(0.0f, Character->GetActorRotation().Yaw, 0.0f);
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	RootBoneYawOffset = (Mesh && Mesh->GetComponentSpaceTransforms().Num() > 0) ? Mesh->GetComponentSpaceTransforms()[0].Rotator().Yaw : 0.0f;
	VisualRotation.Yaw += RootBoneYawOffset;

	// 조준 중 움직이는 동안엔 몸 지연 한도를 줄인다(현재 지연에서 서서히). 멈추면 원래 한도로 돌려 제자리 돌기가 지연을 메우게 한다.
	if (float* MaxRotationError = FindOffsetRootMaxRotationError(GetClass(), CVarMaxRotationError.GetValueOnGameThread()))
	{
		const float From = FMath::Min(*MaxRotationError, FMath::Abs(RootBoneYawOffset));
		if (bIsAiming && bHasAcceleration)
		{
			*MaxRotationError = FMath::Max(CVarAimMoveMaxRotationError.GetValueOnGameThread(),
				From - CVarAimMoveRotationErrorRate.GetValueOnGameThread() * DeltaSeconds);
		}
		else if (bIsAiming && !bAimTurnDbLatched && AimStopElapsed < CVarAimStopSettleTime.GetValueOnGameThread())
		{
			// 멈추는 걸음을 딛는 동안 몸을 카메라 방향으로 마저 돌린다. 남은 지연을 멈춘 뒤 돌기 클립으로 메우면
			// 정지 걸음 뒤에 돌기 걸음이 또 나와 발이 투둑거린다. 이렇게 하면 정지 한 걸음에 방향까지 맞춰 "탁" 선다.
			// 지금 한도에서 줄인다. 루트 각도(RootBoneYawOffset)에는 워핑이 루트를 돌린 몫(이동하며 돌 때 7° 안팎)이 섞여 있어
			// 그 값에서 시작하면 실제 몸 지연(예: 21°)보다 한도가 작아져 첫 프레임에 몸이 7~8°씩 당겨져 몸 전체가 툭 돈다.
			*MaxRotationError = FMath::Max(0.0f, *MaxRotationError - CVarAimStopAlignRate.GetValueOnGameThread() * DeltaSeconds);
		}
		else
		{
			*MaxRotationError = CVarMaxRotationError.GetValueOnGameThread();
		}
	}
	bAimTurnInPlace = bIsAiming && !bHasAcceleration && !bIsFalling && !bIsChangingStance;
	if (!bAimTurnInPlace)
		bAimTurnActive = false;
	else if (FMath::Abs(RootBoneYawOffset) > AimTurnStartYaw)
		bAimTurnActive = true;
	else if (FMath::Abs(RootBoneYawOffset) < 3.0f)
		bAimTurnActive = false;
	LocalVelocity2D = VisualRotation.UnrotateVector(Velocity2D);
	// 조준 중 멈추면 마지막 이동 방향을 유지한다. 방향별 정지 클립(예: 오른쪽 정지)이 아직 루트 모션을
	// 내는 동안 각도를 0(앞)으로 바꾸면, Graph 모드 워핑이 그 차이(90°)만큼 하체를 한 번에 돌려 발이 튄다.
	if (!bIsStopped)
	{
		const float VelocityAngle = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity2D.Y, LocalVelocity2D.X));
		// 조준 이동 중엔 입력 방향으로 워핑하다(아래), 키를 떼면 속도 방향으로 바뀐다. 카메라를 돌리며 옆으로 가면
		// 둘이 30° 가까이 달라 한 프레임에 하체가 그만큼 꺾인다(키를 떼는 순간 툭). 멈추는 동안엔 서서히 따라가게 한다.
		if (bIsAiming && !bHasAcceleration)
		{
			const float Delta = FMath::FindDeltaAngleDegrees(LocalVelocityDirectionAngle, VelocityAngle);
			LocalVelocityDirectionAngle = FRotator::NormalizeAxis(LocalVelocityDirectionAngle + FMath::FInterpTo(0.0f, Delta, DeltaSeconds, 8.0f));
		}
		else
		{
			LocalVelocityDirectionAngle = VelocityAngle;
		}
	}
	else if (!bIsAiming)
		LocalVelocityDirectionAngle = 0.0f;
	else
	{
		// 다만 마지막 속도 방향에는 몸 지연·캡슐 회전 때문에 생긴 어긋남(이동하며 돌다 멈추면 13~17°)이 섞여 있다.
		// 그대로 두면 정지·돌기·대기 클립 내내 하체가 그만큼 비틀린 채 남으니, 고른 정지 클립 방향(45° 단위)으로 서서히 돌린다.
		// 돌기 DB로 넘어간 뒤엔 정지 클립이 끝났으니 정면(0)으로 돌린다 (돌기 클립에 45° 같은 워핑이 걸리면 다리가 비틀린다).
		const float ClipAngle = bAimTurnDbLatched ? 0.0f : FRotator::NormalizeAxis(AimDirectionIndex * 45.0f);
		const float Delta = FMath::FindDeltaAngleDegrees(LocalVelocityDirectionAngle, ClipAngle);
		LocalVelocityDirectionAngle = FRotator::NormalizeAxis(LocalVelocityDirectionAngle + FMath::FInterpTo(0.0f, Delta, DeltaSeconds, 6.0f));
	}

	// 조준 이동은 방향별 클립을 쓰므로, 방향을 바꾸는 동안 속도 방향이 서서히 휘는 것을
	// 워핑이 따라가면 하체가 떨린다. 입력(가속) 방향을 기준으로 삼아 바로 목표 각도로 둔다.
	// 단, 입력 방향이 바뀌었는데 아직 구간을 바꾸지 않은 동안(AimDirectionPendingTime > 0)은 클립이 이전 방향이므로
	// 실제 속도 방향(위에서 계산)을 그대로 쓴다.
	if (bIsAiming && bHasAcceleration && !bIsFalling && AimDirectionPendingTime <= 0.0f)
	{
		const FVector LocalAccel = VisualRotation.UnrotateVector(Acceleration.GetSafeNormal2D());
		LocalVelocityDirectionAngle = FMath::RadiansToDegrees(FMath::Atan2(LocalAccel.Y, LocalAccel.X));
	}

	const bool bBlockCandidate =
			bHasAcceleration
			&& Speed < CharMove->GetMaxSpeed() * BlockedMaxSpeedRatio
			&& FVector::DotProduct(Acceleration, Velocity2D) >= 0.0f;

	if (!bBlockCandidate)
	{
		BlockedTime = 0.0f;
	}
	else if (BlockedTime == 0.0f)
	{
		BlockedStartSpeed = Speed;
		BlockedTime += DeltaSeconds;
	}
	else if (Speed > BlockedStartSpeed + BlockedSpeedGainTolerance)
	{
		BlockedTime = 0.0f;
		BlockedStartSpeed = Speed;
	}
	else
	{
		BlockedTime += DeltaSeconds;
	}

	bIsBlocked = BlockedTime > BlockedTimeThreshold;
	
	if (bDrawTrajectory)
	{
		UPoseSearchTrajectoryLibrary::DrawTransformTrajectory(this, Trajectory, 2.f, 0.0f);
	}
}

void UPlayerAnim::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);
	UPoseSearchTrajectoryLibrary::PoseSearchGenerateTransformTrajectory(
		this,
		TrajectoryData,
		DeltaSeconds,
		TrajectoryState,
		DesiredControllerYawLastUpdate,
		Trajectory
	);

	// 조준 중 제자리에서 카메라를 돌리면 캡슐은 곧바로 따라 돌고, 보이는 몸은 Offset Root Bone 때문에 뒤처진다.
	// 경로는 캡슐 기준이라 캡슐이 다 돌면 "더 돌 필요 없음"이 되어 제자리 회전 클립이 골라지지 않는다.
	// 과거·현재 방향을 보이는 몸 방향(캡슐 + 루트 본 지연)으로 바꿔, 몸이 캡슐 방향까지 돌아야 함을 경로에 담는다.
	if (bAimTurnInPlace)
	{
		const FQuat Lag(FVector::UpVector, FMath::DegreesToRadians(RootBoneYawOffset));
		const FTransformTrajectorySample* Current = Trajectory.Samples.FindByPredicate([](const FTransformTrajectorySample& Sample)
		{
			return Sample.TimeInSeconds >= 0.0f;
		});
		const FQuat VisualFacing = Lag * (Current ? Current->Facing : FQuat::Identity);
		for (FTransformTrajectorySample& Sample : Trajectory.Samples)
		{
			// 돌기 전(지연이 작을 때)엔 모든 방향을 지금 몸 방향으로 고정해 대기 클립을 유지한다.
			// 돌기 DB로 넘어가기 전(정지 DB에서 멈추는 중)도 마찬가지: 정지 DB 안의 돌기 클립이 골라지지 않게 한다.
			if (!bAimTurnActive || !bAimTurnDbLatched)
				Sample.Facing = VisualFacing;
			else if (Sample.TimeInSeconds <= 0.0f)
				Sample.Facing = Lag * Sample.Facing;
		}

		// 몸이 크게 뒤처진 채 카메라가 계속 돌면 먼 미래 방향이 몸 기준 180°를 넘어가 반대쪽 돌기가 더 가까워 보인다
		// (오른쪽으로 도는데 135_L·180_L이 골라진다). 미래 방향을 시간 순으로 이어 붙여 몸 기준 ±AimTurnMaxFutureYaw로 묶는다.
		if (bAimTurnActive && bAimTurnDbLatched)
		{
			const float VisualYaw = VisualFacing.Rotator().Yaw;
			const float MaxRel = CVarAimTurnMaxFutureYaw.GetValueOnAnyThread();
			float PrevYaw = VisualYaw;
			float Rel = 0.0f;
			for (FTransformTrajectorySample& Sample : Trajectory.Samples)
			{
				if (Sample.TimeInSeconds <= 0.0f)
					continue;
				const float Yaw = Sample.Facing.Rotator().Yaw;
				Rel += FMath::FindDeltaAngleDegrees(PrevYaw, Yaw);
				PrevYaw = Yaw;
				Sample.Facing = FRotator(0.0f, VisualYaw + FMath::Clamp(Rel, -MaxRel, MaxRel), 0.0f).Quaternion();
			}
		}
	}

	if (bIsBlocked)
	{
		TArray<FTransformTrajectorySample>& Samples = Trajectory.Samples;
		const int32 CurrentIndex = Samples.IndexOfByPredicate([](const FTransformTrajectorySample& Sample)
		{
			return Sample.TimeInSeconds >= 0.0f;
		});
		
		if (CurrentIndex != INDEX_NONE)
		{
			const FVector CurrentPosition = Samples[CurrentIndex].Position;
			const float CurrentTime = Samples[CurrentIndex].TimeInSeconds;
			for (int32 i = CurrentIndex + 1; i < Samples.Num(); ++i)
			{
				Samples[i].Position = CurrentPosition + Velocity2D * (Samples[i].TimeInSeconds - CurrentTime);
			}
		}
	}
}

// ---- 하이 레디와 팔 뻗기 ----
// 엄폐 컴포넌트가 PlaySlotAnimationAsDynamicMontage로 튼 전환 클립(A_Cover_<높이>_<종류>[_Mirror])인지
static bool IsCoverTransitionMontage(const UAnimMontage* Montage)
{
	if (!Montage || Montage->SlotAnimTracks.Num() == 0 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() == 0)
		return false;
	const UAnimSequenceBase* Anim = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].GetAnimReference();
	if (!Anim)
		return false;
	const FString Name = Anim->GetName();
	// 조준 후 돌아오기(제자리 180도 돌기)도 엄폐 컴포넌트가 트는 전환 클립이다
	if (Name.Contains(TEXT("_Turn_180_")))
		return true;
	return Name.StartsWith(TEXT("A_Cover_")) && (Name.Contains(TEXT("_Enter")) || Name.Contains(TEXT("_Exit")) || Name.Contains(TEXT("_Turn")) || Name.Contains(TEXT("_ToCover")));
}

void UPlayerAnim::UpdateReadyPose(float DeltaSeconds)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(Character);
	const UShooterWeaponComponent* WeaponComp = Player ? Player->GetWeaponComp() : nullptr;
	const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();

	// 장전·교체 몽타주 중엔 그 동작이 보이도록 하이 레디를 그만큼 푼다.
	// 빠져나가는(blend out) 중인 몽타주도 무게를 센다. 사격 반동 몽타주는 팔을 다 뻗은 뒤에만 나오므로 빼고 센다.
	// 장전 몽타주도 뺀다: 장전은 하이 레디를 풀지 않고 팔을 뻗어서(ExtendAlpha) 한다.
	const UWeaponData* Data = Weapon ? Weapon->GetData() : nullptr;
	float MontageWeight = 0.0f;
	for (const FAnimMontageInstance* Instance : MontageInstances)
	{
		if (!Instance || !Instance->Montage)
			continue;
		if (Data && (Instance->Montage == Data->FireMontage || Instance->Montage == Data->CrouchFireMontage || Instance->Montage == Data->ReloadMontage))
			continue;
		// 엄폐 전환 클립(붙기·떼기·좌우 전환·건너가기) 중에도 손은 하이 레디로 든다
		if (IsCoverTransitionMontage(Instance->Montage))
			continue;
		MontageWeight = FMath::Max(MontageWeight, Instance->GetWeight());
	}
	const bool bHasGun = Weapon && Mesh && Player && !WeaponComp->IsSwitching();
	const float ReadyTarget = (CVarHighReady.GetValueOnGameThread() != 0 && bHasGun) ? 1.0f - MontageWeight : 0.0f;
	// 몽타주가 들어올 땐 그 섞임을 그대로 따르고, 하이 레디로 돌아올 땐 몽타주가 한 번에 끝나도 천천히(0.2초) 돌아온다
	ReadyAlpha = ReadyTarget < ReadyAlpha ? ReadyTarget : FMath::FInterpConstantTo(ReadyAlpha, ReadyTarget, DeltaSeconds, 1.0f / 0.2f);

	// 조준하거나 장전할 때 팔을 뻗는다 (장전 몽타주가 빠져나가는 동안에도 뻗은 채로 둔다)
	bool bReloadPose = WeaponComp && WeaponComp->IsReloading();
	if (Data && Data->ReloadMontage)
		for (const FAnimMontageInstance* Instance : MontageInstances)
			if (Instance && Instance->Montage == Data->ReloadMontage && Instance->GetWeight() > 0.05f)
				bReloadPose = true;
	ExtendTarget = (bIsAiming || bReloadPose) ? AllowedExtend : 0.0f;
	ExtendAlpha = FReadyPoseMath::StepExtend(ExtendAlpha, ExtendTarget, DeltaSeconds, CVarReadyExtendTime.GetValueOnGameThread());

	bReadyMuzzleValid = false;
	const float ReadyFwd = CVarReadyFwd.GetValueOnGameThread();
	if (!bHasGun)
	{
		ReadyFwdNow = ReadyFwd;
		return;
	}
	{
		// 벽 앞에선 하이 레디 총을 몸 쪽으로 당긴다: 가슴에서 몸 정면(수평)으로 벽까지 잰다
		const float Margin = CVarReadyWallMargin.GetValueOnGameThread();
		const FVector ChestLoc = Mesh->GetSocketLocation(TEXT("spine_05"));
		const FVector BodyFwd = Player->GetActorForwardVector().GetSafeNormal2D();
		FCollisionQueryParams WallParams(SCENE_QUERY_STAT(ReadyPullWall), false, Player);
		WallParams.AddIgnoredActor(Weapon);
		FHitResult WallHit;
		const bool bFrontWall = GetWorld()->SweepSingleByChannel(WallHit, ChestLoc, ChestLoc + BodyFwd * (ReadyFwd + Margin + 5.0f), FQuat::Identity,
			ECC_Visibility, FCollisionShape::MakeSphere(5.0f), WallParams);
		const float Target = FReadyPoseMath::WallPullFwd(bFrontWall ? WallHit.Distance : -1.0f, ReadyFwd, CVarReadyWallMinFwd.GetValueOnGameThread(), Margin);
		// 당길 땐 바로(벽을 뚫지 않게), 돌아올 땐 천천히
		ReadyFwdNow = Target <= ReadyFwdNow ? Target : FMath::FInterpConstantTo(ReadyFwdNow, Target, DeltaSeconds, CVarReadyWallReturnSpeed.GetValueOnGameThread());
	}
	const int32 HandIndex = Mesh->GetBoneIndex(TEXT("hand_r"));
	if (HandIndex == INDEX_NONE)
		return;
	// 총구의 손 기준 변환 (조준 중이 아니어도 하이 레디 손 목표를 구하려면 필요하다)
	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	MuzzleInHand = Muzzle.GetRelativeTransform(Mesh->GetBoneTransform(HandIndex));
	bReadyMuzzleValid = true;

	// 조준 방향으로 잰 총구 거리 (쇄골 기준). 벽 앞 뻗기 허용량 계산에 쓴다.
	const FVector Clavicle = Mesh->GetSocketLocation(TEXT("clavicle_r"));
	FVector AimViewLoc, CamDir;
	Player->GetAimView(AimViewLoc, CamDir);
	const float MuzzleDist = FVector::DotProduct(Muzzle.GetLocation() - Clavicle, CamDir);
	if (ExtendAlpha < 0.05f && ExtendTarget <= 0.0f)
		ReadyMuzzleDist = MuzzleDist;
	else if (ExtendAlpha > 0.98f && AllowedExtend >= 1.0f)
		AimMuzzleDist = MuzzleDist;

	// 조준 방향 앞 벽: 쇄골에서 다 뻗은 총구보다 조금 더 멀리까지 반지름 5cm 구로 훑는다.
	// 구가 벽에 닿은 거리 = 총구 중심이 벽에서 5cm 떨어지는 거리. 덜 뻗은 총구는 곡선으로 움직여 조금 더 나가므로 3cm를 더 둔다.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ReadyWall), false, Player);
	Params.AddIgnoredActor(Weapon);
	FHitResult Hit;
	const float TraceLen = AimMuzzleDist + 20.0f;
	const bool bWall = GetWorld()->SweepSingleByChannel(Hit, Clavicle, Clavicle + CamDir * TraceLen, FQuat::Identity, ECC_Visibility,
		FCollisionShape::MakeSphere(5.0f), Params);
	AllowedExtend = FReadyPoseMath::AllowedExtend(bWall ? Hit.Distance : -1.0f, ReadyMuzzleDist, AimMuzzleDist, 3.0f);
	DebugMuzzleWallDist = bWall ? Hit.Distance - MuzzleDist : -1.0f;

	// 디버그 값
	DebugReadyHandInShoulder = Mesh->GetSocketTransform(TEXT("upperarm_r")).InverseTransformPosition(Mesh->GetSocketLocation(TEXT("hand_r")));
	DebugMuzzlePitch = Muzzle.GetUnitAxis(EAxis::X).Rotation().Pitch;
	const FVector Head = Mesh->GetSocketLocation(TEXT("head"));
	DebugHandHeadDist = FMath::Min3(FVector::Dist(Head, Muzzle.GetLocation()), FVector::Dist(Head, Mesh->GetSocketLocation(TEXT("hand_r"))),
		FVector::Dist(Head, Mesh->GetSocketLocation(TEXT("hand_l"))));
}

bool UPlayerAnim::IsPoseApproximate() const
{
	if (!bAllowCheapPostProcess)
		return false;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	return !Mesh || Mesh->GetPredictedLODLevel() >= CheapPostProcessLOD;
}

bool UPlayerAnim::IsArmExtended() const
{
	if (ReadyAlpha <= 0.0f)
		return true;
	return FReadyPoseMath::IsExtended(ExtendAlpha, ExtendTarget);
}

// 양손 파지: 왼손(hand_l)의 오른손(hand_r) 기준 변환. 평소 권총 클립에서 잰 값 (za.LogGrip)
static const FTransform& GripLeftInRight()
{
	static const FTransform Grip(FQuat(0.2372, -0.8891, 0.3903, -0.0310).GetNormalized(), FVector(-0.17, 8.27, -4.60));
	return Grip;
}

static TAutoConsoleVariable<float> CVarReadyClavicleRef(TEXT("za.ReadyClavicleRef"), 1.0f,
	TEXT("엄폐 중 하이 레디일 때 쇄골을 기본 자세 쪽으로 돌리는 정도(0~1). 0이면 끈다"));

void FPlayerAnimProxy::ApplyReadyPose(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](const TCHAR* Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex UpperR = ToCompact(TEXT("upperarm_r")), LowerR = ToCompact(TEXT("lowerarm_r")), HandR = ToCompact(TEXT("hand_r"));
	const FCompactPoseBoneIndex UpperL = ToCompact(TEXT("upperarm_l")), LowerL = ToCompact(TEXT("lowerarm_l")), HandL = ToCompact(TEXT("hand_l"));
	const FCompactPoseBoneIndex Chest = ToCompact(TEXT("spine_05")), ClavL = ToCompact(TEXT("clavicle_l")), ClavR = ToCompact(TEXT("clavicle_r"));
	const FCompactPoseBoneIndex Spine3 = ToCompact(TEXT("spine_03")), Neck = ToCompact(TEXT("neck_01"));
	for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL, Chest, ClavL, ClavR, Spine3, Neck })
		if (I == INDEX_NONE)
			return;

	// 엄폐 중엔 쇄골을 기본 자세 쪽으로 돌린다. 한 손으로 총을 든 엄폐 클립을 좌우 반전하면 왼쪽 쇄골이 총 든 팔 자세(앞으로 나옴)를 받아
	// 왼팔 위쪽이 가슴 앞을 가로지르며 파고든다.
	const float ClavicleRef = !bReadyInCover ? 0.0f : FMath::Clamp(CVarReadyClavicleRef.GetValueOnAnyThread(), 0.0f, 1.0f) * ReadyAlpha * (1.0f - ExtendAlpha);
	if (ClavicleRef > 0.0f)
		for (const FCompactPoseBoneIndex I : { ClavL, ClavR })
			Output.Pose[I].SetRotation(FQuat::Slerp(Output.Pose[I].GetRotation(), Bones.GetRefPoseTransform(I).GetRotation(), ClavicleRef).GetNormalized());

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	const FTransform HandRNow = CS.GetComponentSpaceTransform(HandR);

	// 몸 기준 프레임: 가슴 위치, 어깨선으로 정한 정면(Yaw만)
	const FVector ShoulderLine = CS.GetComponentSpaceTransform(ClavR).GetLocation() - CS.GetComponentSpaceTransform(ClavL).GetLocation();
	const FVector Right = FVector(ShoulderLine.X, ShoulderLine.Y, 0.0).GetSafeNormal();
	const FVector Forward = FVector::CrossProduct(Right, FVector::UpVector);
	const FQuat YawOnly = FRotationMatrix::MakeFromXZ(Forward, FVector::UpVector).ToQuat();
	// 가슴 프레임: 위 = 척추(spine_03→neck_01), 오른쪽 = 어깨선. 숙이거나 기울면 같이 기운다.
	const FVector ChestUp = (CS.GetComponentSpaceTransform(Neck).GetLocation() - CS.GetComponentSpaceTransform(Spine3).GetLocation()).GetSafeNormal();
	const FVector ChestForward = FVector::CrossProduct(ShoulderLine.GetSafeNormal(), ChestUp).GetSafeNormal();
	const FQuat ChestRot = FRotationMatrix::MakeFromXZ(ChestForward, ChestUp).ToQuat();
	const float Follow = FMath::Clamp(CVarReadyFollowChest.GetValueOnAnyThread(), 0.0f, 1.0f);
	const FTransform BodyFrame(FQuat::Slerp(YawOnly, ChestRot, Follow), CS.GetComponentSpaceTransform(Chest).GetLocation());

	// 팔을 하이 레디 자세로 다 풀어 둔 뒤(IK), 원래 자세와 본 회전끼리 섞는다(W).
	// 손 목표만 섞으면 IK가 켜지고 꺼지는 순간 팔꿈치 방향이 바뀌어 팔이 튄다. 회전으로 섞으면 W=0에서 원래 자세와 똑같다.
	const FTransform Ready = FReadyPoseMath::ReadyHandTarget(BodyFrame, ReadyOffset, ReadyMuzzleRot, MuzzleInHand);
	const float W = ReadyAlpha * (1.0f - ExtendAlpha);
	const FTransform TargetR = Ready;
	// 왼손은 오른손 기준 양손 파지 위치에 둔다. 클립의 왼손을 그대로 따르면 한 손으로 드는 클립(엄폐 클립)에서 왼손이 총에서 떨어진다.
	const FTransform TargetL = GripLeftInRight() * TargetR;
	const FCompactPose Original(Output.Pose);

	auto SolveArm = [&](FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Lower, FCompactPoseBoneIndex Hand, const FTransform& Target, float Side, TArray<FBoneTransform>& Out)
	{
		FTransform U = CS.GetComponentSpaceTransform(Upper);
		FTransform L = CS.GetComponentSpaceTransform(Lower);
		FTransform H = CS.GetComponentSpaceTransform(Hand);
		const FVector Pole = U.GetLocation() + BodyFrame.TransformVectorNoScale(FVector(0.0, Side * ReadyPoleOut, -ReadyPoleDown));
		AnimationCore::SolveTwoBoneIK(U, L, H, Pole, Target.GetLocation(), false, 1.0, 1.0);
		H.SetRotation(Target.GetRotation());
		Out.Add(FBoneTransform(Upper, U));
		Out.Add(FBoneTransform(Lower, L));
		Out.Add(FBoneTransform(Hand, H));
	};
	TArray<FBoneTransform> Right3, Left3;
	SolveArm(UpperR, LowerR, HandR, TargetR, 1.0f, Right3);
	SolveArm(UpperL, LowerL, HandL, TargetL, -1.0f, Left3);
	CS.SafeSetCSBoneTransforms(Right3);
	CS.SafeSetCSBoneTransforms(Left3);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
	for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL })
	{
		FTransform& Bone = Output.Pose[I];
		Bone.SetRotation(FQuat::Slerp(Original[I].GetRotation(), Bone.GetRotation(), W).GetNormalized());
		Bone.SetTranslation(Original[I].GetTranslation());
	}
}

// 줌(정조준) 총 고정: 이동 클립이 손을 흔들어도 총이 화면에서 움직이지 않게, 총구를 카메라 기준 고정 자리
// (조준점 바로 아래)에 두고 두 팔을 IK로 맞춘다. 견착·지향 사격엔 걸지 않는다.
static TAutoConsoleVariable<int32> CVarADSLock(TEXT("za.ADSLock"), 1, TEXT("줌일 때 총을 조준점 아래 고정 자리에 둔다. 0이면 끈다"));
static TAutoConsoleVariable<float> CVarADSLockFwd(TEXT("za.ADSLockFwd"), 45.0f, TEXT("줌 총구 위치: 카메라에서 앞(cm)"));
static TAutoConsoleVariable<float> CVarADSLockDown(TEXT("za.ADSLockDown"), 7.0f, TEXT("줌 총구 위치: 조준선에서 아래(cm)"));
static TAutoConsoleVariable<float> CVarADSLockRight(TEXT("za.ADSLockRight"), 0.0f, TEXT("줌 총구 위치: 조준선에서 오른쪽(cm, 음수면 왼쪽)"));
static TAutoConsoleVariable<float> CVarADSLockReach(TEXT("za.ADSLockReach"), 0.95f, TEXT("줌 손 목표를 팔 길이의 이 비율 안으로 당긴다 (닿지 않으면 총이 위로 뜬다)"));
static TAutoConsoleVariable<float> CVarADSLockBlendTime(TEXT("za.ADSLockBlendTime"), 0.15f, TEXT("줌 총 고정을 켜고 끄는 시간(초)"));

void UPlayerAnim::UpdateADSLock(float DeltaSeconds)
{
	const AShooterCharacter* Player = Cast<AShooterCharacter>(Character);
	const UShooterWeaponComponent* WeaponComp = Player ? Player->GetWeaponComp() : nullptr;
	const AWeapon* Weapon = WeaponComp ? WeaponComp->GetCurrentWeapon() : nullptr;
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const APlayerCharacter* CameraOwner = Cast<APlayerCharacter>(Character);
	const UCameraComponent* Camera = CameraOwner ? CameraOwner->GetCamera() : nullptr;
	const int32 HandIndex = Mesh ? Mesh->GetBoneIndex(TEXT("hand_r")) : INDEX_NONE;
	// 장전·무기 교체는 손이 따로 움직여야 하므로 풀어 둔다
	const bool bWant = CVarADSLock.GetValueOnGameThread() != 0 && Weapon && Camera && HandIndex != INDEX_NONE
		&& WeaponComp->GetAimState() == EAimState::ADS && !WeaponComp->IsSwitching() && !WeaponComp->IsReloading();
	ADSLockAlpha = FMath::FInterpConstantTo(ADSLockAlpha, bWant ? 1.0f : 0.0f, DeltaSeconds,
		1.0f / FMath::Max(0.01f, CVarADSLockBlendTime.GetValueOnGameThread()));
	if (!bWant)
	{
		if (ADSLockAlpha < 0.01f)
			ADSLockAlpha = 0.0f;
		// 풀리는 동안엔 마지막 목표를 그대로 쓴다 (컴포넌트 공간이라 몸을 따라간다)
		bADSLockValid = bADSLockValid && ADSLockAlpha > 0.0f;
		return;
	}

	// 카메라 프레임: 위치는 카메라, 방향은 조종 회전(스프링 암이 이번 프레임 회전을 아직 못 받았어도 화면과 같은 방향)
	const FQuat ViewQuat = Player->GetControlRotation().Quaternion();
	const FVector ViewDir = ViewQuat.GetForwardVector();
	const FVector ViewUp = ViewQuat.GetUpVector();
	const FVector ViewRight = ViewQuat.GetRightVector();
	const FVector MuzzleLoc = Camera->GetComponentLocation() + ViewDir * CVarADSLockFwd.GetValueOnGameThread()
		- ViewUp * CVarADSLockDown.GetValueOnGameThread() + ViewRight * CVarADSLockRight.GetValueOnGameThread();

	const FTransform Muzzle = Weapon->GetMuzzleTransform();
	const FTransform HandWorld = Mesh->GetBoneTransform(HandIndex);
	FTransform MuzzleInHandNow = Muzzle.GetRelativeTransform(HandWorld);
	MuzzleInHandNow.SetScale3D(FVector::OneVector);
	// 총의 어느 축이 '위'인지는 켜질 때 한 번 정한다 (총구 X축이 총열, 세계 위에 가장 가까운 축이 총 위)
	if (!bADSLockValid)
	{
		const FVector UpLocal = Muzzle.GetRotation().UnrotateVector(FVector::UpVector);
		const FVector A(0.0, FMath::Abs(UpLocal.Y), FMath::Abs(UpLocal.Z));
		ADSMuzzleUpLocal = A.Y > A.Z ? FVector(0.0, FMath::Sign(UpLocal.Y), 0.0) : FVector(0.0, 0.0, FMath::Sign(UpLocal.Z));
	}
	// 총열 = 카메라 정면, 총 위 = 카메라 위
	const FQuat ViewFrame = FRotationMatrix::MakeFromXZ(ViewDir, ViewUp).ToQuat();
	const FQuat UpFix = FRotationMatrix::MakeFromXZ(FVector::XAxisVector, ADSMuzzleUpLocal).ToQuat();
	const FTransform MuzzleTarget((ViewFrame * UpFix.Inverse()).GetNormalized(), MuzzleLoc);
	FTransform HandTarget = MuzzleInHandNow.Inverse() * MuzzleTarget;
	// 팔이 닿지 않으면(하늘을 볼 때 손이 머리 위로 가야 함) 총을 시선 방향 그대로 카메라 쪽으로 당긴다.
	// 손이 못 미치면 총이 목표보다 아래·뒤에 남아 화면 위쪽으로 올라와 조준점을 가린다.
	const int32 ShoulderIndex = Mesh->GetBoneIndex(TEXT("upperarm_r"));
	const int32 LowerIndex = Mesh->GetBoneIndex(TEXT("lowerarm_r"));
	if (ShoulderIndex != INDEX_NONE && LowerIndex != INDEX_NONE && Mesh->GetSkinnedAsset())
	{
		const TArray<FTransform>& RefPose = Mesh->GetSkinnedAsset()->GetRefSkeleton().GetRefBonePose();
		const float Reach = (RefPose[LowerIndex].GetTranslation().Size() + RefPose[HandIndex].GetTranslation().Size())
			* CVarADSLockReach.GetValueOnGameThread();
		const FVector V = HandTarget.GetLocation() - Mesh->GetBoneLocation(TEXT("upperarm_r"));
		if (V.SizeSquared() > FMath::Square(Reach))
		{
			const float VD = FVector::DotProduct(V, ViewDir);
			const float Disc = VD * VD - V.SizeSquared() + Reach * Reach;
			const float Pull = FMath::Max(0.0f, Disc >= 0.0f ? VD - FMath::Sqrt(Disc) : VD);
			HandTarget.AddToTranslation(-ViewDir * Pull);
		}
	}
	ADSHandTargetCS = HandTarget.GetRelativeTransform(Mesh->GetComponentTransform());
	ADSForwardCS = Mesh->GetComponentQuat().UnrotateVector(FRotator(0.0f, Player->GetControlRotation().Yaw, 0.0f).Vector()).GetSafeNormal2D();
	ADSHandTargetCS.SetScale3D(FVector::OneVector);
	bADSLockValid = true;
}

void FPlayerAnimProxy::ApplyADSLock(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](const TCHAR* Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex UpperR = ToCompact(TEXT("upperarm_r")), LowerR = ToCompact(TEXT("lowerarm_r")), HandR = ToCompact(TEXT("hand_r"));
	const FCompactPoseBoneIndex UpperL = ToCompact(TEXT("upperarm_l")), LowerL = ToCompact(TEXT("lowerarm_l")), HandL = ToCompact(TEXT("hand_l"));
	for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL })
		if (I == INDEX_NONE)
			return;

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	// 걸음 흔들림: 클립의 손 위치에서 느린 움직임(평균)을 빼고 빠른 흔들림만 비율만큼 더한다.
	// 총이 화면에 완전히 붙어 있으면 몸만 움직이고 손은 미끄러지는 것처럼 보인다.
	// 몸(루트 본) 기준으로 잰다. 컴포넌트 기준이면 몸이 캡슐에서 밀려나는 움직임까지 흔들림으로 들어간다.
	const FVector HandAnim = CS.GetComponentSpaceTransform(HandR).GetLocation() - CS.GetComponentSpaceTransform(FCompactPoseBoneIndex(0)).GetLocation();
	if (!bADSSwayValid)
	{
		ADSSwaySmoothed = HandAnim;
		bADSSwayValid = true;
	}
	ADSSwaySmoothed = FMath::Lerp(ADSSwaySmoothed, HandAnim, 1.0f - FMath::Exp(-GetDeltaSeconds() / ADSSwaySmoothTime));
	const FVector Sway = (HandAnim - ADSSwaySmoothed).GetClampedToMaxSize(ADSSwayMax) * (ADSSwayWeight * ADSSwaySpeedScale);
	FTransform TargetR = ADSHandTargetCS;
	TargetR.AddToTranslation(Sway);
	const FTransform TargetL = GripLeftInRight() * TargetR;
	// 팔꿈치 방향: 카메라 정면 기준 바깥(주로)·아래. 어깨→손 방향으로 정면을 잡으면 아래를 볼 때 손이 어깨 바로 아래라
	// 정면이 매 프레임 뒤집혀 팔꿈치가 휙휙 돈다. 바깥을 크게 두면 팔이 아래로 뻗어도 방향이 정해진다.
	const FVector Right = FVector::CrossProduct(FVector::UpVector, ADSForwardCS.IsNearlyZero() ? FVector::YAxisVector : ADSForwardCS);
	const FCompactPose Original(Output.Pose);

	auto SolveArm = [&](FCompactPoseBoneIndex Upper, FCompactPoseBoneIndex Lower, FCompactPoseBoneIndex Hand, const FTransform& Target, float Side, TArray<FBoneTransform>& Out)
	{
		FTransform U = CS.GetComponentSpaceTransform(Upper);
		FTransform L = CS.GetComponentSpaceTransform(Lower);
		FTransform H = CS.GetComponentSpaceTransform(Hand);
		const FVector Pole = U.GetLocation() + Right * (Side * ADSPoleOut) - FVector::UpVector * ADSPoleDown;
		AnimationCore::SolveTwoBoneIK(U, L, H, Pole, Target.GetLocation(), false, 1.0, 1.0);
		H.SetRotation(Target.GetRotation());
		Out.Add(FBoneTransform(Upper, U));
		Out.Add(FBoneTransform(Lower, L));
		Out.Add(FBoneTransform(Hand, H));
	};
	TArray<FBoneTransform> Right3, Left3;
	SolveArm(UpperR, LowerR, HandR, TargetR, 1.0f, Right3);
	SolveArm(UpperL, LowerL, HandL, TargetL, -1.0f, Left3);
	CS.SafeSetCSBoneTransforms(Right3);
	CS.SafeSetCSBoneTransforms(Left3);
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
	// 켜고 끌 때는 본 회전끼리 섞는다 (손 목표를 섞으면 팔꿈치 방향이 바뀌며 팔이 튄다)
	if (ADSLockAlpha < 1.0f)
		for (const FCompactPoseBoneIndex I : { UpperR, LowerR, HandR, UpperL, LowerL, HandL })
		{
			FTransform& Bone = Output.Pose[I];
			Bone.SetRotation(FQuat::Slerp(Original[I].GetRotation(), Bone.GetRotation(), ADSLockAlpha).GetNormalized());
			Bone.SetTranslation(Original[I].GetTranslation());
		}
}

// 낮은 엄폐: 골반이 목표 높이보다 높으면 내리고, 두 다리를 IK로 풀어 발은 원래 자리에 둔다.
// 엄폐 이동 클립은 대기 클립보다 골반이 13cm 높아(53 → 65~68cm) 걷기 시작하면 몸이 올라온다.
void FPlayerAnimProxy::ApplyCoverPelvisDrop(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](const TCHAR* Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex Pelvis = ToCompact(TEXT("pelvis"));
	const FCompactPoseBoneIndex Legs[2][3] = {
		{ ToCompact(TEXT("thigh_l")), ToCompact(TEXT("calf_l")), ToCompact(TEXT("foot_l")) },
		{ ToCompact(TEXT("thigh_r")), ToCompact(TEXT("calf_r")), ToCompact(TEXT("foot_r")) } };
	if (Pelvis == INDEX_NONE)
		return;
	for (const auto& Leg : Legs)
		for (const FCompactPoseBoneIndex I : Leg)
			if (I == INDEX_NONE)
				return;

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	FTransform PelvisCS = CS.GetComponentSpaceTransform(Pelvis);
	const float Drop = FCoverMath::LowCoverPelvisDrop(PelvisCS.GetLocation().Z, CoverPelvisTarget, CoverPelvisStrength) * CoverPelvisAlpha;
	if (Drop < 0.01f)
		return;

	// 내리기 전 무릎·발 위치를 기억한다
	FTransform KneeBefore[2], FootBefore[2];
	for (int32 S = 0; S < 2; ++S)
	{
		KneeBefore[S] = CS.GetComponentSpaceTransform(Legs[S][1]);
		FootBefore[S] = CS.GetComponentSpaceTransform(Legs[S][2]);
	}

	PelvisCS.AddToTranslation(FVector(0.0, 0.0, -Drop));
	TArray<FBoneTransform> PelvisOut;
	PelvisOut.Emplace(Pelvis, PelvisCS);
	CS.SafeSetCSBoneTransforms(PelvisOut);

	for (int32 S = 0; S < 2; ++S)
	{
		FTransform U = CS.GetComponentSpaceTransform(Legs[S][0]);
		FTransform L = CS.GetComponentSpaceTransform(Legs[S][1]);
		FTransform H = CS.GetComponentSpaceTransform(Legs[S][2]);
		// 무릎은 원래 무릎이 있던 쪽(앞)으로 더 굽힌다
		AnimationCore::SolveTwoBoneIK(U, L, H, KneeBefore[S].GetLocation(), FootBefore[S].GetLocation(), false, 1.0, 1.0);
		H.SetRotation(FootBefore[S].GetRotation());
		TArray<FBoneTransform> LegOut;
		LegOut.Emplace(Legs[S][0], U);
		LegOut.Emplace(Legs[S][1], L);
		LegOut.Emplace(Legs[S][2], H);
		CS.SafeSetCSBoneTransforms(LegOut);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
}

// ---------- 발 IK (계단·턱) ----------
// 캡슐은 계단을 한 번에 올라서지만 애니메이션 발은 평평한 바닥 기준이라 발이 계단을 뚫는다.
// 발마다 바로 아래 바닥을 재서 캡슐이 선 바닥과의 높이 차만큼 발을 올리거나 내리고, 낮은 발이 닿게 골반을 내린다.
static TAutoConsoleVariable<int32> CVarFootIK(TEXT("za.FootIK"), 1, TEXT("1이면 계단·턱에서 발을 바닥 높이에 맞춘다"));
static TAutoConsoleVariable<float> CVarFootIKMax(TEXT("za.FootIKMax"), 45.0f, TEXT("발 IK로 옮기는 최대 높이(cm)"));
static TAutoConsoleVariable<float> CVarFootIKSpeed(TEXT("za.FootIKSpeed"), 15.0f, TEXT("발 IK 높이를 따라가는 속도(보간)"));
static TAutoConsoleVariable<int32> CVarFootIKDebug(TEXT("za.FootIKDebug"), 0, TEXT("1이면 발 IK 바닥 검사를 그린다"));

void UPlayerAnim::UpdateFootIK(float DeltaSeconds)
{
	const ACharacter* Char = Cast<ACharacter>(TryGetPawnOwner());
	const USkeletalMeshComponent* Mesh = GetSkelMeshComponent();
	const UCharacterMovementComponent* Move = Char ? Char->GetCharacterMovement() : nullptr;
	float Target[2] = { 0.0f, 0.0f };
	if (CVarFootIK.GetValueOnGameThread() != 0 && Char && Mesh && Move && Move->IsMovingOnGround() && Move->CurrentFloor.bBlockingHit && GetWorld())
	{
		const float MaxOff = FMath::Max(CVarFootIKMax.GetValueOnGameThread(), 0.0f);
		const UCapsuleComponent* Capsule = Char->GetCapsuleComponent();
		// 캡슐이 실제로 딛고 있는 바닥 높이 (캡슐은 바닥에서 조금 떠 있다)
		const float GroundZ = Char->GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight() - Move->CurrentFloor.GetDistanceToFloor();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(FootIK), false, Char);
		TArray<AActor*> Attached;
		Char->GetAttachedActors(Attached, true, true);
		Params.AddIgnoredActors(Attached);
		static const FName Feet[2] = { TEXT("foot_l"), TEXT("foot_r") };
		for (int32 S = 0; S < 2; ++S)
		{
			const FVector Foot = Mesh->GetSocketLocation(Feet[S]);
			const FVector Start(Foot.X, Foot.Y, GroundZ + MaxOff);
			const FVector End(Foot.X, Foot.Y, GroundZ - MaxOff);
			FHitResult Hit;
			if (GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z > 0.6f)
				Target[S] = FMath::Clamp(Hit.ImpactPoint.Z - GroundZ, -MaxOff, MaxOff);
			if (CVarFootIKDebug.GetValueOnGameThread() != 0)
				DrawDebugLine(GetWorld(), Start, Hit.bBlockingHit ? Hit.ImpactPoint : End, Hit.bBlockingHit ? FColor::Green : FColor::Red, false, 0.0f, 0, 1.0f);
		}
	}
	const float IKSpeed = CVarFootIKSpeed.GetValueOnGameThread();
	for (int32 S = 0; S < 2; ++S)
		FootIKOffset[S] = FMath::FInterpTo(FootIKOffset[S], Target[S], DeltaSeconds, IKSpeed);
	FootIKPelvis = FMath::FInterpTo(FootIKPelvis, FMath::Min(0.0f, FMath::Min(Target[0], Target[1])), DeltaSeconds, IKSpeed);
}

void FPlayerAnimProxy::ApplyFootIK(FPoseContext& Output)
{
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	const FReferenceSkeleton& RefSkel = Bones.GetReferenceSkeleton();
	const auto ToCompact = [&](const TCHAR* Name)
	{
		const int32 MeshIndex = RefSkel.FindBoneIndex(Name);
		return MeshIndex == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE) : Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshIndex));
	};
	const FCompactPoseBoneIndex Pelvis = ToCompact(TEXT("pelvis"));
	const FCompactPoseBoneIndex Legs[2][3] = {
		{ ToCompact(TEXT("thigh_l")), ToCompact(TEXT("calf_l")), ToCompact(TEXT("foot_l")) },
		{ ToCompact(TEXT("thigh_r")), ToCompact(TEXT("calf_r")), ToCompact(TEXT("foot_r")) } };
	if (Pelvis == INDEX_NONE)
		return;
	for (const auto& Leg : Legs)
		for (const FCompactPoseBoneIndex I : Leg)
			if (I == INDEX_NONE)
				return;

	FCSPose<FCompactPose> CS;
	CS.InitPose(Output.Pose);
	FTransform ThighBefore[2], KneeBefore[2], FootBefore[2];
	float Offset[2];
	for (int32 S = 0; S < 2; ++S)
	{
		ThighBefore[S] = CS.GetComponentSpaceTransform(Legs[S][0]);
		KneeBefore[S] = CS.GetComponentSpaceTransform(Legs[S][1]);
		FootBefore[S] = CS.GetComponentSpaceTransform(Legs[S][2]);
		// 애니메이션이 이미 발을 든 만큼은 빼고 모자란 만큼만 올린다. 걸음 중 든 발에 계단 높이를 통째로 더하면
		// 발이 과하게 솟고 무릎이 이상하게 꺾였다. 내리는 쪽은 디딘 발(들리지 않은 발)에만 준다.
		const FTransform RestFoot = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkel, RefSkel.FindBoneIndex(S == 0 ? TEXT("foot_l") : TEXT("foot_r")));
		const float Lift = FMath::Max(0.0f, static_cast<float>(FootBefore[S].GetLocation().Z - RestFoot.GetLocation().Z));
		Offset[S] = FootIKOffset[S] > 0.0f ? FMath::Max(0.0f, FootIKOffset[S] - Lift)
			: FootIKOffset[S] * (1.0f - FMath::Clamp(Lift / 15.0f, 0.0f, 1.0f));
	}
	if (FootIKPelvis < -0.01f)
	{
		FTransform PelvisCS = CS.GetComponentSpaceTransform(Pelvis);
		PelvisCS.AddToTranslation(FVector(0.0, 0.0, FootIKPelvis));
		TArray<FBoneTransform> PelvisOut;
		PelvisOut.Emplace(Pelvis, PelvisCS);
		CS.SafeSetCSBoneTransforms(PelvisOut);
	}
	for (int32 S = 0; S < 2; ++S)
	{
		FTransform U = CS.GetComponentSpaceTransform(Legs[S][0]);
		FTransform L = CS.GetComponentSpaceTransform(Legs[S][1]);
		FTransform H = CS.GetComponentSpaceTransform(Legs[S][2]);
		// 골반을 내린 만큼 발도 같이 내려갔으므로, 원래 발 위치 + 발 높이 차가 목표다
		const FVector FootTarget = FootBefore[S].GetLocation() + FVector(0.0, 0.0, Offset[S]);
		// 무릎 굽는 방향: 원래 무릎이 엉덩이-발 선에서 벗어난 쪽(앞)으로 멀리 둔 점. 무릎 자리 자체를 힌트로 쓰면
		// 다리가 거의 펴졌을 때 방향이 흔들려 옆으로 꺾였다
		const FVector Hip = ThighBefore[S].GetLocation(), Knee = KneeBefore[S].GetLocation(), Ankle = FootBefore[S].GetLocation();
		const FVector Line = (Ankle - Hip).GetSafeNormal();
		FVector Bend = (Knee - Hip) - Line * FVector::DotProduct(Knee - Hip, Line);
		if (Bend.SizeSquared() < 1.0)
			Bend = FVector(0.0, 1.0, 0.0);	// 다리가 다 펴져 있으면 몸 앞쪽(마네킹 컴포넌트 공간 +Y)으로
		const FVector KneeHint = Knee + Bend.GetSafeNormal() * 50.0 + FVector(0.0, 0.0, FootIKPelvis);
		AnimationCore::SolveTwoBoneIK(U, L, H, KneeHint, FootTarget, false, 1.0, 1.0);
		H.SetRotation(FootBefore[S].GetRotation());
		TArray<FBoneTransform> LegOut;
		LegOut.Emplace(Legs[S][0], U);
		LegOut.Emplace(Legs[S][1], L);
		LegOut.Emplace(Legs[S][2], H);
		CS.SafeSetCSBoneTransforms(LegOut);
	}
	FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(CS), Output.Pose);
}
