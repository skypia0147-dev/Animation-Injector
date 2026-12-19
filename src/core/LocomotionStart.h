#pragma once
#include "PCH.h"
#include "core/AnimDataRegistry.h"
#include "core/GaitSplit.h"
#include "runtime/LadderSpec.h"
#include "runtime/StartShare.h"

#include <array>
#include <functional>

// <Locomotion><Start set blend/> (runtime/LadderSpec.h): a start file before a weapon set's walk or run cycle. 12-19
// user decision: vanilla blends from the standing pose straight into the cycle, so the feet slide as a step begins;
// other games play a start of its own.
//
//   <set>_iStateGen
//     -> <set>_Start_Share      [the set's cyclic generator, <set>_Start_Gait]      by kShareVariable
//        -> <set>_Start_Gait    [the walk's starts, the run's starts]               by kRunVariable
//           -> copies of the cyclic generator and the direction blend, without sync, over the eight start clips
// The share hangs right under the tagging generator (a node between the state and the tagging generator makes iState
// read 0, 11-20). Magic: readied magic moves in MagicBehavior, whose Magic_BSCyclicBlendGen hangs from five parents
// (hand and staff selectors, staff bone switches); the share takes its place in each (12-19, seen in the game).
//
// Files: the cycle's name with Start after Walk / Run (2HM_WalkLeft.hkx -> 2HM_WalkStartLeft.hkx,
// DLC01\CrossBow_RunLeft.hkx -> DLC01\CrossBow_RunStartLeft.hkx), 16 a set; a replacer gives a moveset its own. A set
// with an own tree (2HW, H2H) falls back to its source kind's file as its cycles do.
// Pair: only a cycle file with the annotation kWalkAnnotation / kRunAnnotation has a start before it, so a moveset
// without starts moves as before, whatever the files it does not replace are.
// A start file begins at the standing pose and ends at its cycle's first frame. The starts of one gait have the same
// length and step with the same foot first: a direction that joins begins at the time of the one that plays.
namespace AnimationInjector::LocomotionStart {

inline constexpr const char* kWalkAnnotation = "AI_WalkStart";
inline constexpr const char* kRunAnnotation = "AI_RunStart";
inline constexpr const char* kShareVariable = "AI_StartShare";  // 0 the cycle, 1 the start
inline constexpr const char* kRunVariable = "AI_StartRun";      // 0 the walk's start, 1 the run's

// The start files of the declared sets that exist, for every third-person character project's animation table (after
// OwnLocomotion::Files(), and decided once for the same reason).
const std::vector<std::string>& Files();

struct Built {
    int nodes = 0;                      // generators made (node id budget)
    std::vector<RE::hkbNode*> ladders;  // the set's direction ladders, whose slots are shown for reading
};
// Graph pass, after the own trees and before the ladders are bound. `cyclic`: the set's cyclic generator, `parents`: every
// node that holds it. A failed check, a missing file or no room in the node id budget leaves the graph as it was (one
// warning, nothing built).
Built Build(LadderSet set, RE::hkbBehaviorGraph* graph, RE::hkbCharacter* character, RE::hkbNode* cyclic,
    const std::vector<RE::hkbNode*>& parents, std::vector<AnimData::ClipCopy>& copies,
    const std::function<bool(std::size_t)>& room);

bool Any();  // a set's starts were built

// Clip hooks (core/ClipHooks.cpp), any thread. JoinTime: the time a start clip begins at beside the ones that play, 0
// when it is the first; set as the clip's startTime for its Activate alone.
float JoinTime(const RE::hkbClipGenerator* clip, const RE::hkbContext& context);
void OnClipActivated(RE::hkbClipGenerator* clip, const RE::hkbContext& context);
void OnClipUpdated(RE::hkbClipGenerator* clip);
void OnClipDeactivated(RE::hkbClipGenerator* clip);

// LocomotionDrive's step, once a frame for each actor before its graphs.
struct Shown {
    bool any = false;      // the actor is followed; the rest is for Write and the ladders
    bool playing = false;  // StartShare::Playing, through the frame the cycle takes over in
    bool direct = false;   // StartShare::Direct
    float share = 0.0f, run = 0.0f;
    std::array<bool, GaitSplit::kKinds> made{};  // the cycle's files are made for the split (GaitSplit)
    StartShare::Read read = StartShare::Read::kNone;
    bool readChanged = false;
    float moveBlend = -1.0f;  // blendMoveStart to set, 0 the graph's own back, below 0 leave it
};
Shown Step(RE::Actor* actor, float seconds, const GaitSplit::Moving& now);
void Write(RE::BShkbAnimationGraph* graph, const Shown& shown);
// kPostLoadGame / kNewGame (LocomotionDrive::ResetOnLoad).
void Reset();

}  // namespace AnimationInjector::LocomotionStart
