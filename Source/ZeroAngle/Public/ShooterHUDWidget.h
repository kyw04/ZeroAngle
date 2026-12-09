#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "WeaponTypes.h"
#include "ShooterHUDWidget.generated.h"

class UPlayerWeaponComponent;
class USoundBase;

// 크로스헤어(퍼짐 반영, 정조준에선 숨김), 히트마커(부위별 색·소리), 탄약 표시를 직접 그리는 HUD
UCLASS()
class ZEROANGLE_API UShooterHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// 플레이어의 무기 컴포넌트에 연결한다 (CreateWidget 직후 호출)
	void Init(UPlayerWeaponComponent* InWeaponComp, class UCameraComponent* InCamera);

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

protected:
	virtual void NativeConstruct() override;
	virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	                          FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
	                          bool bParentEnabled) const override;

private:
	UFUNCTION()
	void HandleHitConfirmed(EHitKind Kind);

	TWeakObjectPtr<UPlayerWeaponComponent> WeaponComp;
	TWeakObjectPtr<UCameraComponent> Camera;

	// 블루프린트 위젯은 C++ NativeTick이 기본으로 돌지 않으므로, 상태는 Paint에서 직접 읽는다.
	EHitKind LastHitKind = EHitKind::None;
	double HitStartTime = -1000.0;
};
