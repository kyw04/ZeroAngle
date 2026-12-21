#pragma once

#include "CoreMinimal.h"
#include "Character/ShooterComponentBase.h"
#include "Cover/CoverTypes.h"
#include "Character/LocomotionTypes.h"
#include "ShooterAIDriver.generated.h"

// AI가 플레이어와 같은 몸을 조종하는 계층. 길찾기·조준 회전·조준/사격/장전/엄폐 명령을
// 플레이어 컴포넌트의 입력 함수(MoveByInput, PressAim, StartFire 등)로 넣는다.
// 명령을 하나라도 받기 전엔 컨트롤러·몸을 건드리지 않는다.
UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class ZEROANGLE_API UShooterAIDriver : public UShooterComponentBase
{
	GENERATED_BODY()

public:
	UShooterAIDriver();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// 길찾기로 Goal까지 간다. 내비 위에 없거나 경로가 없으면 false (움직이지 않는다).
	bool MoveTo(const FVector& Goal, float AcceptRadius = 60.f);
	void StopMove();
	bool IsMoving() const { return bMoving; }
	bool HasArrived() const { return bArrived; }
	// 경로를 따라가다 StuckTime 동안 못 움직였다
	bool MoveFailed() const { return bMoveFailed; }

	void SetGait(EGait Gait);
	void SetCrouch(bool bCrouch);

	// 조준점. 있으면 컨트롤 회전(머리·총이 보는 방향)이 회전 속도 제한을 지켜 그쪽으로 돈다.
	void SetAimLocation(const FVector& Point);
	void ClearAimLocation();
	bool HasAimLocation() const { return bHasAim; }
	// 컨트롤 회전이 조준점 방향 ToleranceDeg 안에 들어왔는지
	bool IsAimSettled(float ToleranceDeg) const;

	// 우클릭 누름/뗌과 같다. 엄폐 전환 중엔 끝날 때까지 미룬다.
	void SetAiming(bool bAim);
	bool WantsAim() const { return bWantAim || bAimHold; }
	// 조준 유지: 켜져 있는 동안엔 SetAiming(false)(무기 쪽 점사 끝 조준 풀기 등)가 와도 조준을 유지한다.
	// 열린 곳 교전에서 조준이 켜졌다 꺼졌다 하면 이동 애니메이션 DB가 스트레이프↔일반으로 바뀌며
	// 돌아서 출발하는 클립이 나왔다 끊겼다 한다 (뒷걸음·달리다 말다).
	void SetAimHold(bool bHold) { if (bHold) TakeControl(); bAimHold = bHold; }
	// 한 발 쏜다 (클릭 한 번)
	void PullTrigger();
	void Reload();

	// Info의 벽 앞까지 간 뒤 벽 쪽으로 밀어 (플레이어와 같은 붙기 경로로) 엄폐한다. 길이 없으면 false.
	bool EnterCoverAt(const FCoverInfo& Info);
	void LeaveCover();
	bool IsInCover() const;
	bool IsEnteringCover() const { return bCoverPending; }
	// 엄폐에 붙은 채 벽을 따라 이 방향으로 민다 (이번 틱만. 매 틱 불러야 계속 민다)
	void SlideInCover(const FVector& WorldDir) { CoverSlideDir = WorldDir; }
	// 엄폐 전환 클립 중: 이동·조준 명령을 보류한다
	bool IsBusy() const;

	UPROPERTY(EditAnywhere, Category = AI)
	float AimYawRate = 240.f;
	UPROPERTY(EditAnywhere, Category = AI)
	float AimPitchRate = 120.f;
	// 경로 중간 점에 이만큼 다가가면 다음 점으로
	UPROPERTY(EditAnywhere, Category = AI)
	float PathReachRadius = 60.f;
	// 경로를 따라 이만큼 앞 점을 보고 걷는다 (모퉁이마다 방향이 툭 꺾여 돌기·출발·정지 클립이 번갈아 나오지 않게)
	UPROPERTY(EditAnywhere, Category = AI)
	float PathLookAheadDist = 150.f;
	// 걷는 중 이동 방향을 초당 이 각도까지만 돌린다 (멈춰 있다 출발할 땐 바로)
	UPROPERTY(EditAnywhere, Category = AI)
	float MoveTurnRate = 270.f;
	// 이만큼 앞에 몸이 걸릴 것이 있으면 비켜 간다
	UPROPERTY(EditAnywhere, Category = AI)
	float AvoidProbeDist = 60.f;
	// 이동 중 이 시간 동안 거의 못 움직이면 실패
	UPROPERTY(EditAnywhere, Category = AI)
	float StuckTime = 1.0f;
	// 엄폐 벽 앞에서 이 시간 안에 못 붙으면 포기
	UPROPERTY(EditAnywhere, Category = AI)
	float CoverPushTimeout = 1.5f;
	// 엄폐 중 목적지가 벽에서 이만큼 넘게 떨어져 있어야 벽을 떠난다 (아니면 벽 따라 이동)
	UPROPERTY(EditAnywhere, Category = AI)
	float CoverLeaveDistance = 100.f;

protected:
	virtual void BeginPlay() override;

private:
	void TakeControl();
	void TickMove(float DeltaTime);
	void TickCover(float DeltaTime);
	void TickAim(float DeltaTime);
	// ai.DebugBackwardMove: 몸이 이동 방향을 등지고 움직이면(뒷걸음) 그때 상태를 로그로 남긴다
	void LogBackwardMove();
	// ai.DebugInWall: 몸이 벽 안에 들어가거나 한 프레임에 크게 튀면 그때 상태를 로그로 남긴다
	void CheckInWall(float DeltaTime);
	FVector LastCheckLocation = FVector::ZeroVector;
	bool bWasInWall = false;
	float InWallCheckTimer = 0.f;
	double LastBackwardLog = -100.0;
	// ai.DebugApproach: 플레이어 가까이에서 플레이어 쪽으로 오는 적의 몸·가속·메시 방향을 0.5초마다 남긴다
	void LogApproach();
	double LastApproachLog = -100.0;
	void FeedMove(const FVector& WorldDir);
	FVector DesiredAimDir() const;

	bool bActive = false;

	TArray<FVector> PathPoints;
	int32 PathIndex = 0;
	FVector MoveGoal = FVector::ZeroVector;
	float MoveAcceptRadius = 60.f;
	bool bMoving = false;
	// 달리기 요청이어도 출발은 걷기로 하고 잠깐 뒤 달린다 (서 있다 바로 달리면 달리기 시작 클립이 몸을 숙였다 편다)
	EGait DesiredGait = EGait::Run;
	float MoveTime = 0.f;
	void ApplyGait();
	bool bArrived = false;
	bool bMoveFailed = false;
	float StuckTimer = 0.f;
	FVector LastMoveDir = FVector::ZeroVector;

	bool bHasAim = false;
	FVector AimLocation = FVector::ZeroVector;
	bool bWantAim = false;
	bool bAimHold = false;
	bool bAimApplied = false;

	bool bWantCrouch = false;
	bool bCrouchSet = false;

	bool bCoverPending = false;
	FCoverInfo PendingCover;
	float CoverPushTimer = 0.f;
	FVector CoverSlideDir = FVector::ZeroVector;
};
