#include "core/AimPitch.h"
#include "core/ClipHooks.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "core/PoseTrackBones.h"
#include "Settings.h"
#include "runtime/PairedRig.h"

#include <array>
#include <atomic>

namespace AnimationInjector::AimPitch {
namespace {
using Quat = UpperStabilize::Quat;
constexpr float kRadians = 3.14159265f / 180.0f;

struct Aimed {
    const RE::hkbClipGenerator* clip = nullptr;
    float limit = 0.0f;        // radians
    std::vector<int> parents;  // the root .. Spine's parent
    std::array<int, 3> spine{-1, -1, -1};
    float low = 0.0f, high = 0.0f;  // the turns given, for the log
    std::uint32_t written = 0;
};
// The player's active clips with an aimPitch: one, two while an action hands over to the next.
std::mutex g_lock;
std::vector<Aimed> g_aimed;
std::atomic<int> g_count{0};  // g_aimed's size: no lock for anyone while the player plays none

RE::Actor* ThirdPersonPlayer(const RE::hkbContext& context) {
    auto* actor = ClipHooks::ActorForContext(context);
    if (!actor || !actor->IsPlayerRef()) return nullptr;
    const auto* setup = context.character->setup.get();
    const auto* data = setup ? setup->data.get() : nullptr;
    const auto* strings = data ? data->stringData.get() : nullptr;
    const char* name = strings ? strings->name.c_str() : nullptr;
    return PairedRig::Equal(name ? name : "", "FirstPerson") ? nullptr : actor;
}
void Forget(const RE::hkbClipGenerator* clip) {
    if (g_count.load(std::memory_order_acquire) == 0) return;
    std::scoped_lock guard(g_lock);
    std::erase_if(g_aimed, [&](const Aimed& a) {
        if (a.clip != clip) return false;
        logger::debug("[AimPitch] '{}' ends: turned {:.1f} .. {:.1f} degrees, written={}",
            clip->name.c_str() ? clip->name.c_str() : "", a.low / kRadians, a.high / kRadians, a.written);
        return true;
    });
    g_count.store(static_cast<int>(g_aimed.size()), std::memory_order_release);
}

struct ClipGenerate {
    static void thunk(RE::hkbClipGenerator* clip, const RE::hkbContext& context,
        const PoseTrackReader::Output** children, PoseTrackReader::Output& output, float offset) {
        func(clip, context, children, output, offset);
        if (g_count.load(std::memory_order_acquire) == 0) return;
        std::scoped_lock guard(g_lock);
        for (auto& a : g_aimed) {
            if (a.clip != clip) continue;
            const auto* actor = ClipHooks::ActorForContext(context);
            if (!actor) return;
            // angle.x grows downward.
            const float turn = std::clamp(-actor->data.angle.x, -a.limit, a.limit);
            if (!std::isfinite(turn) || std::fabs(turn) < 1e-4f) return;
            Quat parent{0, 0, 0, 1}, local;
            for (const int bone : a.parents) {
                if (!PoseTrackBones::ReadRotation(output, bone, local)) return;
                parent = UpperStabilize::Multiply(parent, local);
            }
            std::array<Quat, 3> locals;
            for (std::size_t i = 0; i < locals.size(); ++i)
                if (!PoseTrackBones::ReadRotation(output, a.spine[i], locals[i])) return;
            const auto turned = UpperStabilize::LeanSpine(parent, locals, turn);
            for (std::size_t i = 0; i < turned.size(); ++i)
                PoseTrackBones::WriteRotation(output, a.spine[i], turned[i]);
            a.low = std::min(a.low, turn);
            a.high = std::max(a.high, turn);
            ++a.written;
            return;
        }
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
}  // namespace

void Install() {
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_hkbClipGenerator[0]};
    HookWrite::Slot(vtbl, 0x17, ClipGenerate::thunk, ClipGenerate::func);
    HookWatch::NoteSlot("AimPitch ClipGenerate", vtbl, 0x17);
}

void OnClipActivated(const RE::hkbClipGenerator* clip, const RE::hkbContext& context, float degrees) {
    Forget(clip);
    if (!(degrees > 0.0f) || !FrameworkSettings::Get().aimPitch || !ThirdPersonPlayer(context)) return;
    const auto* setup = context.character->setup.get();
    const auto* skeleton = setup ? setup->animationSkeleton.get() : nullptr;
    if (!skeleton || skeleton->bones._size <= 0 || skeleton->bones._size > 1024 || !skeleton->bones._data) return;
    Aimed a;
    a.clip = clip;
    a.limit = degrees * kRadians;
    a.parents = PoseTrackBones::Chain(skeleton, "NPC Spine [Spn0]", a.spine[0]);
    const auto chain1 = PoseTrackBones::Chain(skeleton, "NPC Spine1 [Spn1]", a.spine[1]);
    const auto chain2 = PoseTrackBones::Chain(skeleton, "NPC Spine2 [Spn2]", a.spine[2]);
    // Spine > Spine1 > Spine2, each the next one's own parent: LeanSpine multiplies them in that order.
    if (a.parents.empty() || chain1.size() != a.parents.size() + 1 || chain2.size() != a.parents.size() + 2 ||
        chain2[chain2.size() - 2] != a.spine[1] || chain1[chain1.size() - 2] != a.spine[0]) {
        static std::atomic_bool told{false};
        if (!told.exchange(true))
            logger::warn("[AimPitch] the player's skeleton has no Spine > Spine1 > Spine2: aimPitch does nothing");
        return;
    }
    a.parents.pop_back();
    std::scoped_lock guard(g_lock);
    g_aimed.push_back(std::move(a));
    g_count.store(static_cast<int>(g_aimed.size()), std::memory_order_release);
}
void OnClipDeactivated(const RE::hkbClipGenerator* clip) { Forget(clip); }
void ResetOnLoad() {
    std::scoped_lock guard(g_lock);
    g_aimed.clear();
    g_count.store(0, std::memory_order_release);
}
}  // namespace AnimationInjector::AimPitch
