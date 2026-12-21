#include "Misc/AutomationTest.h"
#include "Weapon/DamageMath.h"
#include "Character/HealthComponent.h"
#include "Character/HealthRegen.h"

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
		H->OnDeath.AddLambda([&Deaths](AActor*) { ++Deaths; });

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

	// 회복: Heal
	{
		UHealthComponent* H = NewObject<UHealthComponent>(GetTransientPackage());
		H->ApplyDamage(60.f);
		TestEqual(TEXT("Heal 30 → 30 오름"), H->Heal(30.f), 30.f);
		TestEqual(TEXT("체력 70"), H->GetHealth(), 70.f);
		TestEqual(TEXT("최대 넘지 않음"), H->Heal(100.f), 30.f);
		TestEqual(TEXT("체력 100"), H->GetHealth(), 100.f);
		H->ApplyDamage(200.f);
		TestEqual(TEXT("죽은 뒤 Heal 0"), H->Heal(10.f), 0.f);
		TestEqual(TEXT("죽은 뒤 체력 0 유지"), H->GetHealth(), 0.f);
	}

	// 공격자 정보와 비율
	{
		UHealthComponent* H = NewObject<UHealthComponent>(GetTransientPackage());
		AActor* Shooter = NewObject<AActor>(GetTransientPackage());
		AActor* GotDamagedBy = nullptr; float GotDelta = 0.f; AActor* GotKiller = nullptr;
		H->OnDamaged.AddLambda([&](float, float Delta, AActor* By) { GotDelta = Delta; GotDamagedBy = By; });
		H->OnDeath.AddLambda([&](AActor* Killer) { GotKiller = Killer; });

		H->ApplyDamage(30.f, Shooter);
		TestEqual(TEXT("피해 알림 Delta"), GotDelta, -30.f);
		TestTrue(TEXT("피해 알림에 쏜 쪽"), GotDamagedBy == Shooter);
		TestEqual(TEXT("비율 0.7"), H->GetHealthRatio(), 0.7f);
		H->Heal(10.f);
		TestTrue(TEXT("회복 알림은 쏜 쪽 없음"), GotDamagedBy == nullptr);
		H->ApplyDamage(500.f, Shooter);
		TestTrue(TEXT("죽음 알림에 쏜 쪽"), GotKiller == Shooter);
		TestEqual(TEXT("죽으면 비율 0"), H->GetHealthRatio(), 0.f);
	}

	// 회복: FHealthRegen::Step
	TestEqual(TEXT("대기 전 회복 없음"), FHealthRegen::Step(50.f, 100.f, 3.9f, 4.f, 25.f, 1.f), 50.f);
	TestEqual(TEXT("대기 뒤 1초 25"), FHealthRegen::Step(50.f, 100.f, 4.f, 4.f, 25.f, 1.f), 75.f);
	TestEqual(TEXT("최대에서 멈춤"), FHealthRegen::Step(90.f, 100.f, 10.f, 4.f, 25.f, 1.f), 100.f);
	TestEqual(TEXT("회복량 0이면 끔"), FHealthRegen::Step(50.f, 100.f, 10.f, 4.f, 0.f, 1.f), 50.f);
	return true;
}

#endif
