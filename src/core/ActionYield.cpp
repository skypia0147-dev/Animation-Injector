#include "PCH.h"
#include "core/ActionYield.h"
#include "core/GraphInjector.h"
#include "core/HavokLayout.h"
#include "core/NodeFactory.h"
#include "core/YieldRule.h"
#include "Settings.h"
#include "runtime/ActionLinks.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ActionRunner.h"
#include "runtime/GameControls.h"
#include "runtime/HeldKeys.h"
#include "runtime/InputSink.h"
#include "runtime/MainThread.h"
#include "runtime/ViewGuard.h"
#include <atomic>
#include <shared_mutex>

namespace AnimationInjector::ActionYield {
namespace {
// Keyed by the interned text (BSFixedString equality is identity); the value keeps it alive.
std::unordered_map<const char*, RE::BSFixedString> events;
std::shared_mutex lock;
std::atomic_bool any{false};  // every event of every actor asks: without such a mod, one read

std::vector<YieldRule::Transition> Read(RE::hkbBehaviorGraph* graph, const void* array) {
    std::vector<YieldRule::Transition> list;
    const auto* layout = static_cast<const Havok::TransitionInfoArrayLayout*>(array);
    for (int i = 0; layout && i < layout->transitions._size; ++i) {
        const auto& t = layout->transitions._data[i];
        list.push_back({t.eventId, NodeFactory::EventNameOf(graph, t.eventId), t.flags, t.condition != nullptr});
    }
    return list;
}

// A bow's or crossbow's aim asks for the same event.
bool Aims(RE::Actor* actor) {
    for (const bool left : {false, true}) {
        const auto* form = actor->GetEquippedObject(left);
        const auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
        if (weapon && (weapon->IsBow() || weapon->IsCrossbow())) return true;
    }
    return false;
}
// The player has begun to use furniture and is not in it yet: what the engine sends now is the furniture's.
bool EntersFurniture(RE::Actor* actor) {
    if (!actor->IsPlayerRef()) return false;
    const auto* state = actor->AsActorState();
    const auto sit = state ? state->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
    return sit == RE::SIT_SLEEP_STATE::kWaitingForSitAnim || sit == RE::SIT_SLEEP_STATE::kWaitingForSleepAnim;
}
// Main thread. The keys were read before the game got them (core/InputDispatchHook).
bool BlockInTime() {
    const auto pressed = HeldKeys::Get().LastAttackPress(
        {HeldKeys::Source::kControl, static_cast<std::uint32_t>(GameControl::kRightAttack)});
    const float now = InputSink::Get()->Now();
    const bool ends = YieldRule::BlockEnds(now, pressed);
    logger::debug("[ActionYield] a block {:.2f}s after the attack key: ends the attack={}",
        pressed ? now - *pressed : -1.0f, ends);
    return ends;
}
}

void Collect(RE::hkbBehaviorGraph* graph) {
    auto* data = graph ? graph->data.get() : nullptr;
    auto* strings = data ? data->stringData.get() : nullptr;
    if (!strings || !graph->rootGenerator || strings->eventNames._size <= YieldRule::kVanillaEvents) return;
    if (NodeFactory::EventNameOf(graph, 0) != YieldRule::kFirstEvent ||
        NodeFactory::EventNameOf(graph, YieldRule::kVanillaEvents - 1) != YieldRule::kLastEvent)
        return;
    for (auto* node : GraphInjector::AllNodes(graph->rootGenerator.get())) {
        if (!node->name.c_str() || std::strcmp(node->name.c_str(), "1HM_Behavior") != 0 ||
            !NodeFactory::SameVTable(node, RE::VTABLE_hkbStateMachine))
            continue;
        auto* machine = static_cast<RE::hkbStateMachine*>(node);
        std::vector<YieldRule::Transition> attack, ready;
        for (int i = 0; i < machine->states._size; ++i) {
            const auto* state = reinterpret_cast<const Havok::StateInfoLayout*>(machine->states._data[i]);
            const char* name = state ? state->name.c_str() : nullptr;
            if (!name) continue;
            if (std::strcmp(name, "AttackState") == 0) attack = Read(graph, state->transitions);
            if (std::strcmp(name, "1HM_Ready_State") == 0) ready = Read(graph, state->transitions);
        }
        const auto chosen = YieldRule::Select(Read(graph, machine->wildcardTransitions.get()), attack, ready);
        std::string added;
        {
            std::unique_lock guard(lock);
            for (const auto& name : chosen) {
                RE::BSFixedString text{name};
                const char* key = text.c_str();
                if (events.try_emplace(key, std::move(text)).second) added += (added.empty() ? "" : ", ") + name;
            }
            any.store(!events.empty(), std::memory_order_release);
        }
        if (!added.empty()) logger::info("[ActionYield] events of other mods that end an action: {}", added);
        return;
    }
}

bool Deferred(RE::Actor* actor, const RE::BSFixedString& event, const std::vector<Actions::CapturedTrigger>& starts) {
    if (!actor || event.empty()) return false;
    // The player's stagger. An NPC's staggerStart is a wildcard of the root machine and needs no help.
    static const RE::BSFixedString stagger{"StaggerPlayer"};
    static const RE::BSFixedString blockStart{"blockStart"};
    const bool furniture = EntersFurniture(actor);
    const bool block =
        !furniture && event == blockStart && FrameworkSettings::Get().blockCancel && actor->IsPlayerRef();
    if (event != stagger && !block && !furniture) {
        if (!any.load(std::memory_order_acquire)) return false;
        std::shared_lock guard(lock);
        if (!events.contains(event.c_str())) return false;
    }
    const int action = Actions::YieldingAction(actor);
    // An action whose own transition waits for this event takes it (runtime/ActionLinks).
    if (action < 0 || (!furniture && ActionLinks::ClaimsEvent(actor->GetHandle(), event))) return false;
    if (block && (!Actions::Spec(action).blockCancels || Aims(actor))) return false;
    // A start on this event whose conditions hold takes it (For Honor in Skyrim's staggers). One whose conditions do
    // not leaves it to the graph, so the action ends as without that start.
    if (std::any_of(starts.begin(), starts.end(),
            [&](const Actions::CapturedTrigger& t) { return Actions::SelectStart(actor, t.action) >= 0; }))
        return false;
    if (!MainThread::IsCurrent()) {
        Actions::ResendOnMain(actor, event);
        return true;
    }
    if (block && !BlockInTime()) return false;
    // The events are the third-person graph's: in first person no dodge would play in the action's place (12-13:
    // Dodge - MCO's event moves nobody there). The block is in both graphs.
    if (event != stagger && !block && !furniture && actor->IsPlayerRef() &&
        ViewGuard::Current() == CameraView::kFirst)
        return false;
    if (auto* runner = Actions::RunnerFor(actor, action, false)) runner->YieldTo(event);
    return false;
}
}
