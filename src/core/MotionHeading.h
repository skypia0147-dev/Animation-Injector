#pragma once
#include "PCH.h"

// 플레이어 루트 모션의 진행 방향 (1.2.5).
//
// The engine moves an actor by its clips' root motion in stretches (MovementTweenerAgentAnimationDriven). As a stretch
// starts it takes the body's heading, and it moves along that one until the stretch ends: turning the body by
// SetHeading, as our Rotate window does (ActionRunner::TurnLikeTdm), does not turn it. Whatever clip follows without
// walking in between is in the same stretch, so another mod's dodge that cut an action rolled along the heading from
// before the action's turn (12-30 user report with TK Dodge; measured with DMCO: 90 degrees off).
//
// So the turn is kept here for the stretch (the steer: the body's heading minus the stretch's) and applied to the
// movement of the whole frame, whichever clips made it. A new stretch starts from the body's heading: no steer.
namespace AnimationInjector::MotionHeading {
void Install();
// Main thread: the runtime turned the player's body by this much (radians, clockwise).
void Turned(float a_angle);
// Main thread, a frame of a playing action in which the runtime did not turn the body: the steer from what the engine
// moved (TdmTurn::SteerFor), for a body that something else turned (TDM's target lock).
void Measure(RE::PlayerCharacter* a_player);
}  // namespace AnimationInjector::MotionHeading
