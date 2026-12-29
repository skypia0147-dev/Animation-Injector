#include "core/SheathSync.h"
#include "core/CallSite.h"
#include "core/ClipHooks.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "core/PoseTrackBones.h"
#include "runtime/PairedRig.h"
#include "runtime/SheathSpec.h"

#include <atomic>
#include <hde64.h>
#include <mutex>

namespace AnimationInjector::SheathSync {
namespace {
using SheathSpec::Rigid;
using Bones = RE::BSTArray<RE::BShkbAnimationGraph::BoneNodeEntry>;
using Tree = RE::BSFlattenedBoneTree;
constexpr std::size_t kMaxDepth = 64;

// ---- one clip's window on one graph

struct Sync {
    const RE::hkbClipGenerator* clip = nullptr;  // identity; null once it ended
    const Bones* bones = nullptr;                // the graph's node list, identity
    RE::FormID actor = 0;
    SheathSpec::Window window;
    int weapon = -1, sheath = -1;               // bone indices
    std::vector<int> weaponChain, sheathChain;  // below their common parent, that parent's child first
    int base = -1;                              // that parent
    RE::BSFixedString baseName;
    Rigid clipWeapon;    // the weapon in that parent's space, from the clip
    Rigid relation;      // the scabbard in the weapon's space, from the clip
    bool ready = false;  // relation was read
    float time = 0.0f;   // the clip's
    float way = 0.0f;    // SheathSpec::Step
    Rigid held;          // the last local place taken from the weapon: what the way back is from
    // The actor's own place for the scabbard: what the engine writes each frame, or, when nothing writes the node,
    // what it held before us.
    RE::NiTransform own, written;
    bool wrote = false;
    std::uint64_t touched = 0;
    // For the debug log's one line a clip: what the world transforms showed of the last frame's relation.
    bool judge = false;
    Rigid judged;
    std::uint32_t writes = 0;
    float worst = 0.0f, worstTurn = 0.0f, ownGap = 0.0f;
    bool elsewhere = false;  // the scabbard hangs at another node than the annotation's
};
std::mutex g_lock;
std::vector<Sync> g_syncs;
std::atomic<int> g_count{0};
std::array<RE::BSFixedString, SheathSpec::kBones.size()> g_names;
RE::BSFixedString g_weaponName;

void Publish() { g_count.store(static_cast<int>(g_syncs.size()), std::memory_order_release); }

const Bones* BonesOf(const RE::hkbContext& context) {
    if (!context.character) return nullptr;
    const auto* graph = reinterpret_cast<const RE::BShkbAnimationGraph*>(
        reinterpret_cast<const std::byte*>(context.character) - offsetof(RE::BShkbAnimationGraph, characterInstance));
    return std::addressof(graph->boneNodes);
}
// A wrong annotation: told once, not at every play of its clip.
void ReportOnce(const char* text) {
    static std::vector<std::string> reported;
    constexpr std::size_t kLimit = 32;
    std::scoped_lock guard(g_lock);
    if (reported.size() >= kLimit || std::find(reported.begin(), reported.end(), text) != reported.end()) return;
    reported.emplace_back(text);
    logger::warn("[SheathSync] '{}' is not AI.SheathSyncOn|bone|node|blend or AI.SheathSyncOff|blend (XML_GUIDE, AI "
                 "commands)",
        text);
}
bool FirstPerson(const RE::hkbContext& context) {
    const auto* setup = context.character->setup.get();
    const auto* data = setup ? setup->data.get() : nullptr;
    const auto* strings = data ? data->stringData.get() : nullptr;
    const char* name = strings ? strings->name.c_str() : nullptr;
    return PairedRig::Equal(name ? name : "", "FirstPerson");
}

// ---- transforms

Rigid From(const RE::NiTransform& t) {
    const RE::NiQuaternion q(t.rotate);
    return {{t.translate.x, t.translate.y, t.translate.z}, SheathSpec::Unit({q.x, q.y, q.z, q.w}), t.scale};
}
void To(const Rigid& r, RE::NiTransform& out) {
    out.translate = {r.t[0], r.t[1], r.t[2]};
    RE::NiQuaternion(r.q[3], r.q[0], r.q[1], r.q[2]).ToRotation(out.rotate);
    out.scale = r.s;
}
bool SamePlace(const RE::NiTransform& a, const RE::NiTransform& b) {
    return std::memcmp(&a, &b, sizeof(RE::NiTransform)) == 0;
}

// The bones of a chain, multiplied, from the clip's own pose.
bool ReadChain(const PoseTrackReader::Output& output, const std::vector<int>& chain, Rigid& out) {
    out = {};
    for (const int bone : chain) {
        const auto r = PoseTrackReader::Read(output, PoseTrackBones::kPoseTrack, bone);
        if (r.error) return false;
        const auto& v = r.qs;
        out = SheathSpec::Compose(
            out, {{v[0], v[1], v[2]}, SheathSpec::Unit({v[4], v[5], v[6], v[7]}), v[8] > 0.0f ? v[8] : 1.0f});
    }
    return true;
}

// ---- the scene: the weapon's and the scabbard's nodes, plain nodes or entries of a flattened tree (NPCs)

struct Scene {
    RE::NiTransform* sheath = nullptr;             // its local
    Rigid weapon, parent;                          // in their common parent's space
    std::optional<Rigid> posed;                    // the weapon in Sync::base's space
    const RE::NiTransform* weaponWorld = nullptr;  // as of the last frame drawn
    const RE::NiTransform* sheathWorld = nullptr;
    const char* holder = "";  // the node "MOV <style>" the scabbard hangs under (SheathSpec::HangsAt)
};

// An entry of the engine's list: a node of its own, or (index >= 0) an entry of the flattened tree its node is, which
// has a node of its own or only transforms. A skeleton can mix them: the player's hand bones are nodes, the scabbard
// bones entries of the tree at "NPC Root [Root]" (12-25; taking the listed node itself moved the whole body).
Tree* TreeOf(const RE::BShkbAnimationGraph::BoneNodeEntry& entry) {
    return static_cast<std::int32_t>(entry.unk08) >= 0 ? netimmerse_cast<Tree*>(entry.node) : nullptr;
}
int IndexIn(Tree& tree, const RE::BShkbAnimationGraph::BoneNodeEntry& entry, const RE::BSFixedString& name) {
    auto& data = tree.GetRuntimeData();
    int index = TreeOf(entry) == &tree ? static_cast<std::int32_t>(entry.unk08) : -1;
    if (index < 0)
        if (const auto it = data.boneMap.find(name); it != data.boneMap.end()) index = it->second;
    return data.boneEntries && index >= 0 && index < static_cast<int>(data.numBones) ? index : -1;
}
RE::NiAVObject* NodeOf(const RE::BShkbAnimationGraph::BoneNodeEntry& entry) {
    if (static_cast<std::int32_t>(entry.unk08) < 0) return entry.node;
    auto* tree = TreeOf(entry);
    if (!tree) return nullptr;
    auto& data = tree->GetRuntimeData();
    return data.boneEntries && entry.unk08 < data.numBones ? data.boneEntries[entry.unk08].node : nullptr;
}
// Whatever the list says, only a node with the bone's own name is moved.
bool Named(const RE::NiAVObject* node, const RE::BSFixedString& name) { return node && node->name == name; }

bool IsHolder(const RE::BSFixedString& name) {
    return name.c_str() && std::string_view(name.c_str()).starts_with(SheathSpec::kHolder);
}

bool FindInNodes(const Bones& bones, const Sync& s, Scene& out) {
    auto* weapon = NodeOf(bones[s.weapon]);
    if (!Named(weapon, g_weaponName)) return false;
    RE::NiAVObject* sheath = NodeOf(bones[s.sheath]);
    if (!bones[s.sheath].node) {
        // Cut from the animation (Immersive Equipment Displays): by name, in this actor's own model only.
        RE::NiNode* root = weapon->parent;
        for (std::size_t i = 0; root && !root->AsFadeNode() && i < kMaxDepth; ++i) root = root->parent;
        if (!root || !root->AsFadeNode()) return false;
        sheath = root->GetObjectByName(g_names[s.window.bone]);
    }
    if (!Named(sheath, g_names[s.window.bone])) return false;
    if (!sheath->parent) return false;
    std::array<const RE::NiNode*, kMaxDepth> above;
    std::size_t depth = 0;
    for (const RE::NiNode* n = sheath->parent; n && depth < above.size(); n = n->parent) above[depth++] = n;
    out.weapon = From(weapon->local);
    auto up = out.weapon;
    std::size_t climbed = 0;
    for (const RE::NiNode* n = weapon->parent; n && climbed < kMaxDepth; n = n->parent, ++climbed) {
        if (n->name == s.baseName) {
            out.posed = up;
            break;
        }
        up = SheathSpec::Compose(From(n->local), up);
    }
    std::size_t common = depth;
    std::size_t steps = 0;
    for (const RE::NiNode* n = weapon->parent; n && steps < kMaxDepth; n = n->parent, ++steps) {
        common = std::find(above.begin(), above.begin() + depth, n) - above.begin();
        if (common < depth) break;
        out.weapon = SheathSpec::Compose(From(n->local), out.weapon);
    }
    if (common >= depth) return false;
    out.parent = {};
    for (std::size_t i = common; i-- > 0;) out.parent = SheathSpec::Compose(out.parent, From(above[i]->local));
    out.sheath = &sheath->local;
    out.weaponWorld = &weapon->world;
    out.sheathWorld = &sheath->world;
    for (std::size_t i = 0; i < common; ++i)
        if (IsHolder(above[i]->name)) {
            out.holder = above[i]->name.c_str();
            break;
        }
    return true;
}
bool FindInTree(const Bones& bones, const Sync& s, Scene& out) {
    auto* tree = TreeOf(bones[s.weapon]);
    if (!tree) tree = TreeOf(bones[s.sheath]);
    if (!tree) return false;
    const int weapon = IndexIn(*tree, bones[s.weapon], g_weaponName);
    const int sheath = IndexIn(*tree, bones[s.sheath], g_names[s.window.bone]);
    if (weapon < 0 || sheath < 0) return false;
    auto& data = tree->GetRuntimeData();
    if (data.boneEntries[weapon].nodeName != g_weaponName ||
        data.boneEntries[sheath].nodeName != g_names[s.window.bone])
        return false;
    const auto count = static_cast<int>(data.numBones);
    const auto local = [&](int i) -> RE::NiTransform& {
        auto& e = data.boneEntries[i];
        return e.node ? e.node->local : e.local;
    };
    const auto world = [&](int i) -> const RE::NiTransform& {
        const auto& e = data.boneEntries[i];
        return e.node ? e.node->world : e.world;
    };
    const auto parentOf = [&](int i) {
        const int p = data.boneEntries[i].parentIndex;
        return p < count ? p : -1;
    };
    std::array<int, kMaxDepth> above;
    std::size_t depth = 0;
    for (int i = parentOf(sheath); i >= 0 && depth < above.size(); i = parentOf(i)) above[depth++] = i;
    out.weapon = From(local(weapon));
    auto up = out.weapon;
    std::size_t climbed = 0;
    for (int i = parentOf(weapon); i >= 0 && climbed < kMaxDepth; i = parentOf(i), ++climbed) {
        if (data.boneEntries[i].nodeName == s.baseName) {
            out.posed = up;
            break;
        }
        up = SheathSpec::Compose(From(local(i)), up);
    }
    std::size_t common = depth, steps = 0;
    for (int i = parentOf(weapon); i >= 0 && steps < kMaxDepth; i = parentOf(i), ++steps) {
        common = std::find(above.begin(), above.begin() + depth, i) - above.begin();
        if (common < depth) break;
        out.weapon = SheathSpec::Compose(From(local(i)), out.weapon);
    }
    if (common >= depth) return false;
    out.parent = {};
    for (std::size_t i = common; i-- > 0;) out.parent = SheathSpec::Compose(out.parent, From(local(above[i])));
    out.sheath = &local(sheath);
    out.weaponWorld = &world(weapon);
    out.sheathWorld = &world(sheath);
    for (std::size_t i = 0; i < common; ++i)
        if (const auto& name = data.boneEntries[above[i]].nodeName; IsHolder(name)) {
            out.holder = name.c_str();
            break;
        }
    return true;
}
bool Find(const Bones& bones, const Sync& s, Scene& out) {
    const auto size = static_cast<int>(bones.size());
    if (s.weapon < 0 || s.weapon >= size || s.sheath < 0 || s.sheath >= size || !bones[s.weapon].node) return false;
    return FindInNodes(bones, s, out) || FindInTree(bones, s, out);
}

void Report(const Sync& s) {
    logger::debug("[SheathSync] {:08X} {} done: written={}, weapon to scabbard drawn against the clip: worst {:.3f} "
                  "units {:.2f} deg, the actor's own place was up to {:.2f} units off",
        s.actor, SheathSpec::kBones[s.window.bone], s.writes, s.worst, s.worstTurn, s.ownGap);
}

// Before the copy: what the last frame showed. The weapon's world scale takes the relation to game units.
void Judge(Sync& s, const Scene& scene) {
    if (!s.judge) return;
    s.judge = false;
    const auto weapon = From(*scene.weaponWorld), sheath = From(*scene.sheathWorld);
    const auto shown = SheathSpec::Compose(SheathSpec::Inverse(weapon), sheath);
    const float off = SheathSpec::Distance(shown.t, s.judged.t), turn = SheathSpec::Degrees(shown.q, s.judged.q);
    s.worst = std::max(s.worst, off);
    s.worstTurn = std::max(s.worstTurn, turn);
}
// After the copy. False: over, forget it.
bool Write(Sync& s, Scene& scene) {
    // Not what we wrote: the engine (or another plugin) gave the node its value again.
    if (!s.wrote || !SamePlace(*scene.sheath, s.written)) s.own = *scene.sheath;
    const bool hangs = SheathSpec::HangsAt(scene.holder, SheathSpec::kBones[s.window.bone], s.window.node);
    if (!hangs && !s.elsewhere)
        logger::debug("[SheathSync] {:08X} {} hangs at '{}', not '{}': left there", s.actor,
            SheathSpec::kBones[s.window.bone], scene.holder, s.window.node);
    s.elsewhere = !hangs;
    // Followed only while the hand has this clip's pose; else the scabbard goes home from the last place it had on the
    // body (12-25: following the hand through a blend threw it in front of the body).
    const auto target = SheathSpec::Compose(scene.weapon, s.relation);
    const float away = s.ready && scene.posed ? SheathSpec::Distance(scene.posed->t, s.clipWeapon.t) : 0.0f;
    const bool follow =
        hangs && s.clip && s.ready && SheathSpec::Open(s.window, s.time) && away <= SheathSpec::kPoseReach;
    s.way = SheathSpec::Step(s.way, follow, s.window, RE::GetSecondsSinceLastFrame());
    if (follow) s.held = SheathSpec::Compose(SheathSpec::Inverse(scene.parent), target);
    const float weight = SheathSpec::Smooth(s.way);
    if (follow && weight >= 1.0f && spdlog::should_log(spdlog::level::debug)) {
        const auto own = SheathSpec::Compose(scene.parent, From(s.own));
        s.ownGap = std::max(s.ownGap, SheathSpec::Distance(own.t, target.t));
        s.judge = true;
        s.judged = s.relation;
    }
    if (weight <= 0.0f) {
        if (s.wrote) *scene.sheath = s.own;
        s.wrote = false;
        return s.clip != nullptr;
    }
    To(SheathSpec::Blend(From(s.own), s.held, weight), s.written);
    s.written.scale = s.own.scale;
    *scene.sheath = s.written;
    s.wrote = true;
    ++s.writes;
    return true;
}

// ---- hooks

struct ClipGenerate {
    static void thunk(RE::hkbClipGenerator* clip, const RE::hkbContext& context,
        const PoseTrackReader::Output** children, PoseTrackReader::Output& output, float offset) {
        func(clip, context, children, output, offset);
        if (g_count.load(std::memory_order_acquire) == 0) return;
        std::scoped_lock guard(g_lock);
        for (auto& s : g_syncs) {
            if (s.clip != clip) continue;
            Rigid weapon, sheath;
            if (!ReadChain(output, s.weaponChain, weapon) || !ReadChain(output, s.sheathChain, sheath)) return;
            s.relation = SheathSpec::Compose(SheathSpec::Inverse(weapon), sheath);
            s.clipWeapon = weapon;
            s.time = clip->localTime;
            s.ready = true;
            return;
        }
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

// The engine's copy of a pose to a graph's nodes: every call of it, each with what it called before us.
constexpr std::size_t kCallers = 5;
template<std::size_t N>
struct PoseCopy {
    static void thunk(const RE::hkQsTransform* pose, Bones* bones, int count) {
        if (!bones || g_count.load(std::memory_order_acquire) == 0) return original(pose, bones, count);
        {
            std::scoped_lock guard(g_lock);
            for (auto& s : g_syncs)
                if (Scene scene; s.bones == bones && s.judge && Find(*bones, s, scene)) Judge(s, scene);
        }
        original(pose, bones, count);
        std::scoped_lock guard(g_lock);
        std::erase_if(g_syncs, [&](Sync& s) {
            if (s.bones != bones) return false;
            Scene scene;
            if (!Find(*bones, s, scene)) return s.clip == nullptr;
            s.touched = ::GetTickCount64();
            if (Write(s, scene)) return false;
            Report(s);
            return true;
        });
        Publish();
    }
    static inline REL::Relocation<decltype(thunk)> original;
};

template<std::size_t... N>
void WriteCalls(const std::vector<CallSite::Site>& sites, std::index_sequence<N...>) {
    const auto one = [&]<std::size_t I>() {
        if (I >= sites.size()) return;
        HookWrite::Call(sites[I].address, PoseCopy<I>::thunk, PoseCopy<I>::original);
        HookWatch::Note(fmt::format("SheathSync pose copy {}", I), sites[I].address, 5);
    };
    (one.template operator()<N>(), ...);
}
// Calls to a_target from a_function to the next function the Address Library names.
void CallsBetween(
    std::uintptr_t function, std::uintptr_t end, std::uintptr_t target, std::vector<std::uintptr_t>& out) {
    if (end <= function || end - function > 0x1000) return;
    for (auto at = function; at < end;) {
        hde64s ins{};
        const auto length = hde64_disasm(reinterpret_cast<const void*>(at), &ins);
        if (!length || (ins.flags & F_ERROR)) return;
        if (length == 5 && ins.opcode == 0xE8 && at + length + static_cast<std::int32_t>(ins.imm.imm32) == target)
            out.push_back(at);
        at += length;
    }
}
}  // namespace

void Install() {
    for (std::size_t i = 0; i < g_names.size(); ++i) g_names[i] = SheathSpec::kBones[i];
    g_weaponName = "WEAPON";  // names ignore case
    REL::Relocation<std::uintptr_t> clip{RE::VTABLE_hkbClipGenerator[0]};
    HookWrite::Slot(clip, 0x17, ClipGenerate::thunk, ClipGenerate::func);
    HookWatch::NoteSlot("SheathSync ClipGenerate", clip, 0x17);
    // The copy (a dense pose, a graph's node list, a count) and the functions that call it, one call each. AE: the
    // calls' places (docs/페어-본포즈-복사경로-0.12.33.md), so a call PairRootRuntime or another plugin hooked first is
    // chained to. SE: the same functions by their order and sizes (62621..62631 = 63562..63572), the calls found by
    // what they call; not seen running.
    const REL::Relocation<std::uintptr_t> copy{REL::RelocationID(62933, 63856)};
    constexpr std::array<CallSite::Place, kCallers> places{{{0, 63563, -1, 0x285}, {0, 63566, -1, 0x71},
        {0, 63568, -1, 0x382}, {0, 63572, -1, 0x2F}, {0, 63589, -1, 0xC1}}};
    const auto search = [&]() {
        std::vector<std::uintptr_t> found;
        if (!REL::Module::IsSE()) return found;
        for (const std::uint64_t id : {62622, 62625, 62627, 62631, 62644})
            CallsBetween(REL::Relocation<std::uintptr_t>{REL::ID(id)}.address(),
                REL::Relocation<std::uintptr_t>{REL::ID(id + 1)}.address(), copy.address(), found);
        return found;
    };
    const auto sites = CallSite::Locate(places, copy.address(), search, "SheathSync pose copy");
    if (sites.empty() || sites.size() > kCallers) {
        logger::warn("[SheathSync] off: {} calls of the pose copy found", sites.size());
        return;
    }
    WriteCalls(sites, std::make_index_sequence<kCallers>{});
}

void OnClipActivated(
    const RE::hkbClipGenerator* clip, const RE::hkbContext& context, const RE::hkaAnimation* animation) {
    OnClipDeactivated(clip);
    if (!animation || !context.character) return;
    SheathSpec::Window window;
    for (const auto& track : animation->annotationTracks)
        for (const auto& note : track.annotations) {
            const char* text = note.text.c_str();
            if (!text || _strnicmp(text, "AI.SheathSync", 13) != 0) continue;
            if (const auto command = SheathSpec::Parse(text + 3))
                SheathSpec::Add(window, *command, note.time);
            else
                ReportOnce(text);
        }
    if (window.bone < 0 || FirstPerson(context)) return;
    const auto* bones = BonesOf(context);
    const auto* actor = ClipHooks::ActorForContext(context);
    const auto* setup = context.character->setup.get();
    const auto* skeleton = setup ? setup->animationSkeleton.get() : nullptr;
    if (!bones || !actor || !skeleton || skeleton->bones._size <= 0 || skeleton->bones._size > 1024) return;
    Sync s;
    s.clip = clip;
    s.bones = bones;
    s.actor = actor->GetFormID();
    s.window = std::move(window);
    s.touched = ::GetTickCount64();
    s.weaponChain = PoseTrackBones::Chain(skeleton, SheathSpec::kWeaponBone, s.weapon);
    s.sheathChain = PoseTrackBones::Chain(skeleton, SheathSpec::kBones[s.window.bone], s.sheath);
    if (s.weaponChain.empty() || s.sheathChain.empty()) return;
    std::size_t shared = 0;
    while (shared < s.weaponChain.size() && shared < s.sheathChain.size() &&
           s.weaponChain[shared] == s.sheathChain[shared])
        ++shared;
    if (shared == 0) return;
    s.base = s.weaponChain[shared - 1];
    s.baseName = skeleton->bones[s.base].name.c_str();
    s.weaponChain.erase(s.weaponChain.begin(), s.weaponChain.begin() + shared);
    s.sheathChain.erase(s.sheathChain.begin(), s.sheathChain.begin() + shared);
    logger::debug("[SheathSync] {:08X} {} at '{}': on {:.3f} over {:.2f}, off {:.3f} over {:.2f}, node {}", s.actor,
        SheathSpec::kBones[s.window.bone], s.window.node, s.window.on, s.window.in, s.window.off, s.window.out,
        static_cast<std::size_t>(s.sheath) < bones->size() && (*bones)[s.sheath].node ? "animated" : "cut");
    std::scoped_lock guard(g_lock);
    const auto now = ::GetTickCount64();
    // An earlier window on this graph still on its way back: this one takes over what the actor's own place is.
    std::erase_if(g_syncs, [&](const Sync& old) {
        if (old.bones != bones) return !old.clip && now - old.touched > 10000;  // a graph that is gone
        if (old.sheath == s.sheath && old.wrote) {
            s.own = old.own;
            s.written = old.written;
            s.wrote = true;
            s.way = old.way;
            s.held = old.held;
        }
        return true;
    });
    g_syncs.push_back(std::move(s));
    Publish();
}
void OnClipDeactivated(const RE::hkbClipGenerator* clip) {
    if (g_count.load(std::memory_order_acquire) == 0) return;
    std::scoped_lock guard(g_lock);
    for (auto& s : g_syncs) {
        if (s.clip != clip) continue;
        s.clip = nullptr;
    }
}
void ResetOnLoad() {
    std::scoped_lock guard(g_lock);
    g_syncs.clear();
    Publish();
}
}  // namespace AnimationInjector::SheathSync
