#include "AI/CameraCorridorSubsystem.h"

#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

bool UCameraCorridorSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

bool UCameraCorridorSubsystem::GetCameraView(FVector& OutLocation, FVector& OutForward) const
{
	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	if (!Cam)
		return false;

	OutLocation = Cam->GetCameraLocation();
	OutForward = Cam->GetCameraRotation().Vector();
	return true;
}

bool UCameraCorridorSubsystem::GetCorridor(FVector& OutStart, FVector& OutEnd) const
{
	const APlayerCameraManager* Cam = UGameplayStatics::GetPlayerCameraManager(GetWorld(), 0);
	const APawn* Player = UGameplayStatics::GetPlayerPawn(GetWorld(), 0);
	if (!Cam || !Player)
		return false;

	FVector Start = Cam->GetCameraLocation();
	FVector End = Player->GetActorLocation();
	Start.Z = End.Z = 0.f;

	FVector Dir = End - Start;
	const float Length = Dir.Size();
	if (Length <= PlayerEndTrim + KINDA_SMALL_NUMBER)
		return false;

	Dir /= Length;
	OutStart = Start;
	OutEnd = End - Dir * PlayerEndTrim;
	return true;
}

bool UCameraCorridorSubsystem::IsPointInCorridor(const FVector& Point, float ExtraRadius) const
{
	FVector Start, End;
	if (!GetCorridor(Start, End))
		return false;

	const FVector Flat(Point.X, Point.Y, 0.f);
	return FMath::PointDistToSegment(Flat, Start, End) < CorridorRadius + ExtraRadius;
}

bool UCameraCorridorSubsystem::FindDetour(const FVector& A, const FVector& B, float Margin, FVector& OutDetour) const
{
	FVector Start, End;
	if (!GetCorridor(Start, End))
		return false;

	const FVector A2(A.X, A.Y, 0.f);
	const FVector B2(B.X, B.Y, 0.f);

	FVector OnPath, OnAxis;
	FMath::SegmentDistToSegmentSafe(A2, B2, Start, End, OnPath, OnAxis);
	if (FVector::Dist(OnPath, OnAxis) > CorridorRadius)
		return false;	// 통로를 지나지 않음

	const FVector Axis = (End - Start).GetSafeNormal();
	const FVector Perp(-Axis.Y, Axis.X, 0.f);
	const float SideA = FVector::DotProduct(A2 - Start, Perp);
	const float SideB = FVector::DotProduct(B2 - Start, Perp);

	FVector Detour2D;
	if (SideA * SideB < 0.f)
	{
		// 통로 반대편으로 가야 함 → 플레이어 너머로 돌아감 (화면을 가리지 않음)
		Detour2D = End + Axis * (PlayerEndTrim + CorridorRadius + Margin);
	}
	else
	{
		// 같은 쪽 → 통로 바깥으로 밀어낸 지점 경유
		const float Side = SideA != 0.f ? FMath::Sign(SideA) : 1.f;
		Detour2D = OnAxis + Perp * Side * (CorridorRadius + Margin);
	}

	OutDetour = FVector(Detour2D.X, Detour2D.Y, A.Z);
	return true;
}