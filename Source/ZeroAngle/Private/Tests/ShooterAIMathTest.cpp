#include "Misc/AutomationTest.h"
#include "ShooterAIMath.h"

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
	TestEqual(TEXT("엄폐 중 밀려남 -> Relocate"), Phase(ECoverPhase::Hide, 0.5f, [](FCoverPhaseInput& In) { In.bInCover = false; }), (int32)ECoverPhase::Relocate);
	return true;
}

#endif
