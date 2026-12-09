#include "Weapon.h"

#include "Components/StaticMeshComponent.h"
#include "WeaponData.h"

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
	if (!Slide->GetStaticMesh())
	{
		return;
	}
	// 후퇴 → (탄이 남았으면) 복귀. 탄이 0이면 후퇴한 채 멈춘다.
	bSlideReturnAfterBack = AmmoInMag > 0;
	SetSlideTarget(1.f, SlideBackTime);
	TopRound->SetVisibility(AmmoInMag > 0);
}

void AWeapon::PlayReloadAnimation(float Duration)
{
	if (!Magazine->GetStaticMesh() || Duration <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	ReloadAnimElapsed = 0.f;
	ReloadAnimDuration = Duration;
	bReloadAnimating = true;
	bReleasedThisReload = false;
	UpdateTickEnabled();
}

void AWeapon::StopReloadAnimation()
{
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
