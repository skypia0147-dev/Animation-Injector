#include "core/LocomotionGraph.h"
#include "core/LocomotionDrive.h"
#include "core/AnimDataRegistry.h"
#include "core/BlenderLayout.h"
#include "core/NodeFactory.h"
#include "core/OwnLocomotion.h"
#include "core/LocomotionStart.h"
#include "core/TreeCopy.h"
#include "core/GaitSplit.h"
#include "core/VanillaLadders.h"
#include "runtime/ActionRegistry.h"
#include "Settings.h"
#include "core/NodeChildren.h"
#include "runtime/TextUtil.h"

#include <array>
#include <atomic>
#include <unordered_map>
#include <unordered_set>

namespace AnimationInjector::LocomotionGraph {
namespace {
using Havok::BlenderGeneratorLayout;
using Havok::ManualSelectorLayout;
using Havok::NodeNamed;
using Havok::Readable;
using Havok::StateTaggingLayout;

using NodeChildren::Child;
using TextUtil::Lower;

// Whether the vanilla record of a covered name is a walk/run speed ladder: a separate walk slot and run slot (the
// lowest and highest slot at 1x) that play different files. A blender of a covered name that is another ladder
// (aiming a bow, sneaking with a weapon) is not one, and its direction blend is left vanilla.
bool SpeedLadder(const VanillaLadders::Ladder* v) {
    if (!v || v->slots.size() < 2) return false;
    int walk = -1, run = -1;
    for (std::size_t i = 0; i < v->slots.size(); ++i)
        if (std::fabs(v->slots[i].playback - 1.0f) < 1e-3f) {
            if (walk < 0) walk = static_cast<int>(i);
            run = static_cast<int>(i);
        }
    return walk >= 0 && run > walk && std::string_view(v->slots[walk].animation) != v->slots[run].animation;
}

// <Tree weapon="2HW" use="2HM">: two-handed axes and hammers move with the greatsword's locomotion, as the 2HW Move
// Fix behavior patch did (1hm_locomotion #0839 2HW_iStateGen.pDefaultGenerator -> 2HM's, #0304
// SneakWeap_DirectionMSG.generators[6] -> [5]). Every node and value is checked first (names, iState 7, 13 sneak
// generators in the vanilla order); anything else leaves the graph as it was.
void AxesAs2HM(const char* graphName, RE::hkbNode* tag2HW, RE::hkbNode* tag2HM, RE::hkbNode* sneak) {
    if (!tag2HW || !tag2HM || !NodeFactory::SameVTable(tag2HW, RE::VTABLE_BSiStateTaggingGenerator) ||
        !NodeFactory::SameVTable(tag2HM, RE::VTABLE_BSiStateTaggingGenerator)) {
        logger::warn("[Tree] {}: 2HW use=\"2HM\" — the 2HW/2HM iState generators were not found; axes move as before",
            graphName);
        return;
    }
    auto* hw = reinterpret_cast<StateTaggingLayout*>(tag2HW);
    auto* hm = reinterpret_cast<StateTaggingLayout*>(tag2HM);
    if (hw->iStateToSetAs != 7 || hm->iStateToSetAs != 7 || !NodeNamed(hm->pDefaultGenerator, nullptr) ||
        !NodeNamed(hw->pDefaultGenerator, nullptr)) {
        logger::warn(
            "[Tree] {}: 2HW use=\"2HM\" — the iState generators are not as expected (iState {}/{}); axes move as "
            "before",
            graphName, hw->iStateToSetAs, hm->iStateToSetAs);
        return;
    }
    const std::string before = NodeFactory::NodeName(hw->pDefaultGenerator);
    if (hw->pDefaultGenerator != hm->pDefaultGenerator) {
        hw->pDefaultGenerator = hm->pDefaultGenerator;
        NodeFactory::AddRef(reinterpret_cast<RE::hkReferencedObject*>(hw->pDefaultGenerator));
    }
    std::string sneakNote = "sneak selector not found";
    if (sneak && NodeFactory::SameVTable(sneak, RE::VTABLE_hkbManualSelectorGenerator)) {
        auto* msg = reinterpret_cast<ManualSelectorLayout*>(sneak);
        auto& g = msg->generators;
        if (g._size == 13 && Readable(g._data, 13 * sizeof(void*)) &&
            NodeNamed(g._data[5], "Sneak2HM_DirectionBlend") &&
            (NodeNamed(g._data[6], "Sneak2HW_DirectionBlend") || g._data[6] == g._data[5])) {
            if (g._data[6] != g._data[5]) {
                g._data[6] = g._data[5];
                NodeFactory::AddRef(reinterpret_cast<RE::hkReferencedObject*>(g._data[6]));
            }
            sneakNote = "sneak uses Sneak2HM_DirectionBlend";
        } else
            sneakNote = "sneak selector not as expected, left as it was";
    }
    logger::info("[Tree] {}: 2HW use=\"2HM\" — 2HW locomotion {} -> {}; {}", graphName, before,
        NodeFactory::NodeName(hm->pDefaultGenerator), sneakNote);
}

}  // namespace

Summary Apply(RE::hkbBehaviorGraph* master, const RE::BSScrapArray<RE::hkbBehaviorGraph*>& graphs,
    RE::hkbCharacter* character, const RoomFn& room) {
    Summary summary;
    const auto& locomotion = Actions::Locomotion();
    if (locomotion.Empty()) return summary;
    const bool split = locomotion.walkSpeed > 0.0f || locomotion.runSpeed > 0.0f;
    GaitSplit::Prepare({locomotion.walkSpeed, locomotion.walkBlend}, {locomotion.runSpeed, locomotion.runBlend});
    // The blender names of every set the declaration covers; the Block sets name the same blenders as the others,
    // in BlockBehavior only.
    std::unordered_map<std::string, LadderSet> rows, blockRows;
    for (std::size_t s = 0; s < kLadderSetCount; ++s) {
        const auto set = static_cast<LadderSet>(s);
        if (!locomotion.Applies(set)) continue;
        for (std::size_t d = 0; d < LadderNames::kDirections.size(); ++d)
            (LadderInBlock(set) ? blockRows : rows)
                .emplace(Lower(LadderBlenderName(set, static_cast<LadderDirection>(d))), set);
    }

    std::vector<RE::hkbBehaviorGraph*> all;
    if (master) all.push_back(master);
    for (auto* g : graphs)
        if (g && g != master) all.push_back(g);
    std::unordered_set<RE::hkbNode*> directionDone;
    std::unordered_set<std::string> matched;
    bool treesDone = false;
    bool unarmedTree = false;  // the H2H tree was made (its files can play)
    // 1HM_Behavior's H2H_SprintPoseBehavior and 1HM_Readied_MSG (OwnLocomotion::FullBodyArms).
    RE::hkbNode* armPose = nullptr;
    RE::hkbNode* readied = nullptr;
    RE::hkbNode* readiedBlend = nullptr;  // H2H_1HM_Readied_Blend
    const bool anyOwn = locomotion.AnyOwnTree();
    std::vector<AnimData::ClipCopy> copies;
    std::vector<Child> buffer;
    for (auto* graph : all) {
        auto* root = graph->rootGenerator.get();
        if (!root) continue;
        const char* graphName = NodeFactory::NodeName(root);
        const bool block = _stricmp(graphName, kBlockGraph) == 0;
        const auto& graphRows = block ? blockRows : rows;
        if (graphRows.empty() && !locomotion.AnyTree()) continue;
        // The graph's direction blenders of a covered name that are speed ladders.
        std::unordered_set<RE::hkbNode*> blenders;
        int other = 0;  // of a covered name, but another ladder
        const auto note = [&](RE::hkbNode* node) {
            const char* name = NodeFactory::NodeName(node);
            if (!graphRows.contains(Lower(name)) || blenders.contains(node)) return;
            matched.insert(Lower(name));
            if (SpeedLadder(VanillaLadders::Find(graphName, name)))
                blenders.insert(node);
            else {
                ++other;
                logger::debug("[Locomotion] {} / {}: left vanilla — not a walk/run speed ladder", graphName, name);
            }
        };
        const bool startMagic = locomotion.starts[static_cast<std::size_t>(LadderSet::kMagic)].declared &&
                                _stricmp(graphName, "MagicBehavior") == 0;
        OwnLocomotion::Found tree;  // the nodes the weapons' trees hang from (<Tree>)
        RE::hkbNode* sneakSelector = nullptr;
        RE::hkbNode* blockSelector = nullptr;                   // BlockBehavior's Shd_Locomotion_MSG (use="own")
        std::array<RE::hkbNode*, kLadderSetCount> startTags{};  // <set>_iStateGen of the sets with <Start>
        RE::hkbNode* magic = nullptr;  // MagicBehavior's readied locomotion and who holds it (<Start>)
        std::vector<RE::hkbNode*> magicParents;
        std::unordered_set<RE::hkbNode*> seen;
        std::vector<RE::hkbNode*> stack{root};
        while (!stack.empty()) {
            auto* node = stack.back();
            stack.pop_back();
            if (!node || !seen.insert(node).second || seen.size() > 200000) continue;
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbBlenderGenerator)) note(node);
            if (block && anyOwn && _stricmp(NodeFactory::NodeName(node), "Shd_Locomotion_MSG") == 0)
                blockSelector = node;
            if (locomotion.AnyStart() && NodeFactory::SameVTable(node, RE::VTABLE_BSiStateTaggingGenerator))
                for (const auto set : kStartSets)
                    if (Lower(NodeFactory::NodeName(node)) == Lower(std::string(LadderSetName(set)) + "_iStateGen"))
                        startTags[static_cast<std::size_t>(set)] = node;
            if (locomotion.AnyTree() && !block) {
                const char* n = NodeFactory::NodeName(node);
                if (_stricmp(n, "2HW_iStateGen") == 0)
                    tree.tag2HW = node;
                else if (_stricmp(n, "2HM_iStateGen") == 0)
                    tree.tag2HM = node;
                else if (_stricmp(n, "1HM_iStateGen") == 0)
                    tree.tag1HM = node;
                else if (_stricmp(n, "Melee_Direction_Behavior") == 0)
                    tree.weapons = node;
                else if (_stricmp(n, "SneakWeap_DirectionMSG") == 0)
                    sneakSelector = node;
                else if (_stricmp(n, "Sneak2HW_DirectionBlend") == 0)
                    tree.sneak2HW = node;
                else if (_stricmp(n, "H2H_SprintPoseBehavior") == 0)
                    armPose = node;
                else if (_stricmp(n, "1HM_Readied_MSG") == 0)
                    readied = node;
                else if (_stricmp(n, "H2H_1HM_Readied_Blend") == 0)
                    readiedBlend = node;
            }
            // Behavior references lead into other graphs; those graphs are walked on their own.
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbBehaviorReferenceGenerator)) continue;
            const int count = NodeChildren::List(node, buffer);
            for (int i = count - 1; i >= 0; --i) stack.push_back(buffer[i].node);
            if (!startMagic) continue;
            for (int i = 0; i < count; ++i) {
                auto* child = buffer[i].node;
                if (!child || !NodeFactory::SameVTable(child, RE::VTABLE_BSCyclicBlendTransitionGenerator) ||
                    _stricmp(NodeFactory::NodeName(child), TreeCopy::kMagicCyclic) != 0)
                    continue;
                magic = child;
                if (magicParents.empty() || magicParents.back() != node) magicParents.push_back(node);
            }
        }
        // <Tree>: each weapon's own tree is made from its source kind's; its direction blenders hold their direction
        // like the ones the walk found.
        const auto take = [&](const OwnLocomotion::Built& built) {
            summary.nodes += built.nodes;
            for (auto* node : built.directionBlenders) note(node);
        };
        const auto fits = [&](std::size_t nodes) { return room(graph, nodes); };
        if (locomotion.AnyTree() && _stricmp(graphName, "Melee_Locomotion_Behavior") == 0) {
            for (std::size_t w = 0; w < kTreeKinds.size(); ++w) {
                const auto weapon = static_cast<TreeWeapon>(w);
                if (locomotion.Use(weapon) == TreeUse::kShared)
                    AxesAs2HM(graphName, tree.tag2HW, tree.tag2HM, sneakSelector);
                else if (locomotion.Use(weapon) == TreeUse::kOwn) {
                    const auto built = OwnLocomotion::Build(weapon, character, tree, copies, fits);
                    if (weapon == TreeWeapon::kH2H) unarmedTree = !built.directionBlenders.empty();
                    take(built);
                    startTags[static_cast<std::size_t>(TreeKindOf(weapon).set)] = built.tag;
                }
            }
            treesDone = true;
        }
        // <Start>: over the trees as they now are.
        std::unordered_set<RE::hkbNode*> startLadders;
        const auto begin = [&](const LocomotionStart::Built& built) {
            summary.nodes += built.nodes;
            startLadders.insert(built.ladders.begin(), built.ladders.end());
        };
        if (locomotion.AnyStart() && _stricmp(graphName, "Melee_Locomotion_Behavior") == 0)
            for (const auto set : kStartSets) {
                if (!locomotion.starts[static_cast<std::size_t>(set)].declared || set == LadderSet::kMagic) continue;
                auto* tag = startTags[static_cast<std::size_t>(set)];
                auto* cyclic =
                    tag ? reinterpret_cast<RE::hkbNode*>(reinterpret_cast<StateTaggingLayout*>(tag)->pDefaultGenerator)
                        : nullptr;
                std::vector<RE::hkbNode*> parents;
                if (tag) parents.push_back(tag);
                // Axes that move with the greatsword's tree (use="2HM") start with it too.
                if (set == LadderSet::k2HM && cyclic && tree.tag2HW && tree.tag2HW != tag &&
                    !TreeCopy::SlotsHolding(tree.tag2HW, cyclic).empty())
                    parents.push_back(tree.tag2HW);
                begin(LocomotionStart::Build(set, graph, character, cyclic, parents, copies, fits));
            }
        if (startMagic && magic)  // the first person's graph of that name has none
            begin(LocomotionStart::Build(LadderSet::kMagic, graph, character, magic, magicParents, copies, fits));
        if (block)
            for (std::size_t w = 0; w < kTreeKinds.size(); ++w)
                if (const auto weapon = static_cast<TreeWeapon>(w); locomotion.Use(weapon) == TreeUse::kOwn)
                    take(OwnLocomotion::BuildBlock(weapon, character, blockSelector, copies, fits));
        if (blenders.empty()) continue;
        summary.blenders += static_cast<int>(blenders.size());
        // The ladders read the held axis (LocomotionDrive::kLadderSpeedVariable): SpeedSampled, kept through a turn.
        int axes = 0;
        for (auto* node : blenders)
            if (LocomotionDrive::RebindLadderSpeed(graph, node)) {
                ++axes;
                LocomotionDrive::NoteLadderClips(node);
                if (split && GaitSplit::BindLadder(graph, node, startLadders.contains(node))) ++summary.gaits;
            }
        summary.ladders += axes;
        // The direction blends over these blenders read the held direction (LocomotionDrive::kDirectionVariable).
        // Every vanilla direction blend is unbound; the BSCyclicBlendTransitionGenerator above it passes its
        // fBlendParameter (bound to Direction) down, so that binding is the one to point elsewhere (11-15).
        int directions = 0;
        std::unordered_set<RE::hkbNode*> visited;
        std::vector<RE::hkbNode*> pending{root};
        while (!pending.empty()) {
            auto* node = pending.back();
            pending.pop_back();
            if (!node || !visited.insert(node).second || visited.size() > 200000) continue;
            auto* blend = NodeFactory::SameVTable(node, RE::VTABLE_BSCyclicBlendTransitionGenerator)
                              ? reinterpret_cast<RE::hkbNode*>(
                                    reinterpret_cast<RE::BSCyclicBlendTransitionGenerator*>(node)->generator)
                              : nullptr;
            if (blend && NodeFactory::SameVTable(blend, RE::VTABLE_hkbBlenderGenerator)) {
                const auto* b = reinterpret_cast<const BlenderGeneratorLayout*>(blend);
                bool parent = false;
                for (int i = 0; i < b->children._size && !parent; ++i)
                    parent = b->children._data[i] &&
                             blenders.contains(reinterpret_cast<RE::hkbNode*>(b->children._data[i]->generator));
                if (parent && directionDone.insert(node).second && LocomotionDrive::RebindDirection(graph, node))
                    ++directions;
            }
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbBehaviorReferenceGenerator)) continue;
            const int count = NodeChildren::List(node, buffer);
            for (int i = count - 1; i >= 0; --i) pending.push_back(buffer[i].node);
        }
        summary.directions += directions;
        logger::info("[Locomotion] {}: {} direction blenders ({} of a covered name are other ladders, {} read the "
                     "held axis), {} direction blends hold their direction",
            graphName, blenders.size(), other, axes, directions);
    }
    int missing = 0;
    for (const auto* table : {&rows, &blockRows})
        for (const auto& [name, set] : *table)
            if (!matched.contains(name)) {
                ++missing;
                logger::debug(
                    "[Locomotion] {} ({}): no graph of the character has this blender", name, LadderSetName(set));
            }
    if (locomotion.AnyTree() && !treesDone)
        logger::warn("[Tree] <Tree> is declared, but this project has no Melee_Locomotion_Behavior graph");
    // Unarmed's own tree shows on the whole body: after the loop, as 1HM_Behavior may come before the locomotion graph.
    if (unarmedTree) OwnLocomotion::FullBodyArms(armPose, readied, readiedBlend);
    if (!copies.empty()) AnimData::QueueCopies(std::move(copies));
    logger::info(
        "[Locomotion] {} direction blenders ({} read the held axis, {} their gaits'), {} direction blends hold "
        "their direction; own trees {} nodes; {} covered blender names not in this project",
        summary.blenders, summary.ladders, summary.gaits, summary.directions, summary.nodes, missing);
    return summary;
}

}  // namespace AnimationInjector::LocomotionGraph
