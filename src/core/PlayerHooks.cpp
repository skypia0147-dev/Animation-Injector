#include "PCH.h"
#include "core/ActionYield.h"
#include "core/FullBodyEntry.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "core/LocomotionDrive.h"
#include "core/PairEntry.h"
#include "core/PlayerHooks.h"
#include "api/PluginAPI.h"
#include "runtime/EventHistory.h"
#include "runtime/EventEffects.h"
#include "runtime/ActionRegistry.h"
#include "runtime/PairFeatures.h"
#include "runtime/ActionLinks.h"
#include "runtime/EventSuppression.h"
#include "runtime/AttackDataLayer.h"
#include "runtime/EventRegistry.h"
#include "runtime/LowerMotion.h"

namespace AnimationInjector::PlayerHooks {

namespace {
// Who sent a trigger event into the graph: the return addresses above the hook as
// module+offset (an engine offset maps to its Address Library id offline).
__declspec(noinline) std::string CallerChain() {
    void* frames[10]{};
    const auto count = RtlCaptureStackBackTrace(2, 10, frames, nullptr);  // skip this and the thunk
    std::string chain;
    for (USHORT i = 0; i < count; ++i) {
        HMODULE module = nullptr;
        char path[MAX_PATH]{};
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCSTR>(frames[i]), &module) ||
            !GetModuleFileNameA(module, path, MAX_PATH)) {
            chain += " ?";
            continue;
        }
        const char* name = std::strrchr(path, '\\');
        chain += fmt::format(" {}+{:X}", name ? name + 1 : path,
            reinterpret_cast<std::uintptr_t>(frames[i]) - reinterpret_cast<std::uintptr_t>(module));
    }
    return chain;
}

// IAnimationGraphManagerHolder::NotifyAnimationGraph — vtable[3] 0x1 (OAR 과 같은 자리). HyperArmor/IFrame 구간이면 stagger 이벤트 차단
template<class T>
struct Notify {
    static bool thunk(RE::IAnimationGraphManagerHolder* a_this, const RE::BSFixedString& a_event) {
        auto* actor =
            static_cast<RE::Actor*>(a_this);  // Actor 의 IAnimationGraphManagerHolder 부분객체 → 정적 캐스트로 되돌림
        // A recentEvent check hears events sent to the graph too, accepted or not (runtime/EventHistory.h).
        EventHistory::Record(actor, a_event.c_str());
        // The engine's own locomotion cross blend: the opposite turns leave it alone (core/LocomotionDrive).
        static const RE::BSFixedString cyclicFreeze{"CyclicFreeze"}, cyclicCrossBlend{"CyclicCrossBlend"};
        if (a_event == cyclicFreeze || a_event == cyclicCrossBlend) LocomotionDrive::NoteCyclicEvent(actor);
        // Pair diagnostics (engine events around paired scenes); every event of every actor passes here.
        if (spdlog::should_log(spdlog::level::debug) && a_event.c_str() &&
            (std::strncmp(a_event.c_str(), "pa_", 3) == 0 || std::strstr(a_event.c_str(), "Paired") ||
                std::strstr(a_event.c_str(), "AI_") || std::strstr(a_event.c_str(), "Hug")))
            logger::debug("[Notify] actor {:08X} ← '{}'", actor->GetFormID(), a_event.c_str());
        if (a_event.c_str() && (Actions::HyperArmorFor(actor) || EventEffects::HyperArmorFor(actor->GetHandle()))) {
            // The engine asks an NPC with staggerStart and the player with StaggerPlayer.
            static RE::BSFixedString stagger{"staggerStart"}, staggerPlayer{"StaggerPlayer"},
                recoilLarge{"recoilLargeStart"}, recoil{"recoilStart"};
            if (a_event == stagger || a_event == staggerPlayer || a_event == recoilLarge || a_event == recoil) {
                logger::debug("[HyperArmor] '{}' blocked (actor {:08X})", a_event.c_str(), actor->GetFormID());
                return true;
            }
        }
        // Snapshot an event-bound partner before downstream graph handlers can change the combat target.
        // The graph's answer cannot tell a real SprintStop from the one Papyrus
        // DisablePlayerControls sends to a standing player (both are refused); the sprint flag
        // captured here can, and the start flow reads it through its 'sprinting' test.
        const auto receipt = PluginAPI::Open(actor, a_event);  // an NPC's event another plugin hears of, else null
        const auto captured = Actions::CaptureEventTrigger(actor, a_event, receipt);
        // A blocked event is kept from the vanilla graph only: a start, a transition and an event QTE on it still
        // hear it (10-29: a start on blockHitStart that blocked it played nothing, its trigger swallowed with the
        // vanilla block hit).
        if (EventSuppression::Consume(actor, a_event)) {
            // The vanilla attack of this event never plays: the attack data the engine writes for it goes.
            AttackDataLayer::NoteKept(actor);
            Actions::CommitEventTrigger(captured);
            ActionLinks::ObserveEvent(actor->GetHandle(), a_event, receipt);
            EventRegistry::ObserveSent(actor, a_event);
            return true;
        }
        // A lower action's moveStop: kept from the graph below (runtime/MoveHold.h), heard as a blocked event is.
        if (LowerMotion::KeepsMoveEvent(actor->GetFormID(), a_event)) {
            Actions::CommitEventTrigger(captured);
            ActionLinks::ObserveEvent(actor->GetHandle(), a_event, receipt);
            EventRegistry::ObserveSent(actor, a_event);
            return true;
        }
        // Another mod's dodge or the player's stagger during an action of ours: the action ends first
        // (core/ActionYield.h).
        if (ActionYield::Deferred(actor, a_event, captured)) {
            if (receipt) receipt->Discard();  // sent again on the main thread, with a receipt of its own
            return true;
        }
        Actions::NoteNpcRequest(actor, a_event);
        // A full-body or paired entry event first sends its shared root entry (core/FullBodyEntry,
        // core/PairEntry); an event is at most one of them.
        const auto fullBody = FullBodyEntry::BeforeNotify(actor, a_event);
        const bool entry = fullBody.sent ? fullBody.accepted : PairEntry::BeforeNotify(actor, a_event).accepted;
        // A block let go while its guard is held (guardOn): the block graph fades for about 0.2s and keeps the guard
        // up meanwhile. Its own instant stop first, so the guard is down with the key; a graph without that event, or
        // the magic block, still gets the plain one.
        static const RE::BSFixedString blockStop{"blockStop"}, blockStopInstant{"blockStopInstant"};
        if (a_event == blockStop && EventEffects::GuardFor(actor->GetHandle())) {
            const bool instant = func(a_this, blockStopInstant);
            logger::debug("[EventEffects] guard {:08X} let go, instant stop accepted={}", actor->GetFormID(), instant);
        }
        const bool graph = func(a_this, a_event);
        if (receipt) receipt->Vanilla(graph);
        const bool accepted = graph || entry;
        const bool queued = Actions::CommitEventTrigger(captured);
        if (!captured.empty() && spdlog::should_log(spdlog::level::debug))
            logger::debug("[TriggerSource] sent actor={:08X} event='{}' graphAccepted={} queued={} sprinting={} from{}",
                actor->GetFormID(), a_event.c_str(), accepted, queued, captured.front().sprinting, CallerChain());
        ActionLinks::ObserveEvent(actor->GetHandle(), a_event, receipt);
        // An event QTE hears the request too (the engine's Ragdoll is only ever sent in).
        EventRegistry::ObserveSent(actor, a_event);
        return queued || accepted;
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
}

void Install() {
    REL::Relocation<std::uintptr_t> pc3{RE::VTABLE_PlayerCharacter[3]};
    REL::Relocation<std::uintptr_t> npc3{RE::VTABLE_Character[3]};
    HookWrite::Slot(pc3, 0x1, Notify<RE::PlayerCharacter>::thunk, Notify<RE::PlayerCharacter>::func);
    HookWatch::NoteSlot("PlayerHooks Notify<PlayerCharacter>", pc3, 0x1);
    HookWrite::Slot(npc3, 0x1, Notify<RE::Character>::thunk, Notify<RE::Character>::func);
    HookWatch::NoteSlot("PlayerHooks Notify<Character>", npc3, 0x1);
    logger::info("[Actor] hooks installed (NotifyAnimationGraph) for PlayerCharacter + Character");
}

}  // namespace AnimationInjector::PlayerHooks
