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

	// 파티클 크기 배율
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ParticleScale = 1.f;

	// 맞은 면에서 바깥으로 띄워 낼 거리 (몸 속에 묻혀 안 보이는 것 방지)
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float ParticleOffset = 0.f;

	// 파티클의 위쪽(Z)을 맞은 면 바깥으로 향하게 (바닥용 효과를 벽·몸에 쓸 때)
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bParticleUpAlongNormal = false;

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
