#include "PCH.h"
#include "runtime/EventSuppression.h"
#include "runtime/ActionLinks.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ActionRunner.h"
#include "runtime/SuppressionPolicy.h"
#include <unordered_map>

namespace AnimationInjector::EventSuppression {
namespace {
struct Rule {
    int action;
    RE::BSFixedString event;
    // The event is the start's own trigger (an event start plays on whoever sends it, 1.1.1). An NPC has no input of
    // ours: the only event it may have kept from the vanilla graph is such a trigger (a start's other blocked events
    // are the player's controls). One that comes while an action of the actor leaves waits for it and starts then
    // (1.1.0, runtime/ActionRegistry DrainTriggers).
    bool ownStart = false;
};
std::vector<Rule> rules;
// Rules by interned event text (BSFixedString equality is identity), in rule order.
std::unordered_map<const char*, std::vector<std::size_t>> byEvent;
thread_local InputAcceptance input;
}
void Load(const std::vector<ActionSpec>& specs) {
    rules.clear();
    byEvent.clear();
    for (int a = 0; a < static_cast<int>(specs.size()); ++a)
        for (const auto& event : specs[a].suppress.events) {
            const auto& t = specs[a].trigger;
            Rule rule{a, RE::BSFixedString(event)};
            const bool own = !t.onEvent.empty() && RE::BSFixedString(t.onEvent) == rule.event;
            rule.ownStart = own;
            rules.push_back(rule);
        }
    for (std::size_t i = 0; i < rules.size(); ++i)
        if (!rules[i].event.empty()) byEvent[rules[i].event.c_str()].push_back(i);
    input.Reset(static_cast<int>(specs.size()));
}
bool Enabled() { return !rules.empty(); }
void BeginInput() { input.Begin(Actions::Count()); }
void EndInput() { input.End(); }
void RecordRequest(int source, int destination, bool accepted) { input.Record(source, destination, accepted); }
bool Consume(RE::Actor* actor, const RE::BSFixedString& event) {
    if (!actor || !event.c_str()) return false;
    // Most animation notifications never enter any condition evaluator.
    const auto found = event.empty() ? byEvent.end() : byEvent.find(event.c_str());
    if (found == byEvent.end()) return false;
    auto* ui = RE::UI::GetSingleton();
    if (!actor->Is3DLoaded() || actor->IsDead() || actor->IsInRagdollState() || !ui || ui->GameIsPaused() ||
        ui->IsMenuOpen(RE::Console::MENU_NAME))
        return false;
    // An NPC's events are blocked too (10-29: an NPC's blockHitStart reached the vanilla graph before its start).
    const bool player = actor == RE::PlayerCharacter::GetSingleton();
    for (const std::size_t index : found->second) {
        const auto& rule = rules[index];
        const auto& spec = Actions::Spec(rule.action);
        const auto when = spec.suppress.when;
        const auto consumed = [&](const char* reason, int destination) {
            logger::debug("[Suppress] event='{}' source={} destination={} reason={}", event.c_str(), rule.action,
                destination, reason);
            return true;
        };
        if (when != SuppressSpec::When::kStartable) {
            int active = -1;
            if (Actions::FindRunner(actor, [&](int i, ActionRunner& runner) {
                    active = i;
                    return runner.IsActive() && (i == rule.action || runner.RequestOrigin() == rule.action);
                }))
                return consumed("active", active);
        }
        // The start's own event while an action of the actor leaves (its exit sent, its clip blending out; 1.1.0):
        // the start waits for it and plays then, so the vanilla graph does not get the event (11-25: an NPC's next
        // attack asked as the clip ended went to the vanilla graph).
        if (rule.ownStart) {
            int leaving = -1;
            if (Actions::FindRunner(actor, [&](int i, ActionRunner& runner) {
                    leaving = i;
                    return runner.Leaving();
                }))
                return consumed("leaving", leaving);
        }
        if (when == SuppressSpec::When::kActive) continue;
        if (!player && !rule.ownStart) continue;
        // The event is the running action's: its transition on it takes it, or the start picks the action that plays
        // already (1.2.3). The vanilla graph played its own over that action, and the transition had no graph state
        // left to go from (12-25: a target on the ground stood up at the next hit in a vanilla stagger). A start with
        // a chance condition is asked both ways, so an event that may start nothing still goes on.
        if (rule.ownStart)
            if (const int taken =
                    Actions::SelectTaken(actor, rule.action, ActionLinks::ClaimsEvent(actor->GetHandle(), event));
                taken >= 0)
                return consumed("taken", taken);
        const auto accepted = player ? input.Result(rule.action) : InputAcceptance::unseen;
        if (accepted != InputAcceptance::unseen) {
            if (accepted >= 0) {
                auto runner = Actions::RunnerRef(actor, accepted);
                if (runner && runner->IsActive()) return consumed("accepted-input", accepted);
            }
            continue;
        }
        // Without an accepted input request, a speculative roll must not swallow
        // a vanilla event. Accepted requests were handled above with their result.
        if (Actions::HasChance(rule.action)) continue;
        // The same read-only preflight is used immediately before keyboard starts.
        if (const int selected = Actions::SelectStart(actor, rule.action); selected >= 0)
            return consumed("startable", selected);
        // Only a vanilla stagger keeps the start out (1.2.2): the vanilla graph takes an attack under its stagger and
        // plays it on past the end (12-23), so it does not get the event either.
        if (rule.ownStart)
            if (const int kept = Actions::SelectStartButForStagger(actor, rule.action); kept >= 0)
                return consumed("staggered", kept);
    }
    return false;
}
}
