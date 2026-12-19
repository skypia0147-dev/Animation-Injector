#pragma once
#include "PCH.h"
#include "runtime/GaitShare.h"
#include "runtime/StartShare.h"

// <Locomotion><Walk speed blend/><Run speed blend/> (runtime/LadderSpec.h): walking and running apart. 12-18 user
// decision for the walk, 12-19 for the run ("make them all 320").
//
// Vanilla moves a walker at its movement type's walking speed (80 in every direction, Skyrim.esm) while its walk files
// step at 39..58 units a second, so every direction ladder mixes a part of the run into a walk (2HM: 19..69%). It moves
// a runner at 370 (171..205 backward) less the weight of what it wears, while the files step at 277..354, so a part of
// the walk is in every run (1..30%). The feet slide wherever the two files step differently (12-17, the user's eye: a
// nearly pure walk does not slide).
//   Speed  the people's movement types walk and run at the declared speeds in every direction, for every actor; speed
//          effects multiply them as before. Walking: Skyrim.esm NPCDefault, NPC1HM, NPC2HM, NPCBow, NPCMagic, and
//          NPCBlocking, NPCMagicCasting; not the ones for sneaking, swimming, riding, attacking (its legs are the
//          attack's own files, made for vanilla's speeds) or aiming a bow. Running: the same less blocking, which has
//          one speed, the walk's: run mode walks there.
//   Split  a walk file made at that speed carries the annotation kWalkAnnotation, a run file kRunAnnotation. While the
//          actor walks or runs with such a file, each direction ladder's axis is its own slot's weight: the file alone,
//          at its own playback, whatever the actor's speed is. Into a gait the axis moves linearly over its `blend`
//          seconds (runtime/GaitShare.h; 12-18 user: the animation blend matters, 0.3 s to tune later).
//   Others every file without the annotation (vanilla, other mods) keeps vanilla's mix.
// Each direction ladder reads a variable of its two slots' weights (AI_LadderGait<walk x100>_<run x100>): the slots
// weigh 39..59 and 285..354 by direction, so one axis can not put every direction on its slot.
namespace AnimationInjector::GaitSplit {

enum Kind : std::uint8_t { kWalk, kRun, kKinds };

inline constexpr const char* kWalkAnnotation = "AI_WalkSplit";
inline constexpr const char* kRunAnnotation = "AI_RunSplit";

// A <Walk> or <Run>: speed 0 when there is none.
struct Gait {
    float speed = 0.0f;
    float blend = 0.0f;
};

// Graph pass (LocomotionGraph::Apply), with the <Locomotion> read. The first call with a speed queues the movement
// types' change on the main thread (once a game session: the forms keep it).
void Prepare(const Gait& walk, const Gait& run);

// A direction ladder's walk and run: its 1x clip named *Walk* and its 1x clip named *Run* that is no strafe run, with the
// slots' weights; null and 0 without one.
struct Slots {
    std::array<const RE::hkbClipGenerator*, kKinds> clip{};
    std::array<float, kKinds> weight{};
};
Slots SlotsOf(const RE::hkbNode* ladder);
// Whether a track of the file has the annotation (ignoring case).
bool Annotated(const RE::hkaAnimation* animation, const char* annotation);

// Graph pass: a direction ladder whose axis is LocomotionDrive::kLadderSpeedVariable reads its slots' variable instead,
// and its walk and run clips are noted. `start`: the ladder is of a set with start files, and its slots can be shown for
// reading (Write). False when it has neither slot (SlotsOf) or the binding is not as expected; it then keeps the ladder
// axis.
bool BindLadder(RE::hkbBehaviorGraph* graph, RE::hkbNode* ladder, bool start);

// Clip hooks (core/ClipHooks.cpp): which of the actor's active walk and run clips play a file with the annotation
// (another ladder's plain walk may be active beside it). A clip whose file is not bound yet at its start is read at its
// first update.
void OnClipActivated(RE::hkbClipGenerator* clip, const RE::hkbContext& context);
void OnClipUpdate(RE::hkbClipGenerator* clip, const RE::hkbContext& context);
void OnClipDeactivated(RE::hkbClipGenerator* clip);

// LocomotionDrive's step, once a frame for each actor before its graphs: the actor's shares moved toward their targets
// (runtime/GaitShare.h), and whether they changed.
struct Moving {
    bool kept = false, standing = false, letGo = false;  // LadderHold's
    bool partial = false;                                // the player's stick part of the way
    float speed = 0.0f;                                  // the graph's Speed
    float startRun = -1.0f;                // a start file plays alone (core/LocomotionStart.h): its run share
    std::array<bool, kKinds> startMade{};  // then: the files of the cycle it leads to are made for the split
};
struct Share {
    GaitShare value;
    bool changed = false;
};
Share Step(RE::Actor* actor, float seconds, const Moving& now);
// How much the actor runs by now: 0 walks, 1 runs or sprints (GaitShare::Frame::run).
float RunOf(RE::Actor* actor, const Moving& now);
// The declared blend into the gait `run` is.
float BlendInto(float run);

// LocomotionDrive's step, for each graph that has the ladder axis: the ladders' variables from `axis` (the ladder axis
// it wrote) and the share; the ladders of a set with start files show the slot `read` names instead. Writes only when
// `force` (the axis or `read` changed) or the share did.
void Write(RE::BShkbAnimationGraph* graph, float axis, const Share& share, StartShare::Read read, bool force);

bool Any();
// kPostLoadGame / kNewGame (LocomotionDrive::ResetOnLoad).
void Reset();

}  // namespace AnimationInjector::GaitSplit
