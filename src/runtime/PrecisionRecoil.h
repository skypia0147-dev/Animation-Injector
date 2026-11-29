#pragma once
#include "PCH.h"

// Precision's small recoil (a swing that meets a wall) and our actions (11-29). While a recoil lasts, Precision's
// behavior patch keeps movement in the engine's allow-rotation mode: a modifier on the master graph's root
// (Precision_SRecoil_MoveRestrict_EDM, on with Collision_Recoil, off with Collision_RecoilCancelable) writes
// bAllowRotation true on every update. In the vanilla attack graph the release comes from Precision's recoil clip (a
// trigger 0.45 s in) or from its 1 s fail-safe after an attack's start. An action of ours plays outside that graph, so
// a recoil heard after the fail-safe had run out was never released: the player went on in the allow-rotation mode
// once the action ended, shaking as the camera turned and sliding on after the movement key was let go, until a jump
// (user report 11-29: by a wall, the second or third hit, a side key; gone with Precision's player recoil off).
// When an actor's actions of ours end or hand it to movement, a recoil heard after the last release is released.
namespace AnimationInjector::PrecisionRecoil {

// The two events the event history (runtime/EventHistory.h) keeps for this, whatever the conditions ask.
const std::vector<std::string>& EventNames();
// Their ids in the history, once it was given its names (runtime/ActionRegistry.cpp).
void SetIds(int recoil, int release);
// `actor`'s last action of ours ends or hands it to movement: Collision_RecoilCancelable goes to its graph when a
// Collision_Recoil came after the last one. Main thread.
void Release(RE::Actor* actor, const char* why);

}  // namespace AnimationInjector::PrecisionRecoil
