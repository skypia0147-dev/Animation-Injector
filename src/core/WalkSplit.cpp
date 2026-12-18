#include "core/WalkSplit.h"
#include "core/BlenderLayout.h"
#include "core/ClipHooks.h"
#include "core/LocomotionDrive.h"
#include "core/NodeFactory.h"
#include "runtime/WalkAxis.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AnimationInjector::WalkSplit {
namespace {

struct Variable {
    RE::BSFixedString name;
    float weight = 0.0f;
    float next = 0.0f;  // the slot above the walk (the strafe run or the run), 0 when there is none
};
using Variables = std::vector<Variable>;

struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};
using NameSet = std::unordered_set<std::string, NameHash, std::equal_to<>>;

std::atomic<float> g_blend{0.3f};
std::atomic<float> g_speed{0.0f};
// Blocking has one speed (vanilla's NPCBlocking): run mode while blocking is a walk too.
std::atomic<bool> g_blockWalks{false};
std::once_flag g_movementTypes;

// Graph pass (g_graphLock), published for the actors' steps and the clip hooks.
std::mutex g_graphLock;
struct Slot {
    std::string variable;
    float weight = 0.0f, next = 0.0f;
};
std::vector<Slot> g_variableList;
NameSet g_walkClipNames;
std::atomic<std::shared_ptr<const Variables>> g_variables;
std::atomic<std::shared_ptr<const NameSet>> g_walkClips;

// Per actor (g_actorLock): how many of its active walk clips play a file with the annotation, and its share. Another
// ladder's walk may be active beside the one that shows (12-18: 1HM_WalkForward started with 2HM_WalkForward on the
// player with a greatsword), so one plain walk does not undo an annotated one.
struct ActorState {
    int walkFiles = 0;
    float share = 0.0f;
    bool made = false;  // walkFiles > 0 at the last step
};
std::mutex g_actorLock;
std::unordered_map<RE::FormID, ActorState> g_actors;
// The active walk clips that play an annotated file, and whose actor they count for.
std::unordered_map<const RE::hkbClipGenerator*, RE::FormID> g_annotatedClips;
// Walk clips started before their file was bound: read at their first update.
std::unordered_set<const RE::hkbClipGenerator*> g_pending;
std::atomic<int> g_pendingCount{0};
std::atomic<int> g_annotatedCount{0};  // g_annotatedClips' size, for the deactivation hook's quick check

bool Contains(const char* text, const char* part) {
    if (!text) return false;
    const std::size_t n = std::strlen(part);
    for (const char* p = text; *p; ++p)
        if (_strnicmp(p, part, n) == 0) return true;
    return false;
}

// The movement types of people walking (Skyrim.esm: NPCDefault, NPC1HM, NPC2HM, NPCBow, NPCMagic) and walking while
// blocking (NPCBlocking), attacking (NPCAttacking, NPCAttacking2H) or casting (NPCMagicCasting): blocking plays the same
// walk files (12-18: at 81 with the 120 files the planted foot slid 40/s). Not the NPC* ones for another movement
// (sneaking, swimming, riding, sprinting, bleeding out, drunk), for a lunge (power attacks, shield charge) or for an
// aimed bow, whose walks are files of their own.
bool PeopleWalk(const char* name) {
    if (!name || std::strncmp(name, "NPC", 3) != 0) return false;
    for (const char* other :
        {"Sneak", "Swim", "Horse", "Sprint", "Bleed", "Drunk", "PowerAttack", "ShieldCharge", "Drawn"})
        if (Contains(name, other)) return false;
    return true;
}

void ApplyMovementTypes(float speed) {
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    int written = 0, seen = 0;
    std::string names;
    for (auto* type : data->GetFormArray<RE::BGSMovementType>()) {
        if (!type) continue;
        ++seen;
        const char* name = type->movementTypeData.typeName.c_str();
        auto& speeds = type->movementTypeData.defaultData.speeds;
        using Dir = RE::Movement::SPEED_DIRECTIONS;
        logger::debug("[WalkSplit] movement type '{}' {:08X}: walk L {:.2f} R {:.2f} F {:.2f} B {:.2f}, run F {:.2f}",
            name ? name : "", type->GetFormID(), speeds[Dir::kLeft][RE::Movement::MaxSpeeds::kWalk],
            speeds[Dir::kRight][RE::Movement::MaxSpeeds::kWalk], speeds[Dir::kForward][RE::Movement::MaxSpeeds::kWalk],
            speeds[Dir::kBack][RE::Movement::MaxSpeeds::kWalk], speeds[Dir::kForward][RE::Movement::MaxSpeeds::kRun]);
        if (!PeopleWalk(name)) continue;
        for (const auto dir : {Dir::kLeft, Dir::kRight, Dir::kForward, Dir::kBack}) {
            // Blocking runs at its walk's speed: it stays one speed.
            auto& run = speeds[dir][RE::Movement::MaxSpeeds::kRun];
            if (run <= speeds[dir][RE::Movement::MaxSpeeds::kWalk] + 1.0f) {
                run = speed;
                if (std::string_view(name) == "NPCBlocking") g_blockWalks.store(true);
            }
            speeds[dir][RE::Movement::MaxSpeeds::kWalk] = speed;
        }
        ++written;
        if (!names.empty()) names += ", ";
        names += name;
    }
    logger::info("[WalkSplit] walking speed {:.1f}: written={} of {} movement types ({})", speed, written, seen, names);
}

const RE::hkaAnimation* AnimationOf(const RE::hkbClipGenerator* clip) {
    auto* control = clip ? clip->animationControl.get() : nullptr;
    return control && control->binding ? control->binding->animation.get() : nullptr;
}

bool Annotated(const RE::hkaAnimation* animation) {
    for (const auto& track : animation->annotationTracks)
        for (const auto& note : track.annotations)
            if (const char* text = note.text.c_str(); text && _stricmp(text, kAnnotation) == 0) return true;
    return false;
}

// g_actorLock held.
void Forget(const RE::hkbClipGenerator* clip) {
    const auto it = g_annotatedClips.find(clip);
    if (it == g_annotatedClips.end()) return;
    if (const auto actor = g_actors.find(it->second); actor != g_actors.end() && actor->second.walkFiles > 0)
        --actor->second.walkFiles;
    g_annotatedClips.erase(it);
}

void Note(RE::Actor* actor, const RE::hkaAnimation* animation, const RE::hkbClipGenerator* clip) {
    if (!Annotated(animation)) return;
    std::scoped_lock guard(g_actorLock);
    Forget(clip);
    auto& state = g_actors[actor->GetFormID()];
    ++state.walkFiles;
    g_annotatedClips.emplace(clip, actor->GetFormID());
    g_annotatedCount.store(static_cast<int>(g_annotatedClips.size()), std::memory_order_relaxed);
    logger::debug("[WalkSplit] {:08X}: walk '{}' carries {} ({} active)", actor->GetFormID(),
        NodeFactory::NodeName(clip), kAnnotation, state.walkFiles);
}

bool IsWalkClip(const RE::hkbClipGenerator* clip) {
    const auto names = g_walkClips.load();
    const char* name = clip ? clip->name.c_str() : nullptr;
    return names && name && names->contains(std::string_view(name));
}

}  // namespace

void Prepare(float speed, float blend) {
    if (speed <= 0.0f) return;
    g_blend.store(blend);
    g_speed.store(speed);
    std::call_once(g_movementTypes, [speed] {
        if (auto* tasks = SKSE::GetTaskInterface()) tasks->AddTask([speed] { ApplyMovementTypes(speed); });
    });
}

bool BindLadder(RE::hkbBehaviorGraph* graph, RE::hkbNode* ladder) {
    if (!graph || !ladder || !NodeFactory::SameVTable(ladder, RE::VTABLE_hkbBlenderGenerator)) return false;
    const auto* blender = reinterpret_cast<const Havok::BlenderGeneratorLayout*>(ladder);
    const RE::hkbClipGenerator* walk = nullptr;
    float weight = 0.0f;
    for (int i = 0; i < blender->children._size; ++i) {
        const auto* child = blender->children._data[i];
        auto* generator = child ? reinterpret_cast<RE::hkbNode*>(child->generator) : nullptr;
        if (!generator || !NodeFactory::SameVTable(generator, RE::VTABLE_hkbClipGenerator)) continue;
        const auto* clip = reinterpret_cast<const RE::hkbClipGenerator*>(generator);
        const char* name = clip->name.c_str();
        if (std::fabs(clip->playbackSpeed - 1.0f) > 0.001f || !Contains(name, "Walk") || Contains(name, "Run"))
            continue;
        if (!walk || child->weight > weight) {
            walk = clip;
            weight = child->weight;
        }
    }
    if (!walk || weight <= 0.0f) return false;
    float next = 0.0f;
    for (int i = 0; i < blender->children._size; ++i)
        if (const auto* child = blender->children._data[i];
            child && child->weight > weight && (next == 0.0f || child->weight < next))
            next = child->weight;
    const std::string variable = fmt::format("AI_LadderWalk{}_{}", static_cast<int>(std::lround(weight * 100.0f)),
        static_cast<int>(std::lround(next * 100.0f)));
    if (!LocomotionDrive::RebindLadderAxis(graph, ladder, variable.c_str())) return false;
    std::scoped_lock guard(g_graphLock);
    bool added = g_walkClipNames.emplace(walk->name.c_str()).second;
    if (added) g_walkClips.store(std::make_shared<const NameSet>(g_walkClipNames));
    if (std::none_of(
            g_variableList.begin(), g_variableList.end(), [&](const auto& v) { return v.variable == variable; })) {
        g_variableList.push_back({variable, weight, next});
        auto list = std::make_shared<Variables>();
        for (const auto& slot : g_variableList)
            list->push_back({RE::BSFixedString(slot.variable.c_str()), slot.weight, slot.next});
        g_variables.store(std::move(list));
    }
    logger::debug("[WalkSplit] '{}': walk '{}' at {:.2f}, next slot {:.2f} -> {}", NodeFactory::NodeName(ladder),
        walk->name.c_str(), weight, next, variable);
    return true;
}

void OnClipActivated(RE::hkbClipGenerator* clip, const RE::hkbContext& context) {
    if (!IsWalkClip(clip)) return;
    auto* actor = ClipHooks::ActorForContext(context);
    if (!actor) return;
    if (const auto* animation = AnimationOf(clip)) {
        Note(actor, animation, clip);
        return;
    }
    std::scoped_lock guard(g_actorLock);
    if (g_pending.insert(clip).second) g_pendingCount.fetch_add(1, std::memory_order_relaxed);
}

void OnClipUpdate(RE::hkbClipGenerator* clip, const RE::hkbContext& context) {
    if (g_pendingCount.load(std::memory_order_relaxed) == 0) return;
    {
        std::scoped_lock guard(g_actorLock);
        if (!g_pending.contains(clip)) return;
    }
    const auto* animation = AnimationOf(clip);
    if (!animation) return;
    {
        std::scoped_lock guard(g_actorLock);
        if (g_pending.erase(clip)) g_pendingCount.fetch_sub(1, std::memory_order_relaxed);
    }
    if (auto* actor = ClipHooks::ActorForContext(context)) Note(actor, animation, clip);
}

void OnClipDeactivated(RE::hkbClipGenerator* clip) {
    if (g_pendingCount.load(std::memory_order_relaxed) == 0 && g_annotatedCount.load(std::memory_order_relaxed) == 0)
        return;
    std::scoped_lock guard(g_actorLock);
    if (g_pending.erase(clip)) g_pendingCount.fetch_sub(1, std::memory_order_relaxed);
    Forget(clip);
    g_annotatedCount.store(static_cast<int>(g_annotatedClips.size()), std::memory_order_relaxed);
}

Share Step(RE::Actor* actor, float seconds) {
    Share out;
    if (!actor || !g_variables.load()) return out;
    const auto* state = actor->AsActorState();
    std::scoped_lock guard(g_actorLock);
    // An actor enters the table with its first annotated walk (Note): the others keep vanilla's mix.
    const auto found = g_actors.find(actor->GetFormID());
    if (found == g_actors.end()) return out;
    auto& s = found->second;
    // Blocking in run mode moves at the walk's speed, with the engine's running state on: that is a walk.
    const bool running = state && (state->IsSprinting() ||
                                      (state->actorState1.running && !(g_blockWalks.load() && actor->IsBlocking())));
    const float target = s.walkFiles > 0 && !running ? 1.0f : 0.0f;
    const float blend = g_blend.load(std::memory_order_relaxed);
    const float before = s.share;
    if (s.share != target) {
        const float step = blend > 0.0f ? seconds / blend : 1.0f;
        s.share = target > s.share ? std::min(target, s.share + step) : std::max(target, s.share - step);
    }
    out.value = s.share;
    out.made = s.walkFiles > 0;
    const bool moved = s.share != before;
    out.changed = moved || out.made != s.made;
    s.made = out.made;
    if (moved && (s.share == 0.0f || s.share == 1.0f) && actor->IsPlayerRef())
        logger::debug("[WalkSplit] player: {}", s.share == 1.0f ? "the walk alone" : "vanilla's walk / run mix");
    return out;
}

void Write(RE::BShkbAnimationGraph* graph, float axis, const Share& share, bool force) {
    // Steady at the walk the values do not change with the axis; steady at 0 they follow it (force).
    if (!graph || (!share.changed && (!force || share.value >= 1.0f))) return;
    const auto variables = g_variables.load();
    if (!variables) return;
    const float made = g_speed.load(std::memory_order_relaxed);
    for (const auto& v : *variables) {
        const float mix = share.made ? WalkAxis(axis, v.weight, v.next, made) : axis;
        const float value = mix + (v.weight - mix) * share.value;
        graph->SetGraphVariableFloat(v.name, value);
    }
}

bool Any() { return g_variables.load() != nullptr; }

void Reset() {
    std::scoped_lock guard(g_actorLock);
    g_actors.clear();
    g_annotatedClips.clear();
    g_annotatedCount.store(0);
    g_pending.clear();
    g_pendingCount.store(0);
}

}  // namespace AnimationInjector::WalkSplit
