#include "Misc/AutomationTest.h"
#include "Weapon/RecoilModel.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAimedPerfectShotsTest, "ZeroAngle.Weapon.AimedPerfectShots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FAimedPerfectShotsTest::RunTest(const FString& Parameters)
{
	const FSpreadSettings S;
	TestEqual(TEXT("조준 첫 발"), FRecoilModel::NextAimedStreak(S, EAimState::Shoulder, 0, 99.0), 1);
	TestEqual(TEXT("조준 연속 셋째 발"), FRecoilModel::NextAimedStreak(S, EAimState::Shoulder, 2, 0.2), 3);
	TestEqual(TEXT("0.5초 지나면 다시 1"), FRecoilModel::NextAimedStreak(S, EAimState::ADS, 3, 0.6), 1);
	TestEqual(TEXT("조준 안 하면 0"), FRecoilModel::NextAimedStreak(S, EAimState::None, 2, 0.1), 0);

	for (int32 i = 1; i <= 3; ++i)
		TestTrue(FString::Printf(TEXT("조준 %d번째 발은 정확"), i), FRecoilModel::IsPerfectAimedShot(S, EAimState::Shoulder, i));
	TestTrue(TEXT("정조준 첫 발도 정확"), FRecoilModel::IsPerfectAimedShot(S, EAimState::ADS, 1));
	TestFalse(TEXT("넷째 발은 기존 퍼짐"), FRecoilModel::IsPerfectAimedShot(S, EAimState::Shoulder, 4));
	TestFalse(TEXT("조준 안 하면 기존 퍼짐"), FRecoilModel::IsPerfectAimedShot(S, EAimState::None, 1));
	TestFalse(TEXT("셈 0은 정확하지 않음"), FRecoilModel::IsPerfectAimedShot(S, EAimState::Shoulder, 0));
	return true;
}

#endif
