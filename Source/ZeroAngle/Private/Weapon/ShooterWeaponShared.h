// UShooterWeaponComponent를 기능별 .cpp로 나누며 둘 이상의 파일이 같이 쓰는 도우미와 콘솔 변수. 정의는 각 기능 파일에 있다.
#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"

// 캐릭터 메시에서 몽타주를 재생한다. Duration이 0보다 크면 그 시간에 끝나도록 재생 속도를 맞춘다.
inline void PlayCharacterMontage(const ACharacter* Character, UAnimMontage* Montage, float Duration = 0.f)
{
	UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (!Anim || !Montage)
	{
		return;
	}
	const float Rate = Duration > 0.f ? Montage->GetPlayLength() / Duration : 1.f;
	Anim->Montage_Play(Montage, Rate);
}

inline void StopCharacterMontage(const ACharacter* Character, UAnimMontage* Montage, float BlendOut = 0.2f)
{
	UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
	if (Anim && Montage)
	{
		Anim->Montage_Stop(BlendOut, Montage);
	}
}

extern TAutoConsoleVariable<float> CVarCoverPeekSpreadScale;
