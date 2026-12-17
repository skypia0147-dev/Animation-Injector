#pragma once
#include "PCH.h"

// 바닐라 이동 클립의 빠진 동기 지점(발 이벤트)을 그래프 템플릿의 트리거 배열에 채운다.
//
// 방향 블렌드(동기 블렌더)는 가중치가 0이 된 방향 클립을 끄고, 다시 섞일 때 0초부터 켠다. 새로 켜진 클립과 재생 중인
// 이웃 클립의 발 이벤트 구성이 다르면 동기가 재생 중인 클립을 끌어당겨 한 프레임에 자세가 튄다. 2HM_RunBackward는
// FootLeft만 있어서(이웃한 뒤왼·뒤오른과 10배속 칸 2HM_RunBackwardFast는 FootRight 0.033도 있음) 뒤왼 -> 뒤 달리기
// 전환에서 뒤왼 클립이 반 주기 끌려갔다(12-18 실측: 프레임당 발 이동 11~45u, 채운 뒤 2.6~2.9u).
//
// GraphInjector의 CreateSymbolIdMap 패스에서 3인칭 캐릭터 프로젝트의 그래프마다 한 번, 엔진이 그래프를 액터마다 복제하기
// 전에 돈다. <Locomotion> 선언과 무관하게 바닐라 그래프를 고친다.
namespace AnimationInjector::SyncPointFix {

struct Summary {
    int written = 0;     // 이벤트를 채운 클립 수
    int mismatched = 0;  // 고친 뒤에도 이웃 방향과 발 이벤트 구성이 다른 클립 쌍(로그만, 고치지 않음)
};

// 표(SyncPointFix.cpp)의 클립 중 그 이벤트가 없는 것에 채운다. 이미 있으면 건드리지 않는다. 그 다음 방향 블렌드마다
// 이웃 방향의 같은 칸끼리 발 이벤트(FootLeft·FootRight) 구성을 비교해 다른 쌍을 로그에 남긴다.
Summary Apply(RE::hkbBehaviorGraph* master, const RE::BSScrapArray<RE::hkbBehaviorGraph*>& graphs);

}  // namespace AnimationInjector::SyncPointFix
