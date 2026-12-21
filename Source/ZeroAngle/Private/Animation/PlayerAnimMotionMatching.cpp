// Fill out your copyright notice in the Description page of Project Settings.
// 모션 매칭 노드 갱신(조준 돌기·정지 검색 조절), 로코모션 로그·디버그

#include "Animation/PlayerAnim.h"
#include "PlayerAnimShared.h"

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
namespace
{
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
TAutoConsoleVariable<float> CVarAimTurnLatchYawRate(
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
TAutoConsoleVariable<float> CVarAimTurnMaxFutureYaw(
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
TAutoConsoleVariable<float> CVarMaxRotationError(
	TEXT("za.MaxRotationError"),
	70.0f,
	TEXT("보이는 몸이 캡슐보다 늦을 수 있는 최대 각도(도). ABP의 Offset Root Bone 값과 같아야 한다."));
TAutoConsoleVariable<float> CVarAimMoveMaxRotationError(
	TEXT("za.AimMoveMaxRotationError"),
	30.0f,
	TEXT("조준 이동 중 몸 지연 최대 각도(도). 몸이 크게 늦으면 이동 방향이 보이는 몸 기준으로 대각선이 되어 정지 클립이 맞지 않아 다리가 튄다. ")
	TEXT("AimTurnStartYaw(25)보다 커야 멈춘 뒤 남은 지연을 제자리 돌기가 메운다(같으면 몸이 비틀린 채 남는다)."));
TAutoConsoleVariable<float> CVarAimMoveRotationErrorRate(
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
TAutoConsoleVariable<float> CVarHipAimBlendRate(
	TEXT("za.HipAimBlendRate"),
	5.0f,
	TEXT("지향 사격 자세를 잡을 때 상체 조준 보정이 켜지는 속도(1/초, 일정 속도)."));
TAutoConsoleVariable<float> CVarAimBlendTime(
	TEXT("za.AimBlendTime"),
	0.2f,
	TEXT("견착 상체 보정·상체 고정이 켜지고 꺼지는 시간(초). 천천히 시작해 천천히 멈춘다(SmoothStep)."));
TAutoConsoleVariable<float> CVarHipAimTurnSpeed(
	TEXT("za.HipAimTurnSpeed"),
	600.0f,
	TEXT("지향 사격 때 상체(총)가 카메라 방향으로 도는 최대 속도(도/초). 작을수록 천천히 돌고 첫 발이 늦게 나간다."));
TAutoConsoleVariable<float> CVarAimStopAlignRate(
	TEXT("za.AimStopAlignRate"),
	150.0f,
	TEXT("조준 중 멈추는 걸음 동안 몸을 카메라 방향으로 돌리는 속도(도/초). 0이면 돌리지 않고 멈춘 뒤 돌기 클립이 메운다."));
TAutoConsoleVariable<float> CVarFootPlantApart(
	TEXT("za.FootPlantApart"),
	4.0f,
	TEXT("두 발 높이 차가 이 값(cm)보다 커지면 한 발이 들린 것으로 본다."));
TAutoConsoleVariable<float> CVarFootPlantTogether(
	TEXT("za.FootPlantTogether"),
	2.0f,
	TEXT("들린 발이 내려와 두 발 높이 차가 이 값(cm)보다 작아지면 발이 땅에 닿은 것으로 본다."));
TAutoConsoleVariable<float> CVarAimStopSettleTime(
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
