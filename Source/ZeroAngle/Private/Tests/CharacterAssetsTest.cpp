#include "Misc/AutomationTest.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Character/HealthComponent.h"
#include "Player/PlayerCharacter.h"
#include "UObject/UObjectHash.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace CharacterAssetsTest
{
	// 액터(또는 CDO) 아래에 있는 체력 컴포넌트 수: 옛 이름("PlayerHealth")으로 저장된 부품이 되살아나면 2가 된다
	int32 CountHealth(const UObject* Owner)
	{
		int32 Count = 0;
		ForEachObjectWithOuter(Owner, [&Count](UObject* Obj)
		{
			if (Obj->IsA<UHealthComponent>() && !Obj->HasAnyFlags(RF_ArchetypeObject | RF_ClassDefaultObject) )
				++Count;
		}, false);
		return Count;
	}
}

// 맵에 놓인 플레이어와 BP가 체력 컴포넌트를 하나만 갖는지 (서브오브젝트 이름 PlayerHealth → Health 변경 뒤)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAssetsTest, "ZeroAngle.CharacterAssets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCharacterAssetsTest::RunTest(const FString& Parameters)
{
	UClass* PlayerBP = LoadClass<AActor>(nullptr, TEXT("/Game/Blueprint/BP_TPSPlayer.BP_TPSPlayer_C"));
	if (!TestNotNull(TEXT("BP_TPSPlayer"), PlayerBP))
		return false;
	int32 CDOHealth = 0;
	ForEachObjectWithOuter(PlayerBP->GetDefaultObject(), [&CDOHealth](UObject* Obj) { if (Obj->IsA<UHealthComponent>()) ++CDOHealth; }, false);
	TestEqual(TEXT("BP_TPSPlayer 기본 객체의 체력 부품 수"), CDOHealth, 1);

	const TCHAR* Maps[] = { TEXT("/Game/Level/TestMap.TestMap"), TEXT("/Game/ModularSubwayTunnels/maps/Metro.Metro") };
	for (const TCHAR* MapPath : Maps)
	{
		const UWorld* World = LoadObject<UWorld>(nullptr, MapPath);
		if (!TestNotNull(FString::Printf(TEXT("맵 %s"), MapPath), World) || !World->PersistentLevel)
			continue;
		int32 Players = 0;
		for (const AActor* Actor : World->PersistentLevel->Actors)
		{
			if (!Actor || !Actor->IsA<APlayerCharacter>())
				continue;
			++Players;
			TArray<UHealthComponent*> Owned;
			Actor->GetComponents(Owned);
			TestEqual(FString::Printf(TEXT("%s %s 소유 체력 부품 수"), MapPath, *Actor->GetName()), Owned.Num(), 1);
			TestEqual(FString::Printf(TEXT("%s %s 하위 체력 객체 수"), MapPath, *Actor->GetName()), CharacterAssetsTest::CountHealth(Actor), 1);
		}
		TestTrue(FString::Printf(TEXT("%s에 플레이어가 놓여 있음"), MapPath), Players > 0);
	}
	return true;
}

#endif
