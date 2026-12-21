#include "Misc/AutomationTest.h"
#include "Weapon/AimInputResolver.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAimInputResolverTest, "ZeroAngle.Aim.InputResolver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FAimInputResolverTest::RunTest(const FString& Parameters)
{
	{
		FAimInputResolver R;
		TestEqual(TEXT("None 누름 -> 견착"), R.OnPressed(EAimState::None), EAimState::Shoulder);
		TestEqual(TEXT("0.1초 탭 -> ADS"), R.OnReleased(EAimState::Shoulder, 0.1f), EAimState::ADS);
	}
	{
		FAimInputResolver R;
		R.OnPressed(EAimState::None);
		TestEqual(TEXT("정확히 0.2초는 홀드 -> None"), R.OnReleased(EAimState::Shoulder, 0.2f), EAimState::None);
	}
	{
		FAimInputResolver R;
		R.OnPressed(EAimState::None);
		TestEqual(TEXT("0.5초 홀드 -> None"), R.OnReleased(EAimState::Shoulder, 0.5f), EAimState::None);
	}
	{
		FAimInputResolver R;
		TestEqual(TEXT("ADS 누름 -> ADS 유지"), R.OnPressed(EAimState::ADS), EAimState::ADS);
		TestEqual(TEXT("ADS 탭 -> None"), R.OnReleased(EAimState::ADS, 0.1f), EAimState::None);
	}
	{
		FAimInputResolver R;
		R.OnPressed(EAimState::ADS);
		TestEqual(TEXT("ADS 홀드 무시 -> ADS"), R.OnReleased(EAimState::ADS, 0.5f), EAimState::ADS);
	}
	return true;
}

#endif
