#pragma once
#include "PCH.h"

// AI.SheathSyncOn / Off (1.2.4, docs/설계-칼집싱크.md): while a clip that carries them plays, the scabbard is put
// where the clip has it beside the weapon in the hand, from the weapon's own place on this actor. What moves only the
// scabbard on one user and not another (the skeleton's nodes above it, the engine's weapon adjustment, Immersive
// Equipment Displays cutting its bone from the animation) no longer moves the two apart.
//
// The clip's own pose is read as it generates (before the graph's later stages change it). The node is written right
// after the engine copied the pose to the nodes and before it works out their world transforms.
// Animation threads: OnClip*, the two hooks. Main thread: Install, ResetOnLoad.
namespace AnimationInjector::SheathSync {
void Install();  // kDataLoaded, after PairRootRuntime (both hook the pose copy; each calls the one before)
void OnClipActivated(
    const RE::hkbClipGenerator* clip, const RE::hkbContext& context, const RE::hkaAnimation* animation);
void OnClipDeactivated(const RE::hkbClipGenerator* clip);
void ResetOnLoad();
}  // namespace AnimationInjector::SheathSync
