#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ShellCasing.generated.h"

// 쏠 때 총에서 튀어나와 떨어지는 탄피. 물리로 튀고, 바닥에 처음 닿을 때(와 크게 튈 때) 소리를 낸다. 몇 초 뒤 사라진다.
// 충돌은 바닥·벽(WorldStatic/WorldDynamic)만 막고 캐릭터·탄·카메라·엄폐 검사는 무시한다.
UCLASS()
class ZEROANGLE_API AShellCasing : public AActor
{
	GENERATED_BODY()

public:
	AShellCasing();

	// 스폰 직후 한 번 부른다. Velocity·Spin은 월드 기준(cm/s, 도/s)
	void Launch(class UStaticMesh* InMesh, const TArray<TObjectPtr<class USoundBase>>& InSounds, const FVector& Velocity, const FVector& Spin);

protected:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<class UStaticMeshComponent> Mesh;

	UFUNCTION()
	void OnHit(UPrimitiveComponent* HitComp, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UPROPERTY()
	TArray<TObjectPtr<class USoundBase>> Sounds;

	int32 SoundsPlayed = 0;
	float LastSoundTime = -1.f;
};
