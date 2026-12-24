#include "runtime/EventSuppression.h"
#include "runtime/ActionLinks.h"
#include "runtime/ActionRegistry.h"
#include "runtime/InputSink.h"
#include <iostream>
#include <stdexcept>
using namespace AnimationInjector;
int main() {
    unsigned checks = 0;
    auto check = [&](bool ok) {
        ++checks;
        if (!ok) throw std::runtime_error("suppression case " + std::to_string(checks));
    };
    try {
        auto* player = RE::PlayerCharacter::GetSingleton();
        RE::Actor npc;
        auto& spec = Actions::specs[0];
        spec.suppress.events = {"blockStart", "bashStart"};
        EventSuppression::Load(Actions::specs);
        check(EventSuppression::Enabled());
        Actions::selected = 1;
        check(!EventSuppression::Consume(player, "unrelated"));
        check(Actions::queries == 0);
        check(!EventSuppression::Consume(&npc, "blockStart"));
        check(Actions::queries == 0);
        check(EventSuppression::Consume(player, "blockStart"));
        check(Actions::queries == 1);
        Actions::selected = -1;
        check(!EventSuppression::Consume(player, "bashStart"));
        EventSuppression::BeginInput();
        EventSuppression::RecordRequest(0, 1, true);
        Actions::runners[1] = {true, 0};
        check(EventSuppression::Consume(player, "bashStart"));
        EventSuppression::RecordRequest(0, 1, false);
        check(EventSuppression::Consume(player, "bashStart"));
        EventSuppression::EndInput();
        check(!EventSuppression::Consume(player, "bashStart"));
        spec.suppress.when = SuppressSpec::When::kActive;
        check(EventSuppression::Consume(player, "bashStart"));  // Active origin follows the Flow-selected action.
        Actions::runners[1].active = false;
        check(!EventSuppression::Consume(player, "bashStart"));
        Actions::selected = 1;
        check(!EventSuppression::Consume(player, "bashStart"));
        spec.suppress.when = SuppressSpec::When::kBoth;
        check(EventSuppression::Consume(player, "bashStart"));
        EventSuppression::BeginInput();
        EventSuppression::RecordRequest(0, 1, false);
        check(!EventSuppression::Consume(player, "blockStart"));
        EventSuppression::EndInput();
        Actions::runners[1].active = true;
        player->dead = true;
        check(!EventSuppression::Consume(player, "blockStart"));
        player->dead = false;
        player->ragdoll = true;
        check(!EventSuppression::Consume(player, "blockStart"));
        player->ragdoll = false;
        player->loaded = false;
        check(!EventSuppression::Consume(player, "blockStart"));
        player->loaded = true;
        RE::UI::GetSingleton()->paused = true;
        check(!EventSuppression::Consume(player, "blockStart"));
        RE::UI::GetSingleton()->paused = false;
        RE::UI::GetSingleton()->console = true;
        check(!EventSuppression::Consume(player, "blockStart"));
        RE::UI::GetSingleton()->console = false;
        EventSuppression::BeginInput();
        EventSuppression::RecordRequest(0, 1, true);
        EventSuppression::Load(Actions::specs);
        spec.suppress.when = SuppressSpec::When::kStartable;
        Actions::selected = -1;
        check(!EventSuppression::Consume(player, "blockStart"));
        Actions::chance = true;
        Actions::selected = 1;
        const int before = Actions::queries;
        check(!EventSuppression::Consume(player, "blockStart"));
        check(Actions::queries == before);
        EventSuppression::BeginInput();
        EventSuppression::RecordRequest(0, 1, true);
        Actions::runners[1] = {true, 0};
        check(EventSuppression::Consume(player, "blockStart"));
        EventSuppression::EndInput();
        Actions::chance = false;
        // An NPC (10-29): a start on blockHitStart keeps that event from its vanilla graph while it can start.
        Actions::runners[1] = {false, -1};
        spec.trigger.onEvent = "blockHitStart";
        spec.suppress = {SuppressSpec::When::kStartable, {"blockHitStart", "blockStart"}};
        EventSuppression::Load(Actions::specs);
        Actions::selected = 1;
        check(EventSuppression::Consume(&npc, "blockHitStart"));
        // Its other blocked event is the player's control: an NPC still blocks with it.
        check(!EventSuppression::Consume(&npc, "blockStart"));
        check(EventSuppression::Consume(player, "blockStart"));
        // Not startable for this NPC, or a chance to roll: the vanilla block hit plays.
        Actions::selected = -1;
        check(!EventSuppression::Consume(&npc, "blockHitStart"));
        Actions::selected = 1;
        Actions::chance = true;
        check(!EventSuppression::Consume(&npc, "blockHitStart"));
        Actions::chance = false;
        // A start for the player only (its condition actorType player, 1.1.1) is not startable for an NPC: the NPC's
        // event goes on to the vanilla graph through the same preflight.
        Actions::selected = -1;
        check(!EventSuppression::Consume(&npc, "blockHitStart"));
        Actions::selected = 1;
        // While an NPC plays the action, the action's block holds for it too.
        spec.suppress.when = SuppressSpec::When::kActive;
        Actions::selected = -1;
        check(!EventSuppression::Consume(&npc, "blockStart"));
        Actions::runners[1] = {true, 0};
        check(EventSuppression::Consume(&npc, "blockStart"));
        npc.dead = true;
        check(!EventSuppression::Consume(&npc, "blockStart"));
        npc.dead = false;
        Actions::runners[1] = {false, -1};
        // 1.1.0: the start's own event while an action of the actor leaves waits for it, kept from the vanilla graph
        // even though the start cannot start yet (an NPC's next attack asked as the clip ends).
        spec.trigger = {"attackStart"};
        spec.suppress = {SuppressSpec::When::kStartable, {"attackStart"}};
        EventSuppression::Load(Actions::specs);
        Actions::selected = -1;
        check(!EventSuppression::Consume(&npc, "attackStart"));
        Actions::runners[1].leaving = true;
        check(EventSuppression::Consume(&npc, "attackStart"));
        check(EventSuppression::Consume(player, "attackStart"));  // an event start is everyone's (1.1.1)
        Actions::runners[1] = {false, -1};
        // 1.2.2: a start only a vanilla stagger keeps out keeps its own event from the vanilla graph.
        check(!EventSuppression::Consume(player, "attackStart"));
        Actions::butForStagger = 1;
        check(EventSuppression::Consume(player, "attackStart"));
        check(EventSuppression::Consume(&npc, "attackStart"));
        Actions::butForStagger = -1;
        // 1.2.3: an event the running action's transition takes, or whose start picks the action that plays already,
        // is not the vanilla graph's either, chance conditions or not.
        Actions::chance = true;
        check(!EventSuppression::Consume(&npc, "attackStart"));
        Actions::startable = 1;
        check(!EventSuppression::Consume(&npc, "attackStart"));  // no transition claims it: the roll decides
        ActionLinks::claimed = true;
        check(EventSuppression::Consume(&npc, "attackStart"));
        check(EventSuppression::Consume(player, "attackStart"));
        Actions::startable = -1;
        check(!EventSuppression::Consume(&npc, "attackStart"));  // claimed, but the start picks nothing: vanilla's
        ActionLinks::claimed = false;
        Actions::running = 1;
        check(EventSuppression::Consume(&npc, "attackStart"));
        Actions::running = -1;
        Actions::chance = false;
        Actions::butForStagger = 1;
        // Not one that blocks while its action plays only, and not a blocked event that is no trigger of the start.
        spec.suppress.when = SuppressSpec::When::kActive;
        check(!EventSuppression::Consume(player, "attackStart"));
        spec.suppress = {SuppressSpec::When::kStartable, {"attackStart", "blockStart"}};
        EventSuppression::Load(Actions::specs);
        check(!EventSuppression::Consume(player, "blockStart"));
        Actions::butForStagger = -1;
        spec.trigger = {};
        spec.suppress.events.clear();
        EventSuppression::Load(Actions::specs);
        check(!EventSuppression::Enabled());
        std::cout << "Production suppression dispatcher checks passed: " << checks << "\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
