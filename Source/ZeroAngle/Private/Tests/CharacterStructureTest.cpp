#include "Misc/AutomationTest.h"
#include "Camera/CameraComponent.h"
#include "AI/Enemy.h"
#include "Character/HealthComponent.h"
#include "Player/PlayerCharacter.h"
#include "Player/PlayerHealthComponent.h"
#include "Character/ShooterCharacter.h"
#include "Character/ShooterMoveComponent.h"
#include "Weapon/ShooterWeaponComponent.h"
#include "UObject/CoreRedirects.h"

#if WITH_DEV_AUTOMATION_TESTS

// 공용 몸(AShooterCharacter) 아래 플레이어(APlayerCharacter)와 적(AEnemy)이 나뉘어 있는지
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterStructureTest, "ZeroAngle.CharacterStructure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCharacterStructureTest::RunTest(const FString& Parameters)
{
	const AEnemy* EnemyCDO = GetDefault<AEnemy>();
	TestFalse(TEXT("적은 플레이어가 아님"), AEnemy::StaticClass()->IsChildOf(APlayerCharacter::StaticClass()));
	TestTrue(TEXT("적은 공용 몸"), AEnemy::StaticClass()->IsChildOf(AShooterCharacter::StaticClass()));
	TestNull(TEXT("적에 카메라 없음"), EnemyCDO->FindComponentByClass<UCameraComponent>());
	TestTrue(TEXT("적 체력은 공용 체력 그대로"),
		EnemyCDO->GetHealthComp() && EnemyCDO->GetHealthComp()->GetClass() == UHealthComponent::StaticClass());

	const APlayerCharacter* PlayerCDO = GetDefault<APlayerCharacter>();
	TestTrue(TEXT("플레이어 체력은 회복 체력"),
		PlayerCDO->GetHealthComp() && PlayerCDO->GetHealthComp()->IsA<UPlayerHealthComponent>());
	TestNotNull(TEXT("플레이어 카메라"), PlayerCDO->GetCamera());
	if (PlayerCDO->GetHealthComp())
		TestEqual(TEXT("플레이어 체력 서브오브젝트 이름 유지"), PlayerCDO->GetHealthComp()->GetFName(), FName(TEXT("PlayerHealth")));
	if (EnemyCDO->GetHealthComp())
		TestEqual(TEXT("적 체력 서브오브젝트 이름 유지"), EnemyCDO->GetHealthComp()->GetFName(), FName(TEXT("Health")));

	UClass* PlayerBP = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprint/BP_TPSPlayer.BP_TPSPlayer_C"));
	TestTrue(TEXT("BP_TPSPlayer 부모가 플레이어"), PlayerBP && PlayerBP->IsChildOf(APlayerCharacter::StaticClass()));

	// 옛 클래스 이름이 새 이름으로 이어지는지 (맵·BP에 저장된 컴포넌트)
	const TPair<const TCHAR*, const TCHAR*> Redirects[] = {
		{ TEXT("/Script/ZeroAngle.PlayerWeaponComponent"), TEXT("/Script/ZeroAngle.ShooterWeaponComponent") },
		{ TEXT("/Script/ZeroAngle.PlayerMoveComponent"), TEXT("/Script/ZeroAngle.ShooterMoveComponent") },
		{ TEXT("/Script/ZeroAngle.PlayerCoverComponent"), TEXT("/Script/ZeroAngle.ShooterCoverComponent") },
		{ TEXT("/Script/ZeroAngle.PlayerBaseComponent"), TEXT("/Script/ZeroAngle.ShooterComponentBase") },
		{ TEXT("/Script/ZeroAngle.PlayerBaseComp"), TEXT("/Script/ZeroAngle.ShooterComponentBase") },
		{ TEXT("/Script/ZeroAngle.MoveComponent"), TEXT("/Script/ZeroAngle.ShooterMoveComponent") },
		{ TEXT("/Script/ZeroAngle.TPSPlayer"), TEXT("/Script/ZeroAngle.PlayerCharacter") },
		{ TEXT("/Script/ZeroAngle.EnemyHealthComponent"), TEXT("/Script/ZeroAngle.HealthComponent") },
	};
	for (const TPair<const TCHAR*, const TCHAR*>& R : Redirects)
	{
		TestEqual(FString::Printf(TEXT("리다이렉트 %s"), R.Key),
			FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Class, FCoreRedirectObjectName(R.Key)).ToString(),
			FString(R.Value));
	}

	UClass* EnemyBP = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprint/BP_Enemy.BP_Enemy_C"));
	const AActor* EnemyBPCDO = EnemyBP ? EnemyBP->GetDefaultObject<AActor>() : nullptr;
	TestTrue(TEXT("BP_Enemy 이동 부품"), EnemyBPCDO && EnemyBPCDO->FindComponentByClass<UShooterMoveComponent>());
	const UShooterWeaponComponent* EnemyWeapon = EnemyBPCDO ? EnemyBPCDO->FindComponentByClass<UShooterWeaponComponent>() : nullptr;
	TestTrue(TEXT("BP_Enemy 무기 부품 이름 유지"), EnemyWeapon && EnemyWeapon->GetFName() == FName(TEXT("WeaponComp")));
	return true;
}

#endif
