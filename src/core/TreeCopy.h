#pragma once
#include "PCH.h"
#include "core/BlenderLayout.h"

// Copies of the pieces of a weapon kind's locomotion tree (a cyclic generator over a direction blend over eight direction
// ladders), for the trees of core/OwnLocomotion and the starts of core/LocomotionStart. Graph pass.
namespace AnimationInjector::TreeCopy {
using Havok::BlenderGeneratorChildLayout;
using Havok::BlenderGeneratorLayout;
using Havok::NodeNamed;

inline constexpr const char* kCyclicSuffix = "BSCyclicBlendTransitionGenerator";
inline constexpr const char* kMagicCyclic = "Magic_BSCyclicBlendGen";  // MagicBehavior's readied locomotion

// Through the game's file system (loose files, archives, MO2's virtual folder). Clip animation names are relative to
// the character project's folder.
bool FileExists(const std::string& animation);

void CopyNodeBase(RE::hkbNode* node, const char* name);
BlenderGeneratorChildLayout* CopyChild(const BlenderGeneratorChildLayout* like, RE::hkbGenerator* generator);
BlenderGeneratorLayout* CopyBlender(
    const BlenderGeneratorLayout* src, const std::string& name, const std::vector<BlenderGeneratorChildLayout*>& kids);
RE::hkbNode* CopyCyclic(const RE::hkbNode* source, const std::string& name, BlenderGeneratorLayout* direction);

struct Source {
    RE::hkbNode* cyclic = nullptr;
    BlenderGeneratorLayout* direction = nullptr;
    std::vector<BlenderGeneratorLayout*> blenders;  // direction's children, in its order
    std::size_t clips = 0;
};
// The tree under `cyclic`, checked; `from` is its prefix with the underscore ("2HM_"). Empty string: usable.
// `cyclic`: what the source kind's locomotion plays (its iState generator's generator, its block selector entry):
// "2HM_BSCyclicBlendTransitionGenerator", "H2H_1HM_BSCyclicBlendTransitionGenerator" (the one-handed tree's name in
// Melee_Locomotion_Behavior), "1HM_BSCyclicBlendTransitionGenerator" (BlockBehavior), kMagicCyclic.
std::string Check(const std::string& from, RE::hkbNode* cyclic, Source& s);

// Where `parent` holds `child`: a manual selector's entries, a blender's children, the default generator of a Bethesda
// generator. Empty for another parent.
std::vector<RE::hkbGenerator**> SlotsHolding(RE::hkbNode* parent, const RE::hkbNode* child);

}  // namespace AnimationInjector::TreeCopy
