// 무기 애니메이션 에셋을 만드는 에디터 콘솔 명령.
// za.MakeFireMontage <원본 시퀀스 경로> <새 이름> : 원본을 첫 프레임 기준 가산(additive) 시퀀스로 복제하고,
//   그 시퀀스로 DefaultSlot 몽타주를 만들어 /Game/Animation/Weapon/Montages 에 저장한다.
#if WITH_EDITOR

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshModel.h"
#include "AnimationRuntime.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"

namespace
{
	const FString MontageFolder = TEXT("/Game/Animation/Weapon/Montages/");

	bool SaveAsset(UObject* Asset)
	{
		UPackage* Package = Asset->GetOutermost();
		Asset->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);
		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(Package, Asset,
			*FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), SaveArgs);
	}

	void MakeFireMontage(const TArray<FString>& Args)
	{
		if (Args.Num() < 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법: za.MakeFireMontage <원본 시퀀스 경로> <새 이름>"));
			return;
		}
		const FString SrcPath = Args[0];
		UAnimSequence* Src = LoadObject<UAnimSequence>(nullptr, *(SrcPath + TEXT(".") + FPackageName::GetShortName(SrcPath)));
		if (!Src)
		{
			UE_LOG(LogTemp, Error, TEXT("[FireMontage] 원본 없음: %s"), *SrcPath);
			return;
		}

		// 1) 가산 시퀀스: 자기 첫 프레임과의 차이만 남겨, 어떤 자세 위에도 반동만 얹히게 한다
		const FString SeqName = TEXT("AS_") + Args[1] + TEXT("_Additive");
		UPackage* SeqPackage = CreatePackage(*(MontageFolder + SeqName));
		UAnimSequence* Additive = Cast<UAnimSequence>(StaticDuplicateObject(Src, SeqPackage, *SeqName, RF_Public | RF_Standalone | RF_Transactional));
		if (!Additive)
			return;
		Additive->Modify();
		Additive->AdditiveAnimType = AAT_LocalSpaceBase;
		Additive->RefPoseType = ABPT_LocalAnimFrame;
		Additive->RefPoseSeq = nullptr;
		Additive->RefFrameIndex = 0;
		Additive->PostEditChange();
		const bool bSeqSaved = SaveAsset(Additive);

		// 2) 몽타주: DefaultSlot 한 트랙에 가산 시퀀스 하나
		const FString MontageName = TEXT("AM_") + Args[1];
		UPackage* MontagePackage = CreatePackage(*(MontageFolder + MontageName));
		UAnimMontage* Montage = NewObject<UAnimMontage>(MontagePackage, *MontageName, RF_Public | RF_Standalone | RF_Transactional);
		Montage->SetSkeleton(Additive->GetSkeleton());
		const float Length = Additive->GetPlayLength();
		FSlotAnimationTrack& Track = Montage->SlotAnimTracks.Num() > 0 ? Montage->SlotAnimTracks[0] : Montage->SlotAnimTracks.AddDefaulted_GetRef();
		Track.SlotName = TEXT("DefaultSlot");
		Track.AnimTrack.AnimSegments.Reset();
		FAnimSegment Segment;
		Segment.SetAnimReference(Additive, true);
		Segment.AnimStartTime = 0.f;
		Segment.AnimEndTime = Length;
		Segment.StartPos = 0.f;
		Track.AnimTrack.AnimSegments.Add(Segment);
		Montage->CompositeSections.Reset();
		FCompositeSection Section;
		Section.SectionName = TEXT("Default");
		Section.SetTime(0.f);
		Montage->CompositeSections.Add(Section);
		Montage->BlendIn.SetBlendTime(0.05f);
		Montage->BlendOut.SetBlendTime(0.15f);
		Montage->SetCompositeLength(Length);
		Montage->PostEditChange();
		const bool bMontageSaved = SaveAsset(Montage);

		UE_LOG(LogTemp, Display, TEXT("[FireMontage] %s(%.2fs) 저장=%d, %s 저장=%d, 가산=%d"),
			*SeqName, Length, bSeqSaved, *MontageName, bMontageSaved, Montage->IsValidAdditive());
	}

	// za.DumpMeshBones <스켈레탈 메시 경로> [스케일] : 본별 버텍스 범위(메시 공간, 스케일 적용)를 로그로 남긴다.
	// 가장 영향이 큰 본으로 버텍스를 나눈다. 총구·조준점 좌표를 잴 때 쓴다.
	void DumpMeshBones(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
			return;
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Args[0] + TEXT(".") + FPackageName::GetShortName(Args[0])));
		const FSkeletalMeshModel* Model = Mesh ? Mesh->GetImportedModel() : nullptr;
		if (!Model || Model->LODModels.Num() == 0)
		{
			UE_LOG(LogTemp, Error, TEXT("[MeshBones] 메시 또는 임포트 데이터 없음"));
			return;
		}
		const float Scale = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 1.f;
		const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
		TMap<int32, FBox> Boxes;
		TMap<int32, TArray<FVector>> Points;
		for (const FSkelMeshSection& Section : Model->LODModels[0].Sections)
		{
			for (const FSoftSkinVertex& V : Section.SoftVertices)
			{
				int32 Best = 0;
				for (int32 i = 1; i < MAX_TOTAL_INFLUENCES; ++i)
					if (V.InfluenceWeights[i] > V.InfluenceWeights[Best])
						Best = i;
				const int32 Bone = Section.BoneMap[V.InfluenceBones[Best]];
				Boxes.FindOrAdd(Bone) += FVector(V.Position) * Scale;
				Points.FindOrAdd(Bone).Add(FVector(V.Position) * Scale);
			}
		}
		for (TPair<int32, TArray<FVector>>& Pair : Points)
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				TArray<float> Vals;
				for (const FVector& P : Pair.Value)
					Vals.Add(P[Axis]);
				Vals.Sort();
				const int32 N = Vals.Num();
				UE_LOG(LogTemp, Display, TEXT("[MeshBones] %s 축%c 5%%=%.2f 50%%=%.2f 95%%=%.2f (n=%d)"),
					*Ref.GetBoneName(Pair.Key).ToString(), TEXT("XYZ")[Axis], Vals[N * 5 / 100], Vals[N / 2], Vals[N * 95 / 100], N);
			}
		}
		// 총열 축 계산: 몸체+슬라이드 버텍스의 주성분(가장 긴 방향)을 총열 축으로 본다.
		// 탄창은 손잡이(뒤쪽)에 있으니 탄창이 음수 쪽이 되도록 방향을 정하고, 탄창 쪽이 아래다.
		{
			TArray<FVector> Frame;
			FVector SlideC = FVector::ZeroVector, MagC = FVector::ZeroVector;
			int32 NS = 0, NM = 0;
			for (const TPair<int32, TArray<FVector>>& Pair : Points)
			{
				const FString BoneName = Ref.GetBoneName(Pair.Key).ToString();
				for (const FVector& P : Pair.Value)
				{
					if (BoneName == TEXT("body") || BoneName == TEXT("slide")) { Frame.Add(P); }
					if (BoneName == TEXT("slide")) { SlideC += P; ++NS; }
					if (BoneName == TEXT("mag")) { MagC += P; ++NM; }
				}
			}
			if (Frame.Num() > 0 && NS > 0 && NM > 0)
			{
				SlideC /= NS; MagC /= NM;
				FVector Mean = FVector::ZeroVector;
				for (const FVector& P : Frame) Mean += P;
				Mean /= Frame.Num();
				double C[3][3] = {};
				for (const FVector& P : Frame)
				{
					const FVector D = P - Mean;
					for (int a = 0; a < 3; ++a) for (int b = 0; b < 3; ++b) C[a][b] += D[a] * D[b];
				}
				FVector U(1, 0.3, 0.1);
				for (int it = 0; it < 100; ++it)
				{
					FVector N(C[0][0]*U.X + C[0][1]*U.Y + C[0][2]*U.Z, C[1][0]*U.X + C[1][1]*U.Y + C[1][2]*U.Z, C[2][0]*U.X + C[2][1]*U.Y + C[2][2]*U.Z);
					U = N.GetSafeNormal();
				}
				if (FVector::DotProduct(MagC - Mean, U) > 0) U = -U; // 탄창(뒤쪽)이 음수 쪽
				FVector Up = (SlideC - MagC).GetSafeNormal();
				Up = (Up - FVector::DotProduct(Up, U) * U).GetSafeNormal();
				const FVector R = FVector::CrossProduct(Up, U);
				// 총 기준 좌표(앞, 오른쪽, 위)에서 본 버텍스 범위
				FBox G(ForceInit);
				for (const FVector& P : Frame)
					G += FVector(FVector::DotProduct(P, U), FVector::DotProduct(P, R), FVector::DotProduct(P, Up));
				UE_LOG(LogTemp, Display, TEXT("[MeshBones] 총열축 앞=%s 오른쪽=%s 위=%s"), *U.ToString(), *R.ToString(), *Up.ToString());
				UE_LOG(LogTemp, Display, TEXT("[MeshBones] 총 좌표 범위 최소=%s 최대=%s (앞,오른쪽,위)"), *G.Min.ToString(), *G.Max.ToString());
				// 정적 총(앞끝 x=0.43, 좌우 중심 0, 슬라이드 윗면 z=2.13)에 맞추는 컴포넌트 변환
				const FMatrix ToFrame(FVector(U.X, R.X, Up.X), FVector(U.Y, R.Y, Up.Y), FVector(U.Z, R.Z, Up.Z), FVector::ZeroVector);
				const FRotator Q = FQuat(ToFrame).Rotator();
				const FVector T(0.43 - G.Max.X, -G.GetCenter().Y, 2.13 - G.Max.Z);
				UE_LOG(LogTemp, Display, TEXT("[MeshBones] 컴포넌트 회전=%s 위치=%s"), *Q.ToString(), *T.ToString());
			}
		}
		// 전체 버텍스에서 앞쪽 끝(최대 X) 1.5cm 단면과 뒤쪽 끝(최소 X) 단면의 중심을 구한다
		{
			FBox All(ForceInit);
			for (const TPair<int32, FBox>& Pair : Boxes)
				All += Pair.Value;
			FBox Front(ForceInit), Rear(ForceInit);
			for (const TPair<int32, TArray<FVector>>& Pair : Points)
				for (const FVector& P : Pair.Value)
				{
					if (P.X > All.Max.X - 1.5f) Front += P;
					if (P.X < All.Min.X + 1.5f) Rear += P;
				}
			UE_LOG(LogTemp, Display, TEXT("[MeshBones] 전체 최소=%s 최대=%s"), *All.Min.ToString(), *All.Max.ToString());
			UE_LOG(LogTemp, Display, TEXT("[MeshBones] 앞끝 단면 최소=%s 최대=%s 중심=%s"), *Front.Min.ToString(), *Front.Max.ToString(), *Front.GetCenter().ToString());
			UE_LOG(LogTemp, Display, TEXT("[MeshBones] 뒤끝 단면 최소=%s 최대=%s 중심=%s"), *Rear.Min.ToString(), *Rear.Max.ToString(), *Rear.GetCenter().ToString());
		}
		for (const TPair<int32, FBox>& Pair : Boxes)
		{
			const FTransform RefPose = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Pair.Key);
			UE_LOG(LogTemp, Display, TEXT("[MeshBones] %s 최소=%s 최대=%s 본위치=%s"),
				*Ref.GetBoneName(Pair.Key).ToString(), *Pair.Value.Min.ToString(), *Pair.Value.Max.ToString(),
				*(RefPose.GetLocation() * Scale).ToString());
		}
	}

	// za.MaskAdditiveUpperBody <가산 시퀀스 경로> [기준 본=spine_01] : 기준 본과 그 자식이 아닌 본(루트·골반·다리)의 트랙을 지운다.
	// 트랙이 없는 본은 기준 자세와 차이가 없어 가산이 0이 된다. 걸으며 장전할 때 장전 클립의 다리·골반 움직임이 걷기 위에 얹히지 않게 한다.
	void MaskAdditiveUpperBody(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogTemp, Warning, TEXT("사용법: za.MaskAdditiveUpperBody <가산 시퀀스 경로> [기준 본]"));
			return;
		}
		UAnimSequence* Seq = LoadObject<UAnimSequence>(nullptr, *(Args[0] + TEXT(".") + FPackageName::GetShortName(Args[0])));
		if (!Seq || !Seq->GetSkeleton() || !Seq->IsValidAdditive())
		{
			UE_LOG(LogTemp, Error, TEXT("[MaskUpper] 가산 시퀀스가 아님: %s"), *Args[0]);
			return;
		}
		const FName RootName = Args.Num() > 1 ? FName(*Args[1]) : FName(TEXT("spine_01"));
		const FReferenceSkeleton& Ref = Seq->GetSkeleton()->GetReferenceSkeleton();
		const int32 RootIndex = Ref.FindBoneIndex(RootName);
		if (RootIndex == INDEX_NONE)
		{
			UE_LOG(LogTemp, Error, TEXT("[MaskUpper] 본 없음: %s"), *RootName.ToString());
			return;
		}
		TArray<FName> Tracks;
		Seq->GetDataModel()->GetBoneTrackNames(Tracks);
		IAnimationDataController& Controller = Seq->GetController();
		Controller.OpenBracket(FText::FromString(TEXT("Mask additive to upper body")));
		int32 Removed = 0;
		for (const FName& Name : Tracks)
		{
			const int32 Index = Ref.FindBoneIndex(Name);
			if (Index == INDEX_NONE || Index == RootIndex || Ref.BoneIsChildOf(Index, RootIndex))
				continue;
			if (Controller.RemoveBoneTrack(Name))
			{
				++Removed;
				UE_LOG(LogTemp, Display, TEXT("[MaskUpper] 트랙 지움: %s"), *Name.ToString());
			}
		}
		Controller.CloseBracket();
		Seq->PostEditChange();
		const bool bSaved = SaveAsset(Seq);
		UE_LOG(LogTemp, Display, TEXT("[MaskUpper] %s: 트랙 %d개 중 %d개 지움, 저장=%d"), *Seq->GetName(), Tracks.Num(), Removed, bSaved);
	}

	// za.DumpAnimTracks <시퀀스 경로> : 움직이는 본 트랙마다 시간별 위치(본 로컬, cm)를 로그로 남긴다.
	// 재장전 소리 타이밍(탄창이 빠지고 들어가는 순간, 슬라이드)을 찾을 때 쓴다.
	void DumpAnimTracks(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
			return;
		UAnimSequence* Seq = LoadObject<UAnimSequence>(nullptr, *(Args[0] + TEXT(".") + FPackageName::GetShortName(Args[0])));
		if (!Seq)
		{
			UE_LOG(LogTemp, Error, TEXT("[AnimTracks] 시퀀스 없음: %s"), *Args[0]);
			return;
		}
		const IAnimationDataModel* Model = Seq->GetDataModel();
		const int32 NumKeys = Model->GetNumberOfKeys();
		const float Length = Seq->GetPlayLength();
		TArray<FName> Tracks;
		Model->GetBoneTrackNames(Tracks);
		UE_LOG(LogTemp, Display, TEXT("[AnimTracks] %s 길이=%.3f초 키=%d 트랙=%d"), *Seq->GetName(), Length, NumKeys, Tracks.Num());
		for (const FName& Name : Tracks)
		{
			FBox Box(ForceInit);
			float MaxAngle = 0.f;
			const FTransform First = Model->GetBoneTrackTransform(Name, FFrameNumber(0));
			for (int32 K = 0; K < NumKeys; ++K)
			{
				const FTransform T = Model->GetBoneTrackTransform(Name, FFrameNumber(K));
				Box += T.GetLocation();
				MaxAngle = FMath::Max(MaxAngle, FMath::RadiansToDegrees(First.GetRotation().AngularDistance(T.GetRotation())));
			}
			const float Move = Box.GetSize().GetMax();
			if (Move < 0.3f && MaxAngle < 2.f)
				continue;
			UE_LOG(LogTemp, Display, TEXT("[AnimTracks] 본 %s 이동폭=%.1fcm 최대회전=%.0f도"), *Name.ToString(), Move, MaxAngle);
			const int32 Step = FMath::Max(1, NumKeys / 40);
			for (int32 K = 0; K < NumKeys; K += Step)
			{
				const FTransform T = Model->GetBoneTrackTransform(Name, FFrameNumber(K));
				const float Time = NumKeys > 1 ? Length * K / (NumKeys - 1) : 0.f;
				UE_LOG(LogTemp, Display, TEXT("[AnimTracks]   %s t=%.3f (%.0f%%) 위치=%s 회전차=%.0f도"), *Name.ToString(), Time, Length > 0.f ? 100.f * Time / Length : 0.f,
					*T.GetLocation().ToCompactString(), FMath::RadiansToDegrees(First.GetRotation().AngularDistance(T.GetRotation())));
			}
		}
	}

	FAutoConsoleCommand DumpAnimTracksCmd(
		TEXT("za.DumpAnimTracks"),
		TEXT("시퀀스에서 움직이는 본 트랙의 시간별 위치를 로그로 남긴다. <시퀀스 경로>"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&DumpAnimTracks));

	FAutoConsoleCommand MaskAdditiveUpperBodyCmd(
		TEXT("za.MaskAdditiveUpperBody"),
		TEXT("가산 시퀀스에서 기준 본(기본 spine_01) 아래가 아닌 본 트랙을 지워 상체에만 가산되게 한다. <가산 시퀀스 경로> [기준 본]"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&MaskAdditiveUpperBody));

	FAutoConsoleCommand DumpMeshBonesCmd(
		TEXT("za.DumpMeshBones"),
		TEXT("스켈레탈 메시의 본별 버텍스 범위를 로그로 남긴다. <메시 경로> [스케일]"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&DumpMeshBones));

	FAutoConsoleCommand MakeFireMontageCmd(
		TEXT("za.MakeFireMontage"),
		TEXT("원본 시퀀스를 첫 프레임 기준 가산 시퀀스로 복제하고 DefaultSlot 몽타주를 만든다. <원본 경로> <새 이름>"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&MakeFireMontage));
}

#endif
