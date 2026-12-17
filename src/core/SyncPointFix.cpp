#include "core/SyncPointFix.h"
#include "core/BlenderLayout.h"
#include "core/NodeChildren.h"
#include "core/NodeFactory.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <unordered_set>

namespace AnimationInjector::SyncPointFix {
namespace {
using Havok::BlenderGeneratorLayout;
using Havok::Readable;

// 발 동기 지점 하나: 'L' = FootLeft, 'R' = FootRight, 시각(초, 클립 시작 기준).
struct Foot {
    char foot;
    float time;
};
// 고칠 클립 하나. 클립 생성기 이름(표의 이름으로 시작: 같은 파일을 0.1배속·10배속으로 트는 `…Slow`·`…Fast` 칸 포함)·재생
// 파일(이름 끝)·지금의 발 트리거(`from`, 순서 무관)가 모두 같을 때만 발 트리거를 `to`로 바꾼다. 다른 모드가 이미 고친 그래프나 같은 이름의 다른 칸은 그대로 둔다. 발이 아닌 트리거는 남긴다.
// 값의 근거: LocomotionRework docs/방향전환_발동기_전수조사.md(2026-12-18). `to`는 그 파일의 실제 착지(발가락 높이와 발
// 디딤 구간)이고, 같은 파일을 바르게 쓰는 바닐라 칸이 있으면 그 값이다.
struct Fix {
    const char* clip;
    const char* file;
    std::array<Foot, 2> from;
    int fromCount;
    std::array<Foot, 2> to;
    int toCount;
};
constexpr Fix kFixes[] = {
    // 2HM (1hm_locomotion·BlockBehavior)
    {"2HM_RunBackward", "2hm_runbackward.hkx", {{{'L', 0.433f}}}, 1, {{{'R', 0.033f}, {'L', 0.433f}}}, 2},
    {"2HM_WalkLeft", "2hm_walkleft.hkx", {{{'R', 0.033f}}}, 1, {{{'R', 0.033f}, {'L', 0.733f}}}, 2},
    {"2HM_WalkBackwardLeft", "2hm_walkbackwardleft.hkx", {{{'L', 1.067f}}}, 1, {{{'L', 0.033f}, {'R', 0.933f}}}, 2},
    {"2HM_WalkBackwardLeft", "2hm_walkbackwardleft.hkx", {{{'L', 0.867f}}}, 1, {{{'L', 0.033f}, {'R', 0.933f}}}, 2},
    {"2HM_WalkBackwardRight", "2hm_walkbackwardright.hkx", {{{'L', 0.8f}, {'R', 1.767f}}}, 2,
        {{{'L', 0.067f}, {'R', 0.933f}}}, 2},
    {"2HM_RunStrafeRight", "2hm_runstraferight.hkx", {{{'L', 0.033f}, {'R', 0.367f}}}, 2,
        {{{'L', 0.267f}, {'R', 0.6f}}}, 2},
    // 활 (1hm_locomotion·BlockBehavior)
    {"Bow_WalkBackwardRight", "bow_walkbackwardright.hkx", {{{'L', 0.8f}, {'R', 1.767f}}}, 2,
        {{{'L', 0.033f}, {'R', 0.933f}}}, 2},
    {"Bow_WalkForward", "bow_walkforward.hkx", {{{'R', 0.367f}, {'R', 0.967f}}}, 2, {{{'L', 0.033f}, {'R', 0.967f}}},
        2},
    {"Bow_RunStrafeRight", "bow_runforwardright.hkx", {{{'L', 0.267f}, {'R', 0.6f}}}, 2,
        {{{'L', 0.033f}, {'R', 0.367f}}}, 2},
    {"Bow_RunStrafeLeft", "bow_runstrafeleft.hkx", {}, 0, {{{'L', 0.265f}, {'R', 0.601f}}}, 2},
    // 활 시위 당김 (bow_direction_behavior)
    {"Bow_WalkBackwardLeft", "bowdrawn_walkbackwardleft.hkx", {{{'L', 0.633f}, {'R', 1.067f}}}, 2,
        {{{'R', 0.533f}, {'L', 1.033f}}}, 2},
    {"Bow_WalkBackwardRight", "bowdrawn_walkbackwardright.hkx", {{{'R', 0.633f}, {'L', 1.067f}}}, 2,
        {{{'L', 0.433f}, {'R', 0.967f}}}, 2},
    // 석궁 (1hm_locomotion), 석궁 조준 (crossbow_direction_behavior: 같은 파일, 1hm_locomotion 칸의 값)
    {"CrossBow_WalkBackwardRight", "crossbow_walkbackwardright.hkx", {{{'L', 0.8f}, {'R', 1.767f}}}, 2,
        {{{'L', 0.033f}, {'R', 0.933f}}}, 2},
    {"CrossBow_WalkBackwardRight", "crossbow_walkbackwardright.hkx", {{{'R', 0.633f}, {'L', 1.067f}}}, 2,
        {{{'L', 0.033f}, {'R', 0.933f}}}, 2},
    {"CrossBow_WalkBackward", "crossbow_walkbackward.hkx", {{{'R', 0.633f}, {'L', 1.233f}}}, 2,
        {{{'L', 0.033f}, {'R', 0.933f}}}, 2},
    {"CrossBow_WalkBackwardLeft", "crossbow_walkbackwardleft.hkx", {{{'L', 0.633f}, {'R', 1.067f}}}, 2,
        {{{'L', 0.033f}, {'R', 0.9f}}}, 2},
    {"CrossBow_WalkLeft", "crossbow_walkleft.hkx", {{{'L', 0.467f}, {'R', 1.033f}}}, 2,
        {{{'R', 0.033f}, {'L', 0.733f}}}, 2},
    {"CrossBow_WalkRight", "crossbow_walkright.hkx", {{{'L', 0.467f}, {'R', 1.033f}}}, 2,
        {{{'L', 0.7f}, {'R', 1.433f}}}, 2},
    // 마법 (1hm_locomotion·magic_readied: 두 발이 같은 시각 / 0_master: 오른발 −29%). 바른 값은 MagicBehavior의 같은 칸.
    {"Magic_WalkBackwardRight", "mag_walkbackwardright.hkx", {{{'R', 0.667f}, {'L', 0.667f}}}, 2,
        {{{'L', 0.667f}, {'R', 1.733f}}}, 2},
    {"Magic_WalkBackwardRight", "mag_walkbackwardright.hkx", {{{'L', 0.8f}, {'R', 1.133f}}}, 2,
        {{{'L', 0.8f}, {'R', 1.733f}}}, 2},
    {"MagicCast_WalkBackwardRight", "magcast_walkbckwrdrht.hkx", {{{'R', 0.667f}, {'L', 0.667f}}}, 2,
        {{{'L', 0.667f}, {'R', 1.7f}}}, 2},
    {"MagicCast_WalkBackwardRight", "magcast_walkbckwrdrht.hkx", {{{'L', 0.8f}, {'R', 1.133f}}}, 2,
        {{{'L', 0.8f}, {'R', 1.7f}}}, 2},
    {"Magic_RunBackward", "mag_runbackward.hkx", {}, 0, {{{'R', 0.033f}, {'L', 0.4f}}}, 2},
    {"MagicCast_RunBackward", "magcast_runbackward.hkx", {}, 0, {{{'R', 0.033f}, {'L', 0.4f}}}, 2},
    {"MagCast_StrafeRight", "magcast_runstraferight.hkx", {{{'L', 0.333f}}}, 1, {{{'L', 0.333f}, {'R', 0.6f}}}, 2},
    // 0.1배속 칸만 틀린 것(1배속 칸은 바름): 마법 시전 앞오른 걷기(0_master)
    {"MagicCast_WalkForwardRightSlow", "magcast_walkfrwrdright.hkx", {{{'R', 0.733f}}}, 1,
        {{{'L', 0.033f}, {'R', 0.733f}}}, 2},
};
constexpr float kTolerance = 0.002f;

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

// 경로의 마지막 이름이 `file`인가(대소문자 무시).
bool PlaysFile(const RE::hkbClipGenerator* clip, const char* file) {
    const char* path = clip->animationName.c_str();
    if (!path) return false;
    const char* base = path;
    for (const char* p = path; *p; ++p)
        if (*p == '\\' || *p == '/') base = p + 1;
    return _stricmp(base, file) == 0;
}

// 클립의 지금 발 트리거가 `from`과 같은가(개수·발·시각, 순서 무관).
bool FeetMatch(const RE::hkbClipGenerator* clip, const Fix& fix, std::int32_t left, std::int32_t right) {
    std::vector<Foot> have;
    if (const auto* triggers = clip->triggers.get())
        for (const auto& t : triggers->triggers) {
            const auto id = static_cast<std::int32_t>(t.event.id);
            if (id != left && id != right) continue;
            if (t.relativeToEndOfClip) return false;
            have.push_back({id == left ? 'L' : 'R', t.localTime});
        }
    if (static_cast<int>(have.size()) != fix.fromCount) return false;
    for (int i = 0; i < fix.fromCount; ++i) {
        const auto& want = fix.from[i];
        const auto hit = std::find_if(have.begin(), have.end(),
            [&](const Foot& f) { return f.foot == want.foot && std::fabs(f.time - want.time) < kTolerance; });
        if (hit == have.end()) return false;
        have.erase(hit);
    }
    return true;
}

// 발 트리거를 `to`로 바꾼 새 배열(발이 아닌 트리거는 그대로, 시각 순). 옛 배열은 놓아 둔다(다른 노드가 같이 쓸 수 있음).
void Rewrite(RE::hkbClipGenerator* clip, const Fix& fix, std::int32_t left, std::int32_t right) {
    std::vector<NodeFactory::TriggerDef> defs;
    if (const auto* old = clip->triggers.get())
        for (const auto& t : old->triggers) {
            const auto id = static_cast<std::int32_t>(t.event.id);
            if (id == left || id == right) continue;
            defs.push_back({t.localTime, id, t.relativeToEndOfClip, t.event.payload.get(), t.acyclic});
        }
    for (int i = 0; i < fix.toCount; ++i) defs.push_back({fix.to[i].time, fix.to[i].foot == 'L' ? left : right, false});
    std::stable_sort(defs.begin(), defs.end(), [](const auto& a, const auto& b) {
        if (a.relativeToEnd != b.relativeToEnd) return !a.relativeToEnd;
        return !a.relativeToEnd && a.time < b.time;
    });
    *reinterpret_cast<RE::hkbClipTriggerArray**>(&clip->triggers) = NodeFactory::MakeTriggerArray(defs);
}

std::string FeetText(const Foot* feet, int count) {
    std::string s;
    for (int i = 0; i < count; ++i) s += fmt::format("{}{}{:.3f}", i ? " " : "", feet[i].foot, feet[i].time);
    return s.empty() ? "none" : s;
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

// 은신 앞오른 걷기(바닐라 sneakwalk_frwrdright.hkx, 1.967초): 파일 주석 FootLeft 1.100·FootRight 1.933이 실제 착지
// (오른발 1.167·왼발 1.933)와 좌우가 바뀌어 있다. 이웃 앞 걷기(sneakwalk_forward.hkx)는 FootRight 1.133·FootLeft 1.933.
constexpr float kSneakDuration = 1.9667f;
constexpr float kSneakLeft = 1.1f;      // 주석 FootLeft (실제 오른발)
constexpr float kSneakRight = 1.9333f;  // 주석 FootRight (실제 왼발)
constexpr float kSneakFixed = 1.1333f;  // 오른발 시각(앞 걷기와 같은 값)

bool HasNote(const RE::hkaAnimation* animation, const char* text, float time) {
    for (const auto& track : animation->annotationTracks)
        for (const auto& note : track.annotations)
            if (std::fabs(note.time - time) < 0.01f)
                if (const char* s = note.text.c_str(); s && _stricmp(s, text) == 0) return true;
    return false;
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
        const int left = FindEvent(graph, "FootLeft");
        const int right = FindEvent(graph, "FootRight");
        if (left < 0 || right < 0) continue;
        for (auto* clip : clips) {
            const char* name = NodeFactory::NodeName(clip);
            if (!name) continue;
            for (const auto& fix : kFixes) {
                if (_strnicmp(name, fix.clip, std::strlen(fix.clip)) != 0 || !PlaysFile(clip, fix.file)) continue;
                // 발 트리거가 없다는 표는 파일 주석을 쓰지 않는 칸(flags 16)에서만 맞는다.
                if (fix.fromCount == 0 && !(clip->flags & 16)) continue;
                if (!FeetMatch(clip, fix, left, right)) continue;
                Rewrite(clip, fix, left, right);
                ++summary.written;
                logger::info("[SyncPoints] {}: '{}' feet {} -> {}", graphName, name,
                    FeetText(fix.from.data(), fix.fromCount), FeetText(fix.to.data(), fix.toCount));
                break;
            }
        }
        for (auto* blend : blends) summary.mismatched += CompareNeighbors(graphName, blend, left, right);
    }
    return summary;
}

void OnClipActivated(RE::hkbClipGenerator* clip) {
    if (!clip || (clip->flags & 16)) return;
    auto* triggers = clip->triggers.get();
    auto* control = clip->animationControl.get();
    const auto* animation = control && control->binding ? control->binding->animation.get() : nullptr;
    if (!triggers || !animation || std::fabs(animation->duration - kSneakDuration) > 0.01f) return;
    // 주석에서 온 트리거(isAnnotation) 둘: 1.100의 것과 1.933의 것.
    RE::hkClipTrigger* first = nullptr;
    RE::hkClipTrigger* second = nullptr;
    for (auto& t : triggers->triggers) {
        if (!t.isAnnotation || t.relativeToEndOfClip) continue;
        if (std::fabs(t.localTime - kSneakLeft) < 0.01f) first = &t;
        if (std::fabs(t.localTime - kSneakRight) < 0.01f) second = &t;
    }
    if (!first || !second || first->event.id == second->event.id) return;
    // 재생 파일이 바닐라의 좌우 바뀐 주석을 가졌을 때만(OAR 교체 파일은 그 파일의 주석 그대로).
    if (!HasNote(animation, "FootLeft", kSneakLeft) || !HasNote(animation, "FootRight", kSneakRight)) return;
    std::swap(first->event.id, second->event.id);
    first->localTime = kSneakFixed;
    static std::atomic_bool logged{false};
    if (!logged.exchange(true))
        logger::info("[SyncPoints] '{}': sneak walk forward-right feet swapped to FootRight {:.3f} FootLeft {:.3f}",
            NodeFactory::NodeName(clip), kSneakFixed, kSneakRight);
}

}  // namespace AnimationInjector::SyncPointFix
