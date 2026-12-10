// 에디터 전용: 조준 이동용 포즈 서치 데이터베이스를 만드는 콘솔 명령 (za.BuildAimDatabases).
// 한 번 실행해 에셋을 만든 뒤에는 쓰지 않는다. 클립 목록은 에디터의 데이터베이스 창에서도 수정할 수 있다.
#if WITH_EDITOR

#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/AnimSequence.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDerivedData.h"

namespace
{
	struct FAimDbSpec
	{
		FString Name;
		FString Template;
		TArray<FString> Folders;
	};

	bool IsStrafeClip(const FString& Name)
	{
		// 일정한 방향으로 달릴 때 전환 클립(Pivot, Box 등)이 골라지지 않도록 방향별 Loop와 Circle Strafe만 쓴다
		return (Name.Contains(TEXT("_Loop_")) && !Name.Contains(TEXT("_offset")) && !Name.Contains(TEXT("_20_")) && !Name.Contains(TEXT("_Loop_LR")) && !Name.Contains(TEXT("_Loop_RR")));
	}
	bool Unused(const FString& Name)
	{
		return false;
	}

	void BuildAimDatabases(const TArray<FString>& Args)
	{
		const FString DbFolder = TEXT("/Game/Animation/MotionMatching/");

		// 기존 데이터베이스에 어떤 클립이 있는지 기록한다
		for (const TCHAR* Name : { TEXT("PSD_Stand_Run"), TEXT("PSD_Stand_Walk"), TEXT("PSD_Crouch_Walk"), TEXT("PSD_Stand_Idle") })
		{
			if (UPoseSearchDatabase* Existing = LoadObject<UPoseSearchDatabase>(nullptr, *(DbFolder + Name + TEXT(".") + Name)))
			{
				FString List;
				for (int32 i = 0; i < Existing->GetNumAnimationAssets(); ++i)
				{
					List += GetNameSafe(Existing->GetAnimationAsset(i)).Replace(TEXT("M_Neutral_"), TEXT("")).Replace(TEXT("_Pistol"), TEXT("")) + TEXT(" ");
				}
				UE_LOG(LogTemp, Display, TEXT("[AimDB] %s (%d): %s"), Name, Existing->GetNumAnimationAssets(), *List);
			}
		}

		// 방향마다 클립 하나짜리 데이터베이스를 만든다. 방향 선택은 PlayerAnim이 입력 방향으로 직접 한다.
		// (측면은 RL이 오른쪽, LL이 왼쪽: 클립 루트 모션 방향으로 확인)
		struct FDirClip { const TCHAR* Dir; const TCHAR* Clip; };
		static const FDirClip Dirs[] = {
			{ TEXT("F"), TEXT("Loop_F") }, { TEXT("FR"), TEXT("Loop_FR") }, { TEXT("R"), TEXT("Loop_RL") }, { TEXT("BR"), TEXT("Loop_BR") },
			{ TEXT("B"), TEXT("Loop_B") }, { TEXT("BL"), TEXT("Loop_BL") }, { TEXT("L"), TEXT("Loop_LL") }, { TEXT("FL"), TEXT("Loop_FL") } };
		TArray<FAimDbSpec> Specs;
		// za.BuildAimDatabases stop: 방향별 정지 DB만 만든다 (대기 루프 + 그 방향 정지 클립 왼발·오른발 + 제자리 회전).
		// 정지 클립이 한 DB에 섞여 있으면 다른 방향(예: 오른쪽 이동 후 BR) 정지가 골라져 발이 튄다.
		// 측면은 이동 루프와 다리 교차가 같은 RR/LL만 쓴다.
		// za.BuildAimDatabases turn: 제자리 회전 전용 DB (대기 루프 + 돌기 클립). 이동하며 카메라를 돌리다 멈출 때
		// 정지 클립과 돌기 클립이 한 DB에 섞여 있으면 둘 사이를 오가며 튄다. 정지 클립을 다 디딘 뒤 이 DB로 바꾼다.
		if (Args.Num() > 0 && Args[0] == TEXT("turn"))
		{
			// 방향별로 나눈다: 한 DB에 왼쪽·오른쪽 돌기가 섞이면 자세가 비슷한 반대 방향 클립이 골라진다.
			const FString Root = TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/");
			for (const TCHAR* Side : { TEXT("L"), TEXT("R") })
			{
				FAimDbSpec Stand{ FString::Printf(TEXT("PSD_Aim_Turn_Stand_%s"), Side), TEXT("PSD_Aim_Stop_Stand_F"), { Root + TEXT("Idle/M_Neutral_Stand_Idle_Loop_Pistol") } };
				FAimDbSpec Crouch{ FString::Printf(TEXT("PSD_Aim_Turn_Crouch_%s"), Side), TEXT("PSD_Aim_Stop_Crouch_F"), { Root + TEXT("Idle/M_Neutral_Crouch_Idle_Loop_Pistol") } };
				for (const TCHAR* Deg : { TEXT("045"), TEXT("090"), TEXT("135"), TEXT("180") })
				{
					Stand.Folders.Add(Root + FString::Printf(TEXT("Idle/M_Neutral_Stand_Turn_%s_%s_Pistol"), Deg, Side));
					Crouch.Folders.Add(Root + FString::Printf(TEXT("Crouch/M_Neutral_Crouch_Idle_Turn_%s_%s_Pistol"), Deg, Side));
				}
				Specs.Add(Stand);
				Specs.Add(Crouch);
			}
		}
		else if (Args.Num() > 0 && Args[0] == TEXT("stop"))
		{
			static const FDirClip StopDirs[] = {
				{ TEXT("F"), TEXT("F") }, { TEXT("FR"), TEXT("FR") }, { TEXT("R"), TEXT("RR") }, { TEXT("BR"), TEXT("BR") },
				{ TEXT("B"), TEXT("B") }, { TEXT("BL"), TEXT("BL") }, { TEXT("L"), TEXT("LL") }, { TEXT("FL"), TEXT("FL") } };
			const FString Root = TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/");
			for (const FDirClip& D : StopDirs)
			{
				Specs.Add({ FString::Printf(TEXT("PSD_Aim_Stop_Stand_%s"), D.Dir), TEXT("PSD_Aim_Idle_Stand"), {
					Root + TEXT("Idle/M_Neutral_Stand_Idle_Loop_Pistol"),
					Root + FString::Printf(TEXT("Walk/M_Neutral_Walk_Stop_%s_Lfoot_Pistol"), D.Clip),
					Root + FString::Printf(TEXT("Walk/M_Neutral_Walk_Stop_%s_Rfoot_Pistol"), D.Clip) } });
				const TCHAR* CrouchRight = FCString::Strcmp(D.Clip, TEXT("FR")) == 0 ? TEXT("Rtfoot") : TEXT("Rfoot");
				Specs.Add({ FString::Printf(TEXT("PSD_Aim_Stop_Crouch_%s"), D.Dir), TEXT("PSD_Aim_Idle_Crouch"), {
					Root + TEXT("Idle/M_Neutral_Crouch_Idle_Loop_Pistol"),
					Root + FString::Printf(TEXT("Crouch/M_Neutral_Crouch_Stop_%s_Lfoot_Pistol"), D.Clip),
					Root + FString::Printf(TEXT("Crouch/M_Neutral_Crouch_Stop_%s_%s_Pistol"), D.Clip, CrouchRight) } });
				// 제자리 돌기 클립은 넣지 않는다: 멈춘 뒤 도는 건 방향별 돌기 DB(za.BuildAimDatabases turn)가 맡는다.
				// 섞여 있으면 멈추는 순간 정지 클립 대신 돌기 클립이 골라진다.
			}
		}
		else
		for (const FDirClip& D : Dirs)
		{
			Specs.Add({ FString::Printf(TEXT("PSD_Aim_Stand_%s"), D.Dir), TEXT("PSD_Stand_Run"),
				{ FString::Printf(TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Walk/M_Neutral_Walk_%s_Pistol"), D.Clip) } });
			Specs.Add({ FString::Printf(TEXT("PSD_Aim_Crouch_%s"), D.Dir), TEXT("PSD_Crouch_Walk"),
				{ FString::Printf(TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Crouch/M_Neutral_Crouch_%s_Pistol"), D.Clip) } });
		}

		FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		for (const FAimDbSpec& Spec : Specs)
		{
			UPoseSearchDatabase* Template = LoadObject<UPoseSearchDatabase>(nullptr, *(DbFolder + Spec.Template + TEXT(".") + Spec.Template));
			if (!Template)
			{
				UE_LOG(LogTemp, Error, TEXT("[AimDB] 템플릿 %s 없음"), *Spec.Template);
				continue;
			}

			const FString PackageName = DbFolder + Spec.Name;
			UPackage* Package = CreatePackage(*PackageName);
			UPoseSearchDatabase* Db = Cast<UPoseSearchDatabase>(StaticDuplicateObject(Template, Package, *Spec.Name, RF_Public | RF_Standalone | RF_Transactional));
			if (!Db)
			{
				continue;
			}
			while (Db->GetNumAnimationAssets() > 0)
			{
				Db->RemoveAnimationAssetAt(Db->GetNumAnimationAssets() - 1);
			}

			int32 Added = 0;
			for (const FString& ClipPath : Spec.Folders)
			{
				UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *(ClipPath + TEXT(".") + FPackageName::GetShortName(ClipPath)));
				if (!Clip)
				{
					UE_LOG(LogTemp, Error, TEXT("[AimDB] 클립 없음: %s"), *ClipPath);
					continue;
				}
				FPoseSearchDatabaseAnimationAsset Entry;
				Entry.AnimAsset = Clip;
				Db->AddAnimationAsset(Entry);
				++Added;
			}

			// 클립 목록을 바꾼 뒤 검색 인덱스를 다시 만들게 한다 (안 하면 예전 인덱스로 검색해 결과가 깨진다)
			Db->Modify(); // 포즈 서치가 캐시한 DB 키를 버리게 한다
		Db->PostEditChange();
			Db->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(Db);
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()), SaveArgs);
			UE_LOG(LogTemp, Display, TEXT("[AimDB] %s: 클립 %d개, 저장=%d"), *Spec.Name, Added, bSaved);
		}
	}

	// 방향별 Loop 클립의 루트 모션 속도(cm/s)와 이동 방향을 로그로 남긴다
	void MeasureLoopClips(const TArray<FString>& Args)
	{
		FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		for (const TCHAR* Folder : { TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Walk"), TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Crouch"), TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Run") })
		{
			TArray<FAssetData> Assets;
			Registry.Get().GetAssetsByPath(Folder, Assets, false);
			for (const FAssetData& Asset : Assets)
			{
				const FString Name = Asset.AssetName.ToString();
				// 인자가 있으면 이름에 그 문자열이 든 클립의 0.05초 구간별 속도 곡선을 남긴다 (정지 클립 감속 측정용)
				if (Args.Num() > 0)
				{
					if (!Name.Contains(Args[0]))
						continue;
					if (const UAnimSequence* Seq = Cast<UAnimSequence>(Asset.GetAsset()))
					{
						const double Len = Seq->GetPlayLength();
						FString Curve;
						for (double T0 = 0.0; T0 < Len; T0 += 0.05)
						{
							const double T1 = FMath::Min(T0 + 0.05, Len);
							const FVector D = Seq->ExtractRootMotionFromRange(T0, T1, FAnimExtractContext(T0, true)).GetTranslation();
							Curve += FString::Printf(TEXT("%.0f "), D.Size2D() / (T1 - T0));
						}
						UE_LOG(LogTemp, Display, TEXT("[ClipCurve] %s len=%.2f : %s"),
							*Name.Replace(TEXT("M_Neutral_"), TEXT("")).Replace(TEXT("_Pistol"), TEXT("")), Len, *Curve);
					}
					continue;
				}
				if (!Name.Contains(TEXT("_Loop_")))
				{
					continue;
				}
				if (const UAnimSequence* Seq = Cast<UAnimSequence>(Asset.GetAsset()))
				{
					const double Len = Seq->GetPlayLength();
					const FTransform Motion = Seq->ExtractRootMotionFromRange(0.0, Len, FAnimExtractContext(0.0, true));
					const FVector T = Motion.GetTranslation();
					UE_LOG(LogTemp, Display, TEXT("[ClipSpeed] %s len=%.2f speed=%.1f dir=(%.0f,%.0f) yaw=%.0f"),
						*Name.Replace(TEXT("M_Neutral_"), TEXT("")).Replace(TEXT("_Pistol"), TEXT("")), Len, T.Size2D() / Len, T.X, T.Y, Motion.Rotator().Yaw);
				}
			}
		}
	}

	// za.SetAimSampling <DB 이름> <끝 시간>: DB의 모든 클립 샘플링 구간을 [0, 끝 시간]으로 제한한다 (끝 시간 0이면 전체)
	void SetAimSampling(const TArray<FString>& Args)
	{
		if (Args.Num() < 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법: za.SetAimSampling <DB 이름> <끝 시간>"));
			return;
		}
		const FString DbPath = TEXT("/Game/Animation/MotionMatching/") + Args[0];
		UPoseSearchDatabase* Db = LoadObject<UPoseSearchDatabase>(nullptr, *(DbPath + TEXT(".") + Args[0]));
		if (!Db)
		{
			UE_LOG(LogTemp, Error, TEXT("[AimDB] %s 없음"), *Args[0]);
			return;
		}
		const float End = FCString::Atof(*Args[1]);
		for (int32 i = 0; i < Db->GetNumAnimationAssets(); ++i)
		{
			if (const FPoseSearchDatabaseAnimationAsset* Src = Db->GetDatabaseAnimationAsset(i))
			{
				FPoseSearchDatabaseAnimationAsset Copy = *Src;
				Copy.SetSamplingRange(FFloatInterval(0.0f, End));
				Db->SetAnimationAssetAt(Copy, i);
			}
		}
		// 클립 목록을 바꾼 뒤 검색 인덱스를 다시 만들게 한다 (안 하면 예전 인덱스로 검색해 결과가 깨진다)
		Db->Modify(); // 포즈 서치가 캐시한 DB 키를 버리게 한다
		Db->PostEditChange();
		Db->MarkPackageDirty();
		UPackage* Package = Db->GetOutermost();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
		UE_LOG(LogTemp, Display, TEXT("[AimDB] %s 샘플링 구간 0~%.2f, 저장=%d"), *Args[0], End, bSaved);
	}

	// za.TrimStopClips <DB 이름 접두사> [여유 초]: DB의 정지 클립(_Stop_)마다 루트가 멈추는 시점을 찾아
	// 샘플링 구간을 [0, 멈춘 시점 + 여유]로 줄인다. 이미 멈춘 뒤의 서 있는 구간이 검색되면, 몸이 카메라보다 늦게 돌던 중
	// 걷던 다리가 한 번에 선 자세로 넘어가 툭 튄다. 서 있는 자세는 같은 DB의 대기 클립이 맡는다.
	void TrimStopClips(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법: za.TrimStopClips <DB 이름 접두사> [여유 초]"));
			return;
		}
		const float Pad = Args.Num() >= 2 ? FCString::Atof(*Args[1]) : 0.1f;
		FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		TArray<FAssetData> Assets;
		Registry.Get().GetAssetsByPath(TEXT("/Game/Animation/MotionMatching"), Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (!Asset.AssetName.ToString().StartsWith(Args[0]))
				continue;
			UPoseSearchDatabase* Db = Cast<UPoseSearchDatabase>(Asset.GetAsset());
			if (!Db)
				continue;
			// Modify()를 불러야 포즈 서치가 캐시해 둔 DB 키를 버리고 검색 인덱스를 새로 만든다
			Db->Modify();
			FString Report;
			for (int32 i = 0; i < Db->GetNumAnimationAssets(); ++i)
			{
				const FPoseSearchDatabaseAnimationAsset* Src = Db->GetDatabaseAnimationAsset(i);
				const UAnimSequence* Seq = Src ? Cast<UAnimSequence>(Src->GetAnimationAsset()) : nullptr;
				if (!Seq || !Seq->GetName().Contains(TEXT("_Stop_")))
					continue;
				// 0.05초 구간 속도가 50cm/s를 넘었다가 5cm/s 아래로 떨어지는 첫 시점
				const double Len = Seq->GetPlayLength();
				double StopTime = Len;
				bool bMoving = false;
				for (double T0 = 0.0; T0 + 0.05 <= Len; T0 += 0.05)
				{
					const float Speed = Seq->ExtractRootMotionFromRange(T0, T0 + 0.05, FAnimExtractContext(T0, true)).GetTranslation().Size2D() / 0.05f;
					if (Speed > 50.0f)
						bMoving = true;
					else if (bMoving && Speed < 5.0f)
					{
						StopTime = T0;
						break;
					}
				}
				const float End = FMath::Min<float>(StopTime + Pad, Len);
				FPoseSearchDatabaseAnimationAsset Copy = *Src;
				Copy.SetSamplingRange(FFloatInterval(0.0f, End));
				Db->SetAnimationAssetAt(Copy, i);
				Report += FString::Printf(TEXT(" %s=%.2f"), *Seq->GetName().Replace(TEXT("M_Neutral_"), TEXT("")).Replace(TEXT("_Pistol"), TEXT("")), End);
			}
			if (Report.IsEmpty())
				continue;
			Db->Modify(); // 포즈 서치가 캐시한 DB 키를 버리게 한다
		Db->PostEditChange();
			Db->MarkPackageDirty();
			UPackage* Package = Db->GetOutermost();
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
			UE_LOG(LogTemp, Display, TEXT("[AimDB] %s 정지 클립 구간 끝:%s 저장=%d"), *Asset.AssetName.ToString(), *Report, bSaved);
		}
	}

	// za.DumpDb <DB 이름>: DB에 든 클립과 샘플링 구간, 검색 인덱스의 클립별 포즈 범위를 로그로 남긴다
	void DumpDb(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
			return;
		const FString DbPath = TEXT("/Game/Animation/MotionMatching/") + Args[0];
		const UPoseSearchDatabase* Db = LoadObject<UPoseSearchDatabase>(nullptr, *(DbPath + TEXT(".") + Args[0]));
		if (!Db)
			return;
		for (int32 i = 0; i < Db->GetNumAnimationAssets(); ++i)
		{
			const FPoseSearchDatabaseAnimationAsset* Src = Db->GetDatabaseAnimationAsset(i);
			const UAnimSequenceBase* Seq = Src ? Cast<UAnimSequenceBase>(Src->GetAnimationAsset()) : nullptr;
			UE_LOG(LogTemp, Display, TEXT("[DumpDb] %s #%d %s len=%.2f range=%.2f~%.2f mirror=%d"), *Args[0], i, *GetPathNameSafe(Seq),
				Seq ? Seq->GetPlayLength() : 0.0f, Src ? Src->GetSamplingRange().Min : 0.0f, Src ? Src->GetSamplingRange().Max : 0.0f,
				Src ? (int32)Src->GetMirrorOption() : -1);
			if (Seq)
			{
				for (const FAnimNotifyEvent& Notify : Seq->Notifies)
				{
					UE_LOG(LogTemp, Display, TEXT("[DumpDb]    notify %s %.2f~%.2f"),
						*GetNameSafe(Notify.NotifyStateClass ? (UObject*)Notify.NotifyStateClass : (UObject*)Notify.Notify),
						Notify.GetTime(), Notify.GetTime() + Notify.GetDuration());
				}
			}
		}
		const UE::PoseSearch::FSearchIndex& Index = Db->GetSearchIndex();
		for (const UE::PoseSearch::FSearchIndexAsset& A : Index.Assets)
		{
			UE_LOG(LogTemp, Display, TEXT("[DumpDb] index src=%d poses=%d first=%d"), A.GetSourceAssetIdx(), A.GetNumPoses(), A.GetFirstPoseIdx());
		}
	}

	FAutoConsoleCommand GDumpDb(
		TEXT("za.DumpDb"),
		TEXT("DB의 클립과 샘플링 구간을 로그로 남긴다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&DumpDb));

	FAutoConsoleCommand GTrimStopClips(
		TEXT("za.TrimStopClips"),
		TEXT("정지 클립의 샘플링 구간을 루트가 멈추는 시점까지로 줄인다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&TrimStopClips));

	// za.SetAimClip <DB 이름> <클립 패키지 경로> [<클립 경로> ...]: DB의 클립을 주어진 클립들로 교체한다
	void SetAimClip(const TArray<FString>& Args)
	{
		if (Args.Num() < 2)
			return;
		const FString DbPath = TEXT("/Game/Animation/MotionMatching/") + Args[0];
		UPoseSearchDatabase* Db = LoadObject<UPoseSearchDatabase>(nullptr, *(DbPath + TEXT(".") + Args[0]));
		if (!Db)
		{
			UE_LOG(LogTemp, Error, TEXT("[AimDB] %s 없음"), *Args[0]);
			return;
		}
		while (Db->GetNumAnimationAssets() > 0)
			Db->RemoveAnimationAssetAt(Db->GetNumAnimationAssets() - 1);
		for (int32 i = 1; i < Args.Num(); ++i)
		{
			UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *(Args[i] + TEXT(".") + FPackageName::GetShortName(Args[i])));
			if (!Clip)
			{
				UE_LOG(LogTemp, Error, TEXT("[AimDB] 클립 없음: %s"), *Args[i]);
				continue;
			}
			FPoseSearchDatabaseAnimationAsset Entry;
			Entry.AnimAsset = Clip;
			Db->AddAnimationAsset(Entry);
		}
		// 클립 목록을 바꾼 뒤 검색 인덱스를 다시 만들게 한다 (안 하면 예전 인덱스로 검색해 결과가 깨진다)
		Db->Modify(); // 포즈 서치가 캐시한 DB 키를 버리게 한다
		Db->PostEditChange();
		Db->MarkPackageDirty();
		UPackage* Package = Db->GetOutermost();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
		UE_LOG(LogTemp, Display, TEXT("[AimDB] %s 클립 %d개, 저장=%d"), *Args[0], Db->GetNumAnimationAssets(), bSaved);
	}

	// za.RemoveAimClips <DB 이름 접두어> <클립 이름 일부>: 이름이 접두어로 시작하는 모든 DB에서 해당 클립을 뺀다 (DB 설정은 그대로)
	void RemoveAimClips(const TArray<FString>& Args)
	{
		if (Args.Num() < 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법: za.RemoveAimClips <DB 이름 접두어> <클립 이름 일부>"));
			return;
		}
		FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		TArray<FAssetData> Assets;
		Registry.Get().GetAssetsByPath(TEXT("/Game/Animation/MotionMatching"), Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (!Asset.AssetName.ToString().StartsWith(Args[0]))
				continue;
			UPoseSearchDatabase* Db = Cast<UPoseSearchDatabase>(Asset.GetAsset());
			if (!Db)
				continue;
			int32 Removed = 0;
			for (int32 i = Db->GetNumAnimationAssets() - 1; i >= 0; --i)
			{
				if (GetNameSafe(Db->GetAnimationAsset(i)).Contains(Args[1]))
				{
					Db->RemoveAnimationAssetAt(i);
					++Removed;
				}
			}
			if (Removed == 0)
				continue;
			Db->Modify(); // 포즈 서치가 캐시한 DB 키를 버리게 한다
		Db->PostEditChange();
			Db->MarkPackageDirty();
			UPackage* Package = Db->GetOutermost();
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
			UE_LOG(LogTemp, Display, TEXT("[AimDB] %s: %d개 제거, 남은 클립 %d개, 저장=%d"), *Asset.AssetName.ToString(), Removed, Db->GetNumAnimationAssets(), bSaved);
		}
	}

	// za.WarmAimDatabases: 조준 DB(PSD_Aim_*)의 검색 인덱스를 미리 만든다. 수정한 DB는 처음 쓸 때 인덱스를 새로 만드는데,
	// 그동안(0.2~0.4초) 그 DB 검색을 건너뛰어 이전 클립(걷기)이 계속 재생되다 정지 클립이 중간부터 들어와 다리가 툭 튄다.
	void WarmAimDatabases(const TArray<FString>& Args)
	{
		using namespace UE::PoseSearch;
		FAssetRegistryModule& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		TArray<FAssetData> Assets;
		Registry.Get().GetAssetsByPath(TEXT("/Game/Animation/MotionMatching"), Assets);
		int32 Count = 0;
		for (const FAssetData& Asset : Assets)
		{
			if (!Asset.AssetName.ToString().StartsWith(TEXT("PSD_")))
				continue;
			if (const UPoseSearchDatabase* Db = Cast<UPoseSearchDatabase>(Asset.GetAsset()))
			{
				const EAsyncBuildIndexResult Result = FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Db,
					ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion);
				if (Result != EAsyncBuildIndexResult::Success)
					UE_LOG(LogTemp, Warning, TEXT("[AimDB] %s 인덱스 준비 실패"), *Asset.AssetName.ToString());
				++Count;
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[AimDB] DB %d개 인덱스 준비 완료"), Count);
	}

	FAutoConsoleCommand GWarmAimDatabases(
		TEXT("za.WarmAimDatabases"),
		TEXT("모션 매칭 DB들의 검색 인덱스를 미리 만든다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&WarmAimDatabases));

	FAutoConsoleCommand GRemoveAimClips(
		TEXT("za.RemoveAimClips"),
		TEXT("이름이 접두어로 시작하는 조준 DB들에서 해당 클립을 뺀다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&RemoveAimClips));

	FAutoConsoleCommand GSetAimClip(
		TEXT("za.SetAimClip"),
		TEXT("조준 DB의 클립을 교체한다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SetAimClip));

	FAutoConsoleCommand GSetAimSampling(
		TEXT("za.SetAimSampling"),
		TEXT("조준 DB의 클립 샘플링 구간을 [0, 끝 시간]으로 제한한다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SetAimSampling));

	FAutoConsoleCommand GMeasureLoopClips(
		TEXT("za.MeasureLoopClips"),
		TEXT("방향별 Loop 클립의 루트 모션 속도를 로그로 남긴다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&MeasureLoopClips));

	FAutoConsoleCommand GBuildAimDatabases(
		TEXT("za.BuildAimDatabases"),
		TEXT("조준 이동용 포즈 서치 데이터베이스(PSD_Aim_*)를 만든다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&BuildAimDatabases));
}

#endif
