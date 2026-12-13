#pragma once
#include "runtime/PairedSession.h"
namespace AnimationInjector::PairRootHandoff {
// A bone's rest rotation as the handoff reads turns: a local axis that lies near the horizontal at rest, and where
// that axis points at rest in the parent's space. The bone's turn about the vertical is read against it.
struct RestTurn {
    RE::NiPoint3 axis{1, 0, 0};
    RE::NiPoint3 direction{1, 0, 0};
};
// From a skeleton reference pose rotation (quaternion x, y, z, w): the bone axis most horizontal at rest.
RestTurn RestTurnFrom(float x, float y, float z, float w);
// The bone whose disappearing offset goes to the actor: the root when the clip moves or turns it, else the COM
// (a clip authored with its motion on the body: the root stays, the COM turns and walks; 11-29, For Honor in
// Skyrim's Black Prior counter, made in HKX_Edit).
enum class Source : std::uint8_t { kRoot, kCom };
// One participant's handoff of the bone's disappearing horizontal offset and turn to the actor as a pair blends out:
// the actor ends where the body ended, facing where it faced. The caller owns it: the AI session keeps one per role
// (the functions below the State ones), NativePairEnd one per participant of each engine-started pair, so several
// pairs can end at once (kill moves between NPCs).
struct State {
    std::uint64_t owner = 0;  // the AI ticket's request or the native participant; a new owner starts over
    int role = 0;
    RE::ActorHandle actor;
    bool armed = false, started = false, stopped = false, sampled = false, chosen = false;
    bool abruptExitSeen = false, abruptExitPending = false;
    Source source = Source::kRoot;
    RE::NiPoint3 previous{}, expectedActor{};
    float previousYaw = 0;       // the source bone's turn against its rest at the last step (radians, counterclockwise)
    RE::NiPoint3 previousCom{};  // the COM's, kept until the source is chosen
    float previousComYaw = 0;
    float yaw = 0, elapsed = 0, distance = 0;
    float turned = 0;  // the actor's heading change handed over (radians)
    // This update's heading change (radians, Skyrim's heading): the caller keeps the player's camera still by it.
    float stepTurn = 0;
    std::uint64_t copySequence = 0;
};
// One main-thread look at the participant, after the animation update. Object arguments are borrowed for the call.
// inheritedAir: the controller's in-air state is the one the previous pair left frozen, not a jump or fall
// (PairedSession::ParticipantStatus::inheritedAir while the pair is live).
struct Frame {
    RE::Actor* actor = nullptr;
    RE::NiAVObject* root = nullptr;  // "NPC Root [Root]" of the actor's third-person skeleton
    RE::NiPoint3 reference{};        // the root's rest translation (skeleton reference pose)
    float delta = 0;
    bool allowedExit = true;
    std::uint64_t sample = 0;  // changes when a new pose was produced
    bool exitRequested = false;
    float exitBudget = 2.0f;
    bool abruptExit = false, locomotion = false, inheritedAir = false;
    RestTurn rootTurn{};            // the root's rest rotation
    RE::NiAVObject* com = nullptr;  // "NPC COM [COM ]" of the same skeleton; none: the root only
    RE::NiPoint3 comReference{};    // the COM's rest translation
    RestTurn comTurn{};             // the COM's rest rotation
    // The pair clip left the graph this frame (its generator deactivated): the end's blend is over.
    bool clipGone = false;
    // The player looks through their own eyes (ViewGuard::PlayerView). Nothing is handed over: the third-person body
    // measured here is not what they see, and their heading is the view itself, which the body's turn would swing.
    bool firstPerson = false;
};
void Update(State& state, std::uint64_t owner, int role, const Frame& frame);
// Sampling or handing over (not yet stopped).
bool Running(const State& state);
void Stop(State& state, const char* reason);

// The AI session's two roles (PairRootRuntime). Main thread only, after graph observations release their locks.
void Update(PairedSession::Ticket ticket, int role, RE::Actor* actor, RE::NiAVObject* root, const char* file,
    float clipTime, float duration, float delta, bool allowedExit, std::uint64_t copySequence, bool exitRequested,
    float exitBudget, const RE::NiPoint3& referenceTranslation = {}, bool abruptExit = false, bool locomotion = false,
    bool inheritedAir = false, const RestTurn& rootTurn = {}, RE::NiAVObject* com = nullptr,
    const RE::NiPoint3& comReference = {}, const RestTurn& comTurn = {}, bool clipGone = false,
    bool firstPerson = false);
// The heading change the role's last update handed over (State::stepTurn).
float StepTurn(int role);
// Drops bookkeeping only. Never teleports an actor back across a load.
void Reset();
void Cancel(int role);
bool Busy(PairedSession::Ticket ticket);
}
