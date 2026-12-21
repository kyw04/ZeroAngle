#include "Misc/AutomationTest.h"
#include "UI/HudFeedbackMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHudFeedbackMathTest, "ZeroAngle.HUD.FeedbackMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FHudFeedbackMathTest::RunTest(const FString& Parameters)
{
	FHealthTrail T; T.Update(1.f, 0.f, 0.5f, 1.f);
	T.Update(0.75f, 0.016f, 0.5f, 1.f);
	TestEqual(TEXT("맞은 직후 꼬리 유지"), T.Trail, 1.f);
	T.Update(0.75f, 0.4f, 0.5f, 1.f);
	TestEqual(TEXT("머무는 중"), T.Trail, 1.f);
	T.Update(0.75f, 0.2f, 0.5f, 1.f); T.Update(0.75f, 0.5f, 0.5f, 1.f);
	TestTrue(TEXT("줄어드는 중"), T.Trail < 1.f && T.Trail > 0.75f);
	T.Update(0.75f, 1.0f, 0.5f, 1.f);
	TestEqual(TEXT("따라붙음"), T.Trail, 0.75f);
	T.Update(0.9f, 0.1f, 0.5f, 1.f);
	TestEqual(TEXT("회복은 꼬리 없음"), T.Trail, 0.9f);

	TestEqual(TEXT("정면=0"), FHitDirection::ScreenAngle(FVector::ZeroVector, 0.f, FVector(100, 0, 0)), 0.f, 1e-3f);
	TestEqual(TEXT("오른쪽=+90"), FHitDirection::ScreenAngle(FVector::ZeroVector, 0.f, FVector(0, 100, 0)), HALF_PI, 1e-3f);
	TestEqual(TEXT("뒤=180"), FMath::Abs(FHitDirection::ScreenAngle(FVector::ZeroVector, 0.f, FVector(-100, 0, 0))), PI, 1e-3f);
	TestEqual(TEXT("yaw 90에서 앞쪽(+Y)=0"), FHitDirection::ScreenAngle(FVector::ZeroVector, 90.f, FVector(0, 100, 0)), 0.f, 1e-3f);
	return true;
}

#endif
