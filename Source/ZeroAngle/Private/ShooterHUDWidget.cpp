#include "ShooterHUDWidget.h"

#include "PlayerWeaponComponent.h"
#include "Weapon.h"
#include "WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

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

void UShooterHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();
	// 매 프레임 다시 그리게 한다 (Slate 무효화 캐시에 막히지 않도록)
	ForceVolatile(true);
}

int32 UShooterHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
                                     FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
                                     bool bParentEnabled) const
{
	LayerId = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	const FVector2f Size = AllottedGeometry.GetLocalSize();
	const FVector2f C = Size * 0.5f;

	// 현재 상태 읽기
	const UPlayerWeaponComponent* WC = WeaponComp.Get();
	const AWeapon* Weapon = WC ? WC->GetCurrentWeapon() : nullptr;
	const bool bHasWeapon = Weapon && Weapon->GetData();
	int32 Ammo = 0, MagazineSize = 0;
	bool bReloading = false, bShowCrosshair = false;
	float CrosshairGapPx = 6.f;
	if (bHasWeapon)
	{
		Ammo = Weapon->AmmoInMag;
		MagazineSize = Weapon->GetData()->MagazineSize;
		bReloading = WC->IsReloading();
		bShowCrosshair = WC->GetAimState() != EAimState::ADS;
		// 퍼짐 각(도)을 화면 픽셀로: 카메라 수평 FOV 기준
		const float HalfFov = FMath::DegreesToRadians(Camera.IsValid() ? Camera->FieldOfView : 90.f) * 0.5f;
		CrosshairGapPx = FMath::Max(4.f, FMath::Tan(FMath::DegreesToRadians(WC->GetCurrentSpread())) / FMath::Tan(HalfFov) * C.X);
	}
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const float HitTimeLeft = FMath::Max(0.f, HitMarkerTime - static_cast<float>(Now - HitStartTime));
	const FPaintGeometry Geo = AllottedGeometry.ToPaintGeometry();

	auto Line = [&](FVector2f A, FVector2f B, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector2f> Pts;
		Pts.Add(A);
		Pts.Add(B);
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId, Geo, Pts, ESlateDrawEffect::None, Color, true, Thickness);
	};

	if (bHasWeapon && bShowCrosshair)
	{
		const float G = CrosshairGapPx;
		const float L = 9.f;
		const FLinearColor White(1.f, 1.f, 1.f, 0.9f);
		Line(C + FVector2f(-G - L, 0.f), C + FVector2f(-G, 0.f), White, 2.f);
		Line(C + FVector2f(G, 0.f), C + FVector2f(G + L, 0.f), White, 2.f);
		Line(C + FVector2f(0.f, -G - L), C + FVector2f(0.f, -G), White, 2.f);
		Line(C + FVector2f(0.f, G), C + FVector2f(0.f, G + L), White, 2.f);
	}

	if (HitTimeLeft > 0.f && LastHitKind != EHitKind::None)
	{
		const float Alpha = FMath::Clamp(HitTimeLeft / FMath::Max(HitMarkerTime, KINDA_SMALL_NUMBER), 0.f, 1.f);
		FLinearColor Color = FLinearColor::White;
		float Inner = 7.f, Outer = 15.f, Thick = 2.f;
		if (LastHitKind == EHitKind::Head)
		{
			Color = FLinearColor(1.f, 0.85f, 0.1f);
		}
		else if (LastHitKind == EHitKind::Kill)
		{
			Color = FLinearColor(1.f, 0.1f, 0.1f);
			Inner = 9.f;
			Outer = 22.f;
			Thick = 3.f;
		}
		Color.A = Alpha;
		for (const FVector2f& D : { FVector2f(1.f, 1.f), FVector2f(-1.f, 1.f), FVector2f(1.f, -1.f), FVector2f(-1.f, -1.f) })
		{
			Line(C + D * Inner, C + D * Outer, Color, Thick);
		}
	}

	if (bHasWeapon)
	{
		const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", 28);
		const FString Text = bReloading ? FString(TEXT("RELOADING")) : FString::Printf(TEXT("%d / %d"), Ammo, MagazineSize);
		const FLinearColor Color = (bReloading || Ammo == 0) ? FLinearColor(1.f, 0.4f, 0.2f) : FLinearColor::White;
		const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
		const FVector2f Pos(Size.X - static_cast<float>(TextSize.X) - 48.f, Size.Y - static_cast<float>(TextSize.Y) - 40.f);
		FSlateDrawElement::MakeText(OutDrawElements, LayerId + 1, AllottedGeometry.ToOffsetPaintGeometry(Pos), Text, Font, ESlateDrawEffect::None, Color);
	}

	return LayerId + 2;
}
