#pragma once
#include "PCH.h"
#include "runtime/GameControls.h"
namespace AnimationInjector::GameControls {
// The stub game's user events (PCH.h UserEvents) as controls.
inline GameControl Of(const std::string& name) {
    return name == "Jump"           ? GameControl::kJump
           : name == "Sprint"       ? GameControl::kSprint
           : name == "Ready Weapon" ? GameControl::kReadyWeapon
                                    : GameControl::kNone;
}
// The stub game's bindings: the right mouse button is Sprint.
inline GameControl BoundTo(RE::INPUT_DEVICE device, std::uint32_t id) {
    return device == RE::INPUT_DEVICE::kMouse && id == 1 ? GameControl::kSprint : GameControl::kNone;
}
}
