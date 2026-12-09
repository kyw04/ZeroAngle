#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "WeaponTypes.h"
#include "ShooterHUDWidget.generated.h"

class UPlayerWeaponComponent;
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
	void Init(UPlayerWeaponComponent* InWeaponComp, UCameraComponent* InCamera);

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

	// 크로스헤어 선 하나의 길이(px). 간격 계산에 쓴다.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = HUD)
	float CrosshairLineLength = 9.f;

protected:
	virtual void NativeOnInitialized() override;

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

	TWeakObjectPtr<UPlayerWeaponComponent> WeaponComp;
	TWeakObjectPtr<UCameraComponent> Camera;

	EHitKind LastHitKind = EHitKind::None;
	double HitStartTime = -1000.0;
};
