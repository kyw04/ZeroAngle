#include "ShooterHUDWidget.h"

#include "PlayerWeaponComponent.h"
#include "PlayerMoveComponent.h"
#include "TPSPlayer.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/Geometry.h"

void UShooterHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// 히트마커는 꼭짓점이 위를 향한 화살촉 이미지다. 각 모서리에서 바깥쪽을 향하도록 돌린다.
	if (HitMarkerTopLeft) HitMarkerTopLeft->SetRenderTransformAngle(-45.f);
	if (HitMarkerTopRight) HitMarkerTopRight->SetRenderTransformAngle(45.f);
	if (HitMarkerBottomLeft) HitMarkerBottomLeft->SetRenderTransformAngle(-135.f);
	if (HitMarkerBottomRight) HitMarkerBottomRight->SetRenderTransformAngle(135.f);
}

void UShooterHUDWidget::Init(UPlayerWeaponComponent* InWeaponComp, UCameraComponent* InCamera)
{
	WeaponComp = InWeaponComp;
	Camera = InCamera;
	if (InWeaponComp)
	{
		InWeaponComp->OnHitConfirmed.AddDynamic(this, &UShooterHUDWidget::HandleHitConfirmed);
	}
}

void UShooterHUDWidget::HandleHitConfirmed(EHitKind Kind)
{
	if (Kind == EHitKind::None)
	{
		return;
	}
	LastHitKind = Kind;
	HitStartTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	USoundBase* Sound = Kind == EHitKind::Kill ? HitSoundKill.Get() : (Kind == EHitKind::Head ? HitSoundHead.Get() : HitSoundBody.Get());
	if (Sound)
	{
		UGameplayStatics::PlaySound2D(this, Sound);
	}
	OnHitConfirmed(Kind);
}

void UShooterHUDWidget::UpdateHUD(float DeltaTime)
{
	const UPlayerWeaponComponent* WC = WeaponComp.Get();
	const AWeapon* Weapon = WC ? WC->GetCurrentWeapon() : nullptr;
	const bool bHasWeapon = Weapon && Weapon->GetData();

	// 크로스헤어: 퍼짐 각(도)을 화면 픽셀로 (카메라 수평 FOV 기준). 정조준에선 숨김.
	// 달리기·전력질주로 움직이는 중엔 쏠 수 없으니 크로스헤어를 숨긴다. 가운데 점은 달리기 땐 남기고 전력질주 땐 숨긴다.
	const bool bCanFireNow = bHasWeapon && WC->CanFireWhileMoving();
	const ATPSPlayer* Owner = Cast<ATPSPlayer>(WC ? WC->GetOwner() : nullptr);
	const bool bSprinting = Owner && Owner->GetMoveComp() && Owner->GetMoveComp()->bSprintHeld
		&& WC->GetAimState() == EAimState::None && Owner->GetVelocity().Size2D() > 50.f;
	const bool bShowCrosshair = bCanFireNow && WC->GetAimState() != EAimState::ADS;
	const ESlateVisibility CrossVis = bShowCrosshair ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	UImage* Lines[4] = { CrosshairLeft, CrosshairRight, CrosshairUp, CrosshairDown };
	for (UImage* Line : Lines)
	{
		if (Line)
		{
			Line->SetVisibility(CrossVis);
		}
	}
	if (bShowCrosshair)
	{
		const float ScreenWidth = GetCachedGeometry().GetLocalSize().X;
		const float HalfFov = FMath::DegreesToRadians(Camera.IsValid() ? Camera->FieldOfView : 90.f) * 0.5f;
		const float Gap = FMath::Max(4.f, FMath::Tan(FMath::DegreesToRadians(WC->GetCurrentSpread())) / FMath::Tan(HalfFov) * ScreenWidth * 0.5f);
		const float Offset = Gap + CrosshairLineLength * 0.5f;
		if (CrosshairLeft) CrosshairLeft->SetRenderTranslation(FVector2D(-Offset, 0.f));
		if (CrosshairRight) CrosshairRight->SetRenderTranslation(FVector2D(Offset, 0.f));
		if (CrosshairUp) CrosshairUp->SetRenderTranslation(FVector2D(0.f, -Offset));
		if (CrosshairDown) CrosshairDown->SetRenderTranslation(FVector2D(0.f, Offset));
	}

	// 가운데 점
	if (CrosshairDot)
	{
		CrosshairDot->SetVisibility(bHasWeapon && !bSprinting ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	}

	// 히트마커(오버워치식): 가운데 둘레 대각선 선 4개가 바깥에서 톡 들어오며 나타났다 사라진다.
	// 몸 흰색 / 머리 빨강 / 처치 빨강(더 크고 멀리).
	UImage* Ticks[4] = { HitMarkerTopLeft, HitMarkerTopRight, HitMarkerBottomLeft, HitMarkerBottomRight };
	const FVector2D Dirs[4] = { FVector2D(-1.f, -1.f), FVector2D(1.f, -1.f), FVector2D(-1.f, 1.f), FVector2D(1.f, 1.f) };
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const float Elapsed = static_cast<float>(Now - HitStartTime);
	const bool bShowHit = Elapsed >= 0.f && Elapsed < HitMarkerTime && LastHitKind != EHitKind::None;
	for (int32 i = 0; i < 4; ++i)
	{
		if (!Ticks[i])
		{
			continue;
		}
		if (!bShowHit)
		{
			Ticks[i]->SetVisibility(ESlateVisibility::Collapsed);
			continue;
		}
		const float T = Elapsed / FMath::Max(HitMarkerTime, KINDA_SMALL_NUMBER);
		FLinearColor Color = FLinearColor::White;
		float Base = 17.f, Scale = 1.f;
		if (LastHitKind == EHitKind::Head)
		{
			Color = FLinearColor(1.f, 0.15f, 0.15f);
		}
		else if (LastHitKind == EHitKind::Kill)
		{
			Color = FLinearColor(1.f, 0.15f, 0.15f);
			Base = 22.f;
			Scale = 1.5f;
		}
		// 앞 30%는 바깥(+7)에서 안쪽으로 모이고, 이후 제자리에서 투명해진다
		const float Pop = FMath::Clamp(1.f - T / 0.3f, 0.f, 1.f) * 7.f;
		Color.A = FMath::Clamp((1.f - T) * 1.6f, 0.f, 1.f);
		Ticks[i]->SetColorAndOpacity(Color);
		Ticks[i]->SetRenderScale(FVector2D(Scale, Scale));
		Ticks[i]->SetRenderTranslation(Dirs[i] * (Base + Pop));
		Ticks[i]->SetVisibility(ESlateVisibility::HitTestInvisible);
	}

	// 탄약: 현재 / 탄창, 재장전 중엔 RELOADING
	if (AmmoText)
	{
		if (bHasWeapon)
		{
			const bool bReloading = WC->IsReloading();
			const int32 Ammo = Weapon->AmmoInMag;
			AmmoText->SetText(FText::FromString(bReloading ? FString(TEXT("RELOADING")) : FString::Printf(TEXT("%d / %d"), Ammo, Weapon->GetData()->MagazineSize)));
			AmmoText->SetColorAndOpacity(FSlateColor((bReloading || Ammo == 0) ? FLinearColor(1.f, 0.4f, 0.2f) : FLinearColor::White));
			AmmoText->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			AmmoText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
}
