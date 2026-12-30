#include "runtime/PartRunner.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "core/UpperLayer.h"
#include "runtime/ActionLinks.h"
#include "runtime/ActionRegistry.h"
#include "runtime/EventEffects.h"
#include "runtime/HeldKeys.h"
#include "runtime/InputSink.h"
#include "runtime/LowerMotion.h"
#include "runtime/PairedSession.h"
#include "runtime/PostCancelTime.h"
#include "runtime/Signals.h"

#include <array>
#include <atomic>
#include <limits>
#include <mutex>
#include <numbers>
#include <string>
#include <unordered_map>

namespace AnimationInjector::PartRunner {
namespace {
constexpr float kDefaultBlend = 0.3f;
constexpr std::size_t kLowerLayer = 3;  // LayerOf(BodyPart::kLower)
constexpr float kDefaultExitBefore = 0.05f;
// An end or release transition was asked for (ActionLinks::ReachedEnd / ForceRelease said one waits) but the action
// still plays this long after: its window never opened. It blends out as it would have.
constexpr float kAskedGrace = 1.0f;
// Standing (UpperLayer::SetStand, user decision 11-21): the upper layer's clip takes the legs while the actor stands.
// At this speed (units/s) or above the legs are the locomotion's: under any walk (a test setup walks from about 80); the
// amount follows the speed as it rises from a stand, so the legs leave with the locomotion's start.
constexpr float kStandSpeed = 60.0f;
constexpr float kStandBlend = 0.25f;  // seconds for the whole way, at most (smooths the speed's steps)
// facing="camera" (11-23): the player's body turns toward the camera's heading this fast (radians/s); the upper
// body takes what is left, at most a quarter turn, and the camera's pitch up to this.
constexpr float kAimTurnRate = 6.0f;
constexpr float kAimYawLimit = 1.5708f;
constexpr float kAimPitchLimit = 1.2f;

enum class Phase : std::uint8_t { kIdle, kIn, kPlay, kOut };
struct Layer {
    int action = -1;
    int queued = -1;  // asked while the mix still crossed (or the layer left with the mix crossing): goes after
    Phase phase = Phase::kIdle;
    float w = 0.0f, written = -1.0f;
    // The slot the action plays in (0 A, 1 B): the end of the mix it stands at, or crosses to while `fading` (the
    // action it took over from) still plays in the other one.
    int slot = 0;
    int fading = -1;
    float mix = 0.0f, mixWritten = -1.0f, handBlend = kDefaultBlend;
    float elapsed = 0.0f;
    float blendIn = kDefaultBlend, blendOut = kDefaultBlend;
    bool endAsked = false, releaseAsked = false;
    // A lower action's Rotate window (12-01): bAllowRotation held on, and the value before it to hand back.
    bool rotateOn = false, rotateBefore = false;
    // A lower action's movement carried over (runtime/LowerMotion.h): the actor's velocity in its own frame, taken on
    // the action's first frame.
    bool carried = false;
    RE::NiPoint3 carry;
    // Seconds since the player let go of the movement keys while it plays (< 0 held or none, MoveHold::kLetGo).
    float letGo = -1.0f;
    float askedAt = 0.0f;
    std::vector<bool> timedFired;
};
struct Entry {
    RE::ActorHandle handle;
    bool player = false;
    bool wasSprinting = false;
    float stand = 0.0f, standWritten = -1.0f;  // the upper layer's standing amount (UpperLayer::SetStand)
    bool aimWritten = false;                   // UpperLayer::SetAim given (facing="camera")
    float aimLogged = 0.0f;
    bool drove = false;  // a lower action turned bAnimationDriven on (given back when it is gone)
    std::array<Layer, kBodyLayers> layers;
    std::unordered_map<int, float> cooldowns;  // action -> seconds left
};
std::unordered_map<RE::FormID, Entry> g_entries;  // main thread

// A lower action's bAnimationDriven left on to what interrupted it (GiveBackDriven): an attack entered from it does not
// turn it off at its end (12-07 user report: after a turn cut by an attack the player could not move; the flag stayed
// on, the keys raised the Speed and nothing moved). It is watched as a full-body action's cancel-out is
// (ActionRunner::PostCancelWatch, runtime/PostCancelTime.h): off once the attack is over, unless one of our actions or
// a pair has it by then. A lower action starting meanwhile takes it over (DriveLower). Kept apart from g_entries,
// which an actor leaves once its layers are idle.
struct DrivenWatch {
    RE::ActorHandle handle;
    float left = PostCancelTime::kWatch;  // seconds
    float age = 0.0f;                     // seconds since the lower action left it
};
std::unordered_map<RE::FormID, DrivenWatch> g_drivenWatch;  // main thread

// The player's sprint, stopped by a part action's start: the held sprint key's repeats are kept from the sprint
// handler until the key goes up or is pressed again (core: SprintHandler::ProcessButton).
std::atomic_bool g_sprintGate{false};

// Clips not ours that started while a lower action played (ForeignClip), noted on the animation threads and taken by
// the next Update. `once`: the clip plays once (another state's, a dodge or a stagger), not a locomotion loop.
struct ForeignStart {
    RE::FormID id;
    std::string clip;
    bool once;
};
std::mutex g_foreignLock;
std::vector<ForeignStart> g_foreign;  // g_foreignLock
// Whether some actor's lower layer comes in or plays (Update, Begin): ForeignClip notes nothing otherwise.
std::atomic_bool g_lowerPlays{false};
// A lower action cut by another state's clip blends out at most this long (seconds): its legs over the new state's.
constexpr float kForeignBlend = 0.2f;

bool Active(const Layer& l) { return l.phase == Phase::kIn || l.phase == Phase::kPlay; }

using Names = std::array<RE::BSFixedString, kBodyLayers>;
Names MakeNames(const char* base) {
    const std::string b(base);
    return {RE::BSFixedString{(b + "0").c_str()}, RE::BSFixedString{(b + "1").c_str()},
        RE::BSFixedString{(b + "2").c_str()}, RE::BSFixedString{(b + "3").c_str()}};
}
const RE::BSFixedString& WeightName(std::size_t layer) {
    static const Names names = MakeNames(UpperLayer::kWeightVariable);
    return names[layer];
}
const RE::BSFixedString& MixName(std::size_t layer) {
    static const Names names = MakeNames(UpperLayer::kMixVariable);
    return names[layer];
}
const RE::BSFixedString& ClipName(std::size_t layer, int slot) {
    static const Names a = MakeNames(UpperLayer::kClipVariable);
    static const Names b = MakeNames(UpperLayer::kClipBVariable);
    return slot ? b[layer] : a[layer];
}

// Every graph of the actor that has the layer's variables, the inactive ones too: the actor's own Get/Set reach the
// active graph only (in first person the player's is the first-person graph, LocomotionDrive 11-20).
template<class F>
void ForGraphs(RE::Actor* actor, F&& f) {
    RE::BSAnimationGraphManagerPtr manager;
    if (!actor || !actor->GetAnimationGraphManager(manager) || !manager) return;
    for (auto& graph : manager->graphs)
        if (graph) f(*graph);
}
void WriteWeight(RE::Actor* actor, std::size_t layer, Layer& l) {
    if (l.written == l.w) return;
    const float value = std::min(l.w, 1.0f - UpperLayer::kBelowFloor);
    ForGraphs(actor, [&](RE::BShkbAnimationGraph& g) { g.SetGraphVariableFloat(WeightName(layer), value); });
    l.written = l.w;
}
void WriteStand(RE::Actor* actor, Entry& e) {
    if (e.standWritten == e.stand) return;
    ForGraphs(actor, [&](RE::BShkbAnimationGraph& g) { UpperLayer::SetStand(&g.characterInstance, e.stand); });
    e.standWritten = e.stand;
}
// The upper layer's standing amount: 1 at a stand, 0 from kStandSpeed and while sneaking (the clip's legs would
// stand the crouch up), no faster than kStandBlend for the whole way. 0 while a lower action plays (1.1.1): its clip
// has the legs.
void UpdateStand(RE::Actor* actor, Entry& e, float delta) {
    static const RE::BSFixedString speedName{"Speed"};
    const auto& l = e.layers[0];
    const auto& lower = e.layers[kLowerLayer];
    float target = 0.0f;
    if ((l.phase != Phase::kIdle || l.w > 0.0f) && lower.phase == Phase::kIdle && lower.w <= 0.0f) {
        float speed = 0.0f;
        actor->GetGraphVariableFloat(speedName, speed);
        target = actor->IsSneaking() ? 0.0f : std::clamp(1.0f - speed / kStandSpeed, 0.0f, 1.0f);
    }
    const float step = delta / kStandBlend;
    e.stand = std::clamp(target, e.stand - step, e.stand + step);
    WriteStand(actor, e);
}
// facing="camera": while the upper layer's action has it, the player turns toward the camera's heading and the upper
// body is aimed at the camera's direction (UpperLayer::SetAim); otherwise the aim is forgotten.
void UpdateAim(RE::Actor* actor, Entry& e, float delta) {
    const auto& l = e.layers[0];
    const bool want = e.player && l.action >= 0 && l.phase != Phase::kIdle && Actions::Spec(l.action).faceCamera;
    auto* camera = want ? RE::Main::WorldRootCamera() : nullptr;
    if (!camera) {
        if (e.aimWritten)
            ForGraphs(actor, [&](RE::BShkbAnimationGraph& g) { UpperLayer::SetAim(&g.characterInstance, false); });
        e.aimWritten = false;
        return;
    }
    const auto wrap = [](float a) { return std::remainder(a, 6.2831853f); };
    // The camera looks along its local +X: its pitch (up positive). Its heading is not read from it: the third-person
    // camera follows the body, so chasing the camera's own heading turned the body round and round (11-23).
    const auto& r = camera->world.rotate;
    const float pitch = std::asin(std::clamp(r.entry[2][0], -1.0f, 1.0f));
    // The camera's turn from the body: the third-person camera's free rotation (its heading is the body's plus that).
    // The body takes it over at kAimTurnRate and the free rotation gives the same back, so the camera stays put.
    auto* playerCamera = RE::PlayerCamera::GetSingleton();
    RE::ThirdPersonState* third = nullptr;
    if (playerCamera && playerCamera->currentState &&
        playerCamera->IsCurrentState(RE::CameraStates::kThirdPerson, RE::CameraStates::kVRThirdPerson))
        third = static_cast<RE::ThirdPersonState*>(playerCamera->currentState.get());
    float away = third && third->freeRotationEnabled ? wrap(third->freeRotation.x) : 0.0f;
    const float step = kAimTurnRate * delta;
    if (const float turn = std::clamp(away, -step, step); turn != 0.0f) {
        actor->SetHeading(actor->GetAngleZ() + turn);
        third->freeRotation.x -= turn;
        away -= turn;
    }
    // The model's yaw is counterclockwise from above: the opposite of a heading's.
    const float yaw = -std::clamp(away, -kAimYawLimit, kAimYawLimit);
    const float up = std::clamp(pitch, -kAimPitchLimit, kAimPitchLimit);
    ForGraphs(actor, [&](RE::BShkbAnimationGraph& g) { UpperLayer::SetAim(&g.characterInstance, true, yaw, up); });
    e.aimWritten = true;
    e.aimLogged -= delta;
    if (e.aimLogged <= 0.0f) {
        e.aimLogged = 1.0f;
        logger::debug("[PartAim] cameraYaw={:.3f} heading={:.3f} free={} yaw={:.3f} pitch={:.3f}",
            playerCamera ? playerCamera->GetRuntimeData2().yaw : 0.0f, actor->GetAngleZ(), third != nullptr, yaw, up);
    }
}
void WriteMix(RE::Actor* actor, std::size_t layer, Layer& l) {
    if (l.mixWritten == l.mix) return;
    ForGraphs(actor, [&](RE::BShkbAnimationGraph& g) { g.SetGraphVariableFloat(MixName(layer), l.mix); });
    l.mixWritten = l.mix;
}
void WriteClip(RE::Actor* actor, std::size_t layer, int slot, int index) {
    ForGraphs(actor, [&](RE::BShkbAnimationGraph& g) { g.SetGraphVariableInt(ClipName(layer, slot), index); });
}

bool FirstPerson(RE::Actor* actor, bool player) {
    if (!player) return false;
    auto* camera = RE::PlayerCamera::GetSingleton();
    return camera && camera->IsInFirstPerson();
}

// Why `actor` cannot play a part action now (null: it can). `leaving`: a full-body action about to exit for a part
// action (a transition's source), not counted as playing.
const char* Blocked(RE::Actor* actor, int leaving = -1) {
    if (!actor || !actor->Is3DLoaded() || actor->IsDead()) return "dead or not loaded";
    auto* state = actor->AsActorState();
    if (!state) return "no actor state";
    if (state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || actor->IsInRagdollState()) return "knocked";
    if (state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) return "sitting or sleeping";
    if (state->IsSwimming()) return "swimming";
    if (actor->IsOnMount()) return "mounted";
    if (actor->IsInKillMove()) return "killmove";
    PairedSession::Ticket ticket;
    if (PairedSession::TryGetTicket(actor->GetHandle(), ticket)) return "pair";
    if (state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) return "attack";
    if (actor->IsBlocking()) return "block";
    switch (state->GetWeaponState()) {
    case RE::WEAPON_STATE::kWantToDraw:
    case RE::WEAPON_STATE::kDrawing:
    case RE::WEAPON_STATE::kWantToSheathe:
    case RE::WEAPON_STATE::kSheathing: return "weapon draw or sheathe";
    default: break;
    }
    for (const auto source : {RE::MagicSystem::CastingSource::kLeftHand, RE::MagicSystem::CastingSource::kRightHand,
             RE::MagicSystem::CastingSource::kOther})
        if (auto* caster = actor->GetMagicCaster(source)) {
            const auto s = caster->state.get();
            if (s == RE::MagicCaster::State::kUnk01 || s == RE::MagicCaster::State::kUnk02 ||
                s == RE::MagicCaster::State::kUnk04 || s == RE::MagicCaster::State::kCharging ||
                s == RE::MagicCaster::State::kCasting)
                return "casting";
        }
    if (auto* cc = actor->GetCharController();
        cc && (cc->context.currentState == RE::hkpCharacterStateType::kInAir ||
                  cc->context.currentState == RE::hkpCharacterStateType::kJumping))
        return "in the air";
    // One that is leaving (its exit sent, blending out) does not count: a transition from it to a part action, or
    // a part action started while it blends out, plays over its exit.
    if (Actions::BusyActive(actor, leaving)) return "a full-body action";
    return nullptr;
}

void RunTimed(RE::Actor* actor, const ActionSpec& spec, Layer& l) {
    const auto& timed = spec.pairFeatures.timed;
    if (timed.empty()) return;
    if (l.timedFired.size() != timed.size()) l.timedFired.assign(timed.size(), false);
    for (std::size_t i = 0; i < timed.size(); ++i)
        if (!l.timedFired[i] && l.elapsed >= timed[i].at) {
            l.timedFired[i] = true;
            const auto context = EventEffects::ContextFor(actor, "part action clip time");
            EventEffects::RunFor(timed[i].function, context, {actor->GetHandle()});
        }
}

// The action's own clock and blends, from its start.
void Arm(Layer& l, int action) {
    const auto& spec = Actions::Spec(action);
    l.action = action;
    l.queued = -1;
    l.elapsed = 0.0f;
    l.blendIn = spec.enterBlend >= 0.0f ? std::max(spec.enterBlend, 0.0f) : kDefaultBlend;
    l.blendOut = spec.exitBlend >= 0.0f ? std::max(spec.exitBlend, 0.0f) : kDefaultBlend;
    l.endAsked = l.releaseAsked = false;
    l.carried = false;
    l.letGo = -1.0f;
    l.askedAt = 0.0f;
    l.timedFired.assign(spec.pairFeatures.timed.size(), false);
}
// The action stops being the layer's: its transitions close and its cooldown starts.
void Leave(Entry& e, const Layer& l) {
    if (l.action < 0) return;
    ActionLinks::End(e.handle, l.action);
    if (const float cooldown = Actions::Spec(l.action).condition.cooldown; cooldown > 0.0f)
        e.cooldowns[l.action] = cooldown;
}

// On an idle layer (w 0): the slot it stands at plays the clip from its start as w rises.
void Begin(RE::Actor* actor, Entry& e, std::size_t layer, int action) {
    auto& l = e.layers[layer];
    Arm(l, action);
    l.phase = Phase::kIn;
    l.fading = -1;
    l.mix = static_cast<float>(l.slot);
    WriteMix(actor, layer, l);
    // The clip index first: the clip child activates (from its start) on the first frame w is above 0.
    WriteClip(actor, layer, l.slot, UpperLayer::ClipIndex(action));
    ActionLinks::Begin(e.handle, action, false, e.player);
    if (Signals::SignalOf(action) >= 0) Signals::Touch(actor);
    if (layer == kLowerLayer) g_lowerPlays.store(true, std::memory_order_relaxed);
    const auto& spec = Actions::Spec(action);
    logger::info("[Part] {:08X} {} '{}' begins (enter {:.2f}s, exit {:.2f}s{})", actor->GetFormID(),
        BodyPartName(spec.body), spec.id, l.blendIn, l.blendOut, spec.loop.enabled ? ", loop" : "");
}

// On a layer whose weight is up and whose mix stands at one end: the action plays in the other slot, from its start
// (that slot weighed nothing), and the mix crosses to it over the action's enter blend.
void Handover(RE::Actor* actor, Entry& e, std::size_t layer, int action, const char* why) {
    auto& l = e.layers[layer];
    const int from = l.action;
    if (Active(l)) Leave(e, l);  // a layer that was leaving left already
    l.fading = from;
    l.slot = 1 - l.slot;
    Arm(l, action);
    l.handBlend = l.blendIn;
    l.phase = Phase::kIn;  // w goes on up (it was 1, or a leave turned back)
    WriteClip(actor, layer, l.slot, UpperLayer::ClipIndex(action));
    ActionLinks::Begin(e.handle, action, false, e.player);
    if (Signals::SignalOf(action) >= 0) Signals::Touch(actor);
    const auto& spec = Actions::Spec(action);
    logger::info("[Part] {:08X} {} '{}' takes over from '{}' ({}, crossing {:.2f}s{})", actor->GetFormID(),
        BodyPartName(spec.body), spec.id, from >= 0 ? Actions::Spec(from).id : "?", why, l.handBlend,
        spec.loop.enabled ? ", loop" : "");
}

// A lower action's Rotate window (12-01): while a lower action drives the movement (bAnimationDriven) the engine
// locks the turn as in a full-body action, with bAllowRotation false (measured 12-01: false all through a turn). On,
// it is held true (a graph modifier writing it false is overruled, as a full-body window does); off, the value from
// before goes back. Left true while walking it would hold the walk input (reference: bAllowRotation blocks walk), so
// every way out hands it back: the window's end, the blend-out's start and an end at once.
void SetLowerRotate(RE::Actor* actor, Layer& l, bool on) {
    static const RE::BSFixedString name{"bAllowRotation"};
    if (!actor) {
        l.rotateOn = false;
        return;
    }
    if (on) {
        bool now = false;
        const bool readable = actor->GetGraphVariableBool(name, now);
        if (!l.rotateOn) {
            l.rotateBefore = readable && now;
            logger::debug(
                "[Part] {:08X} lower Rotate on at {:.2f}s (before {})", actor->GetFormID(), l.elapsed, l.rotateBefore);
        }
        if (!readable || !now) actor->SetGraphVariableBool(name, true);
        l.rotateOn = true;
    } else if (l.rotateOn) {
        actor->SetGraphVariableBool(name, l.rotateBefore);
        l.rotateOn = false;
        logger::debug("[Part] {:08X} lower Rotate off at {:.2f}s", actor->GetFormID(), l.elapsed);
    }
}

void BeginOut(Entry& e, Layer& l, const char* why, RE::Actor* actor) {
    if (!Active(l)) return;
    SetLowerRotate(actor, l, false);
    Leave(e, l);
    l.phase = Phase::kOut;
    l.queued = -1;
    logger::info("[Part] {:08X} '{}' ends: {} (w {:.2f})", actor ? actor->GetFormID() : 0,
        l.action >= 0 ? Actions::Spec(l.action).id : "?", why, l.w);
}
void GiveBackDriven(RE::Actor* actor, Entry& e);
// The moveStop a lower action kept from the graph (runtime/MoveHold.h), sent now: the actor did not move on.
void GiveBackMoveStop(RE::FormID id, RE::Actor* actor) {
    if (!LowerMotion::TakeMoveStop(id) || !actor || !actor->Is3DLoaded()) return;
    static const RE::BSFixedString stop{"moveStop"};
    logger::debug("[Part] {:08X} the kept moveStop is sent", id);
    actor->NotifyAnimationGraph(stop);
}
// `actor`: null for an actor gone or unloaded (its layers are not written). The graph variables a lower action set and
// its LowerMotion entry are handed back even then, through the entry's handle and `id`: left behind, the motion would
// move the actor again when it comes back, and bAnimationDriven / bAllowRotation would stay on in its graph.
void EndAtOnce(RE::FormID id, RE::Actor* actor, Entry& e, const char* why) {
    const auto owner = e.handle.get();
    for (std::size_t i = 0; i < kBodyLayers; ++i) {
        auto& l = e.layers[i];
        if (l.phase == Phase::kIdle && l.w == 0.0f) continue;
        logger::info("[Part] {:08X} '{}' ends at once: {}", id, l.action >= 0 ? Actions::Spec(l.action).id : "?", why);
        if (Active(l)) Leave(e, l);
        SetLowerRotate(owner.get(), l, false);
        if (i == kLowerLayer) {
            LowerMotion::Clear(id);
            GiveBackMoveStop(id, owner.get());
            if (owner)
                GiveBackDriven(owner.get(), e);
            else
                e.drove = false;
        }
        const int slot = l.slot;
        l = Layer{};
        l.slot = slot;
        l.mix = static_cast<float>(slot);
        if (actor) WriteWeight(actor, i, l);
    }
}

// The player's sprint stopped at a part action's start.
void StopSprint(RE::PlayerCharacter* player) {
    player->GetPlayerRuntimeData().playerFlags.isSprinting = false;
    g_sprintGate.store(true);
    logger::info("[Part] the player's sprint stopped for a part action; the held sprint key is ignored until "
                 "released or pressed again");
}

// SprintHandler::ProcessButton: while the gate is up, a held sprint key's repeats are dropped; its release or a new
// press goes through and takes the gate down.
struct SprintButton {
    static void thunk(RE::PlayerInputHandler* handler, RE::ButtonEvent* event, RE::PlayerControlsData* data) {
        if (g_sprintGate.load() && event) {
            if (event->IsDown() || event->IsUp())
                g_sprintGate.store(false);
            else
                return;
        }
        func(handler, event, data);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

// The checks of a start or a transition's destination. `leaving`: a full-body source exiting for it. `again`: the
// same action may play again (a transition to itself restarts it in the other slot).
bool Allowed(RE::Actor* actor, int action, int leaving, bool again) {
    if (!actor || action < 0 || action >= Actions::Count()) return false;
    const auto& spec = Actions::Spec(action);
    const int layer = LayerOf(spec.body);
    const auto deny = [&](const char* why) {
        logger::debug("[Part] '{}' refused: {}", spec.id, why);
        return false;
    };
    if (layer < 0) return false;
    if (!UpperLayer::LayerReady(layer) || UpperLayer::ClipIndex(action) < 0)
        return deny("its layer is not in the graph");
    const bool player = actor->IsPlayerRef();
    if (FirstPerson(actor, player)) return deny("first person");
    if (spec.body == BodyPart::kLower && actor->IsSneaking()) return deny("sneaking (a lower action's legs stand)");
    if (const char* why = Blocked(actor, leaving)) return deny(why);
    if (!player)
        if (auto* state = actor->AsActorState(); state && state->IsSprinting()) return deny("an NPC sprinting");
    if (const auto it = g_entries.find(actor->GetFormID()); it != g_entries.end()) {
        if (const auto c = it->second.cooldowns.find(action); c != it->second.cooldowns.end() && c->second > 0.0f)
            return deny("cooldown");
        const auto& l = it->second.layers[static_cast<std::size_t>(layer)];
        if (!again && l.action == action && Active(l)) return deny("already playing");
    }
    return true;
}

// The actor's entry, its sprint stopped for the player (a sprint the start stopped is not a sprint start a frame
// later: the engine clears its state next update).
Entry& Prepare(RE::Actor* actor) {
    auto& e = g_entries[actor->GetFormID()];
    e.handle = actor->GetHandle();
    e.player = actor->IsPlayerRef();
    auto* state = actor->AsActorState();
    e.wasSprinting = state && state->IsSprinting();
    if (e.player && e.wasSprinting) StopSprint(static_cast<RE::PlayerCharacter*>(actor));
    return e;
}

// The action on its layer: from w 0, over the one playing (the mix crosses), or after the crossing under way.
void Place(RE::Actor* actor, Entry& e, int action, const char* why) {
    const auto layer = static_cast<std::size_t>(LayerOf(Actions::Spec(action).body));
    auto& l = e.layers[layer];
    if (l.phase == Phase::kIdle && l.w <= 0.0f)
        Begin(actor, e, layer, action);
    else if (l.fading < 0)
        Handover(actor, e, layer, action, why);
    else {
        l.queued = action;
        logger::info("[Part] {:08X} '{}' waits for its layer's crossing", actor->GetFormID(), Actions::Spec(action).id);
    }
}

// The bAnimationDriven a lower action turned on goes back off, unless what took over from it drives the actor now: a
// full-body action of ours or an attack (an interruption that came while the lower action blended out).
void GiveBackDriven(RE::Actor* actor, Entry& e) {
    if (!std::exchange(e.drove, false)) return;
    const auto* state = actor->AsActorState();
    if (Actions::BusyActive(actor) || (state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone)) {
        g_drivenWatch.insert_or_assign(actor->GetFormID(), DrivenWatch{actor->GetHandle()});
        logger::debug("[Part] {:08X} bAnimationDriven left on: another action drives the actor (watched to its end)",
            actor->GetFormID());
        return;
    }
    static const RE::BSFixedString driven{"bAnimationDriven"};
    actor->SetGraphVariableBool(driven, false);
}

// A lower action's movement (runtime/LowerMotion.h): the engine runs the root motion of the clips it plays only
// while bAnimationDriven is on (11-30: off, a running player moves by the keys' velocity and no motion is computed),
// so it is on while the lower action comes in and plays and given back (only if this turned it on) as it starts to
// leave: the keys move the actor again while its pose blends out, as a full-body action's exit turns it off at once
// (11-30 user report: weighted by the blend-out, the actor stopped on the held last pose before it moved again).
void DriveLower(RE::Actor* actor, Entry& e, float delta) {
    static const RE::BSFixedString driven{"bAnimationDriven"};
    auto& l = e.layers[kLowerLayer];
    if (l.w > 0.0f && l.action >= 0 && Active(l)) {
        if (!l.carried) {
            // The graph's own Speed and Direction (0 forward, 0.25 right, 0.5 back): they follow the actor's movement
            // frame by frame. The character controller's velocity lagged it (12-01: 92 read while it ran at 339, just
            // after speeding up again, and the actor stopped dead on the action's first frame).
            static const RE::BSFixedString speedName{"Speed"}, directionName{"Direction"};
            float speed = 0.0f, direction = 0.0f;
            actor->GetGraphVariableFloat(speedName, speed);
            actor->GetGraphVariableFloat(directionName, direction);
            const float a = direction * 2.0f * std::numbers::pi_v<float>;
            l.carry = {speed * std::sin(a), speed * std::cos(a), 0.0f};
            l.carried = true;
            // Moving as it began: the locomotion below keeps moving (the upper body's pose). At a stand the engine's
            // own moveStart and moveStop go on reaching it.
            if (speed > 1.0f) LowerMotion::HoldMove(actor->GetFormID(), speed);
            logger::debug("[Part] {:08X} lower '{}' carries ({:.0f}, {:.0f})/s", actor->GetFormID(),
                Actions::Spec(l.action).id, l.carry.x, l.carry.y);
        }
        LowerMotion::Set(actor->GetFormID(), l.action, l.elapsed, l.elapsed - delta, l.w, l.carry);
        // The player lets go of the movement keys: it stops, so the locomotion below does too, its moveStop kept
        // kLetGo seconds (runtime/MoveHold.h) and then sent. A key pressed again ends the count.
        if (e.player && !InputSink::Get()->AnyMoveInput()) {
            if (l.letGo < 0.0f) {
                l.letGo = 0.0f;
                LowerMotion::LetGoMove(actor->GetFormID());
            } else
                l.letGo += delta;
            if (l.letGo >= MoveHold::kLetGo) {
                LowerMotion::ReleaseMove(actor->GetFormID());
                GiveBackMoveStop(actor->GetFormID(), actor);
            }
        } else
            l.letGo = -1.0f;
        bool on = false;
        if (!e.drove && actor->GetGraphVariableBool(driven, on)) {
            if (!on && actor->SetGraphVariableBool(driven, true))
                e.drove = true;
            else if (on && g_drivenWatch.erase(actor->GetFormID()))
                e.drove = true;  // the one a lower action left to an attack: this one gives it back
        }
        return;
    }
    LowerMotion::Clear(actor->GetFormID());
    GiveBackDriven(actor, e);
    LowerMotion::ReleaseMove(actor->GetFormID());
    // With a movement key held the moveStart is coming and cancels the kept moveStop; until the legs have blended out
    // it is waited for (an NPC's has no key to see).
    const bool moving = !e.player || InputSink::Get()->AnyMoveInput();
    if (!moving || l.phase == Phase::kIdle) GiveBackMoveStop(actor->GetFormID(), actor);
}

// The time its transitions read: a loop's counts each cycle (ActionRunner's, moving charge 10-30).
float ClipTime(const ActionSpec& spec, const Layer& l, float duration) {
    return spec.loop.enabled && duration > 0.05f ? std::fmod(l.elapsed, duration) : l.elapsed;
}
}  // namespace

bool CanStart(RE::Actor* actor, int action) { return Allowed(actor, action, -1, false); }

bool Start(RE::Actor* actor, int action, const char* origin) {
    if (!CanStart(actor, action)) return false;
    auto& e = Prepare(actor);
    logger::info("[Part] {:08X} '{}' asked ({})", actor->GetFormID(), Actions::Spec(action).id, origin ? origin : "?");
    Place(actor, e, action, "another start on its layer");
    return true;
}

bool CanLink(RE::Actor* actor, int source, int target) {
    if (!actor || source < 0 || source >= Actions::Count()) return false;
    const auto& from = Actions::Spec(source);
    if (!from.Part()) return Allowed(actor, target, source, false);
    // From a part action: its own layer plays on into the destination (itself again too).
    const bool sameLayer = LayerOf(from.body) == LayerOf(Actions::Spec(target).body);
    return Allowed(actor, target, -1, sameLayer);
}

bool Link(RE::Actor* actor, int source, int target) {
    if (!CanLink(actor, source, target)) return false;
    const auto& from = Actions::Spec(source);
    auto& e = Prepare(actor);
    logger::info("[Part] {:08X} '{}' -> '{}' (transition)", actor->GetFormID(), from.id, Actions::Spec(target).id);
    if (from.Part() && LayerOf(from.body) != LayerOf(Actions::Spec(target).body))
        EndAction(actor, source, "a transition to another layer");
    Place(actor, e, target, "transition");
    return true;
}

bool EndAction(RE::Actor* actor, int action, const char* why, float blend) {
    if (!actor || action < 0 || action >= Actions::Count() || !Actions::Spec(action).Part()) return false;
    const auto it = g_entries.find(actor->GetFormID());
    if (it == g_entries.end()) return false;
    auto& l = it->second.layers[static_cast<std::size_t>(LayerOf(Actions::Spec(action).body))];
    if (l.action != action || !Active(l)) return false;
    if (blend >= 0.0f) l.blendOut = blend;
    BeginOut(it->second, l, why, actor);
    return true;
}

// Each frame (DrivenWatch above).
void WatchDriven(float delta) {
    static const RE::BSFixedString driven{"bAnimationDriven"};
    for (auto it = g_drivenWatch.begin(); it != g_drivenWatch.end();) {
        auto& w = it->second;
        const auto owner = w.handle.get();
        auto* actor = owner.get();
        const auto* state = actor ? actor->AsActorState() : nullptr;
        bool done = !actor || !state || !actor->Is3DLoaded() || actor->IsDead() || actor->IsInRagdollState() ||
                    state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal;
        PairedSession::Ticket ticket;
        if (!done && (PairedSession::TryGetTicket(w.handle, ticket) || Actions::Busy(actor))) {
            done = true;  // one of ours or a pair has it now: theirs to give back
            logger::debug(
                "[Part] {:08X} bAnimationDriven watch retired: an action of ours or a pair took over", it->first);
        }
        if (!done) {
            w.left -= delta;
            w.age += delta;
            const bool attacking = state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
            w.left = PostCancelTime::Left(w.left, w.age, attacking);
            bool on = false;
            if (!attacking) {
                if (actor->GetGraphVariableBool(driven, on) && on) {
                    actor->SetGraphVariableBool(driven, false);
                    logger::debug(
                        "[Part] {:08X} bAnimationDriven turned off: the attack after the lower action is over "
                        "({:.2f}s)",
                        it->first, w.age);
                }
                done = true;
            } else
                done = w.left <= 0.0f;
        }
        it = done ? g_drivenWatch.erase(it) : std::next(it);
    }
}

void Update(float delta) {
    if (!(delta > 0.0f)) return;
    if (!g_drivenWatch.empty()) WatchDriven(delta);
    static std::vector<ForeignStart> foreign;  // main thread: the notes taken this frame
    foreign.clear();
    if (g_lowerPlays.load(std::memory_order_relaxed)) {
        std::lock_guard guard(g_foreignLock);
        foreign.swap(g_foreign);
    }
    for (const auto& f : foreign)
        logger::debug(
            "[Part] {:08X} clip '{}' started under a lower action ({})", f.id, f.clip, f.once ? "plays once" : "loops");
    if (g_entries.empty()) {
        g_lowerPlays.store(false, std::memory_order_relaxed);
        return;
    }
    bool lowerPlays = false;
    for (auto it = g_entries.begin(); it != g_entries.end();) {
        auto& e = it->second;
        auto actorPtr = e.handle.get();
        auto* actor = actorPtr.get();
        for (auto c = e.cooldowns.begin(); c != e.cooldowns.end();)
            c = (c->second -= delta) <= 0.0f ? e.cooldowns.erase(c) : std::next(c);
        const bool any = std::any_of(
            e.layers.begin(), e.layers.end(), [](const Layer& l) { return l.phase != Phase::kIdle || l.w > 0.0f; });
        if (!any) {
            if (e.standWritten > 0.0f && actor) {
                e.stand = 0.0f;
                WriteStand(actor, e);
            }
            if (actor) {
                UpdateAim(actor, e, delta);  // forgets the aim: no action plays
            }
            it = e.cooldowns.empty() ? g_entries.erase(it) : std::next(it);
            continue;
        }
        if (!actor || !actor->Is3DLoaded() || actor->IsDead()) {
            EndAtOnce(it->first, actor && actor->Is3DLoaded() ? actor : nullptr, e, "dead or unloaded");
            ++it;
            continue;
        }
        if (FirstPerson(actor, e.player)) {
            EndAtOnce(it->first, actor, e, "first person");
            ++it;
            continue;
        }
        // Interruptions: whatever put the actor in that state.
        const char* why = Blocked(actor);
        auto* state = actor->AsActorState();
        const bool sprinting = state && state->IsSprinting();
        if (!why && sprinting && !e.wasSprinting) why = "sprint start";
        e.wasSprinting = sprinting;
        // Another state's clip under the lower action (ForeignClip): the graph left its locomotion. Only the lower
        // layer ends; it blends out fast so that its legs do not stay over the new state's.
        if (auto& lower = e.layers[kLowerLayer]; !why && Active(lower)) {
            for (const auto& f : foreign) {
                if (f.id != it->first || !f.once) continue;
                const std::string reason = std::format("another state's clip '{}' started", f.clip);
                lower.blendOut = std::min(lower.blendOut, kForeignBlend);
                BeginOut(e, lower, reason.c_str(), actor);
                break;
            }
        }
        for (std::size_t i = 0; i < kBodyLayers; ++i) {
            auto& l = e.layers[i];
            if (why && Active(l)) BeginOut(e, l, why, actor);
            if (l.phase == Phase::kIdle) continue;
            // The mix crossing to the slot that plays.
            if (l.fading >= 0) {
                const float target = static_cast<float>(l.slot);
                const float step = l.handBlend > 0.0f ? delta / l.handBlend : 1.0f;
                l.mix = target > l.mix ? std::min(target, l.mix + step) : std::max(target, l.mix - step);
                if (l.mix == target) {
                    l.fading = -1;
                    // A request that came while it crossed.
                    if (const int next = std::exchange(l.queued, -1); next >= 0 && Active(l)) {
                        if (Allowed(actor, next, -1, true)) Handover(actor, e, i, next, "after the crossing");
                    } else if (next >= 0)
                        l.queued = next;  // the layer is leaving: it begins once w is back at 0
                }
                WriteMix(actor, i, l);
            }
            const auto& spec = Actions::Spec(l.action >= 0 ? l.action : 0);
            switch (l.phase) {
            case Phase::kIn:
                l.w = l.blendIn > 0.0f ? std::min(1.0f, l.w + delta / l.blendIn) : 1.0f;
                if (l.w >= 1.0f) l.phase = Phase::kPlay;
                [[fallthrough]];
            case Phase::kPlay: {
                l.elapsed += delta;
                RunTimed(actor, spec, l);
                if (l.phase != Phase::kIn && l.phase != Phase::kPlay) break;  // a <Do at> ended it
                float duration = UpperLayer::ClipDuration(l.action);
                ActionLinks::ObserveTime(e.handle, l.action, ClipTime(spec, l, duration), duration);
                if (spec.body == BodyPart::kLower && spec.rotate.enabled) {
                    const auto& r = spec.rotate;
                    const float off =
                        r.offAt < 0.0f ? std::numeric_limits<float>::infinity()
                        : r.offRel     ? (duration > 0.0f ? duration - r.offAt : std::numeric_limits<float>::infinity())
                                       : r.offAt;
                    SetLowerRotate(actor, l, r.onAt >= 0.0f && l.elapsed >= r.onAt && l.elapsed < off);
                }
                // A lower action's move cancel (12-01): from its clip time a movement key, held or pressed, starts the
                // blend-out, and the keys move the player again at once (DriveLower).
                if (spec.body == BodyPart::kLower && spec.recovery.enabled && e.player && !l.endAsked &&
                    spec.recovery.at >= 0.0f && l.elapsed >= spec.recovery.at && InputSink::Get()->AnyMoveInput()) {
                    l.endAsked = true;
                    l.askedAt = l.elapsed;
                    if (spec.recovery.blend >= 0.0f) l.blendOut = spec.recovery.blend;
                    BeginOut(e, l, "movement key (MoveCancel)", actor);
                    break;
                }
                if (spec.loop.enabled) {
                    // maxHold counts from the press of the key that started the charge while it is down (a charge's
                    // start and hold keep one clock), else from this action's start; it counts as the key's release.
                    if (spec.loop.maxHold > 0.0f && !l.releaseAsked) {
                        const auto& held = HeldKeys::Get();
                        const float holding =
                            e.player && held.ChainHeld() ? held.ChainHeldTime(InputSink::Get()->Now()) : l.elapsed;
                        if (holding >= spec.loop.maxHold) {
                            l.releaseAsked = true;
                            l.askedAt = l.elapsed;
                            if (!ActionLinks::ForceRelease(e.handle, l.action)) BeginOut(e, l, "maxHold", actor);
                        }
                    } else if (l.releaseAsked && l.elapsed > l.askedAt + kAskedGrace)
                        BeginOut(e, l, "maxHold (its release transition did not go)", actor);
                    break;
                }
                // A clip played once blends out to end at its Exit time; its length is known once it activated. An
                // on="end" transition goes at that point instead.
                if (!(duration > 0.0f) && l.elapsed > spec.safetyDuration) duration = spec.safetyDuration;
                if (duration > 0.0f && !l.endAsked) {
                    const float exitAt =
                        duration - (spec.exitTriggerBeforeEnd >= 0.0f ? spec.exitTriggerBeforeEnd : kDefaultExitBefore);
                    // A lower action leaves as a full-body action does (it takes the legs and the movement as one
                    // does, 11-30 user report: the turn's pose was gone before it showed): it starts blending out at
                    // its Exit time, the clip holding its last pose. The other parts are gone by then.
                    const float lead = spec.body == BodyPart::kLower ? 0.0f : l.blendOut;
                    // A transition that waits for a later window goes from it instead (ActionLinks::HoldsExit).
                    if (l.elapsed >= exitAt - lead &&
                        !(l.elapsed < duration && ActionLinks::HoldsExit(e.handle, l.action))) {
                        l.endAsked = true;
                        l.askedAt = l.elapsed;
                        if (!ActionLinks::ReachedEnd(e.handle, l.action)) BeginOut(e, l, "its end", actor);
                    }
                } else if (l.endAsked && l.elapsed > l.askedAt + kAskedGrace)
                    BeginOut(e, l, "its end (its end transition did not go)", actor);
                break;
            }
            case Phase::kOut:
                l.elapsed += delta;
                l.w = l.blendOut > 0.0f ? std::max(0.0f, l.w - delta / l.blendOut) : 0.0f;
                if (l.w <= 0.0f) {
                    const int next = std::exchange(l.queued, -1);
                    l.phase = Phase::kIdle;
                    l.action = -1;
                    l.fading = -1;
                    l.mix = static_cast<float>(l.slot);
                    WriteWeight(actor, i, l);
                    WriteMix(actor, i, l);
                    if (next >= 0 && CanStart(actor, next)) Begin(actor, e, i, next);
                    continue;
                }
                break;
            case Phase::kIdle: break;
            }
            WriteWeight(actor, i, l);
        }
        DriveLower(actor, e, delta);
        UpdateStand(actor, e, delta);
        UpdateAim(actor, e, delta);
        if (Active(e.layers[kLowerLayer])) lowerPlays = true;
        ++it;
    }
    if (!lowerPlays && g_lowerPlays.exchange(false, std::memory_order_relaxed)) {
        std::lock_guard guard(g_foreignLock);
        g_foreign.clear();
    }
}

void ForeignClip(RE::Actor* actor, const RE::hkbClipGenerator* clip) {
    if (!g_lowerPlays.load(std::memory_order_relaxed) || !actor || !clip) return;
    const char* name = clip->name.c_str();
    if (!name || _strnicmp(name, "AI_", 3) == 0) return;
    const bool once = clip->mode == RE::hkbClipGenerator::PlaybackMode::kModeSinglePlay;
    std::lock_guard guard(g_foreignLock);
    g_foreign.push_back({actor->GetFormID(), name, once});
}

void End(RE::Actor* actor, int layer, const char* why) {
    if (!actor || layer < 0 || layer >= static_cast<int>(kBodyLayers)) return;
    if (const auto it = g_entries.find(actor->GetFormID()); it != g_entries.end())
        BeginOut(it->second, it->second.layers[static_cast<std::size_t>(layer)], why, actor);
}

void Reset() {
    for (auto& [id, e] : g_entries) {
        auto actor = e.handle.get();
        EndAtOnce(id, actor && actor->Is3DLoaded() ? actor.get() : nullptr, e, "load");
    }
    g_entries.clear();
    g_drivenWatch.clear();
    LowerMotion::Reset();
    UpperLayer::ClearStand();
    g_sprintGate.store(false);
    g_lowerPlays.store(false);
    {
        std::lock_guard guard(g_foreignLock);
        g_foreign.clear();
    }
}

bool Running(RE::Actor* actor, int layer) {
    if (!actor) return false;
    const auto it = g_entries.find(actor->GetFormID());
    if (it == g_entries.end()) return false;
    for (std::size_t i = 0; i < kBodyLayers; ++i)
        if ((layer < 0 || layer == static_cast<int>(i)) && it->second.layers[i].phase != Phase::kIdle) return true;
    return false;
}

int Playing(RE::Actor* actor, int layer) {
    if (!actor || layer < 0 || layer >= static_cast<int>(kBodyLayers)) return -1;
    const auto it = g_entries.find(actor->GetFormID());
    if (it == g_entries.end()) return -1;
    const auto& l = it->second.layers[static_cast<std::size_t>(layer)];
    return Active(l) ? l.action : -1;
}
void Clips(RE::Actor* actor, std::vector<int>& out) {
    if (!actor) return;
    const auto it = g_entries.find(actor->GetFormID());
    if (it == g_entries.end()) return;
    for (const auto layer : kStackOrder) {
        const auto& l = it->second.layers[layer];
        if (l.phase != Phase::kIdle && l.action >= 0) out.push_back(l.action);
        if (l.fading >= 0) out.push_back(l.fading);
    }
}
int Queued(RE::Actor* actor, int layer) {
    if (!actor || layer < 0 || layer >= static_cast<int>(kBodyLayers)) return -1;
    const auto it = g_entries.find(actor->GetFormID());
    return it != g_entries.end() ? it->second.layers[static_cast<std::size_t>(layer)].queued : -1;
}

void Install() {
    REL::Relocation<std::uintptr_t> handler{RE::VTABLE_SprintHandler[0]};
    const auto button =
        REL::VersionShift(0x04, RE::PlayerInputHandler::kAE1799AddedVFuncCount, SKSE::RUNTIME_SSE_1_7_99);
    HookWrite::Slot(handler, button, SprintButton::thunk, SprintButton::func);
    HookWatch::NoteSlot("PartRunner SprintButton", handler, button);
    logger::info("[Part] sprint button hook installed");
}

}  // namespace AnimationInjector::PartRunner
