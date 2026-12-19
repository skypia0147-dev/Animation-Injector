#pragma once
#include "PCH.h"

// <Action aimPitch="30"> (1.2.0, 12-19 user request: an attack aimed up or down reaches higher or lower): while the
// player plays the action, the upper body leans back as the player looks up and bends forward as it looks down, by the
// look's own angle (the player's angle.x) up to that many degrees either way.
//
// Where: hkbClipGenerator::Generate's exit (vfunc 0x17) of the action's own clip, on the animation thread. The turn is
// shared by Spine, Spine1 and Spine2 (UpperStabilize::LeanSpine), the legs and the root keep the clip's. Done on the
// clip, not on the whole graph, the turn comes in and goes out with the action's own blends and never doubles the one
// Precision's behavior patch gives the vanilla weapon states.
// [Input] bAimPitch = false turns it off for every action.
// Who: the player's third-person graph only. First person already turns the whole body with the view.
namespace AnimationInjector::AimPitch {
void Install();  // kDataLoaded, beside CarryPoseLock: the last exit of a clip's pose
// Clip hooks (core/ClipHooks.cpp). `degrees`: the action's aimPitch, 0 for any other clip (a reused node is forgotten).
void OnClipActivated(const RE::hkbClipGenerator* clip, const RE::hkbContext& context, float degrees);
void OnClipDeactivated(const RE::hkbClipGenerator* clip);
void ResetOnLoad();  // kPostLoadGame / kNewGame
}
