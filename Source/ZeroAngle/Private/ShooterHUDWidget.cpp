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
#include "HealthComponent.h"
#include "Rendering/DrawElements.h"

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

void UShooterHUDWidget::BindBody(ATPSPlayer* Body)
{
	if (ATPSPlayer* Old = BoundBody.Get())
	{
		Old->OnBodyHit.Remove(BodyHitHandle);
	}
	BoundBody = Body;
	BodyHitHandle = Body ? Body->OnBodyHit.AddUObject(this, &UShooterHUDWidget::HandleBodyHit) : FDelegateHandle();
}

void UShooterHUDWidget::NativeDestruct()
{
	if (ATPSPlayer* Body = BoundBody.Get())
	{
		Body->OnBodyHit.Remove(BodyHitHandle);
	}
	BoundBody.Reset();
	Super::NativeDestruct();
}

void UShooterHUDWidget::HandleBodyHit(float Damage, AActor* Source, FVector SourceLocation)
{
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	LastBodyHitTime = Now;
	if (!Source)
	{
		return;	// 쏜 쪽이 없으면 방향 표시는 없다
	}
	for (FHitMarkerEntry& E : HitIndicators)
	{
		if (E.Source.Get() == Source)
		{
			E.Location = SourceLocation;
			E.Time = Now;
			return;
		}
	}
	HitIndicators.Add({ Source, SourceLocation, Now });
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

	// 게이지 값: 체력은 주인에게 체력 컴포넌트가 있으면 그 비율, 없으면 가득
	{
		const UHealthComponent* HC = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
		GaugeHealthRatio = HC && HC->MaxHealth > 0.f ? FMath::Clamp(HC->GetHealth() / HC->MaxHealth, 0.f, 1.f) : 1.f;
		bGaugeHasWeapon = bHasWeapon;
		GaugeAmmo = bHasWeapon ? Weapon->AmmoInMag : 0;
		GaugeMagSize = bHasWeapon ? Weapon->GetData()->MagazineSize : 0;
		bGaugeReloading = bHasWeapon && WC->IsReloading();
		HealthTrail.Update(GaugeHealthRatio, DeltaTime, TrailHoldTime, TrailShrinkTime);
	}

	// 피격 번쩍임과 맞은 방향 (방향은 매 프레임 지금 보는 방향 기준으로 다시 계산)
	{
		FlashAlpha = HitFlashTime > 0.f ? FMath::Clamp(1.f - static_cast<float>(Now - LastBodyHitTime) / HitFlashTime, 0.f, 1.f) : 0.f;
		PaintIndicators.Reset();
		const ATPSPlayer* Body = BoundBody.Get();
		// 위치는 맞은 몸 기준(어깨 너머 카메라 기준이면 오른쪽 적이 1시 방향으로 보인다), 방향은 카메라가 보는 쪽
		FVector ViewLoc = Body ? Body->GetActorLocation() : (Camera.IsValid() ? Camera->GetComponentLocation() : FVector::ZeroVector);
		float ViewYaw = 0.f;
		if (Camera.IsValid())
		{
			ViewYaw = Camera->GetComponentRotation().Yaw;
		}
		else if (Body)
		{
			ViewYaw = Body->GetControlRotation().Yaw;
		}
		HitIndicators.RemoveAll([&](const FHitMarkerEntry& E) { return Now - E.Time >= HitIndicatorTime; });
		for (const FHitMarkerEntry& E : HitIndicators)
		{
			const float Alpha = HitIndicatorTime > 0.f ? FMath::Clamp(1.f - static_cast<float>(Now - E.Time) / HitIndicatorTime, 0.f, 1.f) : 0.f;
			PaintIndicators.Add(FVector2D(FHitDirection::ScreenAngle(ViewLoc, ViewYaw, E.Location), Alpha));
		}
	}

	// 탄약: 현재 / 탄창, 재장전 중엔 RELOADING (옆 게이지를 그리면 글자는 숨긴다)
	if (AmmoText)
	{
		if (bDrawSideGauges)
		{
			AmmoText->SetVisibility(ESlateVisibility::Collapsed);
		}
		else if (bHasWeapon)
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

// 조준점 양옆 활 모양 게이지 (화면 가운데를 중심으로 한 원의 왼쪽·오른쪽 호).
// 각도 A: 0 = 수평, +는 위. 왼쪽 점 = C + R*(-cosA, -sinA), 오른쪽 점 = C + R*(cosA, -sinA)
int32 UShooterHUDWidget::NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 Layer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	const FVector2D Size = AllottedGeometry.GetLocalSize();
	if (Size.X <= 0.f || Size.Y <= 0.f)
	{
		return Layer;
	}
	++Layer;
	const FVector2D Center = Size * 0.5f;
	const FPaintGeometry PaintGeo = AllottedGeometry.ToPaintGeometry();
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();

	// 피격 번쩍임: 화면 네 가장자리 띠 (안쪽으로 갈수록 옅게 여러 겹)
	if (FlashAlpha > 0.f)
	{
		const float Band = Size.Y * 0.06f;
		const int32 Layers = 6;
		for (int32 k = 0; k < Layers; ++k)
		{
			const float Inset = Band * (k + 0.5f) / Layers;
			FLinearColor Col = HitFlashColor;
			Col.A *= FlashAlpha * (1.f - float(k) / Layers);
			const TArray<FVector2D> Rect = { FVector2D(Inset, Inset), FVector2D(Size.X - Inset, Inset), FVector2D(Size.X - Inset, Size.Y - Inset),
				FVector2D(Inset, Size.Y - Inset), FVector2D(Inset, Inset) };
			FSlateDrawElement::MakeLines(OutDrawElements, Layer, PaintGeo, Rect, ESlateDrawEffect::None, Col * Tint, true, Band / Layers * AllottedGeometry.Scale);
		}
	}

	// 맞은 방향: 화면 가운데 원 위의 짧은 호 (0 = 위, 시계 방향 +)
	for (const FVector2D& Ind : PaintIndicators)
	{
		const float Radius = Size.Y * HitIndicatorRadius;
		const float HalfA = FMath::DegreesToRadians(HitIndicatorHalfAngle);
		const int32 Steps = FMath::Max(2, FMath::CeilToInt(HitIndicatorHalfAngle * 2.f / 1.5f));
		TArray<FVector2D> Pts;
		Pts.Reserve(Steps + 1);
		for (int32 i = 0; i <= Steps; ++i)
		{
			const float A = Ind.X + FMath::Lerp(-HalfA, HalfA, float(i) / Steps);
			Pts.Add(FVector2D(Center.X + Radius * FMath::Sin(A), Center.Y - Radius * FMath::Cos(A)));
		}
		FLinearColor Col = HitIndicatorColor;
		Col.A *= Ind.Y;
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, PaintGeo, Pts, ESlateDrawEffect::None, Col * Tint, true, FMath::Max(2.f, Size.Y * 0.008f) * AllottedGeometry.Scale);
	}

	if (!bDrawSideGauges)
	{
		return Layer;
	}
	const FVector2D C = Size * 0.5f;
	const float U = Size.Y / 1449.f * GaugeThicknessScale;	// 기준 이미지(높이 1449) 픽셀 → 화면
	const float R = Size.Y * GaugeRadius;
	const float Half = FMath::DegreesToRadians(GaugeHalfAngle);
	const FPaintGeometry PG = AllottedGeometry.ToPaintGeometry();
	const float PxScale = AllottedGeometry.Scale;	// 선 굵기는 화면 픽셀 단위라 위젯 배율(DPI)을 곱한다

	auto Point = [&](float Side, float Angle, float Radius)
	{
		return FVector2D(C.X + Side * Radius * FMath::Cos(Angle), C.Y - Radius * FMath::Sin(Angle));
	};
	auto Line = [&](const TArray<FVector2D>& Pts, const FLinearColor& Color, float Thick)
	{
		FSlateDrawElement::MakeLines(OutDrawElements, Layer, PG, Pts, ESlateDrawEffect::None, Color * InWidgetStyle.GetColorAndOpacityTint(), true, Thick * PxScale);
	};
	auto Arc = [&](float Side, float A0, float A1, float Radius, const FLinearColor& Color, float Thick)
	{
		if (A1 <= A0)
		{
			return;
		}
		const int32 Steps = FMath::Max(2, FMath::CeilToInt(FMath::RadiansToDegrees(A1 - A0) / 1.5f));
		TArray<FVector2D> Pts;
		Pts.Reserve(Steps + 1);
		for (int32 i = 0; i <= Steps; ++i)
		{
			Pts.Add(Point(Side, FMath::Lerp(A0, A1, float(i) / Steps), Radius));
		}
		Line(Pts, Color, Thick);
	};
	// 위아래 끝 괄호 눈금 (호 바깥으로 비스듬한 짧은 선)
	auto Caps = [&](float Side)
	{
		const float CapA = Half + FMath::DegreesToRadians(4.f);
		for (const float S : { 1.f, -1.f })
		{
			Line({ Point(Side, S * CapA, R - 50.f * U), Point(Side, S * CapA, R + 50.f * U) }, GaugeFillColor, 6.f * U);
		}
	};

	// 왼쪽: 체력 호. 아래에서 위로 비율만큼 채운다. 회색 → 붉은 꼬리(지금~꼬리) → 흰색(낮으면 붉게)
	{
		const float Thick = 20.f * U;
		const float FillTop = -Half + 2.f * Half * GaugeHealthRatio;
		const float TrailTop = -Half + 2.f * Half * FMath::Clamp(HealthTrail.Trail, GaugeHealthRatio, 1.f);
		Arc(-1.f, TrailTop, Half, R, GaugeEmptyColor, Thick);
		Arc(-1.f, FillTop, TrailTop, R, TrailColor, Thick);
		Arc(-1.f, -Half, FillTop, R, GaugeHealthRatio < LowHealthRatio ? LowHealthColor : GaugeFillColor, Thick);
		Caps(-1.f);
	}

	// 오른쪽: 탄 눈금. 아래부터 남은 탄 수만큼 채우고, 가운데 칸(탄창 절반)은 안쪽으로 길게 고정
	if (bGaugeHasWeapon && GaugeMagSize > 0)
	{
		const int32 N = GaugeMagSize;
		const float Step = 2.f * Half / N;
		const float Gap = Step * 0.45f;	// 칸 사이 틈 (칸 두께와 비슷하게)
		const float TickThick = FMath::Clamp(R * (Step - Gap), 2.f * U, 26.f * U);	// 호 방향 칸 두께 (px)
		const float Inner = R - 25.f * U, Outer = R + 28.f * U;
		const bool bWarn = bGaugeReloading || GaugeAmmo <= 0;
		for (int32 i = 0; i < N; ++i)
		{
			const float A = -Half + Step * (i + 0.5f);
			const bool bFilled = !bGaugeReloading && i < GaugeAmmo;
			const bool bMiddle = i == N / 2;	// 가운데 칸: 탄창 절반 위치 표시 (늘 고정)
			FLinearColor Color = bFilled ? GaugeFillColor : GaugeEmptyColor;
			if (bWarn)
			{
				Color = GaugeWarnColor;
				Color.A = GaugeEmptyColor.A * 1.6f;
			}
			const float In = bMiddle ? Inner - 50.f * U : Inner;
			Line({ Point(1.f, A, In), Point(1.f, A, Outer) }, Color, TickThick);
		}
	}
	Caps(1.f);

	return Layer;
}
