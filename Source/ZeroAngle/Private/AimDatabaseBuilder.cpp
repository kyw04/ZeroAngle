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
		return (Name.Contains(TEXT("_Loop_")) && !Name.Contains(TEXT("_offset"))) || Name.Contains(TEXT("_Circle_Strafe"));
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

		const TArray<FAimDbSpec> Specs = {
			{ TEXT("PSD_Aim_Stand_Pistol"), TEXT("PSD_Stand_Run"),
			  { TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Run"), TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Walk") } },
			{ TEXT("PSD_Aim_Crouch_Pistol"), TEXT("PSD_Crouch_Walk"),
			  { TEXT("/Game/UEFN_Mannequin/Animations/_FixedPistol/Crouch") } },
		};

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
			for (const FString& Folder : Spec.Folders)
			{
				TArray<FAssetData> Assets;
				Registry.Get().GetAssetsByPath(*Folder, Assets, false);
				Assets.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });
				for (const FAssetData& Asset : Assets)
				{
					if (Asset.GetClass() != UAnimSequence::StaticClass() || !IsStrafeClip(Asset.AssetName.ToString()))
					{
						continue;
					}
					FPoseSearchDatabaseAnimationAsset Entry;
					Entry.AnimAsset = Asset.GetAsset();
					Db->AddAnimationAsset(Entry);
					++Added;
				}
			}

			Db->MarkPackageDirty();
			FAssetRegistryModule::AssetCreated(Db);
			FSavePackageArgs SaveArgs;
			SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
			const bool bSaved = UPackage::SavePackage(Package, Db, *FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()), SaveArgs);
			UE_LOG(LogTemp, Display, TEXT("[AimDB] %s: 클립 %d개, 저장=%d"), *Spec.Name, Added, bSaved);
		}
	}

	FAutoConsoleCommand GBuildAimDatabases(
		TEXT("za.BuildAimDatabases"),
		TEXT("조준 이동용 포즈 서치 데이터베이스(PSD_Aim_*)를 만든다"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&BuildAimDatabases));
}

#endif
