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
		Db->MarkPackageDirty();
		UPackage* Package = Db->GetOutermost();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
		UE_LOG(LogTemp, Display, TEXT("[AimDB] %s 샘플링 구간 0~%.2f, 저장=%d"), *Args[0], End, bSaved);
	}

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
		Db->MarkPackageDirty();
		UPackage* Package = Db->GetOutermost();
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
		UE_LOG(LogTemp, Display, TEXT("[AimDB] %s 클립 %d개, 저장=%d"), *Args[0], Db->GetNumAnimationAssets(), bSaved);
	}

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
