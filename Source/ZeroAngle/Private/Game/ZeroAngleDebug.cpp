#include "Game/ZeroAngleDebug.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarShowDebug(
	TEXT("za.ShowDebug"), 0, TEXT("1이면 화면 디버그(이동/조준 상태 글자, 바인딩 확인, 탄 없음, 피격 글자, 플레이어 탄선)를 보인다"));

bool ZeroAngleDebug::IsShown()
{
	return CVarShowDebug.GetValueOnGameThread() != 0;
}
