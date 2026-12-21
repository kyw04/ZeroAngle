#include "Misc/AutomationTest.h"
#include "Objective/ObjectiveMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FObjectiveMathTest, "ZeroAngle.HUD.ObjectiveMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FObjectiveMathTest::RunTest(const FString& Parameters)
{
	// 상호작용: 거리 안 + 대략 그쪽을 봄 (아주 가까우면 각도 무시)
	const FVector Fwd(1, 0, 0);
	TestTrue(TEXT("앞 150 -> 가능"), FObjectiveMath::CanInteract(FVector::ZeroVector, Fwd, FVector(150, 0, 0), 200.f, 60.f));
	TestFalse(TEXT("앞 250 -> 멂"), FObjectiveMath::CanInteract(FVector::ZeroVector, Fwd, FVector(250, 0, 0), 200.f, 60.f));
	TestFalse(TEXT("옆 150 -> 안 봄"), FObjectiveMath::CanInteract(FVector::ZeroVector, Fwd, FVector(0, 150, 0), 200.f, 60.f));
	TestTrue(TEXT("옆 40 -> 아주 가까움"), FObjectiveMath::CanInteract(FVector::ZeroVector, Fwd, FVector(0, 40, 0), 200.f, 60.f));
	TestTrue(TEXT("높이 차 조금은 허용"), FObjectiveMath::CanInteract(FVector::ZeroVector, Fwd, FVector(150, 0, 120), 200.f, 60.f));
	TestFalse(TEXT("위층(높이 차 큼) -> 불가"), FObjectiveMath::CanInteract(FVector::ZeroVector, Fwd, FVector(100, 0, 300), 200.f, 60.f));

	// 화면 테두리 화살표
	const FVector2D Size(1000, 500);
	FVector2D Pos; float Angle = 0.f;
	TestFalse(TEXT("화면 안 -> 화살표 없음"), FObjectiveMath::EdgeArrow(FVector2D(500, 250), false, Size, 40.f, Pos, Angle));
	TestTrue(TEXT("오른쪽 밖 -> 화살표"), FObjectiveMath::EdgeArrow(FVector2D(1500, 250), false, Size, 40.f, Pos, Angle));
	TestTrue(TEXT("오른쪽 밖 위치"), Pos.Equals(FVector2D(960, 250), 0.5));
	TestEqual(TEXT("오른쪽 밖 각도 0"), Angle, 0.f, 1e-3f);
	FObjectiveMath::EdgeArrow(FVector2D(500, -300), false, Size, 40.f, Pos, Angle);
	TestEqual(TEXT("위 밖 -> 위 테두리"), Pos.Y, 40.0, 0.5);
	// 카메라 뒤: 투영점이 화면 아래쪽 가운데 근처로 나와도 방향을 뒤집어 위 테두리에 붙인다
	TestTrue(TEXT("뒤 -> 화살표"), FObjectiveMath::EdgeArrow(FVector2D(500, 260), true, Size, 40.f, Pos, Angle));
	TestEqual(TEXT("뒤 -> 위 테두리"), Pos.Y, 40.0, 0.5);
	TestTrue(TEXT("뒤 + 화면 안 좌표도 밖 취급"), FObjectiveMath::EdgeArrow(FVector2D(700, 250), true, Size, 40.f, Pos, Angle));
	TestEqual(TEXT("뒤 + 오른쪽 -> 왼쪽 테두리"), Pos.X, 40.0, 0.5);

	// 찾기 반짝임 세기
	TestEqual(TEXT("시작 전 0"), FObjectiveMath::PingAlpha(-0.1f, 2.5f, 2.f), 0.f);
	TestEqual(TEXT("끝난 뒤 0"), FObjectiveMath::PingAlpha(3.0f, 2.5f, 2.f), 0.f);
	const float Mid = FObjectiveMath::PingAlpha(1.0f, 2.5f, 2.f);
	TestTrue(TEXT("중간 0.55~1"), Mid >= 0.55f && Mid <= 1.f);
	TestTrue(TEXT("끝 무렵 흐려짐"), FObjectiveMath::PingAlpha(2.45f, 2.5f, 2.f) < 0.2f);

	// 다음 미션
	TestEqual(TEXT("첫 미완료"), FObjectiveMath::FirstUndone({ true, true, false, false }), 2);
	TestEqual(TEXT("전부 완료"), FObjectiveMath::FirstUndone({ true, true }), (int32)INDEX_NONE);
	TestEqual(TEXT("비어 있음"), FObjectiveMath::FirstUndone({}), (int32)INDEX_NONE);
	return true;
}

#endif
