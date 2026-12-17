#include "core/SyncPointFix.h"
#include "core/BlenderLayout.h"
#include "core/NodeChildren.h"
#include "core/NodeFactory.h"

#include <algorithm>
#include <unordered_set>

namespace AnimationInjector::SyncPointFix {
namespace {
using Havok::BlenderGeneratorLayout;
using Havok::Readable;

// 채울 동기 지점: 클립 생성기 이름(대소문자 무시)과 이벤트·시각(초). 바닐라 1hm_locomotion(Melee_Locomotion_Behavior)과
// BlockBehavior 두 곳에 같은 클립이 있다.
struct Fill {
    const char* clip;
    const char* event;
    float time;
};
// 2HM_RunBackward: FootLeft 0.433만 있음. 뒤왼·뒤오른 달리기와 10배속 칸(2HM_RunBackwardFast, 같은 파일)은 FootRight
// 0.033이 있고, 바닐라 파일의 오른발 착지도 5%(0.033초)다.
constexpr Fill kFills[] = {
    {"2HM_RunBackward", "FootRight", 0.033f},
};

// 그래프 이벤트 이름표에서 찾기만 한다(없으면 -1, 추가하지 않음).
std::int32_t FindEvent(RE::hkbBehaviorGraph* graph, const char* name) {
    auto* data = graph ? graph->data.get() : nullptr;
    auto* strings = data ? data->stringData.get() : nullptr;
    if (!strings) return -1;
    const auto& names = strings->eventNames;
    for (std::int32_t i = 0; i < names._size; ++i)
        if (const char* s = names._data[i].c_str(); s && _stricmp(s, name) == 0) return i;
    return -1;
}

bool HasEvent(const RE::hkbClipTriggerArray* triggers, std::int32_t id) {
    if (!triggers) return false;
    for (const auto& t : triggers->triggers)
        if (static_cast<std::int32_t>(t.event.id) == id) return true;
    return false;
}

// 클립의 트리거 배열을 기존 것 + 새 트리거로 바꾼다(시각 순). 옛 배열은 놓아 둔다(다른 노드가 같이 쓸 수 있음).
void AddTrigger(RE::hkbClipGenerator* clip, std::int32_t id, float time) {
    std::vector<NodeFactory::TriggerDef> defs;
    if (const auto* old = clip->triggers.get())
        for (const auto& t : old->triggers)
            defs.push_back({t.localTime, static_cast<std::int32_t>(t.event.id), t.relativeToEndOfClip,
                t.event.payload.get(), t.acyclic});
    const auto at =
        std::find_if(defs.begin(), defs.end(), [&](const auto& d) { return !d.relativeToEnd && d.time > time; });
    defs.insert(at, NodeFactory::TriggerDef{time, id, false});
    *reinterpret_cast<RE::hkbClipTriggerArray**>(&clip->triggers) = NodeFactory::MakeTriggerArray(defs);
}

// 한 칸의 발 이벤트 구성: 1 = FootLeft, 2 = FootRight.
int FeetOf(const RE::hkbClipGenerator* clip, std::int32_t left, std::int32_t right) {
    int feet = 0;
    if (const auto* triggers = clip->triggers.get())
        for (const auto& t : triggers->triggers) {
            const auto id = static_cast<std::int32_t>(t.event.id);
            if (id == left) feet |= 1;
            if (id == right) feet |= 2;
        }
    return feet;
}

const char* FeetName(int feet) {
    static const char* const names[] = {"none", "FootLeft", "FootRight", "FootLeft+FootRight"};
    return names[feet & 3];
}

// blender의 칸들(클립 생성기만). 칸이 클립이 아니면 null.
std::vector<RE::hkbClipGenerator*> SlotsOf(RE::hkbNode* node) {
    std::vector<RE::hkbClipGenerator*> slots;
    if (!node || !NodeFactory::SameVTable(node, RE::VTABLE_hkbBlenderGenerator)) return slots;
    const auto* b = reinterpret_cast<const BlenderGeneratorLayout*>(node);
    if (b->children._size <= 0 || !Readable(b->children._data, b->children._size * sizeof(void*))) return slots;
    for (int i = 0; i < b->children._size; ++i) {
        const auto* child = b->children._data[i];
        auto* gen = child ? reinterpret_cast<RE::hkbNode*>(child->generator) : nullptr;
        slots.push_back(gen && NodeFactory::SameVTable(gen, RE::VTABLE_hkbClipGenerator)
                            ? reinterpret_cast<RE::hkbClipGenerator*>(gen)
                            : nullptr);
    }
    return slots;
}

// 방향 블렌드(BSCyclicBlendTransitionGenerator 아래 블렌더) 하나: 이웃 방향 사다리의 같은 칸끼리 발 이벤트 비교.
int CompareNeighbors(const char* graphName, RE::hkbNode* blend, std::int32_t left, std::int32_t right) {
    const auto* b = reinterpret_cast<const BlenderGeneratorLayout*>(blend);
    const int n = b->children._size;
    if (n < 3 || !Readable(b->children._data, n * sizeof(void*))) return 0;
    std::vector<std::vector<RE::hkbClipGenerator*>> ladders;
    for (int i = 0; i < n; ++i) {
        const auto* child = b->children._data[i];
        ladders.push_back(SlotsOf(child ? reinterpret_cast<RE::hkbNode*>(child->generator) : nullptr));
    }
    int found = 0;
    for (int i = 0; i < n; ++i) {
        const auto& a = ladders[i];
        const auto& c = ladders[(i + 1) % n];
        for (std::size_t s = 0; s < std::min(a.size(), c.size()); ++s) {
            if (!a[s] || !c[s]) continue;
            const int fa = FeetOf(a[s], left, right), fc = FeetOf(c[s], left, right);
            if (fa == 0 || fc == 0 || fa == fc) continue;  // 발 이벤트가 없는 칸은 정규화 시간으로 맞춘다
            ++found;
            logger::info("[SyncPoints] {}: '{}' has {}, its neighbor '{}' has {}", graphName,
                NodeFactory::NodeName(a[s]), FeetName(fa), NodeFactory::NodeName(c[s]), FeetName(fc));
        }
    }
    return found;
}
}  // namespace

Summary Apply(RE::hkbBehaviorGraph* master, const RE::BSScrapArray<RE::hkbBehaviorGraph*>& graphs) {
    Summary summary;
    std::vector<RE::hkbBehaviorGraph*> all;
    if (master) all.push_back(master);
    for (auto* g : graphs)
        if (g && g != master) all.push_back(g);
    std::vector<NodeChildren::Child> buffer;
    std::unordered_set<RE::hkbNode*> seen;
    for (auto* graph : all) {
        auto* root = graph->rootGenerator.get();
        if (!root) continue;
        const char* graphName = NodeFactory::NodeName(root);
        std::vector<RE::hkbClipGenerator*> clips;
        std::vector<RE::hkbNode*> blends;
        std::vector<RE::hkbNode*> stack{root};
        while (!stack.empty()) {
            auto* node = stack.back();
            stack.pop_back();
            if (!node || !seen.insert(node).second || seen.size() > 400000) continue;
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbClipGenerator))
                clips.push_back(reinterpret_cast<RE::hkbClipGenerator*>(node));
            else if (NodeFactory::SameVTable(node, RE::VTABLE_BSCyclicBlendTransitionGenerator)) {
                auto* blend = reinterpret_cast<RE::hkbNode*>(
                    reinterpret_cast<RE::BSCyclicBlendTransitionGenerator*>(node)->generator);
                if (blend && NodeFactory::SameVTable(blend, RE::VTABLE_hkbBlenderGenerator)) blends.push_back(blend);
            }
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbBehaviorReferenceGenerator)) continue;
            const int count = NodeChildren::List(node, buffer);
            for (int i = count - 1; i >= 0; --i) stack.push_back(buffer[i].node);
        }
        for (const auto& fill : kFills)
            for (auto* clip : clips) {
                const char* name = NodeFactory::NodeName(clip);
                if (!name || _stricmp(name, fill.clip) != 0) continue;
                const int id = FindEvent(graph, fill.event);
                if (id < 0 || HasEvent(clip->triggers.get(), id)) continue;
                AddTrigger(clip, id, fill.time);
                ++summary.written;
                logger::info("[SyncPoints] {}: '{}' + {} at {:.3f}s", graphName, name, fill.event, fill.time);
            }
        if (blends.empty()) continue;
        const int left = FindEvent(graph, "FootLeft");
        const int right = FindEvent(graph, "FootRight");
        if (left < 0 || right < 0) continue;
        for (auto* blend : blends) summary.mismatched += CompareNeighbors(graphName, blend, left, right);
    }
    return summary;
}

}  // namespace AnimationInjector::SyncPointFix
