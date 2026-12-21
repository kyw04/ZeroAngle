#include "Misc/AutomationTest.h"
#include "AI/ShooterAIMath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShooterAIMathTest, "ZeroAngle.AI.ShooterMath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FShooterAIMathTest::RunTest(const FString& Parameters)
{
	// 월드 방향 -> 이동 입력(X 앞, Y 오른쪽, 컨트롤 Yaw 기준)
	TestTrue(TEXT("Yaw 0, +X -> 앞"), FShooterAIMath::WorldDirToInput(FVector(1, 0, 0), 0.f).Equals(FVector2D(1, 0), 1e-3));
	TestTrue(TEXT("Yaw 0, +Y -> 오른쪽"), FShooterAIMath::WorldDirToInput(FVector(0, 1, 0), 0.f).Equals(FVector2D(0, 1), 1e-3));
	TestTrue(TEXT("Yaw 90, +X -> 왼쪽"), FShooterAIMath::WorldDirToInput(FVector(1, 0, 0), 90.f).Equals(FVector2D(0, -1), 1e-3));
	TestTrue(TEXT("영벡터 -> 입력 없음"), FShooterAIMath::WorldDirToInput(FVector::ZeroVector, 30.f).IsNearlyZero());
	TestEqual(TEXT("길이와 상관없이 단위 입력"), FShooterAIMath::WorldDirToInput(FVector(300, 400, 50), 10.f).Size(), 1.0, 1e-3);

	// 조준 회전 속도 제한
	TestEqual(TEXT("Yaw 240도/초 x 0.1초 = 24도"), FShooterAIMath::StepAim(FRotator(0, 0, 0), FRotator(0, 90, 0), 240.f, 120.f, 0.1f).Yaw, 24.0, 1e-3);
	TestEqual(TEXT("180도 넘어 짧은 쪽으로"), FRotator::NormalizeAxis(FShooterAIMath::StepAim(FRotator(0, 170, 0), FRotator(0, -170, 0), 240.f, 120.f, 0.05f).Yaw), -178.0, 1e-3);
	TestEqual(TEXT("목표를 넘지 않는다"), FRotator::NormalizeAxis(FShooterAIMath::StepAim(FRotator(0, 170, 0), FRotator(0, -170, 0), 240.f, 120.f, 0.1f).Yaw), -170.0, 1e-3);
	TestEqual(TEXT("Pitch 120도/초 x 0.1초 = 12도"), FShooterAIMath::StepAim(FRotator(0, 0, 0), FRotator(30, 0, 0), 240.f, 120.f, 0.1f).Pitch, 12.0, 1e-3);

	// 경로 점 진행
	const TArray<FVector> Path = { FVector(0, 0, 0), FVector(100, 0, 0), FVector(200, 0, 0) };
	TestEqual(TEXT("가까우면 다음 점"), FShooterAIMath::AdvancePathIndex(Path, 1, FVector(95, 0, 0), 60.f), 2);
	TestEqual(TEXT("마지막 점 도달 -> Num"), FShooterAIMath::AdvancePathIndex(Path, 2, FVector(190, 0, 0), 60.f), 3);
	TestEqual(TEXT("멀면 그대로"), FShooterAIMath::AdvancePathIndex(Path, 1, FVector(0, 50, 0), 60.f), 1);
	TestEqual(TEXT("높이 차는 무시(2D)"), FShooterAIMath::AdvancePathIndex(Path, 1, FVector(100, 0, 90), 60.f), 2);
	// 빨리 달려 점을 지나쳤으면(반경 밖) 되돌아가지 않고 다음 점으로 (되돌아가면 몸이 돌아선 채 미끄러져 뒷걸음처럼 보인다)
	TestEqual(TEXT("지나침 -> 다음 점"), FShooterAIMath::AdvancePathIndex(Path, 1, FVector(170, 70, 0), 60.f), 2);
	TestEqual(TEXT("마지막 점 지나침 -> Num"), FShooterAIMath::AdvancePathIndex(Path, 2, FVector(290, 20, 0), 60.f), 3);
	TestEqual(TEXT("멀리 옆으로 지나침은 그대로"), FShooterAIMath::AdvancePathIndex(Path, 1, FVector(150, 400, 0), 60.f), 1);

	// 앞보기 점: 지금 위치에서 경로를 따라 일정 거리 앞 (모퉁이에서 방향이 툭 꺾이지 않게)
	const TArray<FVector> Corner = { FVector(0, 0, 0), FVector(100, 0, 0), FVector(100, 200, 0) };
	TestTrue(TEXT("앞보기: 첫 구간 안"), FShooterAIMath::PathLookAhead(Corner, 1, FVector(0, 0, 0), 50.f).Equals(FVector(50, 0, 0), 1e-3));
	TestTrue(TEXT("앞보기: 모퉁이 넘어"), FShooterAIMath::PathLookAhead(Corner, 1, FVector(50, 0, 0), 100.f).Equals(FVector(100, 50, 0), 1e-3));
	TestTrue(TEXT("앞보기: 끝을 넘지 않음"), FShooterAIMath::PathLookAhead(Corner, 1, FVector(100, 100, 0), 500.f).Equals(FVector(100, 200, 0), 1e-3));

	// 앞을 막은 것(다른 적·기둥) 비켜 가기: 막은 면을 따라 미끄러지는 방향. 정면으로 막히면 Hint 쪽으로
	const FVector Avoid1 = FShooterAIMath::AvoidDir(FVector(1, 0, 0), FVector(-1, 0, 0), FVector(0, 1, 0));
	TestTrue(TEXT("정면 막힘 -> Hint 쪽 옆으로"), Avoid1.Equals(FVector(0, 1, 0), 1e-3));
	const FVector Avoid2 = FShooterAIMath::AvoidDir(FVector(1, 0, 0), FVector(-1, 0, 0), FVector(0, -1, 0));
	TestTrue(TEXT("정면 막힘 -> 반대 Hint"), Avoid2.Equals(FVector(0, -1, 0), 1e-3));
	const FVector Avoid3 = FShooterAIMath::AvoidDir(FVector(0.8f, 0.6f, 0), FVector(-1, 0, 0), FVector(1, 0, 0));
	TestTrue(TEXT("비스듬히 막힘 -> 면 따라(+Y)"), Avoid3.Equals(FVector(0, 1, 0), 1e-3));
	TestTrue(TEXT("막은 면과 멀어지는 방향이면 그대로"), FShooterAIMath::AvoidDir(FVector(-1, 0, 0), FVector(-1, 0, 0), FVector(0, 1, 0)).Equals(FVector(-1, 0, 0), 1e-3));

	// 이동 방향 돌리기: 초당 각도 제한, 처음(0 벡터)은 바로
	TestTrue(TEXT("방향: 처음은 바로"), FShooterAIMath::SteerDir(FVector::ZeroVector, FVector(0, 1, 0), 360.f, 0.1f).Equals(FVector(0, 1, 0), 1e-3));
	const FVector Steered = FShooterAIMath::SteerDir(FVector(1, 0, 0), FVector(0, 1, 0), 300.f, 0.1f);
	TestEqual(TEXT("방향: 300도/초 x 0.1초 = 30도"), FMath::RadiansToDegrees(FMath::Atan2(Steered.Y, Steered.X)), 30.0, 1e-2);
	TestTrue(TEXT("방향: 목표를 넘지 않음"), FShooterAIMath::SteerDir(FVector(1, 0, 0), FVector(0, 1, 0), 3000.f, 0.1f).Equals(FVector(0, 1, 0), 1e-3));

	// 엄폐 지점 점수 (낮을수록 좋다)
	auto Cover = [](float Travel, float TargetDist, bool bToken)
	{
		FCoverScoreInput In;
		In.TravelDist = Travel;
		In.TargetDist = TargetDist;
		In.BandMin = 500.f;
		In.BandMax = 1100.f;
		In.bHasToken = bToken;
		return FShooterAIMath::ScoreCover(In);
	};
	TestEqual(TEXT("밴드 안·같은 이동 거리면 같은 점수"), Cover(300.f, 600.f, true), Cover(300.f, 1000.f, true), 1e-3f);
	TestTrue(TEXT("밴드 밖 300cm는 안쪽보다 나쁘다"), Cover(300.f, 1400.f, true) > Cover(300.f, 800.f, true));
	TestTrue(TEXT("밴드 안쪽으로 300cm 벗어나도 나쁘다"), Cover(300.f, 200.f, true) > Cover(300.f, 800.f, true));
	TestTrue(TEXT("이동 거리 2배면 점수가 커진다"), Cover(600.f, 800.f, true) > Cover(300.f, 800.f, true));
	TestTrue(TEXT("토큰 없으면 밴드 먼 쪽을 고른다"), Cover(300.f, 1100.f, false) < Cover(300.f, 500.f, false));
	TestTrue(TEXT("가까운 엄폐(300cm)가 토큰 없을 때 먼 쪽 엄폐(900cm)보다 낫다"), Cover(300.f, 700.f, false) < Cover(900.f, 1100.f, false));
	{
		FCoverScoreInput A, B;
		A.TravelDist = B.TravelDist = 300.f;
		A.TargetDist = B.TargetDist = 800.f;
		A.BandMin = B.BandMin = 500.f;
		A.BandMax = B.BandMax = 1100.f;
		B.ExposedDist = 200.f;
		TestTrue(TEXT("가는 길이 보이면 점수가 나빠진다"), FShooterAIMath::ScoreCover(B) > FShooterAIMath::ScoreCover(A));
	}

	// 노출 정확도 배율
	TestEqual(TEXT("노출 1초: 아직 1"), FShooterAIMath::ExposureSpreadMultiplier(1.f, 1.5f, 5.f, 0.5f), 1.f);
	TestEqual(TEXT("노출 3.25초: 중간 0.75"), FShooterAIMath::ExposureSpreadMultiplier(3.25f, 1.5f, 5.f, 0.5f), 0.75f, 1e-4f);
	TestEqual(TEXT("노출 10초: 최소 0.5"), FShooterAIMath::ExposureSpreadMultiplier(10.f, 1.5f, 5.f, 0.5f), 0.5f, 1e-4f);
	// 재포착
	TestTrue(TEXT("재포착: 1초 뒤"), FShooterAIMath::IsReacquire(1.f, 2.f));
	TestFalse(TEXT("재포착 아님: 3초 뒤"), FShooterAIMath::IsReacquire(3.f, 2.f));
	TestFalse(TEXT("재포착 아님: 처음"), FShooterAIMath::IsReacquire(-1.f, 2.f));

	// 가는 길 노출 길이
	{
		const TArray<FVector> Route = { FVector(0, 0, 0), FVector(400, 0, 0), FVector(400, 200, 0) };
		TestEqual(TEXT("노출: 다 가려짐"), FShooterAIMath::ExposedLength(Route, 50.f, [](const FVector&) { return false; }), 0.f, 1e-3f);
		TestEqual(TEXT("노출: 다 보임 = 전체 길이"), FShooterAIMath::ExposedLength(Route, 50.f, [](const FVector&) { return true; }), 600.f, 1e-2f);
		TestEqual(TEXT("노출: X<200만 보임"), FShooterAIMath::ExposedLength(Route, 50.f, [](const FVector& P) { return P.Y == 0.f && P.X < 200.f; }), 200.f, 1e-2f);
		TestEqual(TEXT("노출: 점 하나뿐이면 0"), FShooterAIMath::ExposedLength({ FVector::ZeroVector }, 50.f, [](const FVector&) { return true; }), 0.f);
	}

	// 엄폐 단계 (숨기 → 내밀기 → 사격 → 숨기)
	auto Phase = [](ECoverPhase Current, float PhaseTime, TFunction<void(FCoverPhaseInput&)> Set = nullptr)
	{
		FCoverPhaseInput In;
		In.Current = Current;
		In.PhaseTime = PhaseTime;
		In.HideTime = 1.5f;
		In.PeekReaction = 0.3f;
		In.bInCover = true;
		In.bCoverStillHides = true;
		In.bTargetVisibleFromPeek = true;
		if (Set)
			Set(In);
		return (int32)FShooterAIMath::NextCoverPhase(In);
	};
	TestEqual(TEXT("도착해 엄폐 진입 -> Hide"), Phase(ECoverPhase::MoveToCover, 2.f), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("도착했지만 아직 안 붙음 -> Attach"), Phase(ECoverPhase::MoveToCover, 2.f, [](FCoverPhaseInput& In) { In.bInCover = false; In.bArrived = true; }), (int32)ECoverPhase::Attach);
	TestEqual(TEXT("가는 중 -> MoveToCover 유지"), Phase(ECoverPhase::MoveToCover, 2.f, [](FCoverPhaseInput& In) { In.bInCover = false; }), (int32)ECoverPhase::MoveToCover);
	TestEqual(TEXT("길 실패 -> Relocate"), Phase(ECoverPhase::MoveToCover, 2.f, [](FCoverPhaseInput& In) { In.bInCover = false; In.bMoveFailed = true; }), (int32)ECoverPhase::Relocate);
	TestEqual(TEXT("붙기 시간 초과 -> Relocate"), Phase(ECoverPhase::Attach, FShooterAIMath::CoverAttachTimeout + 0.1f, [](FCoverPhaseInput& In) { In.bInCover = false; }), (int32)ECoverPhase::Relocate);
	TestEqual(TEXT("내밀다 맞음 -> Hide"), Phase(ECoverPhase::Peek, 0.1f, [](FCoverPhaseInput& In) { In.bTookHit = true; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("쏘다 맞음 -> Hide"), Phase(ECoverPhase::Fire, 0.5f, [](FCoverPhaseInput& In) { In.bTookHit = true; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("탄 0 -> 시간 지나도 Hide 유지"), Phase(ECoverPhase::Hide, 5.f, [](FCoverPhaseInput& In) { In.bMagEmpty = true; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("장전 중 -> Hide 유지"), Phase(ECoverPhase::Hide, 5.f, [](FCoverPhaseInput& In) { In.bReloading = true; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("쏘다 탄 0 -> Hide"), Phase(ECoverPhase::Fire, 0.5f, [](FCoverPhaseInput& In) { In.bMagEmpty = true; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("엄폐가 더는 안 가림 -> Relocate"), Phase(ECoverPhase::Hide, 0.2f, [](FCoverPhaseInput& In) { In.bCoverStillHides = false; }), (int32)ECoverPhase::Relocate);
	TestEqual(TEXT("Hide 시간 전 -> Hide"), Phase(ECoverPhase::Hide, 1.f), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("Hide 시간 경과 -> Peek"), Phase(ECoverPhase::Hide, 1.6f), (int32)ECoverPhase::Peek);
	TestEqual(TEXT("Peek 반응 전 -> Peek"), Phase(ECoverPhase::Peek, 0.2f), (int32)ECoverPhase::Peek);
	TestEqual(TEXT("Peek 반응 경과 + 보임 -> Fire"), Phase(ECoverPhase::Peek, 0.4f), (int32)ECoverPhase::Fire);
	TestEqual(TEXT("Peek 반응 경과 + 안 보임 -> Relocate"), Phase(ECoverPhase::Peek, 0.4f, [](FCoverPhaseInput& In) { In.bTargetVisibleFromPeek = false; }), (int32)ECoverPhase::Relocate);
	TestEqual(TEXT("점사 끝 -> Hide"), Phase(ECoverPhase::Fire, 0.8f, [](FCoverPhaseInput& In) { In.bBurstDone = true; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("쏘는 중 -> Fire 유지"), Phase(ECoverPhase::Fire, 0.8f), (int32)ECoverPhase::Fire);
	TestEqual(TEXT("오래 못 쏨 -> Hide"), Phase(ECoverPhase::Fire, FShooterAIMath::CoverFireTimeout + 0.1f), (int32)ECoverPhase::Hide);
	// 감시: 목표가 숨었으면 내민 채 WatchTime 동안 기다리고, 끝나면 숨는다 (자리 탓이 아니므로 옮기지 않음)
	TestEqual(TEXT("목표 숨음 + 감시 중 -> Peek"), Phase(ECoverPhase::Peek, 2.f, [](FCoverPhaseInput& In) { In.bTargetVisibleFromPeek = false; In.bTargetHiding = true; In.WatchTime = 4.f; }), (int32)ECoverPhase::Peek);
	TestEqual(TEXT("목표 숨음 + 감시 끝 -> Hide"), Phase(ECoverPhase::Peek, 4.5f, [](FCoverPhaseInput& In) { In.bTargetVisibleFromPeek = false; In.bTargetHiding = true; In.WatchTime = 4.f; }), (int32)ECoverPhase::Hide);
	TestEqual(TEXT("감시 중 다시 보임 -> Fire"), Phase(ECoverPhase::Peek, 2.f, [](FCoverPhaseInput& In) { In.bTargetHiding = true; In.WatchTime = 4.f; }), (int32)ECoverPhase::Fire);
	// 측면 시작
	TestTrue(TEXT("측면: 6초 못 봄 + 자리 비음"), FShooterAIMath::ShouldFlank(6.f, 5.f, true, false));
	TestFalse(TEXT("측면 아님: 3초"), FShooterAIMath::ShouldFlank(3.f, 5.f, true, false));
	TestFalse(TEXT("측면 아님: 다른 적이 도는 중"), FShooterAIMath::ShouldFlank(6.f, 5.f, false, false));
	TestFalse(TEXT("측면 아님: 지금 보임"), FShooterAIMath::ShouldFlank(6.f, 5.f, true, true));

	TestEqual(TEXT("엄폐 중 밀려남 -> Relocate"), Phase(ECoverPhase::Hide, 0.5f, [](FCoverPhaseInput& In) { In.bInCover = false; }), (int32)ECoverPhase::Relocate);
	return true;
}

#endif
