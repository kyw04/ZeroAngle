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
	return true;
}

#endif
