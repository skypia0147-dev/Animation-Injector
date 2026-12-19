#include "core/GaitSplit.h"
#include "core/BlenderLayout.h"
#include "core/ClipHooks.h"
#include "core/LocomotionDrive.h"
#include "core/NodeFactory.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace AnimationInjector::GaitSplit {
namespace {

constexpr std::array<const char*, kKinds> kAnnotations{kWalkAnnotation, kRunAnnotation};
constexpr std::array<const char*, kKinds> kNames{"walk", "run"};

struct Variable {
    RE::BSFixedString name;
    std::array<float, kKinds> weight{};  // of its walk and run slots, 0 when the ladder has none
    bool start = false;                  // BindLadder's
};
using Variables = std::vector<Variable>;

struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};
using ClipNames = std::unordered_map<std::string, Kind, NameHash, std::equal_to<>>;

std::array<std::atomic<float>, kKinds> g_blend{0.3f, 0.3f};
std::array<std::atomic<float>, kKinds> g_speed{0.0f, 0.0f};
std::once_flag g_movementTypes;

// Graph pass (g_graphLock), published for the actors' steps and the clip hooks.
std::mutex g_graphLock;
struct Slot {
    std::string variable;
    std::array<float, kKinds> weight{};
    bool start = false;
};
std::vector<Slot> g_variableList;
ClipNames g_clipNames;
std::atomic<std::shared_ptr<const Variables>> g_variables;
std::atomic<std::shared_ptr<const ClipNames>> g_clips;

// Per actor (g_actorLock): its active walk and run clips by whether they play a file with the annotation, and its
// shares. Another ladder's walk may be active beside the one that shows (12-18: 1HM_WalkForward started with
// 2HM_WalkForward on the player with a greatsword), so one plain clip does not undo an annotated one. `made` stays
// while no clip of the gait plays: into a run the run's clip starts only as the axis leaves the walk.
struct ActorState {
    std::array<int, kKinds> annotated{}, plain{};
    std::array<bool, kKinds> made{};
    GaitShare share;
};
struct ActiveClip {
    RE::FormID actor = 0;
    Kind kind = kWalk;
    bool annotated = false;
};
std::mutex g_actorLock;
std::unordered_map<RE::FormID, ActorState> g_actors;
std::unordered_map<const RE::hkbClipGenerator*, ActiveClip> g_active;
// Clips started before their file was bound: read at their first update.
std::unordered_set<const RE::hkbClipGenerator*> g_pending;
std::atomic<int> g_pendingCount{0};
std::atomic<int> g_activeCount{0};  // g_active's size, for the deactivation hook's quick check

bool Contains(const char* text, const char* part) {
    if (!text) return false;
    const std::size_t n = std::strlen(part);
    for (const char* p = text; *p; ++p)
        if (_strnicmp(p, part, n) == 0) return true;
    return false;
}

// The movement types of people walking (Skyrim.esm: NPCDefault, NPC1HM, NPC2HM, NPCBow, NPCMagic) and walking while
// blocking (NPCBlocking) or casting (NPCMagicCasting): blocking plays the same walk files (12-18: at 81 with the 120
// files the planted foot slid 40/s). Not the NPC* ones for another movement (sneaking, swimming, riding, sprinting,
// bleeding out, drunk), for a shield charge or for an aimed bow, whose walks are files of their own. Nor attacking
// (NPCAttacking, NPCAttacking2H, NPCPowerAttacking): an attack on the move shows the legs of the attack's own files
// (1HM_RunFwdAttackRight ..., mixed by SpeedDamped in 1hm_behavior), made for vanilla's speeds (12-19 user decision).
bool PeopleWalk(const char* name) {
    if (!name || std::strncmp(name, "NPC", 3) != 0) return false;
    for (const char* other : {"Sneak", "Swim", "Horse", "Sprint", "Bleed", "Drunk", "Attack", "ShieldCharge", "Drawn"})
        if (Contains(name, other)) return false;
    return true;
}

// Of those, the ones that run. Blocking has one speed (vanilla 81), so run mode walks there too.
bool PeopleRun(const char* name) { return PeopleWalk(name) && !Contains(name, "Block"); }

void ApplyMovementTypes(float walk, float run) {
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    using Dir = RE::Movement::SPEED_DIRECTIONS;
    using Max = RE::Movement::MaxSpeeds;
    int seen = 0;
    std::array<int, kKinds> written{};
    std::array<std::string, kKinds> names;
    const auto count = [&](Kind kind, const char* name) {
        ++written[kind];
        if (!names[kind].empty()) names[kind] += ", ";
        names[kind] += name;
    };
    for (auto* type : data->GetFormArray<RE::BGSMovementType>()) {
        if (!type) continue;
        ++seen;
        const char* name = type->movementTypeData.typeName.c_str();
        auto& speeds = type->movementTypeData.defaultData.speeds;
        logger::debug(
            "[GaitSplit] movement type '{}' {:08X}: walk L {:.2f} R {:.2f} F {:.2f} B {:.2f}, run L {:.2f} R {:.2f} "
            "F {:.2f} B {:.2f}",
            name ? name : "", type->GetFormID(), speeds[Dir::kLeft][Max::kWalk], speeds[Dir::kRight][Max::kWalk],
            speeds[Dir::kForward][Max::kWalk], speeds[Dir::kBack][Max::kWalk], speeds[Dir::kLeft][Max::kRun],
            speeds[Dir::kRight][Max::kRun], speeds[Dir::kForward][Max::kRun], speeds[Dir::kBack][Max::kRun]);
        const bool walks = walk > 0.0f && PeopleWalk(name), runs = run > 0.0f && PeopleRun(name);
        if (!walks && !runs) continue;
        for (const auto dir : {Dir::kLeft, Dir::kRight, Dir::kForward, Dir::kBack}) {
            auto& walkSpeed = speeds[dir][Max::kWalk];
            auto& runSpeed = speeds[dir][Max::kRun];
            if (runs)
                runSpeed = run;
            else if (!PeopleRun(name))
                runSpeed = walk;
            if (walks) walkSpeed = walk;
        }
        if (walks) count(kWalk, name);
        if (runs) count(kRun, name);
    }
    if (walk > 0.0f)
        logger::info("[GaitSplit] walking speed {:.1f}: written={} of {} movement types ({})", walk, written[kWalk],
            seen, names[kWalk]);
    if (run > 0.0f)
        logger::info("[GaitSplit] running speed {:.1f}: written={} of {} movement types ({})", run, written[kRun], seen,
            names[kRun]);
}

// The movement type the actor moves by now has one speed (blocking): the engine's running state stays on, but
// that is a walk.
bool OneSpeed(RE::Actor* actor) {
    const auto* process = actor->GetActorRuntimeData().currentProcess;
    if (!process || !process->high) return false;
    using Dir = RE::Movement::SPEED_DIRECTIONS;
    using Max = RE::Movement::MaxSpeeds;
    const auto& forward = process->high->currentMovementType.defaultData.speeds[Dir::kForward];
    return forward[Max::kRun] > 0.0f && forward[Max::kRun] <= forward[Max::kWalk] + 1.0f;
}

const RE::hkaAnimation* AnimationOf(const RE::hkbClipGenerator* clip) {
    auto* control = clip ? clip->animationControl.get() : nullptr;
    return control && control->binding ? control->binding->animation.get() : nullptr;
}

// g_actorLock held.
void Forget(const RE::hkbClipGenerator* clip) {
    const auto it = g_active.find(clip);
    if (it == g_active.end()) return;
    const auto [formID, kind, annotated] = it->second;
    if (const auto found = g_actors.find(formID); found != g_actors.end()) {
        auto& actor = found->second;
        auto& clips = annotated ? actor.annotated[kind] : actor.plain[kind];
        if (clips > 0) --clips;
        if (actor.annotated[kind] == 0 && actor.plain[kind] > 0) actor.made[kind] = false;
    }
    g_active.erase(it);
}

void Note(RE::Actor* actor, const RE::hkaAnimation* animation, const RE::hkbClipGenerator* clip, Kind kind) {
    const bool annotated =
        g_speed[kind].load(std::memory_order_relaxed) > 0.0f && Annotated(animation, kAnnotations[kind]);
    const auto formID = actor->GetFormID();
    std::scoped_lock guard(g_actorLock);
    Forget(clip);
    // An actor enters the table with its first annotated clip: the others keep vanilla's mix.
    if (!annotated && !g_actors.contains(formID)) return;
    auto& state = g_actors[formID];
    ++(annotated ? state.annotated[kind] : state.plain[kind]);
    state.made[kind] = state.annotated[kind] > 0;
    g_active.emplace(clip, ActiveClip{formID, kind, annotated});
    g_activeCount.store(static_cast<int>(g_active.size()), std::memory_order_relaxed);
    if (annotated)
        logger::debug("[GaitSplit] {:08X}: {} '{}' carries {} ({} active)", formID, kNames[kind],
            NodeFactory::NodeName(clip), kAnnotations[kind], state.annotated[kind]);
}

// 1HM_Behavior plays its own forward walk and run ladder for the arms alone, whatever the weapon (12-19, a greatsword:
// its plain 1HM_WalkForward beside the annotated 2HM_WalkForward). It says nothing about the actor's walk.
bool ArmsOnly(const RE::hkbContext& context) {
    const auto* root = context.behavior ? context.behavior->rootGenerator.get() : nullptr;
    return root && _stricmp(NodeFactory::NodeName(root), "1HM_Behavior") == 0;
}

// kKinds when the clip is no ladder's walk or run.
Kind ClipKind(const RE::hkbClipGenerator* clip) {
    const auto names = g_clips.load();
    const char* name = clip ? clip->name.c_str() : nullptr;
    if (!names || !name) return kKinds;
    const auto it = names->find(std::string_view(name));
    return it == names->end() ? kKinds : it->second;
}

}  // namespace

bool Annotated(const RE::hkaAnimation* animation, const char* annotation) {
    for (const auto& track : animation->annotationTracks)
        for (const auto& note : track.annotations)
            if (const char* text = note.text.c_str(); text && _stricmp(text, annotation) == 0) return true;
    return false;
}

void Prepare(const Gait& walk, const Gait& run) {
    if (walk.speed <= 0.0f && run.speed <= 0.0f) return;
    g_blend[kWalk].store(walk.speed > 0.0f ? walk.blend : run.blend);
    g_blend[kRun].store(run.speed > 0.0f ? run.blend : walk.blend);
    g_speed[kWalk].store(walk.speed);
    g_speed[kRun].store(run.speed);
    std::call_once(g_movementTypes, [walkSpeed = walk.speed, runSpeed = run.speed] {
        if (auto* tasks = SKSE::GetTaskInterface())
            tasks->AddTask([walkSpeed, runSpeed] { ApplyMovementTypes(walkSpeed, runSpeed); });
    });
}

Slots SlotsOf(const RE::hkbNode* ladder) {
    Slots out;
    auto& [clips, weight] = out;
    if (!ladder || !NodeFactory::SameVTable(ladder, RE::VTABLE_hkbBlenderGenerator)) return out;
    const auto* blender = reinterpret_cast<const Havok::BlenderGeneratorLayout*>(ladder);
    for (int i = 0; i < blender->children._size; ++i) {
        const auto* child = blender->children._data[i];
        auto* generator = child ? reinterpret_cast<RE::hkbNode*>(child->generator) : nullptr;
        if (!generator || !NodeFactory::SameVTable(generator, RE::VTABLE_hkbClipGenerator)) continue;
        const auto* clip = reinterpret_cast<const RE::hkbClipGenerator*>(generator);
        const char* name = clip->name.c_str();
        if (std::fabs(clip->playbackSpeed - 1.0f) > 0.001f) continue;
        const bool run = Contains(name, "Run");
        if (run ? Contains(name, "Strafe") : !Contains(name, "Walk")) continue;
        const auto kind = run ? kRun : kWalk;
        if (!clips[kind] || child->weight > weight[kind]) {
            clips[kind] = clip;
            weight[kind] = child->weight;
        }
    }
    return out;
}

bool BindLadder(RE::hkbBehaviorGraph* graph, RE::hkbNode* ladder, bool start) {
    if (!graph) return false;
    const auto [clips, weight] = SlotsOf(ladder);
    if (weight[kWalk] <= 0.0f && weight[kRun] <= 0.0f) return false;
    const std::string variable = fmt::format("AI_LadderGait{}_{}{}", std::lround(weight[kWalk] * 100.0f),
        std::lround(weight[kRun] * 100.0f), start ? "S" : "");
    if (!LocomotionDrive::RebindLadderAxis(graph, ladder, variable.c_str())) return false;
    std::scoped_lock guard(g_graphLock);
    bool added = false;
    for (const auto kind : {kWalk, kRun})
        if (clips[kind]) added |= g_clipNames.emplace(clips[kind]->name.c_str(), kind).second;
    if (added) g_clips.store(std::make_shared<const ClipNames>(g_clipNames));
    if (std::none_of(
            g_variableList.begin(), g_variableList.end(), [&](const auto& v) { return v.variable == variable; })) {
        g_variableList.push_back({variable, weight, start});
        auto list = std::make_shared<Variables>();
        for (const auto& slot : g_variableList)
            list->push_back({RE::BSFixedString(slot.variable.c_str()), slot.weight, slot.start});
        g_variables.store(std::move(list));
    }
    logger::debug("[GaitSplit] '{}': walk '{}' at {:.2f}, run '{}' at {:.2f} -> {}", NodeFactory::NodeName(ladder),
        clips[kWalk] ? clips[kWalk]->name.c_str() : "", weight[kWalk], clips[kRun] ? clips[kRun]->name.c_str() : "",
        weight[kRun], variable);
    return true;
}

void OnClipActivated(RE::hkbClipGenerator* clip, const RE::hkbContext& context) {
    const auto kind = ClipKind(clip);
    if (kind == kKinds || ArmsOnly(context)) return;
    auto* actor = ClipHooks::ActorForContext(context);
    if (!actor) return;
    if (const auto* animation = AnimationOf(clip)) {
        Note(actor, animation, clip, kind);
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
    const auto kind = ClipKind(clip);
    if (auto* actor = ClipHooks::ActorForContext(context); actor && kind != kKinds) Note(actor, animation, clip, kind);
}

void OnClipDeactivated(RE::hkbClipGenerator* clip) {
    if (g_pendingCount.load(std::memory_order_relaxed) == 0 && g_activeCount.load(std::memory_order_relaxed) == 0)
        return;
    std::scoped_lock guard(g_actorLock);
    if (g_pending.erase(clip)) g_pendingCount.fetch_sub(1, std::memory_order_relaxed);
    Forget(clip);
    g_activeCount.store(static_cast<int>(g_active.size()), std::memory_order_relaxed);
}

float RunOf(RE::Actor* actor, const Moving& now) {
    const auto* state = actor->AsActorState();
    if (state && state->IsSprinting()) return 1.0f;
    if (OneSpeed(actor)) return 0.0f;
    if (!actor->IsPlayerRef() || now.partial)
        return GaitShare::RunPart(now.speed, actor->GetWalkSpeed(), actor->GetRunSpeed());
    return state && state->actorState1.running ? 1.0f : 0.0f;
}

float BlendInto(float run) { return g_blend[run >= 0.5f ? kRun : kWalk].load(std::memory_order_relaxed); }

Share Step(RE::Actor* actor, float seconds, const Moving& now) {
    Share out;
    if (!actor || !g_variables.load()) return out;
    const auto* state = actor->AsActorState();
    std::scoped_lock guard(g_actorLock);
    const auto found = g_actors.find(actor->GetFormID());
    if (found == g_actors.end()) return out;
    auto& s = found->second;
    GaitShare::Frame frame;
    const bool player = actor->IsPlayerRef();
    frame.run = RunOf(actor, now);
    if (player && state) {
        const auto& bits = state->actorState1;
        frame.moving = !now.letGo && (bits.movingForward || bits.movingBack || bits.movingLeft || bits.movingRight);
    } else
        frame.moving = now.speed > 0.0f;
    frame.walkActive = s.annotated[kWalk] > 0;
    frame.walkMade = s.made[kWalk];
    frame.runMade = s.made[kRun];
    frame.kept = now.kept;
    frame.standing = now.standing;
    frame.walkBlend = g_blend[kWalk].load(std::memory_order_relaxed);
    frame.runBlend = g_blend[kRun].load(std::memory_order_relaxed);
    frame.seconds = seconds;
    frame.startRun = now.startRun;
    if (now.startRun >= 0.0f) {  // not the last files it played: sheathing plays another set's under a start
        frame.walkMade = now.startMade[kWalk];
        frame.runMade = now.startMade[kRun];
    }
    out.changed = s.share.Step(frame);
    out.value = s.share;
    if (out.changed && player) {
        const auto& v = out.value;
        if (v.walk == 1.0f || v.run == 1.0f || (v.walk == 0.0f && v.run == 0.0f))
            logger::debug("[GaitSplit] player: {}", v.walk == 1.0f  ? "the walk alone"
                                                    : v.run == 1.0f ? "the run alone"
                                                                    : "vanilla's walk / run mix");
    }
    return out;
}

void Write(RE::BShkbAnimationGraph* graph, float axis, const Share& share, StartShare::Read read, bool force) {
    if (!graph || (!share.changed && !force)) return;
    const auto variables = g_variables.load();
    if (!variables) return;
    for (const auto& v : *variables) {
        float value = share.value.Axis(axis, v.weight[kWalk], v.weight[kRun]);
        if (v.start && read != StartShare::Read::kNone)
            if (const float slot = v.weight[read == StartShare::Read::kWalk ? kWalk : kRun]; slot > 0.0f) value = slot;
        graph->SetGraphVariableFloat(v.name, value);
    }
}

bool Any() { return g_variables.load() != nullptr; }

void Reset() {
    std::scoped_lock guard(g_actorLock);
    g_actors.clear();
    g_active.clear();
    g_activeCount.store(0);
    g_pending.clear();
    g_pendingCount.store(0);
}

}  // namespace AnimationInjector::GaitSplit
