#include "Misc/AutomationTest.h"
#include "Animation/ReadyPoseMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReadyPoseMathTest, "ZeroAngle.Anim.ReadyPose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FReadyPoseMathTest::RunTest(const FString& Parameters)
{
	// 벽 앞 허용 뻗기
	TestEqual(TEXT("벽 없음"), FReadyPoseMath::AllowedExtend(-1.f, 20.f, 60.f, 5.f), 1.f);
	TestEqual(TEXT("당김: 벽 없음 -> 그대로"), FReadyPoseMath::WallPullFwd(-1.f, 30.f, 18.f, 10.f), 30.f);
	TestEqual(TEXT("당김: 벽 멂 -> 그대로"), FReadyPoseMath::WallPullFwd(60.f, 30.f, 18.f, 10.f), 30.f);
	TestEqual(TEXT("당김: 벽 35cm -> 25cm"), FReadyPoseMath::WallPullFwd(35.f, 30.f, 18.f, 10.f), 25.f);
	TestEqual(TEXT("당김: 벽 20cm -> 최소 18cm"), FReadyPoseMath::WallPullFwd(20.f, 30.f, 18.f, 10.f), 18.f);
	TestEqual(TEXT("당김: 벽 0cm -> 최소 18cm"), FReadyPoseMath::WallPullFwd(0.f, 30.f, 18.f, 10.f), 18.f);
	TestEqual(TEXT("당김: 최소가 원래보다 크면 원래"), FReadyPoseMath::WallPullFwd(35.f, 30.f, 40.f, 10.f), 30.f);
	TestEqual(TEXT("벽 45cm: 반만"), FReadyPoseMath::AllowedExtend(45.f, 20.f, 60.f, 5.f), 0.5f, 0.001f);
	TestEqual(TEXT("벽이 하이 레디보다 가까움"), FReadyPoseMath::AllowedExtend(10.f, 20.f, 60.f, 5.f), 0.f);
	TestEqual(TEXT("벽이 멀다"), FReadyPoseMath::AllowedExtend(200.f, 20.f, 60.f, 5.f), 1.f);

	// 뻗기 속도
	TestEqual(TEXT("0.09초면 절반"), FReadyPoseMath::StepExtend(0.f, 1.f, 0.09f, 0.18f), 0.5f, 0.001f);
	TestEqual(TEXT("접기는 목표에서 멈춤"), FReadyPoseMath::StepExtend(1.f, 0.f, 1.f, 0.18f), 0.f);
	TestEqual(TEXT("목표를 넘지 않음"), FReadyPoseMath::StepExtend(0.9f, 1.f, 1.f, 0.18f), 1.f);

	// 다 뻗음 판정
	TestTrue(TEXT("0.985는 다 뻗음"), FReadyPoseMath::IsExtended(0.985f, 1.f));
	TestFalse(TEXT("0.9는 아직"), FReadyPoseMath::IsExtended(0.9f, 1.f));
	TestTrue(TEXT("벽 앞 허용치 도달"), FReadyPoseMath::IsExtended(0.5f, 0.5f));

	// 하이 레디 손 목표: 총구가 지정한 위치·방향에 온다
	{
		const FTransform Body(FRotator(0.f, 90.f, 0.f), FVector(0.f, 10.f, 130.f));
		const FVector Offset(25.f, 12.f, 5.f);
		const FRotator MuzzleRot(80.f, 0.f, 0.f);
		const FTransform MuzzleInHand(FRotator(5.f, -10.f, 20.f), FVector(15.f, 2.f, 8.f));
		const FTransform Hand = FReadyPoseMath::ReadyHandTarget(Body, Offset, MuzzleRot, MuzzleInHand);
		const FTransform Muzzle = MuzzleInHand * Hand;
		const FVector WantPos = Body.TransformPosition(Offset);
		const FVector WantDir = Body.TransformVectorNoScale(MuzzleRot.Vector());
		TestTrue(TEXT("총구 위치"), Muzzle.GetLocation().Equals(WantPos, 0.1));
		TestTrue(TEXT("총구 방향"), FVector::DotProduct(Muzzle.GetUnitAxis(EAxis::X), WantDir) > 0.999);
	}
	return true;
}

#endif
