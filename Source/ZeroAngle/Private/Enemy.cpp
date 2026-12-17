// Fill out your copyright notice in the Description page of Project Settings.

#include "Enemy.h"

#include "AIController.h"
#include "ShooterAIController.h"
#include "EnemyAIUtils.h"
#include "EnemyAwarenessComponent.h"
#include "EnemyCombatPositionComponent.h"
#include "EnemyHealthComponent.h"
#include "EnemyNavigatorComponent.h"
#include "EnemyPerceptionComponent.h"
#include "EnemyStaggerComponent.h"
#include "EnemyWeaponComponent.h"
#include "PatrolRouteComponent.h"
#include "ShooterAIDriver.h"
#include "EnemyCoverFinderComponent.h"
#include "PlayerCoverComponent.h"
#include "PlayerMoveComponent.h"
#include "PlayerWeaponComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "HitscanLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PlayerAnim.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

// 먼·화면 밖 적 애니메이션 줄이기. 바꾸면 지금 있는 적 모두에 바로 적용 (끄고 켜서 비교용)
static int32 GEnemyAnimLOD = 1;
static void OnEnemyAnimLODChanged(IConsoleVariable*)
{
	if (!GEngine)
		return;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		UWorld* World = Context.World();
		if (!World || !World->IsGameWorld())
			continue;
		for (TActorIterator<AEnemy> It(World); It; ++It)
			It->ApplyAnimLOD(GEnemyAnimLOD != 0);
	}
}
static FAutoConsoleVariableRef CVarEnemyAnimLOD(
	TEXT("za.EnemyAnimLOD"), GEnemyAnimLOD,
	TEXT("1: 먼 적은 애니메이션 갱신 프레임을 건너뛰고 화면 밖이면 뼈 계산을 안 하며 LOD가 높으면 후처리를 건너뜀. 0: 매 프레임 전부"),
	FConsoleVariableDelegate::CreateStatic(&OnEnemyAnimLODChanged));

// 적은 카메라를 쓰지 않는다 (조준 시점은 GetAimView의 머리 위치): 카메라 붐·카메라·조준 카메라 연출을 만들지 않는다
AEnemy::AEnemy(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer
		.DoNotCreateDefaultSubobject(TEXT("SpringArm"))
		.DoNotCreateDefaultSubobject(TEXT("Camera"))
		.DoNotCreateDefaultSubobject(TEXT("AimCameraComp")))
{
	PrimaryActorTick.bCanEverTick = false;

	Tags.Add(EnemyAI::EnemyTag);

	AutoPossessPlayer = EAutoReceiveInput::Disabled;
	AIControllerClass = AShooterAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// 몸 회전·속도는 플레이어와 같은 이동 컴포넌트(PlayerMoveComponent)가 정한다
	GetCharacterMovement()->bUseRVOAvoidance = true;

	// 이름 "EnemyFSM" 유지 (기존 코드 호환)
	FSM = CreateDefaultSubobject<UEnemyFSM>(TEXT("EnemyFSM"));
	Perception = CreateDefaultSubobject<UEnemyPerceptionComponent>(TEXT("Perception"));
	Awareness = CreateDefaultSubobject<UEnemyAwarenessComponent>(TEXT("Awareness"));
	Navigator = CreateDefaultSubobject<UEnemyNavigatorComponent>(TEXT("Navigator"));
	PatrolRoute = CreateDefaultSubobject<UPatrolRouteComponent>(TEXT("PatrolRoute"));
	Health = CreateDefaultSubobject<UEnemyHealthComponent>(TEXT("Health"));
	Stagger = CreateDefaultSubobject<UEnemyStaggerComponent>(TEXT("Stagger"));
	Weapon = CreateDefaultSubobject<UEnemyWeaponComponent>(TEXT("Weapon"));
	CombatPosition = CreateDefaultSubobject<UEnemyCombatPositionComponent>(TEXT("CombatPosition"));
	Driver = CreateDefaultSubobject<UShooterAIDriver>(TEXT("Driver"));
	CoverFinder = CreateDefaultSubobject<UEnemyCoverFinderComponent>(TEXT("CoverFinder"));

	// 머리 판정 구 (EnemyDummy와 같은 크기·위치). 총알 채널만 막아 시야·엄폐 트레이스에는 영향이 없다
	HeadHitbox = CreateDefaultSubobject<USphereComponent>(TEXT("HeadHitbox"));
	HeadHitbox->SetupAttachment(GetMesh(), TEXT("head"));
	HeadHitbox->SetRelativeLocation(FVector(8.f, 0.f, 0.f));
	HeadHitbox->SetSphereRadius(11.f);
	HeadHitbox->ComponentTags.Add(TEXT("Head"));
	HeadHitbox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	HeadHitbox->SetCollisionResponseToAllChannels(ECR_Ignore);
	HeadHitbox->SetCollisionResponseToChannel(ECC_Bullet, ECR_Block);
	HeadHitbox->SetGenerateOverlapEvents(false);
	HeadHitbox->SetCanEverAffectNavigation(false);

	// 애니메이션 갱신 빈도 파라미터는 등록 전에 만들어지며 이 콜백으로 구간을 정한다. 켜고 끄기는 ApplyAnimLOD
	GetMesh()->bEnableUpdateRateOptimizations = true;
	GetMesh()->OnAnimUpdateRateParamsCreated.BindUObject(this, &AEnemy::OnAnimUpdateRateParamsCreated);

	static ConstructorHelpers::FObjectFinder<UPhysicsAsset> RagdollFinder(
		TEXT("/Game/Fab/UEFN_Mannequin/Model/SKM_UEFN_Mannequin_PhysicsAsset.SKM_UEFN_Mannequin_PhysicsAsset"));
	if (RagdollFinder.Succeeded())
		RagdollPhysicsAsset = RagdollFinder.Object;
}

void AEnemy::BeginPlay()
{
	Super::BeginPlay();
	ApplyAnimLOD(GEnemyAnimLOD != 0);
}

void AEnemy::OnAnimUpdateRateParamsCreated(FAnimUpdateRateParameters* Params)
{
	if (!Params)
		return;
	// 화면 크기 > Full: 매 프레임, > Half: 1프레임 건너뜀, 그 아래: 3프레임 건너뜀 (같은 값을 두 번 넣어 2를 건너뛴다)
	Params->bShouldUseLodMap = false;
	Params->BaseVisibleDistanceFactorThesholds = { AnimFullRateScreenSize, AnimHalfRateScreenSize, AnimHalfRateScreenSize };
	Params->BaseNonRenderedUpdateRate = 4;
	// 건너뛴 프레임은 앞뒤 자세를 보간해 끊겨 보이지 않게 한다
	Params->bInterpolateSkippedFrames = true;
	Params->MaxEvalRateForInterpolation = 4;
}

void AEnemy::ApplyAnimLOD(bool bOn)
{
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body)
		return;
	// 화면 밖이어도 뼈 계산은 멈추지 않는다 (갱신 빈도만 BaseNonRenderedUpdateRate로 줄인다):
	// 무기의 사격 판단이 애님 값(조준·팔 뻗기)을, 시야·조준이 머리 뼈 위치를 읽기 때문 — 카메라 뒤 적도 내밀어 보고 쏴야 한다
	Body->bEnableUpdateRateOptimizations = bOn;
	if (UPlayerAnim* Anim = Cast<UPlayerAnim>(Body->GetAnimInstance()))
		Anim->bAllowCheapPostProcess = bOn;
}

void AEnemy::GetAimView(FVector& OutLoc, FVector& OutDir) const
{
	OutLoc = GetMesh() ? GetMesh()->GetSocketLocation(TEXT("head")) : GetPawnViewLocation();
	OutDir = GetControlRotation().Vector();
}

void AEnemy::OnDied()
{
	if (Driver)
	{
		Driver->StopMove();
		Driver->ClearAimLocation();
		Driver->LeaveCover();	// 전환 클립 중이면 멈춘다
		Driver->SetComponentTickEnabled(false);
	}
	if (CoverFinder)
		CoverFinder->Release();
	if (UPlayerCoverComponent* Cover = GetCoverComp())
	{
		Cover->LeaveCover();
		Cover->SetComponentTickEnabled(false);
	}
	if (UPlayerWeaponComponent* Gun = GetWeaponComp())
	{
		Gun->StopFire();
		Gun->CancelReload(0.f);	// 엄폐를 풀며 다시 시작된 장전도 여기서 멈춘다
		Gun->SetAimState(EAimState::None);
		Gun->SetComponentTickEnabled(false);
	}
	if (UPlayerMoveComponent* Move = GetMoveComp())
		Move->SetComponentTickEnabled(false);
	GetCharacterMovement()->StopMovementImmediately();
	GetCharacterMovement()->DisableMovement();

	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (HeadHitbox)
		HeadHitbox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		if (!Body->GetPhysicsAsset() && RagdollPhysicsAsset)
			Body->SetPhysicsAsset(RagdollPhysicsAsset, true);
		if (!Body->GetPhysicsAsset())
			UE_LOG(LogTemp, Warning, TEXT("[Enemy] %s: 물리 에셋이 없어 래그돌을 못 한다"), *GetName());
		Body->SetCollisionProfileName(TEXT("Ragdoll"));
		Body->SetAllBodiesSimulatePhysics(true);
		Body->SetSimulatePhysics(true);
		Body->WakeAllRigidBodies();
		Body->bBlendPhysics = true;
	}
}

float AEnemy::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent,
                         AController* EventInstigator, AActor* DamageCauser)
{
	AActor* Attacker = (EventInstigator && EventInstigator->GetPawn()) ? EventInstigator->GetPawn() : DamageCauser;

	// 아군 오사 무시
	if (EnemyAI::IsEnemyAI(Attacker))
		return 0.f;

	const float Actual = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	if (Actual <= 0.f || !Health || Health->IsDead())
		return Actual;

	const float Applied = Health->ApplyDamage(Actual, Attacker);

#if ENABLE_DRAW_DEBUG
	// 맞은 부위·피해 표시 (EnemyDummy와 같은 화면 글자). 배율은 무기 쪽에서 부위(머리 판정 구·본 이름)로 이미 적용됐다
	if (GEngine && EnemyAI::IsDebugEnabled() && Applied > 0.f)
	{
		FName Bone = NAME_None;
		if (DamageEvent.IsOfType(FPointDamageEvent::ClassID))
		{
			const FPointDamageEvent& Point = static_cast<const FPointDamageEvent&>(DamageEvent);
			Bone = Point.HitInfo.GetComponent() == HeadHitbox ? FName(TEXT("head")) : Point.HitInfo.BoneName;
		}
		const bool bHead = Bone.ToString().StartsWith(TEXT("head"), ESearchCase::IgnoreCase);
		const TCHAR* KindText = Health->IsDead() ? TEXT("Kill") : (bHead ? TEXT("Head") : TEXT("Body"));
		GEngine->AddOnScreenDebugMessage(8, 1.5f, Health->IsDead() ? FColor::Red : (bHead ? FColor::Yellow : FColor::White),
			FString::Printf(TEXT("%s  -%.0f  HP %.0f  (%s)"), KindText, Applied, Health->GetHealthRatio() * Health->MaxHealth, *Bone.ToString()));
	}
#endif

	if (Stagger && !Health->IsDead())
		Stagger->ApplyHit(Stagger->ResolveStoppingPower(DamageEvent.DamageTypeClass));

	return Actual;
}