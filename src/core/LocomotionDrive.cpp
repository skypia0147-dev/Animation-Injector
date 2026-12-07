#include "core/LocomotionDrive.h"
#include "core/HookWatch.h"
#include "core/BlenderLayout.h"
#include "core/ClipHooks.h"
#include "core/NodeFactory.h"
#include "runtime/InputSink.h"
#include "runtime/LowerMotion.h"
#include "runtime/TdmMovement.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>

namespace AnimationInjector::LocomotionDrive {
namespace {
std::atomic_bool g_enabled{true};

// Opposite turns (11-21, user report: running left then right, or forward then back, pops; vanilla too). The engine
// turns Direction half a circle in one frame (measured ~300 ms after the key change, at the slowest point, Speed
// 13.6, never 0), so the cyclic blend jumps from one side's clips to the other's: 42 units in one frame for the left
// foot from forward to back (vanilla 30, running 4~6). Every vanilla locomotion tree's BSCyclicBlendTransitionGenerator
// has a cross blend for this (CyclicFreeze clones the tree at its blend value, CyclicCrossBlend blends from the clone
// to the live tree, 0.2 s smooth) that no behavior sends (the engine's code does in a full-speed flip: see the engine's
// own cross blend below). On such a turn: CyclicFreeze this frame with the old direction kept, the new direction and
// CyclicCrossBlend the next, so the clone surely holds the old side.
constexpr float kOppositeTurn = 0.375f;  // of a circle (135 degrees) or more
// A reversal the player makes by hand sweeps instead (11-21, user's reproduction, reversal probe): the engine slows
// down keeping the old direction, then at its slowest (Speed 7~12) turns Direction over 2~3 frames through the front or
// the back (0.798 -> 0.890 -> 0.169 -> 0.216), every step under kOppositeTurn, and the blend swept past the front
// run's clips (feet 44~108 in a frame). So below kSlowTurnSpeed the turn is measured from the anchor, the direction as
// the slow part began (it follows only steps under kAnchorStep, a camera's slow turn); kSlowTurn or more from it is
// a turn.
constexpr float kSlowTurnSpeed = 60.0f;
constexpr float kSlowTurn = 0.25f;    // 90 degrees
constexpr float kAnchorStep = 0.01f;  // per frame
// The sweep's first step still showed (the second session, 11-21: caught, but the frame before the freeze had moved
// 0.09 of a circle, feet 20~50 at the cross blend's start). A step of kSweepStep or more while slow is not shown for
// up to kMaxHold: a turn found meanwhile freezes the pose from before the sweep; otherwise the direction then follows.
// Replaying both recorded sessions: no slow step of kSweepStep or more left outside a cross blend.
constexpr float kSweepStep = 0.04f;  // per frame (the slowing drift: 0.008~0.04)
constexpr float kMaxHold = 0.06f;    // seconds
struct Turn {
    const void* graph;
    float direction;
};
std::mutex g_turnLock;
std::vector<Turn> g_turns;  // graphs frozen last frame, waiting for their new direction
std::atomic_int g_turnCount{0};

float Apart(float a, float b) {
    const float d = std::fmod(std::fabs(a - b), 1.0f);
    return std::min(d, 1.0f - d);
}
bool Opposite(float a, float b) { return Apart(a, b) >= kOppositeTurn; }

// Walking turns (12-04, user report: walking, a change of direction shows no blend, vanilla too; running is fine).
// Walking, the engine turns Direction about 0.029 a frame (45 degrees in 4~5 frames, 0.08 s, the test session's 40
// captures at Speed 74~80), so the direction blend changes clips in a twentieth of a 1.5 s step. Between
// kSlowTurnSpeed and kWalkFollowSpeed the held direction follows Direction with time constant kWalkFollowTime
// (45 degrees: half in 0.1 s, 95% in 0.45 s) by the shorter way round. Running, starting, stopping and the turns'
// cross blends take Direction at once as before.
constexpr float kWalkFollowSpeed = 200.0f;  // units/s: walking 74~137, running 339
constexpr float kWalkFollowTime = 0.15f;    // seconds
constexpr float kWalkFollowSnap = 0.002f;   // of a circle: closer than this, Direction itself
float WalkFollow(float held, float next, float speed, float delta) {
    if (speed < kSlowTurnSpeed || speed >= kWalkFollowSpeed || next == held) return next;
    float d = std::fmod(next - held + 1.5f, 1.0f) - 0.5f;  // shorter way, -0.5..0.5
    const float rest = d * std::exp(-delta / kWalkFollowTime);
    if (std::fabs(rest) < kWalkFollowSnap) return next;
    return std::fmod(next - rest + 1.0f, 1.0f);
}

// The engine's own cross blend (11-21, forward/back with the weapon sheathed after a draw and sheathe: the engine kept
// the speed at 340 and sent CyclicFreeze, then CyclicCrossBlend 20 ms later, as it turned Direction; the turn below
// then saw the flip and sent its own CyclicFreeze 10 ms after, cutting that blend: feet 29~34 in a frame, 5~11 with
// it left alone). A turn within kEngineTurnWindow of the engine's CyclicFreeze or CyclicCrossBlend is not ours to do.
constexpr std::uint64_t kEngineTurnWindow = 150;  // ms
thread_local bool t_ourSend = false;              // while the turns below notify the graph
std::mutex g_engineLock;
std::vector<std::pair<RE::FormID, std::uint64_t>> g_engineTurns;  // actor, tick of the engine's last cyclic event
bool EngineTurnedLately(RE::FormID actor) {
    std::scoped_lock guard(g_engineLock);
    const auto now = GetTickCount64();
    std::erase_if(g_engineTurns, [&](const auto& e) { return now - e.second > kEngineTurnWindow; });
    return std::any_of(g_engineTurns.begin(), g_engineTurns.end(), [&](const auto& e) { return e.first == actor; });
}
bool Notify(RE::Actor* actor, const RE::BSFixedString& event) {
    t_ourSend = true;
    const bool accepted = actor->NotifyAnimationGraph(event);
    t_ourSend = false;
    return accepted;
}

// Turn events (kTurnRightToLeftEvent and the others): the player only, from the movement input. A way is the input
// pointing right, left, forward or back (past 0.7 that way, under 0.4 across). The event goes when the opposite way is
// pressed within kPivotGap of the last frame the first one was held, if on that frame the player ran (run or sprint,
// not sneaking) at kPivotSpeed or more (kPivotBackSpeed running back) and its Direction was within 45 degrees of the way: right 0.25, left 0.75, back
// 0.5 (a body TDM had turned to face the way it went reads forward), forward 0 only where back is a backward run (not
// TDM's directional setting, in which back turns the body around and reads forward too).
constexpr float kPivotSpeed = 250.0f;      // units/s: running (a test setup runs at 339, walks under about 130)
constexpr float kPivotBackSpeed = 160.0f;  // units/s: running back (measured 200 running back, 80 walking back)
constexpr float kPivotGap = 0.15f;         // seconds between letting go of one side and pressing the other
constexpr float kPivotCooldown = 0.4f;     // seconds
enum Way : int { kNoWay, kRight, kLeft, kForward, kBack };
constexpr Way OppositeWay(Way w) {
    return w == kRight ? kLeft : w == kLeft ? kRight : w == kForward ? kBack : w == kBack ? kForward : kNoWay;
}
struct Pivot {
    Way way = kNoWay;    // the last way held
    float since = 1e9f;  // seconds since it was last held
    bool ready = false;  // on that frame: running, fast, moving that way without facing it
    float cooldown = 0.0f;
};
Pivot g_pivot;  // the player's, on its update
void PivotStep(RE::Actor* player, float delta) {
    static const RE::BSFixedString speedName{"Speed"}, directionName{"Direction"};
    // The event for leaving each way (index: Way), as the name it is logged by.
    static const char* const names[] = {
        nullptr, kTurnRightToLeftEvent, kTurnLeftToRightEvent, kTurnForwardToBackEvent, kTurnBackToForwardEvent};
    static const RE::BSFixedString events[] = {RE::BSFixedString{}, RE::BSFixedString{names[1]},
        RE::BSFixedString{names[2]}, RE::BSFixedString{names[3]}, RE::BSFixedString{names[4]}};
    static constexpr float facing[] = {0.0f, 0.25f, 0.75f, 0.0f, 0.5f};  // the Direction of a run that way
    auto* controls = RE::PlayerControls::GetSingleton();
    if (!controls) return;
    const float x = controls->data.moveInputVec.x, y = controls->data.moveInputVec.y;
    const Way way = std::fabs(y) < 0.4f   ? (x > 0.7f       ? kRight
                                                : x < -0.7f ? kLeft
                                                            : kNoWay)
                    : std::fabs(x) < 0.4f ? (y > 0.7f       ? kForward
                                                : y < -0.7f ? kBack
                                                            : kNoWay)
                                          : kNoWay;
    auto& p = g_pivot;
    p.cooldown = std::max(0.0f, p.cooldown - delta);
    if (way == kNoWay) {
        p.since += delta;
        return;
    }
    if (way == OppositeWay(p.way) && p.since <= kPivotGap && p.ready && p.cooldown <= 0.0f) {
        const bool accepted = player->NotifyAnimationGraph(events[p.way]);
        logger::info("[Locomotion] turn event {} (graph accepted {})", names[p.way], accepted);
        p.cooldown = kPivotCooldown;
    }
    float speed = 0.0f, direction = -1.0f;
    player->GetGraphVariableFloat(speedName, speed);
    player->GetGraphVariableFloat(directionName, direction);
    const auto* state = player->AsActorState();
    const bool running = state && (state->actorState1.running || state->IsSprinting()) && !player->IsSneaking();
    // Running forward reads forward in TDM's directional setting too, where back turns the body around.
    const bool backRuns =
        way != kForward || TdmMovement::Current(state && state->IsWeaponDrawn()) != TdmMovement::Mode::kDirectional;
    p.ready = running && backRuns && speed >= (way == kBack ? kPivotBackSpeed : kPivotSpeed) && direction >= 0.0f &&
              Apart(direction, facing[way]) <= 0.125f;
    p.way = way;
    p.since = 0.0f;
}
// The direction a graph takes this frame on its way from `held` to `next`. Only the actor's active graph: the events
// reach that one (NotifyAnimationGraph).
// `anchor` and `hold` (the graph's kTurnAnchorVariable and kTurnHoldVariable, null without them) are read and moved
// here.
float TurnStep(RE::Actor* actor, const void* graph, bool active, float held, float next, float speed, float delta,
    float* anchor, float* hold) {
    static const RE::BSFixedString freeze{"CyclicFreeze"};
    static const RE::BSFixedString crossBlend{"CyclicCrossBlend"};
    if (g_turnCount.load(std::memory_order_relaxed) > 0) {
        std::unique_lock guard(g_turnLock);
        const auto it = std::find_if(g_turns.begin(), g_turns.end(), [&](const Turn& t) { return t.graph == graph; });
        if (it != g_turns.end()) {
            g_turns.erase(it);
            g_turnCount.store(static_cast<int>(g_turns.size()), std::memory_order_relaxed);
            guard.unlock();
            if (active) Notify(actor, crossBlend);
            return next;
        }
    }
    bool turn = next != held && Opposite(held, next);
    float shown = next;
    if (anchor && hold) {
        if (speed >= kSlowTurnSpeed) {
            *anchor = next;
            *hold = 0.0f;
        } else {
            const float step = Apart(next, held);
            if (*hold <= 0.0f && step < kAnchorStep) *anchor = next;
            if (Apart(*anchor, next) >= kSlowTurn)
                turn = true;
            else if (step >= kSweepStep && *hold < kMaxHold && active) {
                *hold += delta;
                shown = held;
            } else
                *hold = 0.0f;
        }
    }
    if (turn && EngineTurnedLately(actor->GetFormID())) return next;  // the engine's cross blend: its direction now
    if (!active || !turn) return turn || shown != next ? shown : WalkFollow(held, next, speed, delta);
    if (anchor) *anchor = next;
    if (hold) *hold = 0.0f;
    // Its answer is not whether the cyclic generator heard it: at full speed the engine answers false (11-21, user's
    // reproduction: 7 reversals at Speed 339 flipped Direction in one frame and the turn was dropped on that answer).
    Notify(actor, freeze);
    std::scoped_lock guard(g_turnLock);
    g_turns.push_back({graph, next});
    g_turnCount.store(static_cast<int>(g_turns.size()), std::memory_order_relaxed);
    return held;
}

using Binding = RE::hkbVariableBindingSet::Binding;
// hkbVariableBindingSet::Binding starts with the member path (an hkStringPtr), as GraphInjector reads it.
const char* BindingPath(const Binding& binding) {
    return reinterpret_cast<const RE::hkStringPtr*>(&binding.bindingPath)->c_str();
}

int VariableIndex(RE::hkbBehaviorGraph* graph, const char* name) {
    auto* data = graph ? graph->data.get() : nullptr;
    auto* strings = data ? data->stringData.get() : nullptr;
    return strings ? NodeFactory::FindName(strings->variableNames, name) : -1;
}

// `name` in `graph`: its index, added as a float once. -1 when the graph data is not as expected.
int EnsureVariable(RE::hkbBehaviorGraph* graph, const char* name, float initial = 0.0f) {
    auto* data = graph ? graph->data.get() : nullptr;
    if (!data || !data->stringData || !data->variableInitialValues) return -1;
    auto& names = data->stringData->variableNames;
    if (names._size != data->variableInfos._size) return -1;
    if (const int existing = NodeFactory::FindName(names, name); existing >= 0)
        return data->variableInfos._data[existing].m_type == RE::hkbVariableInfo::VARIABLE_TYPE_REAL ? existing : -1;
    const int count = names._size;
    const int index = data->AddFloatVariable(RE::hkStringPtr(name), initial);
    if (index != count || names._size != count + 1 || data->variableInfos._size != count + 1) return -1;
    return index;
}

// The node's `member` binding to `from` pointed at `to` (added to the graph once), on a copy of its binding set; other
// users of the original set keep `from`. False (one warning) when the binding is not the expected one.
bool RebindParameter(RE::hkbBehaviorGraph* graph, RE::hkbNode* blender, const char* member, const char* from,
    const char* to, bool warn, float initial = 0.0f) {
    const char* name = NodeFactory::NodeName(blender);
    const int source = VariableIndex(graph, from);
    auto* old = blender ? blender->variableBindingSet.get() : nullptr;
    if (source < 0 || !old || !NodeFactory::SameVTable(old, RE::VTABLE_hkbVariableBindingSet) || !old->bindings._data ||
        old->bindings._size < 1 || old->bindings._size > 8) {
        if (warn) logger::warn("[Locomotion] {}: no binding set as expected; the blender keeps {}", name, from);
        return false;
    }
    int at = -1;
    for (int i = 0; i < old->bindings._size; ++i) {
        const auto& b = old->bindings._data[i];
        const char* path = BindingPath(b);
        if (path && std::strcmp(path, member) == 0 && static_cast<std::int8_t>(b.bindingMode) == 0 &&
            b.variableIndex == source)
            at = i;
    }
    const int variable = at >= 0 ? EnsureVariable(graph, to, initial) : -1;
    if (variable < 0) {
        if (warn)
            logger::warn("[Locomotion] {}: {} is not bound to {} here (or {} could not be added); the blender "
                         "keeps {}",
                name, member, from, to, from);
        return false;
    }
    // A copy of the set with that one binding pointed at the variable (GraphInjector's CopyActivityFlag does the same).
    auto* set = static_cast<RE::hkbVariableBindingSet*>(NodeFactory::AllocZero(sizeof(RE::hkbVariableBindingSet)));
    auto* items = static_cast<Binding*>(NodeFactory::AllocZero(sizeof(Binding) * old->bindings._size));
    std::memcpy(set, old, sizeof(*set));
    NodeFactory::InitRefObj(set, RE::VTABLE_hkbVariableBindingSet);
    for (int i = 0; i < old->bindings._size; ++i) items[i] = old->bindings._data[i];
    items[at].variableIndex = variable;
    NodeFactory::OwnArray(set->bindings, items, old->bindings._size);
    blender->variableBindingSet.reset(set);
    blender->areBindablesCached = false;
    return true;
}

std::atomic<RE::hkbNode*> g_switchSample{nullptr};  // a vanilla selector bound to an int variable
std::atomic_int g_switchBinding{-1};                // that binding's place in its set

// The player's stop (12-04 user report after a lower action: letting go of the back key in the forward-to-back turn,
// the upper body ran on, arms swinging, while the legs stopped; 12-07 any stop; 1.1.5 played the locomotion clips at
// Speed / their file's speed, so they slowed with the stop and stood still at Speed 0). The speed ladders' clips (by
// node name, the names the graph pass noted: the per-actor clones keep them) step by `g_playerLadderStep` of their
// timestep: the falling Speed's share, 0 standing, 1 otherwise (Step).
struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};
using NameSet = std::unordered_set<std::string, NameHash, std::equal_to<>>;
std::mutex g_ladderClipLock;
NameSet g_ladderClipNames;                                  // g_ladderClipLock, graph pass
std::atomic<std::shared_ptr<const NameSet>> g_ladderClips;  // published copy, read by the clip hook
std::atomic<float> g_playerLadderStep{1.0f};
float g_playerStopFrom = 1.0f;  // the player's Speed as its stop began (main thread: the player's update)

// A graph was bound (RebindDirection / BindSwitch): until then no actor has a graph to step.
std::atomic_bool g_any{false};

// The values step once a frame for each actor, before the engine updates it.
//   NPCs: Actor::Update (vfunc 0xAD) of Character, with the frame's length read from the engine: the engine passes
//   0 seconds to an NPC's update. Until 11-16 the step was skipped on 0 seconds, so no NPC's values ever changed and
//   every NPC played the walk clip at its file's own speed whatever it did (found with the guards of Whiterun:
//   AI_RateStamp stayed 0 beside the player).
//   The player: PlayerCharacter's UpdateAnimation slot (0x7D), which is called.
struct UpdateAnimation {
    static void thunk(RE::Actor* actor, float delta) {
        // Character::Update is called with 0 for its seconds (measured 11-16: 114,000 calls, every one 0), so the
        // frame's own length is read; it is 0 while the game is paused.
        const float seconds = delta > 0.0f ? delta : RE::GetSecondsSinceLastFrame();
        if (actor && seconds > 0.0f) Step(actor, seconds);
        func(actor, delta);
    }
    // Each of the actor's graphs that has the held direction or a switch, the inactive ones too. The actor's own
    // Get/Set reach its active graph only: in first person the player's is the first-person graph, which has none of
    // them, and the third-person graph kept its last values for as long as the view lasted (11-20, measured). The
    // third-person body still shows there (the shadow, first-person body mods).
    // Speed and Direction are the actor's: read from its active graph (the first-person graph has Speed: 365 while
    // running, 11-20), from the stepped graph's own when the active one lacks them.
    static void Step(RE::Actor* actor, float delta) {
        static const RE::BSFixedString speedName{"Speed"};
        static const RE::BSFixedString direction{"Direction"};
        static const RE::BSFixedString sampled{"SpeedSampled"};
        static const RE::BSFixedString heldDirection{kDirectionVariable};
        static const RE::BSFixedString offName{kOffVariable};
        static const RE::BSFixedString anchorName{kTurnAnchorVariable};
        static const RE::BSFixedString holdName{kTurnHoldVariable};
        static const RE::BSFixedString ladderName{kLadderSpeedVariable};
        static const RE::BSFixedString ladderHoldName{kLadderHoldVariable};
        if (!g_any.load(std::memory_order_relaxed)) return;
        RE::BSAnimationGraphManagerPtr manager;
        if (!actor->GetAnimationGraphManager(manager) || !manager) return;
        const bool enabled = g_enabled.load(std::memory_order_relaxed);
        // The ladders' axis (LadderHold): whether a lower action holds the locomotion, whether the actor runs and
        // moves and whether it stops (the player only, standing with no movement key: a side turn held on its keys
        // also stands for a moment as it ends, 12-04 user report "the side turns went wrong"), read once at the first
        // graph that has the axis.
        bool ladderRead = false, kept = false, runningMoving = false, standing = false, letGo = false;
        float actorSpeed = 0.0f, walkSpeed = 0.0f, runSpeed = 0.0f;
        // The actor's values, read once at the first graph that needs them.
        const auto activeIndex = manager->GetRuntimeData().activeGraph;
        std::uint32_t index = 0;
        bool read = false, hasSpeed = false, hasDirection = false;
        bool stepWritten = false;
        float speed = 0.0f, now = 0.0f;
        for (auto& graph : manager->graphs) {
            const bool active = index++ == activeIndex;
            if (!graph) continue;
            // The own trees' switches: vanilla's nodes while <Locomotion> is off.
            int off = 0;
            if (graph->GetGraphVariableInt(offName, off) && off != (enabled ? 0 : 1))
                graph->SetGraphVariableInt(offName, enabled ? 0 : 1);
            float axisNow = 0.0f, sampledNow = 0.0f;
            if (graph->GetGraphVariableFloat(ladderName, axisNow) &&
                graph->GetGraphVariableFloat(sampled, sampledNow)) {
                if (!ladderRead) {
                    ladderRead = true;
                    float ignored = 0.0f;
                    kept = enabled && LowerMotion::HeldSpeed(actor->GetFormID(), ignored);
                    const auto* state = actor->AsActorState();
                    const bool speedRead = actor->GetGraphVariableFloat(speedName, actorSpeed);
                    runningMoving =
                        state && (state->actorState1.running || state->IsSprinting()) && speedRead && actorSpeed > 0.0f;
                    standing =
                        speedRead && actorSpeed <= 0.0f && actor->IsPlayerRef() && !InputSink::Get()->AnyMoveInput();
                    // The player's movement let go (any stop, 12-07): the engine's own input, so autorun is not a
                    // stop; nothing for NPCs, whose ladder clips the clip hook does not slow.
                    if (enabled && actor->IsPlayerRef()) {
                        const auto* controls = RE::PlayerControls::GetSingleton();
                        letGo = controls && !controls->data.autoMove &&
                                std::fabs(controls->data.moveInputVec.x) < 0.1f &&
                                std::fabs(controls->data.moveInputVec.y) < 0.1f;
                        // Where a stop's axis comes down to (LadderHold::StopAxis): from the steady walking and running
                        // Speeds, whatever changed them (11-16, measured at SpeedMult 70..160).
                        if (letGo) {
                            walkSpeed = actor->GetWalkSpeed();
                            runSpeed = actor->GetRunSpeed();
                        }
                    }
                }
                float timer = 0.0f;
                graph->GetGraphVariableFloat(ladderHoldName, timer);
                const float timerBefore = timer;
                const float next = LadderHold::Step(
                    axisNow, sampledNow, kept, runningMoving, standing, letGo, walkSpeed, runSpeed, delta, timer);
                if (next != axisNow) graph->SetGraphVariableFloat(ladderName, next);
                if (timer != timerBefore) graph->SetGraphVariableFloat(ladderHoldName, timer);
                // The player stopping: the ladders' clips slow with the Speed and stand still. A stop from a run or walk
                // slows by the Speed over the Speed it began at (the axis is SpeedSampled's scale, not Speed's: 112
                // against 80 in the 12-07 walk); the stop after a lower action, whose Speed fell to 0 in the action,
                // by the Speed over the held axis.
                if (actor->IsPlayerRef() && !stepWritten) {
                    stepWritten = true;
                    float step = 1.0f;
                    if (enabled && !kept && timer != 0.0f && !InputSink::Get()->AnyMoveInput()) {
                        if (timer <= LadderHold::kStopping) {
                            if (timerBefore > LadderHold::kStopping) g_playerStopFrom = std::max(actorSpeed, 1.0f);
                            step = std::clamp(actorSpeed / g_playerStopFrom, 0.0f, 1.0f);
                        } else
                            step = next > 1.0f ? std::clamp(actorSpeed / next, 0.0f, 1.0f) : 0.0f;
                    }
                    const float before = g_playerLadderStep.exchange(step, std::memory_order_relaxed);
                    if ((before < 1.0f) != (step < 1.0f))
                        logger::debug("[Locomotion] player stopping: ladder clips {} (Speed {:.0f}, axis {:.0f})",
                            step < 1.0f ? "slow down" : "play on", actorSpeed, next);
                }
            }
            float held = 0.0f;
            if (!graph->GetGraphVariableFloat(heldDirection, held)) continue;  // no direction blend of ours
            if (!read) {
                read = true;
                hasSpeed = actor->GetGraphVariableFloat(speedName, speed);
                hasDirection = actor->GetGraphVariableFloat(direction, now);
            }
            float graphSpeed = speed;
            if (!hasSpeed && !graph->GetGraphVariableFloat(speedName, graphSpeed)) continue;
            float graphDirection = now;
            if (!hasDirection && !graph->GetGraphVariableFloat(direction, graphDirection)) continue;
            // Under a lower action the locomotion goes on as it was (runtime/MoveHold.h): its direction too.
            if (float heldSpeed = 0.0f; LowerMotion::HeldSpeed(actor->GetFormID(), heldSpeed)) continue;
            // Held while the speed is 0. As a diagonal stop ends the engine turns Direction to the straight side in
            // one frame (front-left 0.875 -> left 0.75, 11-15), switching the direction blend from one ladder to
            // another while the stop's cross-fade still shows it. Moving, it follows Direction (TurnStep).
            float nextDirection = enabled && graphSpeed <= 0.0f ? held : graphDirection;
            if (enabled) {
                float anchor = 0.0f, hold = 0.0f;
                const bool tracked =
                    graph->GetGraphVariableFloat(anchorName, anchor) && graph->GetGraphVariableFloat(holdName, hold);
                const float anchorBefore = anchor, holdBefore = hold;
                nextDirection = TurnStep(actor, graph.get(), active, held, nextDirection, graphSpeed, delta,
                    tracked ? &anchor : nullptr, tracked ? &hold : nullptr);
                if (tracked && anchor != anchorBefore) graph->SetGraphVariableFloat(anchorName, anchor);
                if (tracked && hold != holdBefore) graph->SetGraphVariableFloat(holdName, hold);
            }
            if (nextDirection != held) graph->SetGraphVariableFloat(heldDirection, nextDirection);
        }
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
// The player's own UpdateAnimation slot: the same step, its own original.
struct PlayerUpdateAnimation {
    static void thunk(RE::Actor* actor, float delta) {
        if (actor && delta > 0.0f) {
            if (g_enabled.load(std::memory_order_relaxed)) PivotStep(actor, delta);
            UpdateAnimation::Step(actor, delta);
        }
        func(actor, delta);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
}  // namespace

void SetEnabled(bool on) { g_enabled.store(on); }

void ResetOnLoad() {
    {
        std::scoped_lock guard(g_turnLock);
        g_turns.clear();
        g_turnCount.store(0, std::memory_order_relaxed);
    }
    {
        std::scoped_lock guard(g_engineLock);
        g_engineTurns.clear();
    }
    g_pivot = Pivot{};
    g_playerLadderStep.store(1.0f);
    g_playerStopFrom = 1.0f;
}

void NoteLadderClips(RE::hkbNode* ladder) {
    if (!ladder || !NodeFactory::SameVTable(ladder, RE::VTABLE_hkbBlenderGenerator)) return;
    const auto* blender = reinterpret_cast<const Havok::BlenderGeneratorLayout*>(ladder);
    std::scoped_lock guard(g_ladderClipLock);
    bool added = false;
    for (int i = 0; i < blender->children._size; ++i) {
        const auto* child = blender->children._data[i];
        auto* generator = child ? reinterpret_cast<RE::hkbNode*>(child->generator) : nullptr;
        if (!generator || !NodeFactory::SameVTable(generator, RE::VTABLE_hkbClipGenerator)) continue;
        const char* name = NodeFactory::NodeName(generator);
        if (name && *name) added |= g_ladderClipNames.emplace(name).second;
    }
    if (added) g_ladderClips.store(std::make_shared<const NameSet>(g_ladderClipNames));
}

float LadderClipStep(const RE::hkbClipGenerator* clip, const RE::hkbContext& context) {
    const float step = g_playerLadderStep.load(std::memory_order_relaxed);
    if (step >= 1.0f || !clip) return 1.0f;
    auto* actor = ClipHooks::ActorForContext(context);
    if (!actor || !actor->IsPlayerRef()) return 1.0f;
    const char* name = clip->name.c_str();
    const auto names = g_ladderClips.load();
    return name && names && names->contains(std::string_view(name)) ? step : 1.0f;
}

void NoteCyclicEvent(RE::Actor* actor) {
    if (t_ourSend || !actor) return;
    const auto id = actor->GetFormID();
    std::scoped_lock guard(g_engineLock);
    const auto now = GetTickCount64();
    for (auto& e : g_engineTurns)
        if (e.first == id) {
            e.second = now;
            return;
        }
    g_engineTurns.emplace_back(id, now);
}

bool RebindDirection(RE::hkbBehaviorGraph* graph, RE::hkbNode* cyclic) {
    const bool done = RebindParameter(graph, cyclic, "fBlendParameter", "Direction", kDirectionVariable, false);
    if (done) {
        g_any.store(true);
        EnsureVariable(graph, kTurnAnchorVariable, 0.0f);
        EnsureVariable(graph, kTurnHoldVariable, 0.0f);
    }
    return done;
}

bool RebindLadderSpeed(RE::hkbBehaviorGraph* graph, RE::hkbNode* ladder) {
    const bool done = RebindParameter(graph, ladder, "blendParameter", "SpeedSampled", kLadderSpeedVariable, true);
    if (done) {
        g_any.store(true);
        EnsureVariable(graph, kLadderHoldVariable, 0.0f);
    }
    return done;
}

void NoteSwitchSample(RE::hkbBehaviorGraph* graph, RE::hkbNode* selector) {
    if (g_switchSample.load() || !selector) return;
    auto* data = graph ? graph->data.get() : nullptr;
    const auto* set = selector->variableBindingSet.get();
    if (!data || !set || !NodeFactory::SameVTable(set, RE::VTABLE_hkbVariableBindingSet) || !set->bindings._data ||
        set->bindings._size < 1 || set->bindings._size > 8)
        return;
    for (int i = 0; i < set->bindings._size; ++i) {
        const auto& b = set->bindings._data[i];
        const char* path = BindingPath(b);
        if (!path || std::strcmp(path, "selectedGeneratorIndex") != 0 || static_cast<std::int8_t>(b.bindingMode) != 0 ||
            b.variableIndex < 0 || b.variableIndex >= data->variableInfos._size ||
            data->variableInfos._data[b.variableIndex].m_type != RE::hkbVariableInfo::VARIABLE_TYPE_INT32)
            continue;
        g_switchBinding.store(i);
        g_switchSample.store(selector);
        return;
    }
}
const RE::hkbNode* SwitchSample() { return g_switchSample.load(); }

bool BindSwitch(RE::hkbBehaviorGraph* graph, RE::hkbNode* selector) {
    const auto* sample = g_switchSample.load();
    const int at = g_switchBinding.load();
    auto* data = graph ? graph->data.get() : nullptr;
    const auto* old = sample ? sample->variableBindingSet.get() : nullptr;
    if (!selector || !old || at < 0 || at >= old->bindings._size || !data || !data->stringData ||
        !data->variableInitialValues)
        return false;
    auto& names = data->stringData->variableNames;
    if (names._size != data->variableInfos._size) return false;
    int variable = NodeFactory::FindName(names, kOffVariable);
    if (variable < 0) {
        const int count = names._size;
        variable = data->AddIntVariable(RE::hkStringPtr(kOffVariable), g_enabled.load() ? 0 : 1);
        if (variable != count || names._size != count + 1 || data->variableInfos._size != count + 1) return false;
    } else if (data->variableInfos._data[variable].m_type != RE::hkbVariableInfo::VARIABLE_TYPE_INT32)
        return false;
    auto* set = static_cast<RE::hkbVariableBindingSet*>(NodeFactory::AllocZero(sizeof(RE::hkbVariableBindingSet)));
    auto* item = static_cast<Binding*>(NodeFactory::AllocZero(sizeof(Binding)));
    std::memcpy(set, old, sizeof(*set));
    NodeFactory::InitRefObj(set, RE::VTABLE_hkbVariableBindingSet);
    *item = old->bindings._data[at];
    item->variableIndex = variable;
    NodeFactory::OwnArray(set->bindings, item, 1);
    set->indexOfActivationBinding = -1;
    selector->variableBindingSet.reset(set);
    selector->areBindablesCached = false;
    g_any.store(true);
    return true;
}

void Install() {
    REL::Relocation<std::uintptr_t> character{RE::VTABLE_Character[0]};
    REL::Relocation<std::uintptr_t> player{RE::VTABLE_PlayerCharacter[0]};
    UpdateAnimation::func = character.write_vfunc(0xAD, UpdateAnimation::thunk);
    HookWatch::NoteSlot("LocomotionDrive UpdateAnimation", character, 0xAD);
    PlayerUpdateAnimation::func = player.write_vfunc(0x7D, PlayerUpdateAnimation::thunk);
    HookWatch::NoteSlot("LocomotionDrive PlayerUpdateAnimation", player, 0x7D);
    logger::info("[Locomotion] per-actor hook installed (Character::Update, PlayerCharacter::UpdateAnimation)");
}

}  // namespace AnimationInjector::LocomotionDrive
