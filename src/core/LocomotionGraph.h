#pragma once
#include "PCH.h"
#include "runtime/LadderSpec.h"
#include <functional>

// The graph side of <Locomotion> (runtime/LadderSpec.h): the weapons' own trees and the direction blends that hold their
// direction.
//
// Runs inside GraphInjector's CreateSymbolIdMap pass, after the actions, on the third-person character project's
// graphs, before the engine links them and clones them per actor.
//   <Tree>  each weapon kind's own tree (core/OwnLocomotion.h) or its shared 2HM tree (AxesAs2HM), with a switch to
//           vanilla's node at each place (LocomotionDrive::kOffVariable).
//   every set the declaration covers (LocomotionSpec::Applies): the BSCyclicBlendTransitionGenerator above its
//           direction blenders (`<set>_<Direction>Blend`, the Block sets in BlockBehavior only) reads the held direction
//           (LocomotionDrive::RebindDirection), so a stop keeps the direction it had and an opposite turn cross-blends.
//           Its direction blenders read LocomotionDrive::kLadderSpeedVariable instead of SpeedSampled: the same value,
//           except that a lower action (a turn) keeps the run it began with (runtime/MoveHold.h LadderHold).
// The direction blenders themselves are vanilla's: their slots, weights and playback speeds are not changed (12-04,
// user decision: the walk / run split and the playback that kept the feet on the ground were removed in 1.1.6). An own
// tree's files are made to step as the vanilla clips they stand in for.
namespace AnimationInjector::LocomotionGraph {

// Whether `graph` may take `nodes` more nodes (GraphInjector's node id budget).
using RoomFn = std::function<bool(RE::hkbBehaviorGraph* graph, std::size_t nodes)>;

struct Summary {
    int blenders = 0;    // direction blenders found with a covered name
    int directions = 0;  // direction blends that hold their direction
    int ladders = 0;     // direction blenders that read the held axis (LocomotionDrive::kLadderSpeedVariable)
    int nodes = 0;       // nodes the trees made
};

// One project's graphs (the master and every graph the symbol map links). Reads Actions::Locomotion(); does nothing
// without a <Locomotion>.
Summary Apply(RE::hkbBehaviorGraph* master, const RE::BSScrapArray<RE::hkbBehaviorGraph*>& graphs,
    RE::hkbCharacter* character, const RoomFn& room);

// In-game comparison with vanilla ([Debug] iLadderToggleKey). Main thread. Off: the own trees' switches pick vanilla's
// nodes and the direction blends follow Direction as vanilla's (LocomotionDrive::SetEnabled). Starts on; not saved.
void Toggle();
bool Enabled();

}  // namespace AnimationInjector::LocomotionGraph
