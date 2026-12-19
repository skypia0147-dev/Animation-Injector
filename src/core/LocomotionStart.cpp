#include "core/LocomotionStart.h"
#include "core/AnimationLimit.h"
#include "core/ClipHooks.h"
#include "core/LocomotionDrive.h"
#include "core/NodeFactory.h"
#include "core/TreeCopy.h"
#include "core/VanillaLadders.h"
#include "runtime/ActionRegistry.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace AnimationInjector::LocomotionStart {
namespace {
using namespace TreeCopy;
using GaitSplit::Kind;
using GaitSplit::kKinds;
using GaitSplit::kRun;
using GaitSplit::kWalk;
using Phase = StartShare::Phase;

constexpr const char* kTree = "Melee_Locomotion_Behavior";
constexpr std::array<const char*, kKinds> kAnnotations{kWalkAnnotation, kRunAnnotation};
constexpr std::array<const char*, kKinds> kSplits{GaitSplit::kWalkAnnotation, GaitSplit::kRunAnnotation};
constexpr std::array<const char*, kKinds> kGaits{"Walk", "Run"};

// "2HM_" of a set.
std::string Prefix(LadderSet set) {
    return std::string(LadderNames::kSets[static_cast<std::size_t>(set)].second) + "_";
}

// ...\2HM_WalkLeft.hkx -> ...\2HM_WalkStartLeft.hkx; empty when the file is not the gait's.
std::string StartOf(std::string path, Kind kind) {
    const std::string gait = kGaits[kind];
    const auto slash = path.find_last_of("\\/");
    const auto at = path.find(gait, slash == std::string::npos ? 0 : slash + 1);
    if (at == std::string::npos) return {};
    path.insert(at + gait.size(), "Start");
    return path;
}

// The start file a set plays for the ladder `blender`: its own and, for a set with an own tree, the source kind's.
struct Choice {
    std::string own, source;
};
Choice FilesOf(LadderSet set, const std::string& blender, Kind kind) {
    Choice out;
    const auto* ladder = VanillaLadders::Find(kTree, blender);
    if (!ladder) return out;
    for (const auto& slot : ladder->slots) {
        const std::string_view file = slot.animation;
        if (std::fabs(slot.playback - 1.0f) > 1e-3f || file.find("Strafe") != std::string_view::npos) continue;
        if (auto start = StartOf(slot.animation, kind); !start.empty()) out.own = std::move(start);
    }
    for (const auto& tree : kTreeKinds) {
        if (tree.set != set) continue;
        out.source = out.own;
        if (const auto at = out.own.find(tree.from); at != std::string::npos)
            out.own.replace(at, tree.from.size(), tree.xml);
    }
    return out;
}

bool Registered(const std::string& file) {
    const auto& files = Files();
    return !file.empty() && std::any_of(files.begin(), files.end(),
                                [&](const std::string& f) { return _stricmp(f.c_str(), file.c_str()) == 0; });
}

// The clips of the built sets, by name (graph pass, g_graphLock), published for the hooks.
struct ClipInfo {
    LadderSet set = LadderSet::k1HM;
    Kind kind = kKinds;  // kKinds: another slot of a ladder
    bool start = false;
};
struct NameHash {
    using is_transparent = void;
    std::size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
};
using ClipNames = std::unordered_map<std::string, ClipInfo, NameHash, std::equal_to<>>;
std::mutex g_graphLock;
ClipNames g_names;
std::atomic<std::shared_ptr<const ClipNames>> g_clips;

// Per actor, g_actorLock.
struct Playing {
    const RE::hkbClipGenerator* clip = nullptr;
    Kind kind = kWalk;
    float time = 0.0f, duration = 0.0f;  // duration 0: its file is not bound yet
};
struct ActorState {
    const void* graph = nullptr;  // whose clips these are: another one after its 3D was made anew
    int active = 0;               // clips of a built set's tree that play
    std::vector<Playing> starts;  // the start clips among them
    bool updated = false;         // a start clip went on since the last step
    // This tree's cycle files, since it began: read, with a start made for them, made for the split.
    std::array<bool, kKinds> read{}, paired{}, made{};
    StartShare share;
    LadderSet set = LadderSet::k1HM;
    // The last tree that was read, with that weapon: the blend into the next start is set before its files are known.
    std::array<bool, kKinds> known{};
    RE::FormID weapon = 0;
    bool blendSet = false;
};
struct Active {
    RE::FormID actor = 0;
    ClipInfo info;
    bool read = false;
};
std::mutex g_actorLock;
std::unordered_map<RE::FormID, ActorState> g_actors;
std::unordered_map<const RE::hkbClipGenerator*, Active> g_active;
std::atomic<int> g_activeCount{0};
std::atomic<int> g_watched{0};  // start clips and unread cycle clips: the ones an update is for
// blendMoveStart as the graphs have it, read before it is first set.
std::atomic<float> g_moveStart{-1.0f};

const RE::hkaAnimation* AnimationOf(const RE::hkbClipGenerator* clip) {
    auto* control = clip ? clip->animationControl.get() : nullptr;
    return control && control->binding ? control->binding->animation.get() : nullptr;
}

const ClipInfo* InfoOf(const ClipNames& names, const RE::hkbClipGenerator* clip) {
    const char* name = clip ? clip->name.c_str() : nullptr;
    if (!name) return nullptr;
    const auto it = names.find(std::string_view(name));
    return it == names.end() ? nullptr : &it->second;
}
// A graph the starts were built in: others (BlockBehavior, 1HM_Behavior's arms, the first person's) play clips of the
// same names.
bool InBuiltGraph(const RE::hkbContext& context) {
    const auto* data = context.behavior ? context.behavior->data.get() : nullptr;
    auto* strings = data ? data->stringData.get() : nullptr;
    return strings && NodeFactory::FindName(strings->variableNames, kShareVariable) >= 0;
}

// g_actorLock held.
void Forget(std::unordered_map<const RE::hkbClipGenerator*, Active>::iterator it) {
    if (const auto found = g_actors.find(it->second.actor); found != g_actors.end()) {
        auto& state = found->second;
        if (state.active > 0) --state.active;
        std::erase_if(state.starts, [&](const Playing& p) { return p.clip == it->first; });
    }
    if (!it->second.read) g_watched.fetch_sub(1, std::memory_order_relaxed);  // never read: a start clip
    g_active.erase(it);
}

// g_actorLock held. A cycle file is bound: whether it has a start.
void Read(ActorState& state, const ClipInfo& info, const RE::hkaAnimation* animation) {
    if (info.kind == kKinds) return;
    state.read[info.kind] = true;
    if (GaitSplit::Annotated(animation, kAnnotations[info.kind])) state.paired[info.kind] = true;
    if (GaitSplit::Annotated(animation, kSplits[info.kind])) state.made[info.kind] = true;
}
}  // namespace

const std::vector<std::string>& Files() {
    static const std::vector<std::string> files = [] {
        std::vector<std::string> out;
        const auto& locomotion = Actions::Locomotion();
        const auto add = [&](const std::string& file) {
            const auto same = [&](const std::string& f) { return _stricmp(f.c_str(), file.c_str()) == 0; };
            if (std::any_of(out.begin(), out.end(), same)) return true;
            if (file.empty() || !FileExists(file)) return false;
            out.push_back(file);
            return true;
        };
        for (const auto set : kStartSets) {
            if (!locomotion.starts[static_cast<std::size_t>(set)].declared) continue;
            int found = 0;
            std::string missing;
            for (std::size_t d = 0; d < LadderNames::kDirections.size(); ++d)
                for (const auto kind : {kWalk, kRun}) {
                    const auto choice = FilesOf(set, LadderBlenderName(set, static_cast<LadderDirection>(d)), kind);
                    if (add(choice.own) || add(choice.source))
                        ++found;
                    else
                        missing += (missing.empty() ? "" : ", ") + choice.own;
                }
            logger::info("[Start] {}: {} of 16 start files found{}{}", LadderSetName(set), found,
                missing.empty() ? "" : "; not found: ", missing);
        }
        return out;
    }();
    return files;
}

Built Build(LadderSet set, RE::hkbBehaviorGraph* graph, RE::hkbCharacter* character, RE::hkbNode* cyclic,
    const std::vector<RE::hkbNode*>& parents, std::vector<AnimData::ClipCopy>& copies,
    const std::function<bool(std::size_t)>& room) {
    Built out;
    const auto setName = LadderSetName(set);
    const auto fail = [&](const std::string& reason) {
        logger::warn("[Start] {}: {}; it moves without start files", setName, reason);
        return Built{};
    };
    if (!cyclic || parents.empty()) return fail("its locomotion was not found");
    std::vector<RE::hkbGenerator**> slots;
    for (auto* parent : parents) {
        const auto held = SlotsHolding(parent, cyclic);
        if (held.empty())
            return fail(fmt::format(
                "'{}' holds its locomotion where it cannot be replaced", parent ? NodeFactory::NodeName(parent) : "?"));
        slots.insert(slots.end(), held.begin(), held.end());
    }
    const std::string prefix = Prefix(set);
    Source source;
    if (const auto reason = Check(prefix, cyclic, source); !reason.empty()) return fail(reason);

    // Everything is checked before a node is made.
    struct Start {
        const RE::hkbClipGenerator* like = nullptr;
        std::string name, file;
        std::uint16_t binding = 0;
    };
    std::array<std::array<Start, 8>, kKinds> starts;
    for (std::size_t i = 0; i < 8; ++i) {
        auto* ladder = reinterpret_cast<RE::hkbNode*>(source.blenders[i]);
        const std::string blender = NodeFactory::NodeName(ladder);
        const auto gaits = GaitSplit::SlotsOf(ladder);
        for (const auto kind : {kWalk, kRun}) {
            auto& s = starts[kind][i];
            s.like = gaits.clip[kind];
            if (!s.like) return fail(fmt::format("{} has no {} slot", blender, kGaits[kind]));
            const auto choice = FilesOf(set, blender, kind);
            s.file = Registered(choice.own) ? choice.own : Registered(choice.source) ? choice.source : "";
            if (s.file.empty()) return fail(fmt::format("the start file '{}' was not found", choice.own));
            const int index = NodeFactory::EnsureAnimationName(character, s.file.c_str());
            if (index < 0 || index > AnimationLimit::MaxBindingIndex())
                return fail(fmt::format("no animation index for '{}'", s.file));
            s.binding = static_cast<std::uint16_t>(index);
            // 2HM_LeftBlend -> 2HM_WalkStartLeft
            s.name = prefix + kGaits[kind] + "Start" +
                     blender.substr(prefix.size(), blender.size() - prefix.size() - std::strlen("Blend"));
        }
    }
    constexpr std::size_t kNodes = 2 + 2 * (2 + 8);
    if (!room(kNodes)) return fail(fmt::format("{} more nodes do not fit the node id budget", kNodes));

    const auto* likeChild = source.direction->children._data[0];
    const auto child = [&](RE::hkbNode* generator, float weight) {
        auto* c = CopyChild(likeChild, reinterpret_cast<RE::hkbGenerator*>(generator));
        c->weight = weight;
        return c;
    };
    const auto pair = [&](const char* name, RE::hkbNode* zero, RE::hkbNode* one) {
        auto* b = CopyBlender(source.blenders[0], prefix + name, {child(zero, 0.0f), child(one, 1.0f)});
        b->flags = BlenderGeneratorLayout::kParametricBlend;
        b->blendParameter = 0.0f;
        return reinterpret_cast<RE::hkbNode*>(b);
    };
    ClipNames names;
    std::vector<AnimData::ClipCopy> clipCopies;
    std::array<RE::hkbNode*, kKinds> gaits{};
    int held = 0;
    for (const auto kind : {kWalk, kRun}) {
        std::vector<BlenderGeneratorChildLayout*> kids;
        for (std::size_t i = 0; i < 8; ++i) {
            const auto& s = starts[kind][i];
            // Its own annotations give its events and foot timing, as an own tree's file does (core/OwnLocomotion.cpp).
            auto* clip = NodeFactory::MakeClip(s.name.c_str(), s.file.c_str(), s.binding, nullptr, s.like, true);
            clipCopies.push_back(AnimData::ClipCopy{NodeFactory::NodeName(s.like), s.name, false});
            kids.push_back(CopyChild(source.direction->children._data[i], clip));
            names.emplace(s.name, ClipInfo{set, kind, true});
        }
        auto* direction = CopyBlender(source.direction, prefix + kGaits[kind] + "Start_Direction_Blend", kids);
        direction->flags = static_cast<std::int16_t>(direction->flags & ~BlenderGeneratorLayout::kSync);
        gaits[kind] = CopyCyclic(source.cyclic, prefix + kGaits[kind] + "Start_" + kCyclicSuffix, direction);
        if (LocomotionDrive::RebindDirection(graph, gaits[kind])) ++held;
        // A stop slows them as it slows the cycles.
        LocomotionDrive::NoteLadderClips(reinterpret_cast<RE::hkbNode*>(direction));
    }
    auto* gait = pair("Start_Gait", gaits[kWalk], gaits[kRun]);
    auto* top = pair("Start_Share", source.cyclic, gait);
    // Their parameter bindings come with the ladder they copy.
    if (held != static_cast<int>(kKinds) || !LocomotionDrive::BindParameter(graph, gait, kRunVariable, 0.0f) ||
        !LocomotionDrive::BindParameter(graph, top, kShareVariable, StartShare::kBoth))
        return fail("its blenders could not be bound");
    for (auto** slot : slots) {
        *slot = reinterpret_cast<RE::hkbGenerator*>(top);
        NodeFactory::AddRef(reinterpret_cast<RE::hkReferencedObject*>(top));
    }
    copies.insert(copies.end(), clipCopies.begin(), clipCopies.end());
    out.nodes = static_cast<int>(kNodes);

    for (auto* ladder : source.blenders) {
        auto* node = reinterpret_cast<RE::hkbNode*>(ladder);
        out.ladders.push_back(node);
        const auto shown = GaitSplit::SlotsOf(node);
        for (int i = 0; i < ladder->children._size; ++i) {
            const auto* clip = reinterpret_cast<const RE::hkbClipGenerator*>(ladder->children._data[i]->generator);
            const Kind kind = clip == shown.clip[kWalk] ? kWalk : clip == shown.clip[kRun] ? kRun : kKinds;
            // The gait's over another slot of the same name (MagicBehavior's slow Magic_WalkBackwardLeft).
            auto& info = names.try_emplace(NodeFactory::NodeName(clip), ClipInfo{set, kind, false}).first->second;
            if (kind != kKinds) info.kind = kind;
        }
    }
    {
        std::scoped_lock guard(g_graphLock);
        g_names.merge(names);
        g_clips.store(std::make_shared<const ClipNames>(g_names));
    }
    logger::info("[Start] {}: {} -> {} ({} places, {} nodes, 16 start clips: '{}' ... '{}')", setName,
        NodeFactory::NodeName(parents.front()), NodeFactory::NodeName(top), slots.size(), out.nodes,
        starts[kWalk][0].file, starts[kRun][7].file);
    return out;
}

bool Any() { return g_clips.load() != nullptr; }

float JoinTime(const RE::hkbClipGenerator* clip, const RE::hkbContext& context) {
    const auto names = g_clips.load();
    if (!names) return 0.0f;
    const auto* info = InfoOf(*names, clip);
    if (!info || !info->start) return 0.0f;
    const auto* actor = ClipHooks::ActorForContext(context);
    if (!actor) return 0.0f;
    std::scoped_lock guard(g_actorLock);
    const auto it = g_actors.find(actor->GetFormID());
    if (it == g_actors.end()) return 0.0f;
    float at = 0.0f;
    for (const auto& p : it->second.starts) {
        // A file that was not loaded yet: the engine activates the clip again as it comes.
        if (p.clip == clip && it->second.graph == context.behavior) return p.time;
        if (p.clip == clip) continue;
        if (p.kind == info->kind) return p.time;
        at = p.time;  // the other gait's: OnClipActivated takes the same part of its own length
    }
    return at;
}

void OnClipActivated(RE::hkbClipGenerator* clip, const RE::hkbContext& context) {
    const auto names = g_clips.load();
    if (!names) return;
    const auto* info = InfoOf(*names, clip);
    if (!info || !InBuiltGraph(context)) return;
    auto* actor = ClipHooks::ActorForContext(context);
    if (!actor) return;
    const auto* animation = AnimationOf(clip);
    const auto formID = actor->GetFormID();
    std::scoped_lock guard(g_actorLock);
    const auto before = g_active.find(clip);
    const bool again = before != g_active.end() && before->second.actor == formID;
    if (before != g_active.end()) Forget(before);
    auto& state = g_actors[formID];
    if (const void* graph = context.behavior; state.graph != graph) {
        for (auto it = g_active.begin(); it != g_active.end();) {
            const auto next = std::next(it);
            if (it->second.actor == formID) Forget(it);
            it = next;
        }
        state.graph = graph;
    }
    if (state.active++ == 0 && !again) {
        state.read = state.paired = state.made = {};
        state.starts.clear();
    }
    state.set = info->set;
    Active active{formID, *info, false};
    if (info->start) {
        Playing p{clip, info->kind, clip->startTime, animation ? animation->duration : 0.0f};
        // Beside the other gait's start alone: the same part of the way through.
        const bool same =
            std::any_of(state.starts.begin(), state.starts.end(), [&](const Playing& s) { return s.kind == p.kind; });
        auto* control = clip->animationControl.get();
        if (control && !same && !state.starts.empty() && p.duration > 0.0f && state.starts.front().duration > 0.0f) {
            p.time = state.starts.front().time / state.starts.front().duration * p.duration;
            clip->localTime = control->localTime = p.time;
        }
        state.starts.push_back(p);
        g_watched.fetch_add(1, std::memory_order_relaxed);
        if (actor->IsPlayerRef())
            logger::debug(
                "[Start] player: '{}' from {:.3f} of {:.3f}", NodeFactory::NodeName(clip), p.time, p.duration);
    } else if (animation) {
        Read(state, *info, animation);
        active.read = true;
    } else
        g_watched.fetch_add(1, std::memory_order_relaxed);
    g_active.emplace(clip, active);
    g_activeCount.store(static_cast<int>(g_active.size()), std::memory_order_relaxed);
}

void OnClipUpdated(RE::hkbClipGenerator* clip) {
    if (g_watched.load(std::memory_order_relaxed) == 0) return;
    std::scoped_lock guard(g_actorLock);
    const auto it = g_active.find(clip);
    if (it == g_active.end() || it->second.read) return;
    const auto* animation = AnimationOf(clip);
    const auto found = g_actors.find(it->second.actor);
    if (!animation || found == g_actors.end()) return;
    if (it->second.info.start) {
        for (auto& p : found->second.starts)
            if (p.clip == clip) {
                p.time = clip->animationControl->localTime;
                p.duration = animation->duration;
                found->second.updated = true;
            }
        return;
    }
    Read(found->second, it->second.info, animation);
    it->second.read = true;
    g_watched.fetch_sub(1, std::memory_order_relaxed);
}

void OnClipDeactivated(RE::hkbClipGenerator* clip) {
    if (g_activeCount.load(std::memory_order_relaxed) == 0) return;
    std::scoped_lock guard(g_actorLock);
    const auto it = g_active.find(clip);
    if (it == g_active.end()) return;
    Forget(it);
    g_activeCount.store(static_cast<int>(g_active.size()), std::memory_order_relaxed);
}

Shown Step(RE::Actor* actor, float seconds, const GaitSplit::Moving& now) {
    Shown out;
    if (!actor || !Any()) return out;
    const bool player = actor->IsPlayerRef();
    const auto formID = actor->GetFormID();
    std::scoped_lock guard(g_actorLock);
    auto found = g_actors.find(formID);
    if (found == g_actors.end()) {
        if (!player) return out;
        found = g_actors.try_emplace(formID).first;
    }
    auto& state = found->second;
    auto& share = state.share;
    const auto phase = share.phase;
    const auto reading = share.reading;

    StartShare::Frame frame;
    frame.still = now.speed <= 1.0f;
    frame.active = state.active > 0;
    frame.starts = !state.starts.empty();
    frame.updated = std::exchange(state.updated, false);
    frame.walkRead = state.read[kWalk];
    frame.runRead = state.read[kRun];
    frame.walkPaired = state.paired[kWalk];
    frame.runPaired = state.paired[kRun];
    // One gait's start: the two have other lengths. Between the gaits the cycle takes its mix after the start.
    frame.run = GaitSplit::RunOf(actor, now) >= 0.5f ? 1.0f : 0.0f;
    frame.gaitBlend = GaitSplit::BlendInto(frame.run);
    frame.seconds = seconds;
    const Kind shown = share.run >= 0.5f ? kRun : kWalk;
    for (const bool other : {false, true}) {  // the shown gait's clips, else the other's
        for (const auto& p : state.starts)
            if ((p.kind != shown) == other && p.duration > 0.0f) frame.left = std::min(frame.left, p.duration - p.time);
        if (frame.left < StartShare::kNoClip) break;
    }
    share.Step(frame);

    const bool changed = share.phase != phase;
    const auto* right = actor->GetEquippedObject(false);
    const RE::FormID weapon = right ? right->GetFormID() : 0;
    if (changed && phase == Phase::kRead) {
        state.known = state.paired;
        state.weapon = weapon;
    }
    if (player && changed && share.phase != Phase::kRead && share.phase != Phase::kReady)
        logger::debug("[Start] player: {} {} at {:.3f} s", LadderSetName(state.set),
            share.Playing()                ? (share.run >= 0.5f ? "run start" : "walk start")
            : share.phase == Phase::kLeave ? "leaves the start, the other gait has none"
            : phase == Phase::kRead        ? "no start for this cycle"
                                           : "cycle",
            share.age);

    out.any = true;
    // And the frame the cycle takes over in: GaitSplit knows its files once they are active, a frame later.
    out.playing = share.Playing() || (phase == Phase::kPlay && share.phase == Phase::kOff && frame.active);
    out.direct = share.Direct();
    out.share = share.share;
    out.run = share.run;
    out.made = state.made;
    out.read = share.reading;
    out.readChanged = share.reading != reading;
    // The blend out of the standing pose: set while the actor stands with the weapon whose cycle last had a start, kept
    // through the start.
    bool blend = state.blendSet && share.phase != Phase::kOff;
    if (share.phase == Phase::kReady) {
        const auto* actorState = actor->AsActorState();
        blend = weapon == state.weapon && state.known[frame.run >= 0.5f ? kRun : kWalk] && actorState &&
                actorState->IsWeaponDrawn() && !actor->IsSneaking();
    }
    if (blend)
        out.moveBlend = std::max(0.001f, Actions::Locomotion().starts[static_cast<std::size_t>(state.set)].blend);
    else if (state.blendSet)
        out.moveBlend = 0.0f;
    state.blendSet = blend;
    return out;
}

void Write(RE::BShkbAnimationGraph* graph, const Shown& shown) {
    static const RE::BSFixedString shareName{kShareVariable}, runName{kRunVariable}, blendName{"blendMoveStart"};
    float share = 0.0f, run = 0.0f, blend = 0.0f;
    if (!graph || !shown.any || !graph->GetGraphVariableFloat(shareName, share)) return;
    if (share != shown.share) graph->SetGraphVariableFloat(shareName, shown.share);
    if (graph->GetGraphVariableFloat(runName, run) && run != shown.run)
        graph->SetGraphVariableFloat(runName, shown.run);
    if (shown.moveBlend < 0.0f || !graph->GetGraphVariableFloat(blendName, blend)) return;
    if (shown.moveBlend > 0.0f) {
        float unread = -1.0f;
        g_moveStart.compare_exchange_strong(unread, blend);
        if (blend != shown.moveBlend) graph->SetGraphVariableFloat(blendName, shown.moveBlend);
    } else if (const float before = g_moveStart.load(); before >= 0.0f)
        graph->SetGraphVariableFloat(blendName, before);
}

void Reset() {
    std::scoped_lock guard(g_actorLock);
    g_actors.clear();
    g_active.clear();
    g_activeCount.store(0);
    g_watched.store(0);
}

}  // namespace AnimationInjector::LocomotionStart
