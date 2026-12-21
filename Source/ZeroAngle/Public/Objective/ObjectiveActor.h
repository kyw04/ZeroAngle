#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ObjectiveActor.generated.h"

class UStaticMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class EObjectiveKind : uint8
{
	Pickup	UMETA(DisplayName = "줍기"),	// 완료하면 사라진다
	Press	UMETA(DisplayName = "누르기"),	// 완료해도 남는다
};

// 레벨에 놓는 미션 목표. Order 순서대로 하나씩 진행한다 (UObjectiveSubsystem)
UCLASS()
class ZEROANGLE_API AObjectiveActor : public AActor
{
	GENERATED_BODY()

public:
	AObjectiveActor();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = Objective)
	TObjectPtr<UStaticMeshComponent> Mesh;

	// 미션 목록에 뜨는 이름
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Objective)
	FText Title = FText::FromString(TEXT("목표"));

	// 진행 순서 (작은 것부터). 같으면 레벨에 놓인 순서
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Objective)
	int32 Order = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Objective)
	EObjectiveKind Kind = EObjectiveKind::Press;

	// 찾기(F) 때 메시 위에 씌우는 반짝임 (스칼라 파라미터 "Alpha")
	UPROPERTY(EditAnywhere, Category = Objective)
	TObjectPtr<UMaterialInterface> PingMaterial;

	// 화면 마커·안내 문구를 띄울 높이 (액터 기준)
	UPROPERTY(EditAnywhere, Category = Objective)
	float MarkerHeight = 80.f;

	bool IsDone() const { return bDone; }
	void Complete();
	void SetHighlight(float Alpha);
	FVector GetMarkerLocation() const { return GetActorLocation() + FVector(0.f, 0.f, MarkerHeight); }

	UFUNCTION(BlueprintImplementableEvent, Category = Objective)
	void OnCompleted();

private:
	bool bDone = false;
	float LastAlpha = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PingMID;
};
