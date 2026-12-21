#include "Misc/AutomationTest.h"
#include "Cover/CoverMath.h"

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

	// 키 입력: 카메라가 벽을 바라봄(앞 +X, 오른쪽 +Y)
	{
		const FVector CamF(1.0f, 0.0f, 0.0f), CamR(0.0f, 1.0f, 0.0f);
		TestEqual(TEXT("카메라가 벽을 봄 -> 부호 +1"), FCoverMath::KeyAlongSign(CamR, N), 1.0f);
		TestEqual(TEXT("카메라가 벽 반대를 봄 -> 부호 -1"), FCoverMath::KeyAlongSign(-CamR, N), -1.0f);
		TestEqual(TEXT("카메라가 벽을 따라 봄(수직) -> +1"), FCoverMath::KeyAlongSign(FVector(-1.0f, 0.0f, 0.0f), N), 1.0f);

		TestEqual(TEXT("D -> MoveRight"), FCoverMath::DecideKeyMove(FVector2D(0, 1), CamF, 1.0f, Info), ECoverMove::MoveRight);
		TestEqual(TEXT("A -> MoveLeft"), FCoverMath::DecideKeyMove(FVector2D(0, -1), CamF, 1.0f, Info), ECoverMove::MoveLeft);
		TestEqual(TEXT("부호 -1이면 D -> MoveLeft"), FCoverMath::DecideKeyMove(FVector2D(0, 1), CamF, -1.0f, Info), ECoverMove::MoveLeft);
		TestEqual(TEXT("S(벽에서 멀어짐) -> Leave"), FCoverMath::DecideKeyMove(FVector2D(-1, 0), CamF, 1.0f, Info), ECoverMove::Leave);
		TestEqual(TEXT("W(벽 쪽) -> Stay"), FCoverMath::DecideKeyMove(FVector2D(1, 0), CamF, 1.0f, Info), ECoverMove::Stay);
		TestEqual(TEXT("키 없음 -> Stay"), FCoverMath::DecideKeyMove(FVector2D(0, 0), CamF, 1.0f, Info), ECoverMove::Stay);
		TestEqual(TEXT("W+D -> MoveRight"), FCoverMath::DecideKeyMove(FVector2D(1, 1), CamF, 1.0f, Info), ECoverMove::MoveRight);
		TestEqual(TEXT("S+D -> Leave"), FCoverMath::DecideKeyMove(FVector2D(-1, 1), CamF, 1.0f, Info), ECoverMove::Leave);
		TestEqual(TEXT("카메라가 벽을 따라 볼 때 W -> Stay"), FCoverMath::DecideKeyMove(FVector2D(1, 0), FVector(0.0f, 1.0f, 0.0f), 1.0f, Info), ECoverMove::Stay);
		TestEqual(TEXT("카메라가 벽 반대를 볼 때 W -> Leave"), FCoverMath::DecideKeyMove(FVector2D(1, 0), -CamF, 1.0f, Info), ECoverMove::Leave);
		TestEqual(TEXT("카메라가 벽 반대를 볼 때 S -> Stay"), FCoverMath::DecideKeyMove(FVector2D(-1, 0), -CamF, 1.0f, Info), ECoverMove::Stay);
		const FVector Diag(-0.7071f, 0.7071f, 0.0f);
		TestEqual(TEXT("비스듬한 카메라, W가 벽에서 45도 멀어짐 -> Leave"), FCoverMath::DecideKeyMove(FVector2D(1, 0), Diag, 1.0f, Info), ECoverMove::Leave);
		FCoverInfo Edge = Info;
		Edge.bAtRightEdge = true;
		TestEqual(TEXT("오른쪽 끝에서 D -> BlockedRight"), FCoverMath::DecideKeyMove(FVector2D(0, 1), CamF, 1.0f, Edge), ECoverMove::BlockedRight);
		TestEqual(TEXT("오른쪽 끝에서 A -> MoveLeft"), FCoverMath::DecideKeyMove(FVector2D(0, -1), CamF, 1.0f, Edge), ECoverMove::MoveLeft);
	}

	TestFalse(TEXT("모서리 0.29초"), FCoverMath::ShouldTurnCorner(0.29f, true));
	TestTrue(TEXT("모서리 0.3초"), FCoverMath::ShouldTurnCorner(0.3f, true));
	TestFalse(TEXT("모서리 없음"), FCoverMath::ShouldTurnCorner(1.0f, false));

	TestEqual(TEXT("골반 66, 목표 53, 강도 1 -> 13 내림"), FCoverMath::LowCoverPelvisDrop(66.f, 53.f, 1.f), 13.f, 0.001f);
	TestEqual(TEXT("강도 0.5 -> 절반"), FCoverMath::LowCoverPelvisDrop(66.f, 53.f, 0.5f), 6.5f, 0.001f);
	TestEqual(TEXT("목표보다 낮으면 그대로"), FCoverMath::LowCoverPelvisDrop(50.f, 53.f, 1.f), 0.f);
	TestEqual(TEXT("강도는 0~1로 자름"), FCoverMath::LowCoverPelvisDrop(66.f, 53.f, 2.f), 13.f, 0.001f);

	{
		const FCoverMoveCurve Lin = FCoverMath::MakeMoveCurve({ 0.f, 50.f, 100.f }, 2.f);
		TestEqual(TEXT("곡선: 등속이면 절반 시간에 0.5"), Lin.Evaluate(1.f), 0.5f, 0.001f);
		TestEqual(TEXT("곡선: 시작 0"), Lin.Evaluate(0.f), 0.f, 0.001f);
		TestEqual(TEXT("곡선: 끝을 넘으면 1"), Lin.Evaluate(5.f), 1.f, 0.001f);
		const FCoverMoveCurve Fast = FCoverMath::MakeMoveCurve({ 0.f, 90.f, 100.f }, 2.f);
		TestEqual(TEXT("곡선: 앞에서 빨리 가면 절반 시간에 0.9"), Fast.Evaluate(1.f), 0.9f, 0.001f);
		const FCoverMoveCurve Still = FCoverMath::MakeMoveCurve({ 0.f, 0.f, 0.f }, 1.f);
		TestEqual(TEXT("곡선: 이동 없는 클립은 시간 비례"), Still.Evaluate(0.25f), 0.25f, 0.001f);
		TestEqual(TEXT("곡선: 샘플 없음 -> 1"), FCoverMoveCurve().Evaluate(0.5f), 1.f);
	}
	TestTrue(TEXT("Turn: 낮은 엄폐, 멈춤, 반대 키 새로 누름"), FCoverMath::ShouldStartTurn(true, false, 5.f, 138.f, ECoverSide::Left, ECoverSide::Right, true));
	TestFalse(TEXT("Turn: 같은 쪽 키"), FCoverMath::ShouldStartTurn(true, false, 5.f, 138.f, ECoverSide::Left, ECoverSide::Left, true));
	TestFalse(TEXT("Turn: 걷는 중"), FCoverMath::ShouldStartTurn(true, false, 140.f, 138.f, ECoverSide::Left, ECoverSide::Right, true));
	TestFalse(TEXT("Turn: 높은 엄폐"), FCoverMath::ShouldStartTurn(false, false, 5.f, 138.f, ECoverSide::Left, ECoverSide::Right, true));
	TestFalse(TEXT("Turn: 내미는 중"), FCoverMath::ShouldStartTurn(true, true, 5.f, 138.f, ECoverSide::Left, ECoverSide::Right, true));
	TestFalse(TEXT("Turn: 누르고 있던 키(새로 누름 아님)"), FCoverMath::ShouldStartTurn(true, false, 5.f, 138.f, ECoverSide::Left, ECoverSide::Right, false));
	TestTrue(TEXT("건너가기: 0.3초, 모서리 없음, 낮은 엄폐"), FCoverMath::ShouldCrossToCover(0.3f, false, true));
	TestFalse(TEXT("건너가기: 0.29초"), FCoverMath::ShouldCrossToCover(0.29f, false, true));
	TestFalse(TEXT("건너가기: 모서리 우선"), FCoverMath::ShouldCrossToCover(1.f, true, true));
	TestFalse(TEXT("건너가기: 높은 엄폐"), FCoverMath::ShouldCrossToCover(1.f, false, false));
	TestTrue(TEXT("후보 벽: 같은 방향 200cm"), FCoverMath::IsGapCoverCandidate(FVector(1, 0, 0), FVector(1, 0, 0), 200.f, 400.f, 30.f));
	TestTrue(TEXT("후보 벽: 25도"), FCoverMath::IsGapCoverCandidate(FVector(1, 0, 0), FRotator(0, 25, 0).Vector(), 200.f, 400.f, 30.f));
	TestFalse(TEXT("후보 벽: 40도"), FCoverMath::IsGapCoverCandidate(FVector(1, 0, 0), FRotator(0, 40, 0).Vector(), 200.f, 400.f, 30.f));
	TestFalse(TEXT("후보 벽: 너무 멂"), FCoverMath::IsGapCoverCandidate(FVector(1, 0, 0), FVector(1, 0, 0), 401.f, 400.f, 30.f));
	TestFalse(TEXT("후보 벽: 거리 0(같은 벽)"), FCoverMath::IsGapCoverCandidate(FVector(1, 0, 0), FVector(1, 0, 0), 0.f, 400.f, 30.f));
	TestEqual(TEXT("다가가기: 멀면 원래 속도"), FCoverMath::ApproachAlpha(400.f, 108.f, 200.f), 1.f, 0.001f);
	TestEqual(TEXT("다가가기: 붙기 거리 안이면 최저 속도"), FCoverMath::ApproachAlpha(100.f, 108.f, 200.f), 0.f, 0.001f);
	TestEqual(TEXT("다가가기: 줄이는 구간 가운데는 절반"), FCoverMath::ApproachAlpha(208.f, 108.f, 200.f), 0.5f, 0.001f);
	TestTrue(TEXT("다가가 붙기: 붙기 거리 안, 정면"), FCoverMath::ShouldApproachAttach(100.f, 108.f, 0.95f, false, false));
	TestFalse(TEXT("다가가 붙기: 아직 멂"), FCoverMath::ShouldApproachAttach(120.f, 108.f, 0.95f, false, false));
	TestFalse(TEXT("다가가 붙기: 비스듬히 지나감"), FCoverMath::ShouldApproachAttach(100.f, 108.f, 0.5f, false, false));
	TestFalse(TEXT("다가가 붙기: 조준 중"), FCoverMath::ShouldApproachAttach(100.f, 108.f, 0.95f, true, false));
	TestFalse(TEXT("다가가 붙기: 전력질주 중"), FCoverMath::ShouldApproachAttach(100.f, 108.f, 0.95f, false, true));

	// 엄폐 키(E)
	TestEqual(TEXT("키: 엄폐 밖 -> 다가가기"), FCoverMath::DecideCoverKey(false, false, false, false), ECoverKeyAction::Approach);
	TestEqual(TEXT("키: 엄폐 밖 조준 중 -> 무시"), FCoverMath::DecideCoverKey(false, false, true, false), ECoverKeyAction::None);
	TestEqual(TEXT("키: 전환 중 -> 무시"), FCoverMath::DecideCoverKey(true, true, false, false), ECoverKeyAction::None);
	TestEqual(TEXT("키: 엄폐 밖 전환 중 -> 무시"), FCoverMath::DecideCoverKey(false, true, false, false), ECoverKeyAction::None);
	TestEqual(TEXT("키: 엄폐 가운데 -> 떼기"), FCoverMath::DecideCoverKey(true, false, false, false), ECoverKeyAction::Exit);
	TestEqual(TEXT("키: 엄폐 끝 -> 건너가기 또는 떼기"), FCoverMath::DecideCoverKey(true, false, false, true), ECoverKeyAction::CrossOrExit);
	TestEqual(TEXT("키: 엄폐 중 조준(내밀기) -> 무시"), FCoverMath::DecideCoverKey(true, false, true, true), ECoverKeyAction::None);
	TestTrue(TEXT("키 다가가기: 입력 없음 -> 계속"), FCoverMath::ShouldKeepKeyApproach(0.5f, false, 0.f, false, false));
	TestTrue(TEXT("키 다가가기: 벽 쪽 입력 0.8 -> 계속"), FCoverMath::ShouldKeepKeyApproach(0.5f, true, 0.8f, false, false));
	TestFalse(TEXT("키 다가가기: 다른 쪽 입력 0.6 -> 취소"), FCoverMath::ShouldKeepKeyApproach(0.5f, true, 0.6f, false, false));
	TestFalse(TEXT("키 다가가기: 2초 -> 취소"), FCoverMath::ShouldKeepKeyApproach(2.0f, false, 0.f, false, false));
	TestTrue(TEXT("키 다가가기: 1.99초 -> 계속"), FCoverMath::ShouldKeepKeyApproach(1.99f, false, 0.f, false, false));
	TestFalse(TEXT("키 다가가기: 조준 -> 취소"), FCoverMath::ShouldKeepKeyApproach(0.5f, false, 0.f, true, false));
	TestFalse(TEXT("키 다가가기: 추락 -> 취소"), FCoverMath::ShouldKeepKeyApproach(0.5f, false, 0.f, false, true));

	return true;
}

#endif
