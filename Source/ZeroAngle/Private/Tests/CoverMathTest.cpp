#include "Misc/AutomationTest.h"
#include "CoverMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCoverMathTest, "ZeroAngle.Cover.Math",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FCoverMathTest::RunTest(const FString& Parameters)
{
	// 벽이 +X쪽에 있고, 캐릭터는 벽 앞(-X쪽)에 있다. 법선은 벽에서 캐릭터 쪽.
	const FVector N(-1.0f, 0.0f, 0.0f);
	const FVector R = FCoverMath::WallRight(N);

	TestEqual(TEXT("WallRight"), R, FVector(0.0f, 1.0f, 0.0f)); // 벽(+X)을 바라볼 때 오른쪽은 +Y

	TestEqual(TEXT("눈 막힘 -> High"), FCoverMath::ClassifyHeight(true, true), ECoverHeight::High);
	TestEqual(TEXT("허리만 막힘 -> Low"), FCoverMath::ClassifyHeight(false, true), ECoverHeight::Low);
	TestEqual(TEXT("안 막힘 -> None"), FCoverMath::ClassifyHeight(false, false), ECoverHeight::None);

	TestFalse(TEXT("0.14초 -> 안 붙음"), FCoverMath::ShouldAttach(0.14f, false, false));
	TestTrue(TEXT("0.15초 -> 붙음"), FCoverMath::ShouldAttach(0.15f, false, false));
	TestFalse(TEXT("조준 중 -> 안 붙음"), FCoverMath::ShouldAttach(1.0f, true, false));
	TestFalse(TEXT("전력질주 중 -> 안 붙음"), FCoverMath::ShouldAttach(1.0f, false, true));

	FCoverInfo Info;
	Info.WallNormal = N;
	Info.Height = ECoverHeight::Low;

	TestEqual(TEXT("벽 쪽 입력 -> Stay"), FCoverMath::DecideMove(-N, Info), ECoverMove::Stay);
	TestEqual(TEXT("입력 없음 -> Stay"), FCoverMath::DecideMove(FVector::ZeroVector, Info), ECoverMove::Stay);
	TestEqual(TEXT("벽에서 멀어짐 -> Leave"), FCoverMath::DecideMove(N, Info), ECoverMove::Leave);
	TestEqual(TEXT("오른쪽 -> MoveRight"), FCoverMath::DecideMove(R, Info), ECoverMove::MoveRight);
	TestEqual(TEXT("왼쪽 -> MoveLeft"), FCoverMath::DecideMove(-R, Info), ECoverMove::MoveLeft);
	TestEqual(TEXT("대각선 바깥 0.7 -> Leave"), FCoverMath::DecideMove((N + R).GetSafeNormal(), Info), ECoverMove::Leave);
	TestEqual(TEXT("대각선 벽 쪽 -> MoveRight"), FCoverMath::DecideMove((-N + R).GetSafeNormal(), Info), ECoverMove::MoveRight);

	{
		FCoverInfo Edge = Info;
		Edge.bAtRightEdge = true;
		TestEqual(TEXT("오른쪽 끝에서 오른쪽 -> BlockedRight"), FCoverMath::DecideMove(R, Edge), ECoverMove::BlockedRight);
		TestEqual(TEXT("오른쪽 끝에서 왼쪽 -> MoveLeft"), FCoverMath::DecideMove(-R, Edge), ECoverMove::MoveLeft);
	}
	{
		FCoverInfo Edge = Info;
		Edge.bAtLeftEdge = true;
		TestEqual(TEXT("왼쪽 끝에서 왼쪽 -> BlockedLeft"), FCoverMath::DecideMove(-R, Edge), ECoverMove::BlockedLeft);
	}

	{
		FCoverInfo Low = Info;
		TestTrue(TEXT("Low 가운데 조준 가능"), FCoverMath::CanAim(Low));

		FCoverInfo High = Info;
		High.Height = ECoverHeight::High;
		TestFalse(TEXT("High 가운데 조준 불가"), FCoverMath::CanAim(High));
		High.bAtLeftEdge = true;
		TestTrue(TEXT("High 왼쪽 끝 조준 가능"), FCoverMath::CanAim(High));
		High.bAtLeftEdge = false;
		High.bAtRightEdge = true;
		TestTrue(TEXT("High 오른쪽 끝 조준 가능"), FCoverMath::CanAim(High));

		FCoverInfo NoCover;
		TestFalse(TEXT("엄폐 아님 조준 판정 불가"), FCoverMath::CanAim(NoCover));
	}

	TestFalse(TEXT("Low 웅크리기 토글 불가"), FCoverMath::CanToggleCrouch(ECoverHeight::Low));
	TestTrue(TEXT("High 웅크리기 토글 가능"), FCoverMath::CanToggleCrouch(ECoverHeight::High));

	TestFalse(TEXT("모서리 0.29초"), FCoverMath::ShouldTurnCorner(0.29f, true));
	TestTrue(TEXT("모서리 0.3초"), FCoverMath::ShouldTurnCorner(0.3f, true));
	TestFalse(TEXT("모서리 없음"), FCoverMath::ShouldTurnCorner(1.0f, false));

	return true;
}

#endif
