#pragma once
#include <cstdint>

// The input side of LocomotionGraph::Toggle: a keyboard press (DirectInput code) outside menus. Switches <Locomotion>
// (own trees, held directions) when it is [Debug] iLadderToggleKey. Main thread. Kept apart from LocomotionGraph.h so
// the input sink needs no graph types.
namespace AnimationInjector::LocomotionToggle {
void OnKeyDown(std::uint32_t code);
}
