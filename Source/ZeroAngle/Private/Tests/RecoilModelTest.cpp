#include "Misc/AutomationTest.h"
#include "Weapon/RecoilModel.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRecoilModelTest, "ZeroAngle.Weapon.Recoil",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

static FRecoilSettings MakeSettings(int32 Num, float Random)
{
	FRecoilSettings S;
	S.RandomPitch = Random;
	S.RandomYaw = Random;
	for (int32 i = 0; i < Num; ++i)
	{
		S.Pattern.Add(FVector2D(1.0f + i, 0.1f * (i + 1)));
	}
	return S;
}

bool FRecoilModelTest::RunTest(const FString& Parameters)
{
	// 재현성: 같은 시드 -> 같은 결과
	{
		const FRecoilSettings S = MakeSettings(10, 0.2f);
		FRandomStream A(42), B(42);
		const FVector2D KA = FRecoilModel::Kick(S, 3, EAimState::None, A);
		const FVector2D KB = FRecoilModel::Kick(S, 3, EAimState::None, B);
		TestEqual(TEXT("같은 시드 Pitch"), KA.X, KB.X);
		TestEqual(TEXT("같은 시드 Yaw"), KA.Y, KB.Y);
	}
	// 랜덤 0이면 패턴 그대로, 견착/정조준은 배율
	{
		const FRecoilSettings S = MakeSettings(10, 0.f);
		FRandomStream R(1);
		const FVector2D K = FRecoilModel::Kick(S, 2, EAimState::None, R);
		TestEqual(TEXT("None Pitch"), K.X, S.Pattern[2].X);
		TestEqual(TEXT("None Yaw"), K.Y, S.Pattern[2].Y);
		const FVector2D KS = FRecoilModel::Kick(S, 2, EAimState::Shoulder, R);
		TestEqual(TEXT("Shoulder 배율"), KS.X, S.Pattern[2].X * S.ShoulderMultiplier);
		const FVector2D KA = FRecoilModel::Kick(S, 2, EAimState::ADS, R);
		TestEqual(TEXT("ADS 배율"), KA.X, S.Pattern[2].X * 0.5f);
	}
	// 패턴보다 긴 연사: 마지막 4발 구간 반복
	{
		const FRecoilSettings S = MakeSettings(10, 0.f);
		FRandomStream R(1);
		const FVector2D K = FRecoilModel::Kick(S, 12, EAimState::None, R);
		TestEqual(TEXT("12번째 == Pattern[8]"), K.X, S.Pattern[8].X);
		TestTrue(TEXT("0이 아님"), K.X > 0.f);
		const FVector2D Far = FRecoilModel::Kick(S, 100000, EAimState::None, R);
		TestTrue(TEXT("매우 긴 연사도 0이 아님"), Far.X > 0.f);
	}
	// 패턴이 비어 있거나 짧아도 크래시 없음
	{
		FRecoilSettings Empty;
		Empty.RandomPitch = 0.f;
		Empty.RandomYaw = 0.f;
		FRandomStream R(1);
		const FVector2D K = FRecoilModel::Kick(Empty, 5, EAimState::None, R);
		TestEqual(TEXT("빈 패턴은 0 (랜덤 0)"), K.X, 0.0);
		const FRecoilSettings Short = MakeSettings(2, 0.f);
		const FVector2D K2 = FRecoilModel::Kick(Short, 7, EAimState::None, R);
		TestTrue(TEXT("짧은 패턴 반복"), K2.X > 0.f);
	}
	// 퍼짐
	{
		FSpreadSettings S;
		S.MoveAdd = 0.f;
		const float Hip = FRecoilModel::Spread(S, EAimState::None, 0.f, 0.f, false);
		const float Sh = FRecoilModel::Spread(S, EAimState::Shoulder, 0.f, 0.f, false);
		const float Ads = FRecoilModel::Spread(S, EAimState::ADS, 0.f, 0.f, false);
		TestTrue(TEXT("ADS < 견착 < 지향"), Ads < Sh && Sh < Hip);
		const float Capped = FRecoilModel::Spread(S, EAimState::None, 1000.f, 0.f, false);
		TestEqual(TEXT("Bloom은 Max를 넘지 않음"), Capped, S.HipBase + S.Max);
		const float Crouch = FRecoilModel::Spread(S, EAimState::None, 0.f, 0.f, true);
		TestEqual(TEXT("웅크리면 0.8배"), Crouch, Hip * 0.8f);
		S.MoveAdd = 2.f;
		const float Moving = FRecoilModel::Spread(S, EAimState::None, 0.f, 1.f, false);
		TestEqual(TEXT("이동 가산"), Moving, Hip + 2.f);
	}
	return true;
}

#endif
