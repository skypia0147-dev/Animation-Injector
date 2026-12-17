#pragma once
#include "PCH.h"

// 바닐라 이동 클립의 틀린 발 동기 지점(FootLeft·FootRight)을 실제 착지로 고친다.
//
// 방향 블렌드(동기 블렌더)는 이웃 방향 사다리를 섞을 때 공통 동기 지점으로 위상을 맞추고, 가중치가 0이 된 방향 클립을 껐다가
// 다시 섞일 때 0초부터 켠다. 한 칸의 발 이벤트가 빠졌거나(2HM_RunBackward는 FootLeft만) 반대 발 자리에 있으면 동기가 재생
// 중인 클립을 끌어당겨 방향을 바꿀 때 자세가 튀거나 발이 미끄러진다(12-18 실측: 2HM 뒤왼 -> 뒤 달리기 프레임당 발 이동
// 11~45u, 고친 뒤 2.8~2.9u). 고칠 칸과 값은 LocomotionRework docs/방향전환_발동기_전수조사.md(바닐라 비헤이비어 12개 전수).
//
// Apply: GraphInjector의 CreateSymbolIdMap 패스에서 3인칭 캐릭터 프로젝트의 그래프마다 한 번, 엔진이 그래프를 액터마다
// 복제하기 전에 그래프 트리거를 고친다. <Locomotion> 선언과 무관하다. 지금 트리거가 표의 바닐라 값과 같을 때만 바꾼다.
// OnClipActivated: 파일 주석을 쓰는 칸(은신 앞오른 걷기)은 클립이 시작될 때 엔진이 주석을 트리거로 바꾼 뒤, 재생 파일이
// 바닐라의 틀린 주석을 가졌을 때만 고친다(OAR 교체 파일은 그 파일의 주석 그대로).
namespace AnimationInjector::SyncPointFix {

struct Summary {
    int written = 0;     // 발 트리거를 고친 클립 수
    int mismatched = 0;  // 고친 뒤에도 이웃 방향과 발 이벤트 구성이 다른 클립 쌍(로그만, 고치지 않음)
};

// 표(SyncPointFix.cpp)의 클립 중 클립 이름·재생 파일·지금의 발 트리거가 모두 표와 같은 것의 발 트리거를 바꾼다. 그 다음
// 방향 블렌드마다 이웃 방향의 같은 칸끼리 발 이벤트(FootLeft·FootRight) 구성을 비교해 다른 쌍을 로그에 남긴다.
Summary Apply(RE::hkbBehaviorGraph* master, const RE::BSScrapArray<RE::hkbBehaviorGraph*>& graphs);

// 클립이 시작된 직후(ClipHooks Activate): 주석에서 온 발 트리거를 고칠 칸이면 고친다. 매 시작마다 불리므로 대상이 아니면
// 길이 비교에서 바로 돌아온다.
void OnClipActivated(RE::hkbClipGenerator* clip);

}  // namespace AnimationInjector::SyncPointFix
