#include "UI/ShooterHUDWidget.h"

#include "Weapon/ShooterWeaponComponent.h"
#include "Character/ShooterMoveComponent.h"
#include "Player/PlayerCharacter.h"
#include "Weapon/Weapon.h"
#include "Weapon/WeaponData.h"
#include "Camera/CameraComponent.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/Geometry.h"
#include "Character/HealthComponent.h"
#include "Rendering/DrawElements.h"
#include "Objective/ObjectiveActor.h"
#include "Objective/ObjectiveMath.h"
#include "Objective/ObjectiveSubsystem.h"
#include "Cover/ShooterCoverComponent.h"
#include "Player/PlayerObjectiveComponent.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Styling/CoreStyle.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"

void UShooterHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	// 히트마커는 꼭짓점이 위를 향한 화살촉 이미지다. 각 모서리에서 바깥쪽을 향하도록 돌린다.
	if (HitMarkerTopLeft) HitMarkerTopLeft->SetRenderTransformAngle(-45.f);
	if (HitMarkerTopRight) HitMarkerTopRight->SetRenderTransformAngle(45.f);
	if (HitMarkerBottomLeft) HitMarkerBottomLeft->SetRenderTransformAngle(-135.f);
	if (HitMarkerBottomRight) HitMarkerBottomRight->SetRenderTransformAngle(135.f);
}

void UShooterHUDWidget::Init(UShooterWeaponComponent* InWeaponComp, UCameraComponent* InCamera)
{
	WeaponComp = InWeaponComp;
	Camera = InCamera;
	if (InWeaponComp)
	{
		InWeaponComp->OnHitConfirmed.AddDynamic(this, &UShooterHUDWidget::HandleHitConfirmed);
	}
}

void UShooterHUDWidget::BindBody(APlayerCharacter* Body)
{
	if (APlayerCharacter* Old = BoundBody.Get())
	{
		Old->OnBodyHit.Remove(BodyHitHandle);
	}
	BoundBody = Body;
	BodyHitHandle = Body ? Body->OnBodyHit.AddUObject(this, &UShooterHUDWidget::HandleBodyHit) : FDelegateHandle();
}

void UShooterHUDWidget::NativeDestruct()
{
	if (APlayerCharacter* Body = BoundBody.Get())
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
	const UShooterWeaponComponent* WC = WeaponComp.Get();
	const AWeapon* Weapon = WC ? WC->GetCurrentWeapon() : nullptr;
	const bool bHasWeapon = Weapon && Weapon->GetData();

	// 크로스헤어: 퍼짐 각(도)을 화면 픽셀로 (카메라 수평 FOV 기준). 정조준에선 숨김.
	// 달리기·전력질주로 움직이는 중엔 쏠 수 없으니 크로스헤어를 숨긴다. 가운데 점은 달리기 땐 남기고 전력질주 땐 숨긴다.
	const bool bCanFireNow = bHasWeapon && WC->CanFireWhileMoving();
	const AShooterCharacter* Owner = Cast<AShooterCharacter>(WC ? WC->GetOwner() : nullptr);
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
	// 직선 히트마커: 앞 20%는 바깥에서 톡 모이고, 나머지 동안 바깥쪽으로 퍼지며 투명해진다 (NativePaint에서 그린다)
	bPaintHitMarker = bHitMarkerLines && bShowHit;
	if (bPaintHitMarker)
	{
		const float T = Elapsed / FMath::Max(HitMarkerTime, KINDA_SMALL_NUMBER);
		const bool bKill = LastHitKind == EHitKind::Kill;
		HitPaintColor = LastHitKind == EHitKind::Body ? FLinearColor::White : FLinearColor(1.f, 0.15f, 0.15f);
		HitPaintScale = bKill ? HitMarkerKillScale : 1.f;
		const float Pop = FMath::Clamp(1.f - T / 0.2f, 0.f, 1.f) * 5.f;
		const float Out = FMath::SmoothStep(0.2f, 1.f, T);
		HitPaintOffset = (HitMarkerGap + Pop + HitMarkerSpread * Out) * HitPaintScale;
		HitPaintColor.A = 1.f - Out;
	}
	for (int32 i = 0; i < 4; ++i)
	{
		if (!Ticks[i])
		{
			continue;
		}
		if (!bShowHit || bHitMarkerLines)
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
		const UHealthComponent* HC = Owner ? Owner->GetHealthComp() : nullptr;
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
		const APlayerCharacter* Body = BoundBody.Get();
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

	UpdateObjectives(BoundBody.Get());
}

void UShooterHUDWidget::BuildKeyHints(const APlayerCharacter* Body)
{
	const UInputMappingContext* IMC = Body ? Body->GetInputMappingContext() : nullptr;
	if (!IMC)
		return;
	bKeyHintsBuilt = true;
	// 보여줄 순서와 이름 (IA_Look 등 목록에 없는 건 안 보여준다)
	static const TPair<const TCHAR*, const TCHAR*> Order[] = {
		{ TEXT("IA_Move"), TEXT("이동") }, { TEXT("IA_Sprint"), TEXT("달리기") }, { TEXT("IA_Walk"), TEXT("걷기") },
		{ TEXT("IA_Crouch"), TEXT("앉기") }, { TEXT("IA_Cover"), TEXT("엄폐") }, { TEXT("IA_Aim"), TEXT("조준") },
		{ TEXT("IA_Fire"), TEXT("사격") }, { TEXT("IA_Reload"), TEXT("장전") }, { TEXT("IA_EquipSlot1"), TEXT("무기 1") },
		{ TEXT("IA_EquipSlot2"), TEXT("무기 2") }, { TEXT("IA_Interact"), TEXT("상호작용 / 목표 찾기") },
	};
	TMap<FString, TArray<FString>> KeysByAction;
	for (const FEnhancedActionKeyMapping& M : IMC->GetMappings())
	{
		if (!M.Action || !M.Key.IsValid())
			continue;
		TArray<FString>& Keys = KeysByAction.FindOrAdd(M.Action->GetName());
		const FString Name = M.Key.GetDisplayName(false).ToString();
		if (!Keys.Contains(Name))
			Keys.Add(Name);
	}
	KeyHintLines.Reset();
	for (const TPair<const TCHAR*, const TCHAR*>& Entry : Order)
	{
		const TArray<FString>* Keys = KeysByAction.Find(Entry.Key);
		if (!Keys || Keys->Num() == 0)
			continue;
		FKeyHintLine Line;
		Line.ActionName = Entry.Key;
		Line.Label = Entry.Value;
		// 이동 네 키는 한 덩어리로 (W/A/S/D -> WASD)
		const bool bWasd = Line.ActionName == TEXT("IA_Move") && Keys->Contains(TEXT("W")) && Keys->Contains(TEXT("A"))
			&& Keys->Contains(TEXT("S")) && Keys->Contains(TEXT("D"));
		Line.Keys = bWasd ? FString(TEXT("WASD")) : FString::Join(*Keys, TEXT(" / "));
		if (Line.ActionName == TEXT("IA_Interact"))
			InteractKeyName = (*Keys)[0];
		KeyHintLines.Add(Line);
	}
}

void UShooterHUDWidget::HandleObjectiveCompleted()
{
	// 상호작용 소리 = 처치 소리. 마지막 미션이면 바로 게임이 멈추므로 UI 소리로 낸다 (멈춤에도 끝까지 나게)
	if (HitSoundKill)
		UGameplayStatics::PlaySound2D(this, HitSoundKill, 1.f, 1.f, 0.f, nullptr, nullptr, true);
}

void UShooterHUDWidget::UpdateObjectives(const APlayerCharacter* Body)
{
	// 시작 안내: 0.5초에 걸쳐 나타나 머물다 마지막 0.8초에 사라진다
	if (StartBannerTime < 0.f)
		StartBannerTime = 0.f;
	else if (const UWorld* W = GetWorld())
		StartBannerTime += W->GetDeltaSeconds();
	{
		const float T = StartBannerTime, D = FMath::Max(StartBannerDuration, 1.4f);
		PaintBannerAlpha = StartBannerText.IsEmpty() || T >= D ? 0.f
			: FMath::Min(FMath::Clamp(T / 0.5f, 0.f, 1.f), FMath::Clamp((D - T) / 0.8f, 0.f, 1.f));
	}
	if (!bKeyHintsBuilt)
		BuildKeyHints(Body);
	if (!bObjectiveSoundBound)
	{
		if (UObjectiveSubsystem* Sub = GetWorld() ? GetWorld()->GetSubsystem<UObjectiveSubsystem>() : nullptr)
		{
			Sub->OnObjectiveCompleted.AddUObject(this, &UShooterHUDWidget::HandleObjectiveCompleted);
			bObjectiveSoundBound = true;
		}
	}

	PaintObjectiveLines.Reset();
	bPaintAllDone = false;
	PaintPingAlpha = 0.f;
	bPaintMarker = bPaintEdgeArrow = bPaintInteract = false;

	const UObjectiveSubsystem* Objectives = GetWorld() ? GetWorld()->GetSubsystem<UObjectiveSubsystem>() : nullptr;
	const AObjectiveActor* Current = Objectives ? Objectives->GetCurrent() : nullptr;
	const bool bCanInteract = Body && Body->GetObjectiveComp() && Body->GetObjectiveComp()->CanInteractNow();
	const bool bInCover = Body && Body->GetCoverComp() && Body->GetCoverComp()->IsInCover();
	for (FKeyHintLine& Line : KeyHintLines)
		Line.bHighlight = (Line.ActionName == TEXT("IA_Interact") && bCanInteract) || (Line.ActionName == TEXT("IA_Cover") && bInCover);

	if (!Objectives)
		return;
	for (const TWeakObjectPtr<AObjectiveActor>& O : Objectives->GetObjectives())
	{
		if (!O.IsValid())
			continue;
		FObjectiveLine Line;
		Line.Text = O->Title.ToString();
		Line.State = O->IsDone() ? 2 : (O.Get() == Current ? 1 : 0);
		PaintObjectiveLines.Add(Line);
	}
	bPaintAllDone = Objectives->IsAllDone();
	if (!Current)
		return;

	// 화면 위치: 카메라 앞이면 투영, 뒤면 카메라 기준 좌우·위아래 방향으로 테두리에
	APlayerController* PC = GetOwningPlayer();
	if (!PC || !PC->PlayerCameraManager)
		return;
	const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
	const FRotator CamRot = PC->PlayerCameraManager->GetCameraRotation();
	const FVector Target = Current->GetMarkerLocation();
	const FVector ToTarget = Target - CamLoc;
	const FVector2D Size = GetCachedGeometry().GetLocalSize();
	if (Size.X <= 0.f || Size.Y <= 0.f)
		return;
	const FRotationMatrix CamM(CamRot);
	const bool bInFront = FVector::DotProduct(ToTarget, CamM.GetUnitAxis(EAxis::X)) > 1.f;
	FVector2D ScreenPos;
	bool bProjected = false;
	if (bInFront)
		bProjected = UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(PC, Target, ScreenPos, false);
	if (!bProjected)
	{
		const FVector2D Side(FVector::DotProduct(ToTarget, CamM.GetUnitAxis(EAxis::Y)), -FVector::DotProduct(ToTarget, CamM.GetUnitAxis(EAxis::Z)));
		ScreenPos = Size * 0.5f + (Side.IsNearlyZero() ? FVector2D(0.f, -1.f) : Side.GetSafeNormal()) * (Size.X + Size.Y);
	}
	PaintDistanceM = Body ? FVector::Dist(Body->GetActorLocation(), Current->GetActorLocation()) / 100.f : 0.f;

	// 가까우면 "F 상호작용" (찾기와 상관없이)
	if (bCanInteract && bProjected)
	{
		bPaintInteract = true;
		PaintInteractPos = ScreenPos;
	}

	// 마커(거리·화살표)는 늘 띄운다. F(찾기)는 물체를 반짝이게 하고 마커도 그동안 더 밝게
	PaintPingAlpha = FMath::Max(0.8f, Objectives->GetPingAlpha());
	FVector2D EdgePos;
	float Angle = 0.f;
	if (FObjectiveMath::EdgeArrow(ScreenPos, false, Size, ObjectiveEdgeMargin, EdgePos, Angle))
	{
		bPaintEdgeArrow = true;
		PaintMarkerPos = EdgePos;
		PaintArrowAngle = Angle;
	}
	else
	{
		bPaintMarker = true;
		PaintMarkerPos = ScreenPos;
	}
}

int32 UShooterHUDWidget::PaintObjectives(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer, const FLinearColor& Tint) const
{
	const TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	const FVector2D Size = Geo.GetLocalSize();
	const FPaintGeometry PaintGeo = Geo.ToPaintGeometry();
	// 글자 + 그림자. Pos는 왼쪽 위. 그린 크기를 돌려준다
	auto Text = [&](const FString& Str, const FVector2D& Pos, const FSlateFontInfo& Font, const FLinearColor& Color) -> FVector2D
	{
		const FVector2D TextSize = Measure->Measure(Str, Font);
		FLinearColor Shadow(0.f, 0.f, 0.f, 0.7f * Color.A);
		FSlateDrawElement::MakeText(Out, Layer, Geo.ToPaintGeometry(TextSize, FSlateLayoutTransform(Pos + FVector2D(1.5f, 1.5f))), Str, Font,
			ESlateDrawEffect::None, Shadow * Tint);
		FSlateDrawElement::MakeText(Out, Layer + 1, Geo.ToPaintGeometry(TextSize, FSlateLayoutTransform(Pos)), Str, Font,
			ESlateDrawEffect::None, Color * Tint);
		return TextSize;
	};
	auto Line = [&](const TArray<FVector2D>& Pts, const FLinearColor& Color, float Thick)
	{
		FSlateDrawElement::MakeLines(Out, Layer + 1, PaintGeo, Pts, ESlateDrawEffect::None, Color * Tint, true, Thick * Geo.Scale);
	};
	// 글자 뒤 어두운 판 (글자보다 한 층 아래)
	const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("GenericWhiteBox");
	auto Panel = [&](const FVector2D& Pos, const FVector2D& PanelSize, float Alpha = 1.f)
	{
		if (PanelColor.A <= 0.f || !WhiteBrush)
			return;
		const FVector2D Pad(PanelPadding, PanelPadding);
		FSlateDrawElement::MakeBox(Out, Layer - 1, Geo.ToPaintGeometry(PanelSize + Pad * 2.f, FSlateLayoutTransform(Pos - Pad)), WhiteBrush,
			ESlateDrawEffect::None, FLinearColor(PanelColor.R, PanelColor.G, PanelColor.B, PanelColor.A * Alpha) * Tint);
	};
	// 글자 테두리: 밝은 바닥 위에서도 읽히게
	auto Outlined = [](FSlateFontInfo Font)
	{
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = FLinearColor(0.f, 0.f, 0.f, 0.9f);
		return Font;
	};

	// 미션 목록
	if (bDrawObjectives && PaintObjectiveLines.Num() > 0)
	{
		const FSlateFontInfo TitleFont = Outlined(FCoreStyle::GetDefaultFontStyle("Bold", ObjectiveFontSize + 4));
		const FSlateFontInfo ItemFont = Outlined(FCoreStyle::GetDefaultFontStyle("Regular", ObjectiveFontSize));
		const FSlateFontInfo CurFont = Outlined(FCoreStyle::GetDefaultFontStyle("Bold", ObjectiveFontSize));
		// 판 크기를 먼저 잰다
		{
			const FVector2D TitleS = Measure->Measure(TEXT("미션"), TitleFont);
			FVector2D PanelSize(TitleS.X, TitleS.Y + 6.f);
			for (const FObjectiveLine& L : PaintObjectiveLines)
			{
				const FVector2D S = Measure->Measure(TEXT("> ") + L.Text, L.State == 1 ? CurFont : ItemFont);
				PanelSize.X = FMath::Max(PanelSize.X, (double)S.X);
				PanelSize.Y += S.Y + 4.f;
			}
			Panel(ObjectiveListPos, PanelSize);
		}
		FVector2D Pos = ObjectiveListPos;
		Pos.Y += Text(TEXT("미션"), Pos, TitleFont, ObjectiveColor).Y + 6.f;
		for (const FObjectiveLine& L : PaintObjectiveLines)
		{
			const bool bCur = L.State == 1, bDone = L.State == 2;
			const FString Str = (bCur ? FString(TEXT("> ")) : FString(TEXT("   "))) + L.Text;
			const FLinearColor Color = bDone ? FLinearColor(1.f, 1.f, 1.f, 0.5f) : (bCur ? ObjectiveColor : FLinearColor(1.f, 1.f, 1.f, 0.9f));
			const FVector2D S = Text(Str, Pos, bCur ? CurFont : ItemFont, Color);
			if (bDone)
				Line({ Pos + FVector2D(0.f, S.Y * 0.55f), Pos + FVector2D(S.X, S.Y * 0.55f) }, Color, 1.5f);
			Pos.Y += S.Y + 4.f;
		}
	}

	// 키 안내: 오른쪽 아래부터 위로 쌓는다
	if (bDrawKeyHints && KeyHintLines.Num() > 0)
	{
		const FSlateFontInfo KeyFont = Outlined(FCoreStyle::GetDefaultFontStyle("Bold", KeyHintFontSize));
		const FSlateFontInfo LabelFont = Outlined(FCoreStyle::GetDefaultFontStyle("Regular", KeyHintFontSize));
		float KeyColW = 0.f;
		for (const FKeyHintLine& L : KeyHintLines)
			KeyColW = FMath::Max(KeyColW, (float)Measure->Measure(L.Keys, KeyFont).X);
		float LabelColW = 0.f;
		for (const FKeyHintLine& L : KeyHintLines)
			LabelColW = FMath::Max(LabelColW, (float)Measure->Measure(L.Label, LabelFont).X);
		const float RowH = Measure->Measure(TEXT("가A"), LabelFont).Y + 4.f;
		const float Left = Size.X - KeyHintMargin.X - LabelColW - 12.f - KeyColW;
		float Y = Size.Y - KeyHintMargin.Y - RowH * KeyHintLines.Num();
		Panel(FVector2D(Left, Y), FVector2D(KeyColW + 12.f + LabelColW, RowH * KeyHintLines.Num() - 4.f));
		for (const FKeyHintLine& L : KeyHintLines)
		{
			const float A = L.bHighlight ? 1.f : 0.9f;
			const FLinearColor KeyColor = L.bHighlight ? ObjectiveColor : FLinearColor(1.f, 1.f, 1.f, A);
			const float KeyW = Measure->Measure(L.Keys, KeyFont).X;
			Text(L.Keys, FVector2D(Left + KeyColW - KeyW, Y), KeyFont, KeyColor);
			Text(L.Label, FVector2D(Left + KeyColW + 12.f, Y), LabelFont, FLinearColor(1.f, 1.f, 1.f, A));
			Y += RowH;
		}
	}

	// 목표 위 "F 상호작용"
	if (bPaintInteract)
	{
		const FSlateFontInfo Font = Outlined(FCoreStyle::GetDefaultFontStyle("Bold", ObjectiveFontSize + 2));
		const FString Str = FString::Printf(TEXT("[%s] 상호작용"), *InteractKeyName);
		const FVector2D S = Measure->Measure(Str, Font);
		Text(Str, PaintInteractPos - FVector2D(S.X * 0.5f, S.Y + 24.f), Font, ObjectiveColor);
	}

	// 목표 찾기: 화면 안이면 마름모 + 거리, 밖이면 테두리 화살표 + 거리
	if (bPaintMarker || bPaintEdgeArrow)
	{
		FLinearColor Color = ObjectiveColor;
		Color.A = FMath::Clamp(PaintPingAlpha * 1.2f, 0.f, 1.f);
		const FVector2D P = PaintMarkerPos;
		const FSlateFontInfo Font = Outlined(FCoreStyle::GetDefaultFontStyle("Bold", ObjectiveFontSize - 2));
		const FString Dist = FString::Printf(TEXT("%.0f m"), PaintDistanceM);
		const FVector2D DS = Measure->Measure(Dist, Font);
		if (bPaintMarker)
		{
			const float R = 12.f;
			Line({ P + FVector2D(0, -R), P + FVector2D(R, 0), P + FVector2D(0, R), P + FVector2D(-R, 0), P + FVector2D(0, -R) }, Color, 2.5f);
			Text(Dist, P + FVector2D(-DS.X * 0.5f, R + 4.f), Font, Color);
		}
		else
		{
			const FVector2D Dir(FMath::Cos(PaintArrowAngle), FMath::Sin(PaintArrowAngle));
			const FVector2D Perp(-Dir.Y, Dir.X);
			const float L = 22.f, W = 14.f;
			const FVector2D Tip = P + Dir * L * 0.5f;
			const FVector2D Back = P - Dir * L * 0.5f;
			Line({ Back + Perp * W, Tip, Back - Perp * W, Back + Perp * W }, Color, 3.f);
			// 거리 글자는 화살표에서 화면 안쪽으로
			const FVector2D TextCenter = P - Dir * (L + 14.f);
			Text(Dist, TextCenter - DS * 0.5f, Font, Color);
		}
	}

	// 시작 안내 문구 (위쪽 가운데)
	if (PaintBannerAlpha > 0.f)
	{
		FSlateFontInfo Font = Outlined(FCoreStyle::GetDefaultFontStyle("Bold", StartBannerFontSize));
		Font.OutlineSettings.OutlineColor.A *= PaintBannerAlpha;	// 테두리도 같이 흐려지게
		const FString Str = StartBannerText.ToString();
		const FVector2D S = Measure->Measure(Str, Font);
		const FVector2D Pos(Size.X * 0.5f - S.X * 0.5f, Size.Y * StartBannerHeight - S.Y * 0.5f);
		Panel(Pos - FVector2D(12.f, 0.f), S + FVector2D(24.f, 0.f), PaintBannerAlpha);
		FLinearColor Color = ObjectiveColor;
		Color.A = PaintBannerAlpha;
		Text(Str, Pos, Font, Color);
	}

	// 다 끝나면 게임 규칙(GameMode)이 멈추고 완료 화면을 띄운다
	return Layer + 2;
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

	// 히트마커: 가운데 둘레 대각선 직선 4개
	if (bPaintHitMarker)
	{
		const FVector2D Diag[4] = { FVector2D(-1.f, -1.f), FVector2D(1.f, -1.f), FVector2D(-1.f, 1.f), FVector2D(1.f, 1.f) };
		const float Len = HitMarkerLength * HitPaintScale;
		for (const FVector2D& D : Diag)
		{
			const FVector2D Dir = D.GetSafeNormal();
			const TArray<FVector2D> Pts = { Center + Dir * HitPaintOffset, Center + Dir * (HitPaintOffset + Len) };
			FSlateDrawElement::MakeLines(OutDrawElements, Layer, PaintGeo, Pts, ESlateDrawEffect::None, HitPaintColor * Tint, true,
				FMath::Max(HitMarkerThickness * HitPaintScale, 0.5f) * AllottedGeometry.Scale);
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

	Layer = PaintObjectives(AllottedGeometry, OutDrawElements, Layer + 1, Tint);
	return Layer;
}
