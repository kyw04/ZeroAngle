#include "AI/ShooterAIController.h"

void AShooterAIController::UpdateControlRotation(float DeltaTime, bool bUpdatePawn)
{
	// 컨트롤 회전은 건드리지 않고, 엔진처럼 몸에만 알린다 (몸이 컨트롤 회전을 따를지는 폰 설정이 정한다)
	APawn* const MyPawn = GetPawn();
	if (!MyPawn || !bUpdatePawn)
		return;
	const FRotator Rot = GetControlRotation();
	if (!MyPawn->GetActorRotation().Equals(Rot, 1e-3f))
		MyPawn->FaceRotation(Rot, DeltaTime);
}
