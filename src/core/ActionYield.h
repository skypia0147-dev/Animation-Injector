#pragma once
#include "PCH.h"
#include "runtime/ActionRegistry.h"
#include <vector>

// Another mod's dodge ends an action of ours (1.1.9). Such a mod sends an event its transitions in 1HM_Behavior take;
// our actions play in FullBodyPlayerIdles, where that graph is not active, so the event was dropped (12-12: Dodge - MCO,
// TK Dodge RE). The event ends the action through a short blend (FullBodyEntry::kYieldEvent) and then goes to the graph.
// It does so at any time of the action: the mod's own cancel windows are not read (2026-12-12 user decision).
// The vanilla stagger of the player ends it the same way: 0_master takes StaggerPlayer in Default_State, where the
// vanilla attacks play, and not in FullBodyPlayerIdles (12-12: no stagger during our attacks). Stagger resistance
// (armorOn, an iframe) keeps the event from coming here (core/PlayerHooks).
// Every action gives way (2026-12-13 user decision), but for pairs, which the engine holds, and stagger actions
// (signal="Staggered"), which hold the actor as a vanilla stagger does (ActionSpec::yields).
// Furniture takes the player from it too (1.2.1): the engine asks for the sitting idle once, as the player begins to use
// the furniture, and FullBodyPlayerIdles refused it, so the player stood locked for about 14 s, until the engine put them
// on it (12-23, a report with Wintersun's prayer mat during a sprint stop).
// With [Input] bBlockCancel the player's blockStart ends an attack, or an action between two, the same way and the block
// plays (2026-12-13 user decision; off by default). When: YieldRule::BlockEnds. The engine sends it once, at the press.
namespace AnimationInjector::ActionYield {
// A graph of the third-person character project, before it is injected: the events of core/YieldRule.h are read.
void Collect(RE::hkbBehaviorGraph* graph);
// The NotifyAnimationGraph hook, before the graph gets the event. The action ends here, and the caller sends the event
// on. Off the main thread the event waits for the next update instead: true, the caller sends nothing.
// starts: the starts of ours on this event. One that plays now takes the actor itself, and nothing is ended here.
bool Deferred(RE::Actor* actor, const RE::BSFixedString& event, const std::vector<Actions::CapturedTrigger>& starts);
}
