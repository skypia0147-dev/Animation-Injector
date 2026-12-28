#pragma once
#include "PCH.h"
#include "runtime/Receipts.h"

// The runtime's side of api/AnimationInjectorAPI.h: other plugins hear what became of the events sent to NPCs.
namespace AnimationInjector::PluginAPI {
// The receipt of an event about to go to the actor's graph: null for the player, for an event no start or transition
// names, and while nobody listens. Any thread.
Receipts::Slip Open(RE::Actor* actor, const RE::BSFixedString& event);
// Main thread, once a frame: the outcomes since the last one, to every listener.
void Deliver();
}  // namespace AnimationInjector::PluginAPI
