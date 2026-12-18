#pragma once
#include "PCH.h"

// <Locomotion><Walk speed blend/> (runtime/LadderSpec.h), 12-18 user decision: walking and running apart again.
//
// Vanilla moves a walker at its movement type's walking speed (80 in every direction, Skyrim.esm) while its walk files
// step at 39..58 units a second, so every direction ladder mixes a part of the run into a walk (2HM: 19..69%), and the
// feet slide wherever the two files step differently (12-17, the user's eye: a nearly pure walk does not slide).
//   Speed  the walking speed of the people's movement types (Skyrim.esm NPCDefault, NPC1HM, NPC2HM, NPCBow, NPCMagic;
//          and NPCBlocking, NPCAttacking, NPCAttacking2H, NPCMagicCasting; not the ones for sneaking, swimming, riding,
//          lunging or aiming a bow) is `speed` in every direction, for every actor: their walk files are to be made at
//          it. Blocking has one speed, so its run is `speed` too and run mode while blocking counts as a walk.
//   Split  a walk file made at that speed carries the annotation kAnnotation. While the actor walks (not running or
//          sprinting) with such a file, each direction ladder's axis is its own walk slot's weight: the walk alone, at
//          its own playback. Into and out of that (a run, a stop and start the other way) the axis moves between the
//          ladder axis and the walk slot linearly over `blend` seconds, whatever the speed does (12-18 user: the
//          animation blend matters, 0.3 s to tune later).
//   Others every walk file without the annotation (vanilla, other mods) keeps vanilla's mix: at the
//          faster walk more of the run mixes in, and the feet keep the ground as vanilla's blend makes them.
//   Mix    while such a walk mixes with the run (running backward at 165..205, starting and stopping a run) the ladder
//          axis is read again for a walk of `speed` in the walk slot (runtime/WalkAxis.h): the engine's counts on
//          vanilla's 39..59 and the feet slid.
// Each direction ladder reads a variable of its walk slot's and next slot's weights (AI_LadderWalk<walk x100>_<next
// x100>): the walk slots weigh 39..59 by direction, so one axis can not put every direction on its walk.
namespace AnimationInjector::WalkSplit {

inline constexpr const char* kAnnotation = "AI_WalkSplit";

// Graph pass (LocomotionGraph::Apply), with the <Locomotion> read. The first call with a speed queues the movement
// types' change on the main thread (once a game session: the forms keep it).
void Prepare(float speed, float blend);

// Graph pass: a direction ladder whose axis is LocomotionDrive::kLadderSpeedVariable reads its walk slot's variable
// instead, and its walk clip is noted. False when it has no walk slot (a 1x clip named *Walk*) or the binding is not as
// expected; it then keeps the ladder axis.
bool BindLadder(RE::hkbBehaviorGraph* graph, RE::hkbNode* ladder);

// Clip hooks (core/ClipHooks.cpp): the actor walks with a file made for <Walk> while one of its active walk clips
// plays a file with kAnnotation (another ladder's plain walk may be active beside it). A clip whose file is not bound
// yet at its start is read at its first update.
void OnClipActivated(RE::hkbClipGenerator* clip, const RE::hkbContext& context);
void OnClipUpdate(RE::hkbClipGenerator* clip, const RE::hkbContext& context);
void OnClipDeactivated(RE::hkbClipGenerator* clip);

// LocomotionDrive's step, once a frame for each actor before its graphs: its walk share (0 the ladder axis, 1 the walk
// slot) moved toward its target, and whether one of its active walks is made for <Walk>. `changed` when either did.
struct Share {
    float value = 0.0f;
    bool made = false;
    bool changed = false;
};
Share Step(RE::Actor* actor, float seconds);

// LocomotionDrive's step, for each graph that has the ladder axis: the walk variables from `axis` (the ladder axis it
// wrote) and the share. Writes only when `force` or the share is between its ends.
void Write(RE::BShkbAnimationGraph* graph, float axis, const Share& share, bool force);

bool Any();
// kPostLoadGame / kNewGame (LocomotionDrive::ResetOnLoad).
void Reset();

}  // namespace AnimationInjector::WalkSplit
