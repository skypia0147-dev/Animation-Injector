#include "core/PairRootRuntime.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "core/NativePairAlignment.h"
#include "core/NativePairEnd.h"
#include "compat/OpenAnimationReplacerAPI-Animations.h"
#include "PCH.h"
#include "runtime/ClipPresence.h"
#include "runtime/PairFeatures.h"
#include "core/ClipHooks.h"
#include "core/AimPitch.h"
#include "core/SheathSync.h"
#include "core/SyncPointFix.h"
#include "core/GaitSplit.h"
#include "core/NodeFactory.h"
#include "core/GraphInjector.h"
#include "core/LocomotionDrive.h"
#include "core/LocomotionStart.h"
#include "core/UpperLayer.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ActionRunner.h"
#include "runtime/ClipWindows.h"
#include "runtime/PartRunner.h"
#include "Settings.h"
#include "runtime/PairedSession.h"
#include "runtime/Carry.h"
#include "RE/B/BShkbAnimationGraph.h"
#include <mutex>

namespace AnimationInjector::ClipHooks {

// The context's character is the graph's own characterInstance member; step back to the graph.
constexpr std::size_t characterInstanceOffset = offsetof(RE::BShkbAnimationGraph, characterInstance);
static_assert(characterInstanceOffset == 0xC0, "BShkbAnimationGraph::characterInstance moved");
RE::Actor* ActorForContext(const RE::hkbContext& a_ctx) {
    if (!a_ctx.character) return nullptr;
    auto* graph = reinterpret_cast<RE::BShkbAnimationGraph*>(
        reinterpret_cast<std::byte*>(a_ctx.character) - characterInstanceOffset);
    return graph->holder;
}

namespace {
void DumpAnnotations(RE::hkbClipGenerator* a_this, const char* a_when) {
    static std::mutex lock;  // clip hooks can run on several animation threads
    static std::unordered_set<std::string> dumped;
    const char* nm = a_this->name.c_str();
    if (!FrameworkSettings::Get().debug || !nm) return;
    RE::hkaAnimation* anim = nullptr;
    if (auto* ac = a_this->animationControl.get(); ac && ac->binding && ac->binding->animation.get())
        anim = ac->binding->animation.get();
    if (!anim) return;  // 바인딩이 올 때까지 기다린다 (Activate 시점엔 대개 없음)
    {
        std::lock_guard guard(lock);
        if (!dumped.insert(nm).second) return;
    }
    const int nTrig = a_this->triggers.get() ? a_this->triggers->triggers._size : -1;
    logger::debug("[Clip] '{}' ({}) length {:.3f}s, triggers {}, annotation tracks {}", nm, a_when, anim->duration,
        nTrig, anim->annotationTracks._size);
    for (int t = 0; t < anim->annotationTracks._size; ++t) {
        const auto& tr = anim->annotationTracks._data[t];
        std::string list;
        for (int k = 0; k < tr.annotations._size && k < 24; ++k) {
            const auto& an = tr.annotations._data[k];
            list += fmt::format(" [{:.3f} '{}']", an.time, an.text.c_str() ? an.text.c_str() : "");
        }
        logger::debug("[Clip]   track '{}' {} annotations:{}", tr.trackName.c_str() ? tr.trackName.c_str() : "",
            tr.annotations._size, list);
    }
}

// OAR's animation interface, or nullptr without OAR.
OAR_API::Animations::IAnimationsInterface* OarAnimations() {
    static auto* oar = []() -> OAR_API::Animations::IAnimationsInterface* {
        auto module = GetModuleHandleW(L"OpenAnimationReplacer.dll");
        if (!module) return nullptr;
        auto request = reinterpret_cast<OAR_API::Animations::_RequestPluginAPI_Animations>(
            GetProcAddress(module, "RequestPluginAPI_Animations"));
        if (!request) return nullptr;
        const auto* plugin = SKSE::PluginDeclaration::GetSingleton();
        return request(OAR_API::Animations::InterfaceVersion::V1, plugin->GetName().data(), plugin->GetVersion());
    }();
    return oar;
}
// Whether OAR gives this clip a file of its own now.
bool Replaced(const RE::hkbClipGenerator* clip) {
    auto* oar = OarAnimations();
    if (!oar) return false;
    const auto info = oar->GetCurrentReplacementAnimationInfo(const_cast<RE::hkbClipGenerator*>(clip));
    const char* selected = info.animationPath.c_str();
    return selected && *selected;
}
struct Activate {
    static void thunk(RE::hkbClipGenerator* a_this, const RE::hkbContext& a_ctx) {
        int action = -1, variant = -1;
        const bool ours = Actions::FindClip(a_this->name.c_str(), action, variant);
        // OAR selects synchronized replacements before the internal clip's
        // Activate. Paired base indices were registered before graph linking;
        // rebinding here would overwrite OAR's already selected replacement.
        if (ours && !Actions::Spec(action).paired.enabled && a_ctx.character) {
            const char* want = a_this->animationName.c_str();
            const int idx = NodeFactory::EnsureAnimationName(a_ctx.character, want);
            // OAR can deduplicate identical bytes across differently named paths.
            // Query the active selection instead of inferring ownership from a path.
            auto* oar = OarAnimations();
            const auto info =
                oar ? oar->GetCurrentReplacementAnimationInfo(a_this) : OAR_API::Animations::ReplacementAnimationInfo{};
            const char* selected = info.animationPath.c_str();
            const int selectedIndex = a_this->animationBindingIndex;
            const bool replacement = selected && *selected;
            if (replacement) {
                logger::debug("[Clip] '{}' preserving replacement index={} path='{}'", a_this->name.c_str(),
                    selectedIndex, selected);
            } else if (idx >= 0 && idx != a_this->animationBindingIndex) {
                logger::debug(
                    "[Clip] '{}' bindingIndex {} → {}", a_this->name.c_str(), a_this->animationBindingIndex, idx);
                a_this->animationBindingIndex = static_cast<std::uint16_t>(idx);
            } else if (idx < 0)
                logger::warn("[Clip] '{}' animation name could not be added to animationNames", a_this->name.c_str());
        }
        // The upper body follows the player's look up and down (core/AimPitch.h).
        AimPitch::OnClipActivated(a_this, a_ctx, ours ? Actions::Spec(action).aimPitch : 0.0f);
        // A start file beside one that plays begins at its time (core/LocomotionStart.h).
        const float ownStart = a_this->startTime;
        const float join = LocomotionStart::JoinTime(a_this, a_ctx);
        if (join > 0.0f) a_this->startTime = join;
        func(a_this, a_ctx);
        LocomotionStart::OnClipActivated(a_this, a_ctx);
        if (join > 0.0f) a_this->startTime = ownStart;
        // Foot sync points the engine just made from a vanilla file's wrong annotations (core/SyncPointFix.h).
        SyncPointFix::OnClipActivated(a_this);
        // Whether the actor's walk or run is made for <Walk> / <Run> (core/GaitSplit.h).
        GaitSplit::OnClipActivated(a_this, a_ctx);
        // Any clip that sends a registered window's on and off events owns that window (11-02).
        if (auto* ac = a_this->animationControl.get(); ac && ac->binding && ac->binding->animation.get())
            ClipWindows::Activated(a_this, ac->binding->animation.get(), ActorForContext(a_ctx));
        // AI.SheathSyncOn / Off (core/SheathSync.h).
        if (auto* ac = a_this->animationControl.get(); ac && ac->binding)
            SheathSync::OnClipActivated(a_this, a_ctx, ac->binding->animation.get());
        // A part layer's clip (body=, core/UpperLayer.h): its length, for the runner's exit time.
        if (auto* ac = a_this->animationControl.get(); ac && ac->binding && ac->binding->animation.get())
            UpperLayer::OnClipActivated(a_this, ac->binding->animation.get());
        // Another state's clip under a lower action ends it (runtime/PartRunner.h ForeignClip).
        if (!ours) PartRunner::ForeignClip(ActorForContext(a_ctx), a_this);
        if (!ours || Actions::Spec(action).paired.enabled) return;
        float dur = 0.0f;
        bool moves = false;
        if (auto* ac = a_this->animationControl.get(); ac && ac->binding && ac->binding->animation.get()) {
            const auto* animation = ac->binding->animation.get();
            dur = animation->duration;
            // Whether the HKX moves the actor: AMR reads "animmotion x y z" annotations on any track.
            for (const auto& track : animation->annotationTracks)
                for (const auto& note : track.annotations)
                    if (const char* text = note.text.c_str(); text && std::strncmp(text, "animmotion ", 11) == 0)
                        moves = true;
        }
        // An optional clip with nothing to play for this actor (runtime/ClipPresence.h: the replacer gives it no file
        // and its own path has none): a negative length, and the runner ends it at once.
        if (Actions::Spec(action).optional && ClipPresence::NothingToPlay(action, Replaced(a_this))) dur = -1.0f;
        // Adopts an external entry and updates the runner, now or on the main thread's next update.
        Actions::ClipActivated(ActorForContext(a_ctx), action, variant, dur, moves);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

// The speed ladders' clips of the player stopping after a lower action (core/LocomotionDrive.h LadderClipStep).
struct Update {
    static void thunk(RE::hkbClipGenerator* a_this, const RE::hkbContext& a_ctx, float a_step) {
        GaitSplit::OnClipUpdate(a_this, a_ctx);
        func(a_this, a_ctx, a_step * LocomotionDrive::LadderClipStep(a_this, a_ctx));
        LocomotionStart::OnClipUpdated(a_this);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

// Baseline observation uses participant identities captured under the graph lock.
void ObservePair(RE::BSSynchronizedClipGenerator* node, const RE::hkbContext& context, bool exiting) {
    if (node) NativePairAlignment::Observe(*node, context, exiting);
    PairedSession::Ticket ticket;
    RE::ActorHandle actor;
    if (!node) return;
    if (!PairedSession::TryGetParticipant(context, actor, ticket)) {
        // A pair the AI session does not run (a vanilla kill move, another mod's paired idle).
        NativePairEnd::ObserveClip(ActorForContext(context), context, *node, exiting);
        return;
    }
    PairRootRuntime::ObserveClip(ticket, actor, context, *node, exiting);
    Carry::ObserveClip(ticket, actor, context, *node, exiting);
    PairFeatures::ObserveSync(ticket, actor, *node, exiting);
    if (exiting)
        PairedSession::ObserveSyncDeactivate(ticket, actor, context, *node);
    else
        PairedSession::ObserveSyncActivate(ticket, actor, context, *node);
}
struct SyncActivate {
    static void thunk(RE::BSSynchronizedClipGenerator* node, const RE::hkbContext& context) {
        func(node, context);
        // The clip inside started in func: its windows are its actor's prefixed annotations (runtime/ClipWindows.h).
        if (node && node->clipGenerator) ClipWindows::Synchronized(node->clipGenerator, node->syncAnimPrefix.c_str());
        ObservePair(node, context, false);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
struct SyncUpdate {
    static void thunk(RE::BSSynchronizedClipGenerator* node, const RE::hkbContext& context, float delta) {
        func(node, context, delta);
        // Also here, for a clip inside that starts after the synchronized clip did.
        if (node && node->clipGenerator) ClipWindows::Synchronized(node->clipGenerator, node->syncAnimPrefix.c_str());
        ObservePair(node, context, false);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
struct SyncDeactivate {
    static void thunk(RE::BSSynchronizedClipGenerator* node, const RE::hkbContext& context) {
        ObservePair(node, context, false);
        ObservePair(node, context, true);
        func(node, context);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

struct Deactivate {
    static void thunk(RE::hkbClipGenerator* a_this, const RE::hkbContext& a_ctx) {
        func(a_this, a_ctx);
        ClipWindows::Deactivated(a_this);
        GaitSplit::OnClipDeactivated(a_this);
        LocomotionStart::OnClipDeactivated(a_this);
        AimPitch::OnClipDeactivated(a_this);
        SheathSync::OnClipDeactivated(a_this);
        int action = -1, variant = -1;
        if (!Actions::FindClip(a_this->name.c_str(), action, variant)) return;
        if (Actions::Spec(action).paired.enabled) return;
        DumpAnnotations(a_this, "deactivate");
        Actions::ClipDeactivated(ActorForContext(a_ctx), action, variant);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

}

void Install() {
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_hkbClipGenerator[0]};
    HookWrite::Slot(vtbl, 0x7, Deactivate::thunk, Deactivate::func);
    HookWatch::NoteSlot("ClipHooks Deactivate", vtbl, 0x7);
    REL::Relocation<std::uintptr_t> svt{RE::VTABLE_BSSynchronizedClipGenerator[0]};
    HookWrite::Slot(svt, 0x4, SyncActivate::thunk, SyncActivate::func);
    HookWatch::NoteSlot("ClipHooks SyncActivate", svt, 0x4);
    HookWrite::Slot(svt, 0x7, SyncDeactivate::thunk, SyncDeactivate::func);
    HookWatch::NoteSlot("ClipHooks SyncDeactivate", svt, 0x7);
    HookWrite::Slot(svt, 0x5, SyncUpdate::thunk, SyncUpdate::func);
    HookWatch::NoteSlot("ClipHooks SyncUpdate", svt, 0x5);
    logger::debug("[Clip] hooks installed (hkbClipGenerator Deactivate; Activate at kPostLoad)");
}

void InstallActivation() {
    static bool installed = false;
    if (installed) return;
    installed = true;
    REL::Relocation<std::uintptr_t> vtbl{RE::VTABLE_hkbClipGenerator[0]};
    HookWrite::Slot(vtbl, 0x4, Activate::thunk, Activate::func);
    HookWatch::NoteSlot("ClipHooks Activate", vtbl, 0x4);
    HookWrite::Slot(vtbl, 0x5, Update::thunk, Update::func);
    HookWatch::NoteSlot("ClipHooks Update", vtbl, 0x5);
    logger::info("[Clip] hkbClipGenerator Activate and Update hooked after every plugin (previous targets {:X}, {:X})",
        Activate::func.address(), Update::func.address());
}

}  // namespace AnimationInjector::ClipHooks
