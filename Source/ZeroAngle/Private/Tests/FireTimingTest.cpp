#include "Misc/AutomationTest.h"
#include "Weapon/FireGate.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFireGateTest, "ZeroAngle.Weapon.FireGate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFireGateTest::RunTest(const FString& Parameters)
{
	{
		FFireGate Gate;
		TestFalse(TEXT("탄 0 -> 발사 불가"), Gate.CanFire(0.0, 0, false, false));
		TestTrue(TEXT("탄 1 -> 발사 가능"), Gate.CanFire(0.0, 1, false, false));
	}
	{
		FFireGate Gate;
		Gate.OnFired(0.0, 600.f);
		TestFalse(TEXT("600RPM 0.09초 -> 불가"), Gate.CanFire(0.09, 10, false, false));
		TestTrue(TEXT("600RPM 0.1초 -> 가능"), Gate.CanFire(0.1, 10, false, false));
	}
	{
		FFireGate Gate;
		TestFalse(TEXT("재장전 중 -> 불가"), Gate.CanFire(0.0, 10, true, false));
		TestFalse(TEXT("교체 중 -> 불가"), Gate.CanFire(0.0, 10, false, true));
	}
	{
		FFireGate Gate;
		Gate.OnFired(0.0, 0.f);
		TestTrue(TEXT("RPM 0 이하는 간격 없음(크래시 없음)"), Gate.CanFire(0.0, 10, false, false));
	}
	return true;
}

#endif
