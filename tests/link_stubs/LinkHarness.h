#pragma once
#include "runtime/ConditionValues.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "runtime/PairFeatureSpec.h"
#include "runtime/HeldKeys.h"
#include "runtime/Receipts.h"

namespace logger {
template<class... Args>
void debug(const char*, Args&&...) {}
template<class... T>
void info(const char*, T&&...) {}
template<class... T>
void warn(const char*, T&&...) {}
}
namespace RE {
struct BSFixedString {
    std::string value;
    BSFixedString(const char* s = "") : value(s) {}
    bool empty() const { return value.empty(); }
    bool operator==(const BSFixedString&) const = default;
};
struct Actor;
struct ActorPtr {
    Actor* value;
    Actor* get() const { return value; }
    Actor* operator->() const { return value; }
    explicit operator bool() const { return value != nullptr; }
};
struct ActorHandle {
    explicit operator bool() const { return *this != ActorHandle{}; }
    unsigned id = 0;
    bool operator==(const ActorHandle&) const = default;
    ActorPtr get() const;
};
struct Actor {
    unsigned id = 0;
    bool exists = true, loaded = true, dead = false, ragdoll = false;
    // An NPC's combat (on="npc" transitions, 1.1.0).
    bool combat = false;
    struct RuntimeData {
        ActorHandle currentCombatTarget;
    } runtime;
    bool Is3DLoaded() const { return loaded; }
    bool IsDead() const { return dead; }
    bool IsInRagdollState() const { return ragdoll; }
    bool IsInCombat() const { return combat; }
    RuntimeData& GetActorRuntimeData() { return runtime; }
    unsigned GetFormID() const { return id; }
    bool GetGraphVariableBool(const BSFixedString&, bool& value) {
        value = false;
        return true;
    }
};
inline std::array<Actor, 4> actors;
inline ActorPtr ActorHandle::get() const {
    return {id && id < actors.size() && actors[id].exists ? &actors[id] : nullptr};
}
}
namespace AnimationInjector {
namespace ActionLinks {
void Begin(RE::ActorHandle, int, bool, bool, RE::ActorHandle = {});
void End(RE::ActorHandle, int);
void ObserveTime(RE::ActorHandle, int, float, float = 0);
void ObserveEvent(RE::ActorHandle, const RE::BSFixedString&, const Receipts::Slip& = {});
struct InputResult {
    bool claimed = false, taken = false, kept = false;
};
enum class InputPhase : std::uint8_t { kDown, kHeld, kUp };
InputResult Input(std::uint32_t, bool, GameControl = GameControl::kNone, InputPhase = InputPhase::kDown, float = -1.0f);
void SetPressTiming(PressKinds::Timing);
struct Forward {
    HeldKeys::Key key;
    PressKinds::Press press = PressKinds::Press::kDown;
    float downAt = 0;
    int direction = -1;
};
std::vector<Forward> TakeForwards();
void DropPress(HeldKeys::Key);
bool ClaimsEvent(RE::ActorHandle, const RE::BSFixedString&);
void Update(float);
void ResetOnLoad();
void Cancel(RE::ActorHandle);
bool HasPendingTransition(RE::ActorHandle);
bool RequestHandoff(RE::ActorHandle, int, int);
bool ReachedEnd(RE::ActorHandle, int);
bool ForceRelease(RE::ActorHandle, int);
bool HoldsExit(RE::ActorHandle, int);
}
struct HarnessSpec {
    std::string id;
    struct {
        bool enabled = false;
    } paired, loop;
    std::vector<int> clips;
    std::vector<ActionLinkSpec> links;
    bool part = false;  // body= (runtime/PartRunner.h)
    float enterBlend = -1.0f;
    bool Part() const { return part; }
};
inline std::array<HarnessSpec, 4> specs;
class ActionRunner {
public:
    enum class State { kIdle, kActive };
    int index = 0, starts = 0, exits = 0, restarts = 0;
    bool preflight = true, condition = true, accept = true;
    State state = State::kIdle;
    bool CanRequestLink() const { return preflight; }
    bool CanRequest() const { return condition; }
    const HarnessSpec& Spec() const { return specs[index]; }
    State GetState() const { return state; }
    bool leaving = false;
    bool Leaving() const { return leaving; }
    bool Request(int = -1) {
        ++starts;
        if (accept) state = State::kActive;
        return accept;
    }
    bool RequestLinked(ActionRunner&, const RE::BSFixedString&, const RE::BSFixedString&) { return Request(0); }
    bool RestartLinked(const RE::BSFixedString&, const RE::BSFixedString&) {
        ++restarts;
        return accept;
    }
    RE::ActorHandle pairedTarget;
    bool pairTargetValid = true;
    bool ValidPairedTarget(RE::ActorHandle target) const { return pairTargetValid && static_cast<bool>(target); }
    bool CanRequestPairLink(RE::ActorHandle target) const { return preflight && ValidPairedTarget(target); }
    bool RequestPaired(RE::ActorHandle target = {}) {
        pairedTarget = target;
        return Request(0);
    }
    bool ExitForLink() {
        ++exits;
        state = State::kIdle;
        return true;
    }
};
inline std::array<std::array<ActionRunner, 4>, 4> runners;
namespace Actions {
inline RE::ActorHandle CaptureTarget(RE::Actor*, int, RE::ActorHandle partner = {}) {
    return partner ? partner : RE::ActorHandle{2};
}
inline int flowSelection = -2;
inline std::vector<std::uint64_t> requestSeeds;
inline int resolvedMovement = -2;  // the movement direction the last request read
// The flows ResolveFlow refuses (an on="npc" transition's checks that do not hold), by destination, and the partner the
// last one was read with.
inline std::vector<int> refusedFlows;
inline RE::ActorHandle resolvedPartner;
inline int ResolveFlow(
    RE::Actor*, int action, RE::ActorHandle partner = {}, bool = false, ConditionValues::Request* request = nullptr) {
    resolvedPartner = partner;
    if (std::find(refusedFlows.begin(), refusedFlows.end(), action) != refusedFlows.end()) return -1;
    if (request) {
        resolvedMovement = request->movementCaptured ? request->movementDirection : -2;
        request->Chance(action, 0, 30);
        requestSeeds.push_back(request->seed);
    }
    return flowSelection == -2 ? action : flowSelection;
}
inline int Count() { return static_cast<int>(specs.size()); }
inline const HarnessSpec& Spec(int index) { return specs[index]; }
inline int IndexOf(std::string_view id) {
    for (int i = 0; i < Count(); ++i)
        if (specs[i].id == id) return i;
    return -1;
}
inline ActionRunner* RunnerFor(RE::Actor* actor, int index, bool) {
    return actor ? &runners[actor->id][index] : nullptr;
}
// Same lookup as RunnerFor; the stub runners outlive the test, so the reference does not own them.
inline std::shared_ptr<ActionRunner> RunnerRef(RE::Actor* actor, int index) {
    auto* r = RunnerFor(actor, index, false);
    return r ? std::shared_ptr<ActionRunner>(std::shared_ptr<void>{}, r) : nullptr;
}
}
namespace PairedSession {
struct Ticket {
    unsigned generation = 1, request = 1;
    bool operator==(const Ticket&) const = default;
};
enum class Phase { kIdle, kPlaying, kStopping };
enum class EndReason { kCancelled, kUnavailable };
struct Participant {
    RE::ActorHandle actor;
    bool graphStateRestored = true;
};
struct Status {
    Ticket ticket;
    int action = 0;
    Phase phase = Phase::kPlaying;
    EndReason lastEnd = EndReason::kCancelled;
    Participant initiator{{1}}, target{{2}};
};
inline Status status;
inline int cancellations = 0;
inline int handoffs = 0, completions = 0;
inline bool allowHandoff = true, actorStarted = false, partnerStarted = false;
inline Status ReadStatus() { return status; }
inline bool TryGetTicket(RE::ActorHandle actor, Ticket& ticket) {
    if (status.phase == Phase::kIdle || (actor != status.initiator.actor && actor != status.target.actor)) return false;
    ticket = status.ticket;
    return true;
}
inline void Cancel(Ticket) {
    ++cancellations;
    status.phase = Phase::kStopping;
}
inline bool BeginOrdinaryHandoff(Ticket ticket, RE::ActorHandle actor, int, int) {
    if (!allowHandoff || ticket != status.ticket || status.phase != Phase::kPlaying ||
        (actor != status.initiator.actor && actor != status.target.actor))
        return false;
    auto a = status.initiator.actor.get(), b = status.target.actor.get();
    if (!a || !b || !a->loaded || !b->loaded || a->dead || b->dead || a->ragdoll || b->ragdoll) return false;
    ++handoffs;
    Cancel(ticket);
    return true;
}
inline void CompleteOrdinaryHandoff(Ticket, RE::ActorHandle, bool a, bool b) {
    ++completions;
    actorStarted = a;
    partnerStarted = b;
}
}
}
