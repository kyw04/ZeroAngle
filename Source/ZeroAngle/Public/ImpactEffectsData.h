#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ImpactEffectsData.generated.h"

class UMaterialInterface;
class UNiagaraSystem;
class USoundBase;

// 표면 한 종류에 맞았을 때의 효과
USTRUCT(BlueprintType)
struct FImpactEffect
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UMaterialInterface> Decal;

	// 데칼 크기 (X = 깊이)
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector DecalSize = FVector(4.f, 6.f, 6.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UNiagaraSystem> Particles;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<USoundBase> Sound;
};

USTRUCT(BlueprintType)
struct FImpactEffectEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TEnumAsByte<EPhysicalSurface> Surface = SurfaceType_Default;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FImpactEffect Effect;
};

// 물리 재질 -> 탄착 효과 매핑
UCLASS(BlueprintType)
class ZEROANGLE_API UImpactEffectsData : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TArray<FImpactEffectEntry> Entries;

	// 매핑에 없는 표면
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FImpactEffect Default;

	const FImpactEffect& Find(EPhysicalSurface Surface) const
	{
		for (const FImpactEffectEntry& E : Entries)
		{
			if (E.Surface == Surface)
			{
				return E.Effect;
			}
		}
		return Default;
	}
};
