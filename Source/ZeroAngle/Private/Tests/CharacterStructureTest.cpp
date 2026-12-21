#include "Misc/AutomationTest.h"
#include "Camera/CameraComponent.h"
#include "Enemy.h"
#include "HealthComponent.h"
#include "PlayerCharacter.h"
#include "PlayerHealthComponent.h"
#include "ShooterCharacter.h"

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
		TestEqual(TEXT("체력 서브오브젝트 이름"), PlayerCDO->GetHealthComp()->GetFName(), FName(TEXT("Health")));

	UClass* PlayerBP = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprint/BP_TPSPlayer.BP_TPSPlayer_C"));
	TestTrue(TEXT("BP_TPSPlayer 부모가 플레이어"), PlayerBP && PlayerBP->IsChildOf(APlayerCharacter::StaticClass()));
	return true;
}

#endif
