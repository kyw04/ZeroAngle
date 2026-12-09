#include "ShooterHUDWidget.h"

#include "PlayerWeaponComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/Geometry.h"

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
	const bool bShowCrosshair = bHasWeapon && WC->GetAimState() != EAimState::ADS;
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

	// 히트마커: 몸 흰색 / 머리 노란색 / 처치 빨강(크게). 시간이 지나면 투명해진다.
	if (HitMarker)
	{
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		const float Left = FMath::Max(0.f, HitMarkerTime - static_cast<float>(Now - HitStartTime));
		if (Left > 0.f && LastHitKind != EHitKind::None)
		{
			FLinearColor Color = FLinearColor::White;
			float Scale = 1.f;
			if (LastHitKind == EHitKind::Head)
			{
				Color = FLinearColor(1.f, 0.85f, 0.1f);
			}
			else if (LastHitKind == EHitKind::Kill)
			{
				Color = FLinearColor(1.f, 0.1f, 0.1f);
				Scale = 1.6f;
			}
			Color.A = Left / FMath::Max(HitMarkerTime, KINDA_SMALL_NUMBER);
			HitMarker->SetColorAndOpacity(FSlateColor(Color));
			HitMarker->SetRenderScale(FVector2D(Scale, Scale));
			HitMarker->SetVisibility(ESlateVisibility::HitTestInvisible);
		}
		else
		{
			HitMarker->SetVisibility(ESlateVisibility::Collapsed);
		}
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
