#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Weapon/WeaponTypes.h"
#include "UI/HudFeedbackMath.h"
#include "ShooterHUDWidget.generated.h"

class UShooterWeaponComponent;
class APlayerCharacter;
class UCameraComponent;
class UImage;
class UTextBlock;
class USoundBase;

// 크로스헤어(퍼짐 반영, 정조준에선 숨김), 히트마커(부위별 색·소리), 탄약 표시.
// 위젯 블루프린트(WBP_ShooterHUD)에 아래 이름의 위젯을 배치하면 코드가 갱신한다. 없는 위젯은 건너뛴다.
UCLASS()
class ZEROANGLE_API UShooterHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 플레이어의 무기 컴포넌트에 연결한다 (CreateWidget 직후 호출)
	void Init(UShooterWeaponComponent* InWeaponComp, UCameraComponent* InCamera);

	// 플레이어 몸의 맞음 알림에 연결한다 (Init 다음에 호출). 번쩍임과 맞은 방향 표시를 띄운다.
	void BindBody(APlayerCharacter* Body);

	// 매 프레임 플레이어가 호출한다. (블루프린트 위젯은 C++ NativeTick이 기본으로 돌지 않는다)
	void UpdateHUD(float DeltaTime);

	// 히트마커 연출을 블루프린트에서 덧붙일 수 있는 훅
	UFUNCTION(BlueprintImplementableEvent)
	void OnHitConfirmed(EHitKind Kind);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Sound)
	TObjectPtr<USoundBase> HitSoundBody;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Sound)
	TObjectPtr<USoundBase> HitSoundHead;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Sound)
	TObjectPtr<USoundBase> HitSoundKill;

	// 히트마커 표시 시간
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = HUD)
	float HitMarkerTime = 0.25f;

	// 미션 목록 (왼쪽 위)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	bool bDrawObjectives = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	FVector2D ObjectiveListPos = FVector2D(40.f, 40.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	int32 ObjectiveFontSize = 20;
	// 미션 목록·키 안내 뒤에 까는 반투명 어두운 판 (밝은 배경에서도 글자가 보이게)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	FLinearColor PanelColor = FLinearColor(0.f, 0.f, 0.f, 0.55f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	float PanelPadding = 12.f;
	// 목표 찾기 화살표를 화면 가장자리에서 얼마나 안쪽에 둘지 (px)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	float ObjectiveEdgeMargin = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Objective")
	FLinearColor ObjectiveColor = FLinearColor(1.f, 0.82f, 0.2f, 1.f);

	// 키 안내 (오른쪽 아래)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|KeyHints")
	bool bDrawKeyHints = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|KeyHints")
	FVector2D KeyHintMargin = FVector2D(40.f, 40.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|KeyHints")
	int32 KeyHintFontSize = 16;

	// 게임 시작 때 화면 위쪽 가운데에 잠깐 띄우는 안내 문구. 비우면 안 띄운다
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|StartBanner")
	FText StartBannerText = FText::FromString(TEXT("모든 미션을 달성하세요!"));
	// 보이는 시간(초, 나타나고 사라지는 시간 포함)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|StartBanner")
	float StartBannerDuration = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|StartBanner")
	int32 StartBannerFontSize = 34;
	// 화면 높이 대비 세로 위치 (0 = 맨 위)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|StartBanner")
	float StartBannerHeight = 0.18f;

	// 히트마커를 직선으로 그린다 (끄면 예전 화살촉 이미지 4개)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|HitMarker")
	bool bHitMarkerLines = true;
	// 선 두께 (px)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|HitMarker", meta = (ClampMin = "0.5"))
	float HitMarkerThickness = 2.f;
	// 선 길이 (px)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|HitMarker", meta = (ClampMin = "1"))
	float HitMarkerLength = 9.f;
	// 가운데에서 선 안쪽 끝까지 거리 (px, 대각선 방향)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|HitMarker")
	float HitMarkerGap = 10.f;
	// 사라지면서 바깥쪽으로 퍼지는 거리 (px)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|HitMarker")
	float HitMarkerSpread = 10.f;
	// 처치 때 크기 배율
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|HitMarker")
	float HitMarkerKillScale = 1.4f;

	// 크로스헤어 선 하나의 길이(px). 간격 계산에 쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = HUD)
	float CrosshairLineLength = 9.f;

	// 조준점 양옆 활 모양 게이지: 왼쪽 체력 호, 오른쪽 탄 눈금 (아래부터 차오름). 켜면 AmmoText 글자는 숨긴다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	bool bDrawSideGauges = true;
	// 게이지 반지름 (화면 높이 비율, 화면 가운데 기준)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	float GaugeRadius = 0.54f;
	// 호가 위아래로 펼쳐지는 각도 (도, 수평선 기준 한쪽)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	float GaugeHalfAngle = 34.f;
	// 전체 크기 배율 (선 굵기·눈금 길이)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	float GaugeThicknessScale = 1.f;
	// 채워진 부분 / 빈 부분 색
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	FLinearColor GaugeFillColor = FLinearColor(1.f, 1.f, 1.f, 0.95f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	FLinearColor GaugeEmptyColor = FLinearColor(1.f, 1.f, 1.f, 0.22f);
	// 탄 0발·장전 중 색
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Gauge")
	FLinearColor GaugeWarnColor = FLinearColor(1.f, 0.4f, 0.2f, 0.95f);

	// 체력 호의 붉은 꼬리: 맞은 뒤 머무는 시간 / 따라 줄어드는 시간(초)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float TrailHoldTime = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float TrailShrinkTime = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor TrailColor = FLinearColor(1.f, 0.25f, 0.2f, 0.9f);
	// 이 비율 미만이면 체력 호를 붉게
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float LowHealthRatio = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor LowHealthColor = FLinearColor(1.f, 0.2f, 0.15f, 0.95f);
	// 맞았을 때 화면 가장자리 번쩍임
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float HitFlashTime = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor HitFlashColor = FLinearColor(1.f, 0.f, 0.f, 0.35f);
	// 맞은 방향 표시: 보이는 시간, 원 반지름(화면 높이 비율, 게이지 반지름보다 크면 게이지 바깥), 호 반각(도), 색
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float HitIndicatorTime = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float HitIndicatorRadius = 0.36f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	float HitIndicatorHalfAngle = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "HUD|Health")
	FLinearColor HitIndicatorColor = FLinearColor(1.f, 0.15f, 0.1f, 0.9f);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;

	// WBP_ShooterHUD에 같은 이름으로 배치
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrosshairLeft;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrosshairRight;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrosshairUp;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrosshairDown;
	// 가운데 점 (무기를 들고 있으면 정조준에서도 보임)
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> CrosshairDot;
	// 히트마커: 가운데 둘레의 대각선 짧은 선 4개
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> HitMarkerTopLeft;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> HitMarkerTopRight;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> HitMarkerBottomLeft;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UImage> HitMarkerBottomRight;
	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> AmmoText;

private:
	UFUNCTION()
	void HandleHitConfirmed(EHitKind Kind);

	TWeakObjectPtr<UShooterWeaponComponent> WeaponComp;
	TWeakObjectPtr<UCameraComponent> Camera;

	EHitKind LastHitKind = EHitKind::None;
	double HitStartTime = -1000.0;

	// 게이지 그리기용 값 (UpdateHUD에서 갱신, NativePaint에서 그림)
	float GaugeHealthRatio = 1.f;
	int32 GaugeAmmo = 0;
	int32 GaugeMagSize = 0;
	bool bGaugeReloading = false;
	bool bGaugeHasWeapon = false;

	// 체력 알림
	void HandleBodyHit(float Damage, AActor* Source, FVector SourceLocation);
	struct FHitMarkerEntry
	{
		TWeakObjectPtr<AActor> Source;
		FVector Location = FVector::ZeroVector;
		double Time = 0.0;
	};
	TWeakObjectPtr<APlayerCharacter> BoundBody;
	FDelegateHandle BodyHitHandle;
	FHealthTrail HealthTrail;
	TArray<FHitMarkerEntry> HitIndicators;
	double LastBodyHitTime = -1000.0;
	// 그리기용 (UpdateHUD에서 갱신)
	float FlashAlpha = 0.f;
	// 히트마커 선 그리기용 (UpdateHUD에서 갱신)
	bool bPaintHitMarker = false;
	float HitPaintOffset = 0.f;		// 가운데에서 선 안쪽 끝까지
	float HitPaintScale = 1.f;
	FLinearColor HitPaintColor = FLinearColor::White;

	// 미션 그리기용 (UpdateHUD에서 갱신)
	struct FObjectiveLine
	{
		FString Text;
		int32 State = 0;	// 0 남음, 1 지금, 2 끝남
	};
	TArray<FObjectiveLine> PaintObjectiveLines;
	bool bPaintAllDone = false;
	float PaintPingAlpha = 0.f;
	bool bPaintMarker = false;		// 화면 안 마커(마름모)
	bool bPaintEdgeArrow = false;	// 화면 밖 화살표
	FVector2D PaintMarkerPos = FVector2D::ZeroVector;
	float PaintArrowAngle = 0.f;
	float PaintDistanceM = 0.f;
	float StartBannerTime = -1.f;	// 안내 문구를 띄운 뒤 지난 시간 (-1 = 아직 시작 전)
	float PaintBannerAlpha = 0.f;
	bool bPaintInteract = false;	// 목표 위 "F 상호작용"
	FVector2D PaintInteractPos = FVector2D::ZeroVector;
	bool bInteractOnScreen = false;

	// 키 안내 (입력 매핑에서 한 번 만든다)
	struct FKeyHintLine
	{
		FString ActionName;
		FString Label;
		FString Keys;
		bool bHighlight = false;
	};
	TArray<FKeyHintLine> KeyHintLines;
	FString InteractKeyName = TEXT("F");
	bool bKeyHintsBuilt = false;
	void BuildKeyHints(const APlayerCharacter* Body);
	void HandleObjectiveCompleted();
	bool bObjectiveSoundBound = false;
	void UpdateObjectives(const APlayerCharacter* Body);
	int32 PaintObjectives(const FGeometry& Geo, FSlateWindowElementList& Out, int32 Layer, const FLinearColor& Tint) const;
	TArray<FVector2D> PaintIndicators;	// X = 화면 각도(라디안), Y = 알파 배율
};
