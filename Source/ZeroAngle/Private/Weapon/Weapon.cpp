#include "Weapon/Weapon.h"

#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimSequence.h"
#include "Weapon/WeaponData.h"
#include "TimerManager.h"
#include "Engine/World.h"

AWeapon::AWeapon()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	SetRootComponent(Mesh);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded())
	{
		Mesh->SetStaticMesh(Cube.Object);
		Mesh->SetRelativeScale3D(FVector(0.5f, 0.08f, 0.18f));
	}

	SkelMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("SkelMesh"));
	SkelMesh->SetupAttachment(Mesh);
	SkelMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkelMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

	Slide = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Slide"));
	Slide->SetupAttachment(Mesh);
	Slide->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Magazine = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Magazine"));
	Magazine->SetupAttachment(Mesh);
	Magazine->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	TopRound = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TopRound"));
	TopRound->SetupAttachment(Magazine);
	TopRound->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Muzzle = CreateDefaultSubobject<USceneComponent>(TEXT("Muzzle"));
	Muzzle->SetupAttachment(Mesh);
	Muzzle->SetRelativeLocation(FVector(60.f, 0.f, 0.f));

	Sight = CreateDefaultSubobject<USceneComponent>(TEXT("Sight"));
	Sight->SetupAttachment(Mesh);
	Sight->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
}

FTransform AWeapon::GetMuzzleTransform() const
{
	return Muzzle->GetComponentTransform();
}

FTransform AWeapon::GetSightTransform() const
{
	return Sight->GetComponentTransform();
}

void AWeapon::BeginPlay()
{
	Super::BeginPlay();
	MagazineSeatLocation = Magazine->GetRelativeLocation();
	SlideForwardLocation = Slide->GetRelativeLocation();
	// 탄수는 스폰한 쪽이 정한 뒤 RefreshAmmoVisuals()를 호출한다.
}

void AWeapon::UpdateTickEnabled()
{
	SetActorTickEnabled(bReloadAnimating || !FMath::IsNearlyEqual(SlideAlpha, SlideTarget) || bSlideReturnAfterBack);
}

void AWeapon::SetSlideTarget(float NewTarget, float TravelTime)
{
	SlideTarget = NewTarget;
	SlideSpeed = 1.f / FMath::Max(TravelTime, KINDA_SMALL_NUMBER);
	UpdateTickEnabled();
}

void AWeapon::RefreshAmmoVisuals()
{
	// 스켈레탈 총: 재장전 애니메이션의 첫 프레임을 기본 자세로 둔다.
	// 이 애니메이션은 루트 본이 100배로 들어 있어 총 메시 컴포넌트 스케일 0.01과 한 쌍이다(BP에서 설정).
	// 자세를 애니메이션으로 고정하지 않으면 기본 자세(스케일 1)에서 재생 중에만 100배로 커진다.
	if (!bSkelReloading && !bSkelOneShot && UsesSkelReload(1.f) && SkelMesh->AnimationData.AnimToPlay != GetRestAnim())
	{
		ResetSkelPose();
	}
	if (!bReloadAnimating)
	{
		TopRound->SetVisibility(AmmoInMag > 0);
	}
	// 탄이 없으면 슬라이드가 뒤에서 멈춘다. 반대로 탄이 있는데 락이 걸려 있으면(재장전 직후) 앞으로 돌아온다.
	if (!bReloadAnimating && Slide->GetStaticMesh())
	{
		bSlideReturnAfterBack = false;
		SetSlideTarget(AmmoInMag > 0 ? 0.f : 1.f, SlideForwardTime);
	}
}

void AWeapon::PlayFireEffects()
{
	// 스켈레탈 총: 마지막 탄이면 FireLast(뒤에서 멈춤), 아니면 Fire. 끝나면 기본 자세(Idle/Empty)로 돌아간다.
	if (SkelMesh && SkelMesh->GetSkeletalMeshAsset() && Data && !bSkelReloading)
	{
		UAnimSequence* FireClip = (AmmoInMag <= 0 && Data->WeaponFireLastAnim) ? Data->WeaponFireLastAnim.Get() : Data->WeaponFireAnim.Get();
		if (FireClip)
		{
			PlaySkelOneShot(FireClip);
			TopRound->SetVisibility(AmmoInMag > 0);
			return;
		}
		// 발사 클립이 없어도 탄 수에 맞는 기본 자세(마지막 탄이면 Empty = 슬라이드 뒤)로 바꾼다
		if (!bSkelOneShot && SkelMesh->AnimationData.AnimToPlay != GetRestAnim())
		{
			ResetSkelPose();
		}
	}
	if (!Slide->GetStaticMesh())
	{
		return;
	}
	// 후퇴 → (탄이 남았으면) 복귀. 탄이 0이면 후퇴한 채 멈춘다.
	bSlideReturnAfterBack = AmmoInMag > 0;
	SetSlideTarget(1.f, SlideBackTime);
	TopRound->SetVisibility(AmmoInMag > 0);
}

bool AWeapon::UsesSkelReload(float Duration) const
{
	return Duration > KINDA_SMALL_NUMBER && SkelMesh && SkelMesh->GetSkeletalMeshAsset()
		&& Data && Data->WeaponReloadAnim;
}

UAnimSequence* AWeapon::GetRestAnim() const
{
	if (!Data)
		return nullptr;
	UAnimSequence* Rest = AmmoInMag > 0 ? Data->WeaponIdleAnim.Get() : Data->WeaponEmptyAnim.Get();
	return Rest ? Rest : Data->WeaponReloadAnim.Get();
}

void AWeapon::ResetSkelPose()
{
	if (SkelMesh && SkelMesh->GetSkeletalMeshAsset())
	{
		// 재생을 멈추고 기본 자세(탄이 있으면 Idle, 없으면 Empty)의 첫 프레임으로 되돌린다
		if (UAnimSequence* Rest = GetRestAnim())
		{
			SkelMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			SkelMesh->SetAnimation(Rest);
		}
		SkelMesh->Stop();
		SkelMesh->SetPosition(0.f, false);
	}
}

void AWeapon::PlaySkelOneShot(UAnimSequence* Anim)
{
	if (!Anim || !SkelMesh || !SkelMesh->GetSkeletalMeshAsset() || !GetWorld())
		return;
	bSkelOneShot = true;
	SkelMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	SkelMesh->PlayAnimation(Anim, false);
	SkelMesh->SetPlayRate(1.f);
	GetWorldTimerManager().SetTimer(SkelOneShotTimer, this, &AWeapon::EndSkelOneShot, FMath::Max(Anim->GetPlayLength(), 0.02f), false);
}

void AWeapon::EndSkelOneShot()
{
	bSkelOneShot = false;
	if (!bSkelReloading)
		ResetSkelPose();
}

void AWeapon::PlayReloadAnimation(float Duration, float StartFraction)
{
	StartFraction = FMath::Clamp(StartFraction, 0.f, 1.f);
	if (UsesSkelReload(Duration))
	{
		bSkelReloading = true;
		bSkelOneShot = false;
		GetWorldTimerManager().ClearTimer(SkelOneShotTimer);
		bReloadStartedEmpty = AmmoInMag <= 0;
		SkelMesh->PlayAnimation(Data->WeaponReloadAnim, false);
		SkelMesh->SetPlayRate(Data->WeaponReloadAnim->GetPlayLength() / Duration);
		if (StartFraction > 0.f)
			SkelMesh->SetPosition(StartFraction * Data->WeaponReloadAnim->GetPlayLength(), false);
		return;
	}
	if (!Magazine->GetStaticMesh() || Duration <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	ReloadAnimElapsed = StartFraction * Duration;
	ReloadAnimDuration = Duration;
	bReloadAnimating = true;
	bReleasedThisReload = false;
	UpdateTickEnabled();
}

void AWeapon::StopReloadAnimation()
{
	if (bSkelReloading)
	{
		bSkelReloading = false;
		ResetSkelPose();
		// 슬라이드 락 상태에서 장전했다면 슬라이드가 닫히는 연출을 한 번 보여 준다
		if (bReloadStartedEmpty && Data && Data->WeaponSlideReleaseAnim && AmmoInMag > 0)
		{
			PlaySkelOneShot(Data->WeaponSlideReleaseAnim);
		}
		bReloadStartedEmpty = false;
	}
	bReloadAnimating = false;
	Magazine->SetVisibility(true);
	Magazine->SetRelativeLocation(MagazineSeatLocation);
	RefreshAmmoVisuals();
	UpdateTickEnabled();
}

void AWeapon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// 슬라이드
	if (!FMath::IsNearlyEqual(SlideAlpha, SlideTarget))
	{
		SlideAlpha = FMath::FInterpConstantTo(SlideAlpha, SlideTarget, DeltaSeconds, SlideSpeed);
		if (FMath::IsNearlyEqual(SlideAlpha, 1.f) && SlideTarget == 1.f && bSlideReturnAfterBack)
		{
			bSlideReturnAfterBack = false;
			SetSlideTarget(0.f, SlideForwardTime);
		}
	}
	Slide->SetRelativeLocation(SlideForwardLocation + SlideBackOffset * SlideAlpha);

	// 재장전
	if (bReloadAnimating)
	{
		ReloadAnimElapsed += DeltaSeconds;
		const float T = ReloadAnimElapsed / ReloadAnimDuration;
		if (T >= 1.f)
		{
			// 정상 종료. 탄수(AmmoInMag)는 소유자가 채운 뒤 RefreshAmmoVisuals()를 호출한다.
			bReloadAnimating = false;
			Magazine->SetVisibility(true);
			Magazine->SetRelativeLocation(MagazineSeatLocation);
			TopRound->SetVisibility(true);
			UpdateTickEnabled();
			return;
		}

		float DropAlpha = 0.f; // 0 = 꽂힘, 1 = 완전히 빠짐
		bool bMagVisible = true;
		if (T < EjectEnd)
		{
			const float A = T / EjectEnd;
			DropAlpha = A * A; // 가속하며 빠짐
		}
		else if (T < InsertStart)
		{
			DropAlpha = 1.f;
			bMagVisible = false; // 떨어진 탄창은 사라지고 새 탄창을 꺼내는 구간
		}
		else if (T < InsertEnd)
		{
			const float A = (T - InsertStart) / (InsertEnd - InsertStart);
			DropAlpha = FMath::Square(1.f - A); // 감속하며 올라옴
		}

		// 새 탄창은 총알이 들어 있다. 빠지는 중에는 원래 탄창 상태 그대로.
		const bool bRoundShown = T < EjectEnd ? AmmoInMag > 0 : true;
		TopRound->SetVisibility(bMagVisible && bRoundShown);
		Magazine->SetVisibility(bMagVisible);
		Magazine->SetRelativeLocation(MagazineSeatLocation + MagazineDropOffset * DropAlpha);

		// 탄창이 꽂히면 슬라이드 릴리스
		if (T >= InsertEnd && !bReleasedThisReload)
		{
			bReleasedThisReload = true;
			if (Slide->GetStaticMesh())
			{
				bSlideReturnAfterBack = false;
				SetSlideTarget(0.f, SlideForwardTime);
			}
		}
	}

	UpdateTickEnabled();
}
