#include "Misc/AutomationTest.h"
#include "DamageMath.h"
#include "HealthComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHealthTest, "ZeroAngle.Health",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHealthTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("head 배율"), FDamageMath::Compute(20.f, TEXT("head"), 2.f), 40.f);
	TestEqual(TEXT("몸 배율 없음"), FDamageMath::Compute(20.f, TEXT("spine_03"), 2.f), 20.f);
	TestEqual(TEXT("본 이름 없음"), FDamageMath::Compute(20.f, NAME_None, 2.f), 20.f);

	{
		UHealthComponent* H = NewObject<UHealthComponent>(GetTransientPackage());
		int32 Deaths = 0;
		H->OnDeath.AddLambda([&Deaths]() { ++Deaths; });

		TestEqual(TEXT("시작 체력"), H->GetHealth(), 100.f);
		TestEqual(TEXT("30 피해는 Kill 아님(Body)"), H->ApplyDamage(30.f), EHitKind::Body);
		TestEqual(TEXT("70 남음"), H->GetHealth(), 70.f);
		TestEqual(TEXT("150 피해는 Kill"), H->ApplyDamage(150.f), EHitKind::Kill);
		TestEqual(TEXT("체력 0"), H->GetHealth(), 0.f);
		TestTrue(TEXT("사망"), H->IsDead());
		TestEqual(TEXT("OnDeath 1회"), Deaths, 1);

		TestEqual(TEXT("사망 후 피해는 None"), H->ApplyDamage(10.f), EHitKind::None);
		TestEqual(TEXT("체력 0 유지"), H->GetHealth(), 0.f);
		TestEqual(TEXT("OnDeath 추가 호출 없음"), Deaths, 1);

		H->ResetHealth();
		TestEqual(TEXT("리셋 후 체력"), H->GetHealth(), 100.f);
		TestFalse(TEXT("리셋 후 생존"), H->IsDead());
		TestEqual(TEXT("리셋 후 다시 사망 가능"), H->ApplyDamage(100.f), EHitKind::Kill);
		TestEqual(TEXT("OnDeath 2회"), Deaths, 2);
	}
	return true;
}

#endif
