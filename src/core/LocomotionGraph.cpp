#include "core/LocomotionGraph.h"
#include "core/LocomotionDrive.h"
#include "core/LocomotionToggle.h"
#include "core/AnimDataRegistry.h"
#include "core/BlenderLayout.h"
#include "core/NodeFactory.h"
#include "core/OwnLocomotion.h"
#include "core/VanillaLadders.h"
#include "runtime/ActionRegistry.h"
#include "Settings.h"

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

struct RawArr {
    void* data;
    std::int32_t size;
    std::int32_t capFlags;
};
struct Child {
    RE::hkbNode* node;
    void* info;
};
// The node's children as the engine lists them (hkbNode virtuals 8 and 9), as GraphInjector's ListChildren.
int ListChildren(RE::hkbNode* node, std::vector<Child>& buffer) {
    using GetMaxFn = int (*)(RE::hkbNode*, int);
    using GetChildrenFn = void (*)(RE::hkbNode*, int, RawArr*);
    auto** vt = *reinterpret_cast<void***>(node);
    const int max = reinterpret_cast<GetMaxFn>(vt[8])(node, 0);
    if (max <= 0 || max > 4096) return 0;
    buffer.assign(static_cast<std::size_t>(max), Child{});
    RawArr arr{
        buffer.data(), 0, static_cast<std::int32_t>(static_cast<std::uint32_t>(max) | NodeFactory::kDontDealloc)};
    struct ChildrenOut {
        RawArr* arr;
        std::int32_t n;
        std::int32_t pad;
    } out{&arr, 0, 0};
    reinterpret_cast<GetChildrenFn>(vt[9])(node, 0, reinterpret_cast<RawArr*>(&out));
    return std::clamp(arr.size, 0, max);
}

std::string Lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

std::atomic_bool g_enabled{true};
std::atomic_bool g_any{false};  // a project was patched (Toggle has something to switch)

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

void Notify(const char* text) {
    using func_t = void(const char*, const char*, bool);
    static REL::Relocation<func_t> func{RELOCATION_ID(52050, 52933)};
    func(text, nullptr, true);
}

// <Tree weapon="2HW" use="2HM">: two-handed axes and hammers move with the greatsword's locomotion, as the 2HW Move
// Fix behavior patch did (1hm_locomotion #0839 2HW_iStateGen.pDefaultGenerator -> 2HM's, #0304
// SneakWeap_DirectionMSG.generators[6] -> [5]). Every node and value is checked first (names, iState 7, 13 sneak
// generators in the vanilla order); anything else leaves the graph as it was. Each place gets a switch to vanilla's
// node (OwnLocomotion::Switch), as the own trees' places do, so Toggle turns it back to vanilla too (review R6, 11-20).
void AxesAs2HM(const char* graphName, RE::hkbBehaviorGraph* graph, const std::function<bool(std::size_t)>& room,
    RE::hkbNode* tag2HW, RE::hkbNode* tag2HM, RE::hkbNode* sneak) {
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
        auto* shared = OwnLocomotion::Switch(graph, reinterpret_cast<RE::hkbNode*>(hm->pDefaultGenerator),
            reinterpret_cast<RE::hkbNode*>(hw->pDefaultGenerator), "AI_Switch_2HWShared", room);
        hw->pDefaultGenerator = reinterpret_cast<RE::hkbGenerator*>(shared);
        NodeFactory::AddRef(reinterpret_cast<RE::hkReferencedObject*>(shared));
    }
    std::string sneakNote = "sneak selector not found";
    if (sneak && NodeFactory::SameVTable(sneak, RE::VTABLE_hkbManualSelectorGenerator)) {
        auto* msg = reinterpret_cast<ManualSelectorLayout*>(sneak);
        auto& g = msg->generators;
        if (g._size == 13 && Readable(g._data, 13 * sizeof(void*)) &&
            NodeNamed(g._data[5], "Sneak2HM_DirectionBlend") &&
            (NodeNamed(g._data[6], "Sneak2HW_DirectionBlend") || g._data[6] == g._data[5])) {
            if (g._data[6] != g._data[5]) {
                auto* shared = OwnLocomotion::Switch(graph, reinterpret_cast<RE::hkbNode*>(g._data[5]),
                    reinterpret_cast<RE::hkbNode*>(g._data[6]), "AI_Switch_Sneak2HWShared", room);
                g._data[6] = reinterpret_cast<RE::hkbGenerator*>(shared);
                NodeFactory::AddRef(reinterpret_cast<RE::hkReferencedObject*>(shared));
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
    RE::hkbNode* readiedBlend = nullptr;       // H2H_1HM_Readied_Blend
    RE::hkbBehaviorGraph* armGraph = nullptr;  // the graph they are in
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
        OwnLocomotion::Found tree;  // the nodes the weapons' trees hang from (<Tree>)
        RE::hkbNode* sneakSelector = nullptr;
        RE::hkbNode* blockSelector = nullptr;  // BlockBehavior's Shd_Locomotion_MSG (use="own")
        std::unordered_set<RE::hkbNode*> seen;
        std::vector<RE::hkbNode*> stack{root};
        while (!stack.empty()) {
            auto* node = stack.back();
            stack.pop_back();
            if (!node || !seen.insert(node).second || seen.size() > 200000) continue;
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbBlenderGenerator)) note(node);
            if (block && anyOwn && _stricmp(NodeFactory::NodeName(node), "Shd_Locomotion_MSG") == 0)
                blockSelector = node;
            // A vanilla selector bound to an int variable: what the own trees' switches are copied from.
            if (locomotion.AnyTree() && NodeFactory::SameVTable(node, RE::VTABLE_hkbManualSelectorGenerator))
                LocomotionDrive::NoteSwitchSample(graph, node);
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
                else if (_stricmp(n, "H2H_SprintPoseBehavior") == 0) {
                    armPose = node;
                    armGraph = graph;
                } else if (_stricmp(n, "1HM_Readied_MSG") == 0)
                    readied = node;
                else if (_stricmp(n, "H2H_1HM_Readied_Blend") == 0)
                    readiedBlend = node;
            }
            // Behavior references lead into other graphs; those graphs are walked on their own.
            if (NodeFactory::SameVTable(node, RE::VTABLE_hkbBehaviorReferenceGenerator)) continue;
            const int count = ListChildren(node, buffer);
            for (int i = count - 1; i >= 0; --i) stack.push_back(buffer[i].node);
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
                    AxesAs2HM(graphName, graph, fits, tree.tag2HW, tree.tag2HM, sneakSelector);
                else if (locomotion.Use(weapon) == TreeUse::kOwn) {
                    const auto built = OwnLocomotion::Build(weapon, graph, character, tree, copies, fits);
                    if (weapon == TreeWeapon::kH2H) unarmedTree = !built.directionBlenders.empty();
                    take(built);
                }
            }
            treesDone = true;
        }
        if (block)
            for (std::size_t w = 0; w < kTreeKinds.size(); ++w)
                if (const auto weapon = static_cast<TreeWeapon>(w); locomotion.Use(weapon) == TreeUse::kOwn)
                    take(OwnLocomotion::BuildBlock(weapon, graph, character, blockSelector, copies, fits));
        if (blenders.empty()) continue;
        summary.blenders += static_cast<int>(blenders.size());
        // The ladders read the held axis (LocomotionDrive::kLadderSpeedVariable): SpeedSampled, kept through a turn.
        int axes = 0;
        for (auto* node : blenders)
            if (LocomotionDrive::RebindLadderSpeed(graph, node)) {
                ++axes;
                LocomotionDrive::NoteLadderClips(node);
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
            const int count = ListChildren(node, buffer);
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
    if (unarmedTree)
        OwnLocomotion::FullBodyArms(
            armGraph, armPose, readied, readiedBlend, [&](std::size_t nodes) { return room(armGraph, nodes); });
    if (!copies.empty()) AnimData::QueueCopies(std::move(copies));
    g_any.store(true);
    logger::info("[Locomotion] {} direction blenders ({} read the held axis), {} direction blends hold their "
                 "direction; own trees {} nodes; {} covered blender names not in this project",
        summary.blenders, summary.ladders, summary.directions, summary.nodes, missing);
    return summary;
}

bool Enabled() { return g_enabled.load(); }

void Toggle() {
    if (!g_any.load()) {
        Notify("Animation Injector: no <Locomotion> is loaded");
        return;
    }
    const bool on = !g_enabled.load();
    g_enabled.store(on);
    LocomotionDrive::SetEnabled(on);
    logger::info("[Locomotion] {}", on ? "on" : "off (vanilla)");
    Notify(on ? "Animation Injector: locomotion ON" : "Animation Injector: locomotion OFF (vanilla)");
}

}  // namespace AnimationInjector::LocomotionGraph

namespace AnimationInjector::LocomotionToggle {
void OnKeyDown(std::uint32_t code) {
    const auto key = FrameworkSettings::Get().ladderToggleKey;
    if (key && code == static_cast<std::uint32_t>(key)) LocomotionGraph::Toggle();
}
}  // namespace AnimationInjector::LocomotionToggle
