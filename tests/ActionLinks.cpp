#include "LinkHarness.h"
#include "runtime/DirectLinkRetirement.h"
#include "core/PairRootRuntime.h"
#include "runtime/HeldKeys.h"
#include "runtime/PartRunner.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
using namespace AnimationInjector;

void Setup(std::string partner = "B", bool sourcePaired = true) {
    Actions::requestSeeds.clear();
    Actions::flowSelection = -2;
    PairRootRuntime::busy = false;
    ActionLinks::ResetOnLoad();
    specs = {};
    runners = {};
    PairedSession::status = {};
    PairedSession::cancellations = 0;
    PairedSession::handoffs = PairedSession::completions = 0;
    PairedSession::allowHandoff = true;
    PairedSession::actorStarted = PairedSession::partnerStarted = false;
    for (unsigned actor = 0; actor < RE::actors.size(); ++actor) {
        RE::actors[actor] = {};
        RE::actors[actor].id = actor;
        for (int action = 0; action < 4; ++action) runners[actor][action].index = action;
    }
    specs[0].id = "Pair";
    specs[0].paired.enabled = sourcePaired;
    specs[1].id = "A";
    specs[2].id = "B";
    specs[3].id = "OtherPair";
    specs[3].paired.enabled = true;
    ActionLinkSpec link;
    link.action = "A";
    link.partnerAction = partner;
    link.key = 9;
    specs[0].links = {link};
}
void Press() {
    ActionLinks::Begin({1}, 0, specs[0].paired.enabled, true);
    ActionLinks::Input(9, false);
    ActionLinks::Update(0.01f);
}
void Release() {
    PairedSession::status.phase = PairedSession::Phase::kIdle;
    ActionLinks::End({1}, 0);
    ActionLinks::Update(0.21f);
}
// What an NPC's events became (runtime/Receipts.h): each is told started or dropped exactly once, whatever path ends it.
void TestReceipts() {
    using namespace Receipts;
    SetListening(true);
    Take();
    const RE::BSFixedString light("attackStart"), power("attackPowerStartInPlace"), open("Open"), close("Close");
    // Attack (0) -> A (1) on attackStart in the window [Open, Close], kept from 0.2 s on; -> B (2) on the power event.
    const auto begin = [&](float time) {
        Setup("", false);
        RE::actors[1].combat = true;
        RE::actors[1].runtime.currentCombatTarget = {2};
        auto& links = specs[0].links;
        links.assign(2, {});
        links[0].action = "A";
        links[0].event = "attackStart";
        links[1].action = "B";
        links[1].event = "attackPowerStartInPlace";
        for (auto& l : links) {
            l.openEvent = "Open";
            l.closeEvent = "Close";
            l.openAt = l.closeAt = -1;
            l.bufferFrom = 0.2f;
        }
        ActionLinks::Begin({1}, 0, false, false);
        ActionLinks::ObserveTime({1}, 0, time);
        Take();
    };
    const auto send = [&](const RE::BSFixedString& event) {
        const auto slip = Open(1, event.value, Source::kEvent);
        ActionLinks::ObserveEvent({1}, event, slip);
        return slip->Id();
    };
    const auto update = [] { ActionLinks::Update(0.01f); };
    const auto is = [](const Record& r, std::uint64_t id, Outcome outcome, Reason reason = Reason::kNone) {
        return r.id == id && r.outcome == outcome && r.reason == reason;
    };
    // Two outcomes of one frame may come in either order: each is there, once.
    const auto once = [&](const std::vector<Record>& all, std::uint64_t of, Outcome outcome, Reason reason) {
        return std::count_if(all.begin(), all.end(),
                   [&](const Record& r) { return r.id == of && r.outcome != Outcome::kBuffered; }) == 1 &&
               std::any_of(all.begin(), all.end(), [&](const Record& r) { return is(r, of, outcome, reason); });
    };
    // Kept, then started as the window opens.
    begin(0.3f);
    auto id = send(light);
    update();
    auto told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kBuffered) && told[0].npc == 1);
    Tick(0.25f);
    ActionLinks::ObserveEvent({1}, open);
    update();
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kStarted) && told[0].action == 1 && told[0].from == 0);
    assert(told[0].waited > 0.24f && told[0].waited < 0.26f && told[0].event == "attackStart");
    // In the open window: started at once, never kept.
    begin(0.3f);
    ActionLinks::ObserveEvent({1}, open);
    id = send(light);
    update();
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kStarted));
    // Too early, after the window, and kept until it closed.
    begin(0.1f);
    id = send(light);
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kDropped, Reason::kTooEarly));
    ActionLinks::ObserveEvent({1}, close);
    id = send(light);
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kDropped, Reason::kWindowClosed));
    begin(0.3f);
    id = send(light);
    ActionLinks::ObserveEvent({1}, close);
    told = Take();
    assert(told.size() == 2 && is(told[1], id, Outcome::kDropped, Reason::kWindowClosed));
    // The same event again takes the first one's place; an event the graph gives back (no receipt) does not.
    begin(0.3f);
    id = send(light);
    const auto second = send(light);
    ActionLinks::ObserveEvent({1}, light);
    ActionLinks::ObserveEvent({1}, open);
    update();
    told = Take();
    assert(told.size() == 4 && is(told[0], id, Outcome::kBuffered));
    assert(is(told[1], id, Outcome::kDropped, Reason::kReplaced));
    assert(is(told[2], second, Outcome::kBuffered) && is(told[3], second, Outcome::kStarted));
    // Another transition goes first: what waited in the source's other windows was replaced.
    begin(0.3f);
    specs[0].links[1].openEvent = "PowerOpen";
    ActionLinks::Begin({1}, 0, false, false);
    ActionLinks::ObserveTime({1}, 0, 0.3f);
    id = send(power);
    const auto first = send(light);
    ActionLinks::ObserveEvent({1}, open);
    update();
    ActionLinks::End({1}, 0);
    told = Take();
    assert(told.size() == 4 && once(told, first, Outcome::kStarted, Reason::kNone));
    assert(once(told, id, Outcome::kDropped, Reason::kReplaced));
    // Conditions, a graph that refuses, the action ending, the NPC cancelled, a load.
    begin(0.3f);
    ActionLinks::ObserveEvent({1}, open);
    Actions::flowSelection = -1;
    id = send(light);
    update();
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kDropped, Reason::kConditions));
    begin(0.3f);
    ActionLinks::ObserveEvent({1}, open);
    runners[1][1].accept = false;
    specs[0].clips = specs[1].clips = {0};
    id = send(light);
    update();
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kDropped, Reason::kRefused));
    begin(0.3f);
    id = send(light);
    ActionLinks::End({1}, 0);
    told = Take();
    assert(told.size() == 2 && is(told[1], id, Outcome::kDropped, Reason::kInterrupted));
    begin(0.3f);
    id = send(light);
    ActionLinks::Cancel({1});
    told = Take();
    assert(told.size() == 2 && is(told[1], id, Outcome::kDropped, Reason::kInterrupted));
    begin(0.3f);
    id = send(light);
    {
        const ResetScope reset;
        ActionLinks::ResetOnLoad();
    }
    told = Take();
    assert(told.size() == 2 && is(told[1], id, Outcome::kDropped, Reason::kReset));
    // A cooldown.
    begin(0.3f);
    specs[0].links[0].cooldown = 5.0f;
    ActionLinks::Begin({1}, 0, false, false);
    ActionLinks::ObserveEvent({1}, open);
    send(light);
    update();
    ActionLinks::Begin({1}, 0, false, false);
    ActionLinks::ObserveEvent({1}, open);
    Take();
    id = send(light);
    update();
    told = Take();
    assert(told.size() == 1 && is(told[0], id, Outcome::kDropped, Reason::kCooldown));
    // The NPC's own choice (on="npc") goes as the window opens: told as its own, and what waited was replaced.
    begin(0.3f);
    {
        ActionLinkSpec own;
        own.action = "A";
        own.onNpc = true;
        own.openEvent = "Open";
        own.openAt = own.closeAt = -1;
        specs[0].links[1].openEvent = "PowerOpen";
        specs[0].links.push_back(own);
    }
    ActionLinks::Begin({1}, 0, false, false);
    ActionLinks::ObserveTime({1}, 0, 0.3f);
    id = send(power);
    ActionLinks::ObserveEvent({1}, open);
    update();
    ActionLinks::End({1}, 0);
    told = Take();
    assert(told.size() == 3 && is(told[0], id, Outcome::kBuffered));
    assert(std::any_of(told.begin(), told.end(), [](const Record& r) {
        return r.outcome == Outcome::kStarted && r.source == Source::kSelf && r.event.empty();
    }));
    assert(once(told, id, Outcome::kDropped, Reason::kReplaced));
    // Its choice that starts nothing, an event nothing listens to, and an ending transition: nothing is told.
    begin(0.3f);
    send(RE::BSFixedString("moveStart"));
    specs[0].links[0].end = true;
    ActionLinks::Begin({1}, 0, false, false);
    ActionLinks::ObserveTime({1}, 0, 0.3f);
    send(light);
    Receipts::Open(1, {}, Source::kSelf);
    ActionLinks::ObserveEvent({1}, open);
    update();
    assert(Take().empty());
    // Without a listener there are no receipts, but a sender still gets its id.
    SetListening(false);
    assert(!Receipts::Open(1, "attackStart", Source::kEvent) && Receipts::Open(1, "attackStart", Source::kSend));
    assert(Take().empty());
}
int main() {
    Setup("", false);
    specs[0].links[0].action = "OtherPair";
    Press();
    assert(runners[1][3].starts == 1 && runners[1][3].pairedTarget == RE::ActorHandle{2});
    Setup("", false);
    specs[0].links[0].action = "OtherPair";
    runners[1][3].pairTargetValid = false;
    Press();
    assert(runners[1][0].exits == 0 && runners[1][3].starts == 0);
    Setup("", false);
    Actions::flowSelection = -1;
    Press();
    assert(runners[1][0].exits == 0 && runners[1][1].starts == 0 && PairedSession::cancellations == 0);
    Setup("", false);
    Actions::flowSelection = 2;
    Press();
    assert(runners[1][1].starts == 0 && runners[1][2].starts == 1);
    Setup();
    specs[0].links[0].event = "PartnerBranch";
    ActionLinks::Begin({1}, 0, true, true, {2});
    ActionLinks::ObserveEvent({3}, RE::BSFixedString("PartnerBranch"));
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 0);
    ActionLinks::ObserveEvent({2}, RE::BSFixedString("PartnerBranch"));
    ActionLinks::ObserveEvent({1}, RE::BSFixedString("PartnerBranch"));
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 1 && runners[2][2].starts == 1);
    ActionLinks::ObserveEvent({2}, RE::BSFixedString("PartnerBranch"));
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 1);
    DirectLinkRetirement early;
    assert(!early.Deactivate());  // Old clip ended: wait before releasing source slots.
    assert(early.Commit());       // New clip activated: source may now retire.
    DirectLinkRetirement late;
    assert(!late.Commit());     // New clip activated: do not reuse the old runner yet.
    assert(late.Deactivate());  // Late callback retires the old runner, not the destination.
    early = {};
    late = {};
    assert(!early.committed && !early.deactivated && !late.committed && !late.deactivated);
    Setup();
    Press();
    assert(PairedSession::cancellations == 1 && runners[1][1].starts == 1 && runners[2][2].starts == 1);
    assert(PairedSession::status.phase == PairedSession::Phase::kStopping);
    assert(PairedSession::handoffs == 1 && PairedSession::completions == 1);
    assert(!ActionLinks::HasPendingTransition({1}));  // Immediate handoff has no pending gap.
    assert(PairedSession::actorStarted && PairedSession::partnerStarted);
    Release();
    assert(runners[1][1].starts == 1 && runners[2][2].starts == 1 && runners[3][2].starts == 0);

    Setup();
    runners[2][2].preflight = false;
    Press();
    assert(PairedSession::cancellations == 0);  // Invalid partner leaves the pair running.
    runners[2][2].preflight = true;
    ActionLinks::Input(9, false);
    ActionLinks::Update(0.01f);
    Release();
    assert(runners[2][2].starts == 1);  // The window can accept a later valid input.

    Setup();
    runners[2][2].condition = false;
    Press();
    assert(runners[1][1].starts == 0 && runners[2][2].starts == 0);
    assert(PairedSession::completions == 1 && !PairedSession::actorStarted && !PairedSession::partnerStarted);
    Setup();
    RE::actors[2].exists = false;
    Press();
    assert(runners[1][1].starts == 0 && runners[3][2].starts == 0);  // Never retarget a nearby actor.
    Setup();
    RE::actors[2].ragdoll = true;
    Press();
    assert(runners[1][1].starts == 0);
    Setup();
    PairedSession::allowHandoff = false;
    Press();
    assert(runners[1][1].starts == 0);
    Setup();
    ActionLinks::Begin({1}, 0, true, true);
    ActionLinks::Input(9, false);
    ActionLinks::ResetOnLoad();
    Release();
    assert(runners[1][1].starts == 0);

    Setup();
    runners[2][2].accept = false;
    Press();
    Release();
    assert(runners[1][1].starts == 0);
    Setup();
    runners[1][1].accept = false;
    Press();
    Release();
    assert(runners[2][2].starts == 1 && runners[2][2].exits == 1);
    assert(PairedSession::completions == 1 && !PairedSession::actorStarted && PairedSession::partnerStarted);
    Setup("A");
    Press();
    Release();
    assert(runners[1][1].starts == 1 && runners[2][1].starts == 1);
    Setup("");
    Press();
    Release();
    assert(runners[1][1].starts == 1 && runners[2][2].starts == 0);
    Setup("Missing");
    Press();
    assert(PairedSession::cancellations == 0);
    Setup("OtherPair");
    Press();
    assert(PairedSession::cancellations == 0);
    Setup("B", false);
    Press();
    assert(runners[1][0].exits == 0);
    Setup("", false);
    Press();
    assert(runners[1][0].exits == 1 && runners[1][1].starts == 1);
    Setup("", false);
    specs[0].links[0].action = "OtherPair";
    Press();
    assert(runners[1][3].starts == 1);
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    Release();
    assert(runners[1][3].starts == 1);
    // Paired destinations retain their existing cleanup wait and cancellation guards.
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    assert(ActionLinks::HasPendingTransition({1}) && ActionLinks::HasPendingTransition({2}));
    assert(!ActionLinks::HasPendingTransition({3}));
    ActionLinks::Update(8.1f);
    assert(!ActionLinks::HasPendingTransition({1}) && !ActionLinks::HasPendingTransition({2}));
    assert(runners[1][3].starts == 0);
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    ++PairedSession::status.ticket.request;
    Release();
    assert(runners[1][3].starts == 0);
    assert(!ActionLinks::HasPendingTransition({1}));
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    ActionLinks::ResetOnLoad();
    Release();
    assert(runners[1][3].starts == 0);
    assert(!ActionLinks::HasPendingTransition({1}));
    Setup();
    PairedSession::status.initiator.actor = {2};
    PairedSession::status.target.actor = {1};
    specs[0].links[0].event = "Branch";
    ActionLinks::Begin({2}, 0, true, false);
    ActionLinks::ObserveEvent({2}, RE::BSFixedString("Branch"));
    ActionLinks::Update(0.01f);
    PairedSession::status.phase = PairedSession::Phase::kIdle;
    ActionLinks::End({2}, 0);
    ActionLinks::Update(0.21f);
    assert(runners[2][1].starts == 1 && runners[1][2].starts == 1);  // Roles are independent of player identity.
    // 10-29: an event a running action has a transition on is that transition's, as a key is (an event start on it
    // is ignored), for the actor playing it and its pair partner, until the action ends; a key transition claims none.
    Setup("", false);
    specs[0].links[0].key = 0;
    specs[0].links[0].event = "blockHitStart";
    assert(!ActionLinks::ClaimsEvent({1}, RE::BSFixedString("blockHitStart")));
    ActionLinks::Begin({1}, 0, false, true);
    assert(ActionLinks::ClaimsEvent({1}, RE::BSFixedString("blockHitStart")));
    assert(!ActionLinks::ClaimsEvent({1}, RE::BSFixedString("other")));
    assert(!ActionLinks::ClaimsEvent({2}, RE::BSFixedString("blockHitStart")));
    assert(!ActionLinks::ClaimsEvent({1}, RE::BSFixedString("")));
    ActionLinks::End({1}, 0);
    assert(!ActionLinks::ClaimsEvent({1}, RE::BSFixedString("blockHitStart")));
    Setup();
    specs[0].links[0].event = "PartnerBranch";
    ActionLinks::Begin({1}, 0, true, true, {2});
    assert(ActionLinks::ClaimsEvent({2}, RE::BSFixedString("PartnerBranch")));
    Setup("", false);
    ActionLinks::Begin({1}, 0, false, true);
    assert(!ActionLinks::ClaimsEvent({1}, RE::BSFixedString("blockHitStart")));
    // <Transition end="true"> (1.0.8): its trigger ends the source through its exit; nothing starts.
    Setup("", false);
    specs[0].links[0] = {};
    specs[0].links[0].end = true;
    specs[0].links[0].event = "Stop";
    ActionLinks::Begin({1}, 0, false, true);
    ActionLinks::ObserveEvent({1}, RE::BSFixedString("Other"));
    ActionLinks::Update(.01f);
    assert(runners[1][0].exits == 0);
    ActionLinks::ObserveEvent({1}, RE::BSFixedString("Stop"));
    ActionLinks::Update(.01f);
    assert(runners[1][0].exits == 1);
    for (int action = 1; action < 4; ++action) assert(runners[1][action].starts == 0);
    assert(!ActionLinks::HasPendingTransition({1}));
    // By a key too, beside a transition that goes somewhere on another key.
    Setup("", false);
    specs[0].links[0].partnerAction.clear();
    specs[0].links.push_back({});
    specs[0].links[1].end = true;
    specs[0].links[1].key = 7;
    ActionLinks::Begin({1}, 0, false, true);
    ActionLinks::Input(7, false);
    ActionLinks::Update(.01f);
    assert(runners[1][0].exits == 1 && runners[1][1].starts == 0);
    // The actual dispatcher bypasses ExitForLink for eligible ordinary nodes.
    Setup("", false);
    specs[0].clips = {0};
    specs[1].clips = {0};
    Press();
    assert(runners[1][0].exits == 0 && runners[1][1].starts == 1);
    assert(!ActionLinks::HasPendingTransition({1}));
    Setup("", false);
    specs[0].clips = {0};
    specs[1].clips = {0};
    runners[1][1].preflight = false;
    Press();
    assert(runners[1][0].exits == 0 && runners[1][1].starts == 0);
    Setup("", false);
    specs[0].clips = {0};
    specs[1].clips = {0};
    auto& timed = specs[0].links[0];
    timed.openAt = .5f;
    timed.closeAt = .1f;
    timed.closeRelativeToEnd = true;
    ActionLinks::Begin({1}, 0, false, true);
    ActionLinks::Input(9, false);
    ActionLinks::ObserveTime({1}, 0, .3f, 2);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 0);
    ActionLinks::ObserveTime({1}, 0, .6f, 2);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 1);
    // An end-based from (12-08, NBTP - MCO's charge: from="end-0.12"): an event before it waits, it goes once the clip
    // time reaches 0.12 s before the end. Closed at the start, though openAt is not after it.
    Setup("", false);
    specs[0].clips = {0};
    specs[1].clips = {0};
    specs[0].links[0].key = 0;
    specs[0].links[0].event = "MCO_ChargedAttack";
    specs[0].links[0].openAt = .12f;
    specs[0].links[0].openRelativeToEnd = true;
    ActionLinks::Begin({1}, 0, false, true);
    assert(ActionLinks::ClaimsEvent({1}, RE::BSFixedString("MCO_ChargedAttack")));
    ActionLinks::ObserveTime({1}, 0, .2f, 2);
    ActionLinks::ObserveEvent({1}, RE::BSFixedString("MCO_ChargedAttack"));
    ActionLinks::Update(.01f);
    ActionLinks::ObserveTime({1}, 0, 1.8f, 2);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 0);
    ActionLinks::ObserveTime({1}, 0, 1.9f, 2);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 1);
    // The action plays on past its Exit point only while such a transition is on its way (1.2.6): its event heard, its
    // window still to come, its checks holding.
    {
        const auto charge = [&](bool event) {
            Setup("", false);
            specs[0].clips = {0};
            specs[1].clips = {0};
            specs[0].links[0].key = 0;
            specs[0].links[0].event = "MCO_ChargedAttack";
            specs[0].links[0].openAt = .12f;
            specs[0].links[0].openRelativeToEnd = true;
            ActionLinks::Begin({1}, 0, false, true);
            ActionLinks::ObserveTime({1}, 0, .06f, .5f);
            if (event) ActionLinks::ObserveEvent({1}, RE::BSFixedString("MCO_ChargedAttack"));
            ActionLinks::Update(.01f);
            ActionLinks::ObserveTime({1}, 0, .2f, .5f);  // its Exit point, 0.3 s before the end
        };
        charge(false);
        assert(!ActionLinks::HoldsExit({1}, 0));  // a clip without the annotation leaves as ever
        charge(true);
        assert(ActionLinks::HoldsExit({1}, 0) && !ActionLinks::HoldsExit({1}, 1) && !ActionLinks::HoldsExit({2}, 0));
        const auto seed = Actions::requestSeeds.back();
        ActionLinks::ObserveTime({1}, 0, .39f, .5f);
        assert(ActionLinks::HoldsExit({1}, 0));  // the window's time reached, its transition goes in Update
        ActionLinks::Update(.01f);
        assert(runners[1][1].starts == 1);
        for (const auto s : Actions::requestSeeds) assert(s == seed);  // one roll, however often it was read
        // The key let go on the way: the action leaves at once.
        charge(true);
        assert(ActionLinks::HoldsExit({1}, 0));
        Actions::refusedFlows = {1};
        assert(!ActionLinks::HoldsExit({1}, 0));
        // The checks fail as the window opens: it does not hold the action any longer.
        ActionLinks::ObserveTime({1}, 0, .39f, .5f);
        ActionLinks::Update(.01f);
        Actions::refusedFlows.clear();
        assert(runners[1][1].starts == 0 && !ActionLinks::HoldsExit({1}, 0));
        // A window counted from the start is none of this.
        charge(true);
        Setup("", false);
        specs[0].links[0].event = "MCO_ChargedAttack";
        specs[0].links[0].openAt = 1.0f;
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::ObserveTime({1}, 0, .2f, .5f);
        ActionLinks::ObserveEvent({1}, RE::BSFixedString("MCO_ChargedAttack"));
        assert(!ActionLinks::HoldsExit({1}, 0));
    }
    // Rapid G presses remain owned by stage 2 after stage 1 retires.
    Setup("", false);
    for (int i = 0; i < 3; ++i) {
        specs[i].clips = {0};
        ActionLinkSpec link;
        link.action = specs[(i + 1) % 3].id;
        link.key = 9;
        link.openAt = .45f;
        specs[i].links = {link};
    }
    ActionLinks::Begin({1}, 0, false, true);
    for (int cycle = 0; cycle < 12; ++cycle) {
        const int stage = cycle % 3, next = (stage + 1) % 3;
        const int before = runners[1][next].starts;
        for (int press = 0; press < 20; ++press) {
            assert(ActionLinks::Input(9, false).claimed);
            assert(ActionLinks::Input(9, false, GameControl::kNone, ActionLinks::InputPhase::kUp).claimed);
            ActionLinks::ObserveTime({1}, stage, .01f * press, 2);
            ActionLinks::Update(.01f);
            assert(runners[1][next].starts == before);
        }
        ActionLinks::ObserveTime({1}, stage, .5f, 2);
        ActionLinks::Update(.01f);
        assert(runners[1][next].starts == before + 1);
        // Model the production activation/retirement callbacks.
        ActionLinks::Begin({1}, next, false, true);
        ActionLinks::End({1}, stage);
        assert(ActionLinks::Input(9, false, GameControl::kNone, ActionLinks::InputPhase::kUp).claimed);
        assert(!ActionLinks::Input(10, false).claimed);  // Unrelated dodge key remains available.
        assert(!ActionLinks::Input(9, true).claimed);    // Device namespaces remain distinct.
    }
    ActionLinks::End({1}, 0);
    assert(!ActionLinks::Input(9, false).claimed);

    // Non-buffered windows still reserve the key outside their acceptance range.
    Setup("", false);
    specs[0].clips = {0};
    specs[1].clips = {0};
    specs[0].links[0].openAt = .5f;
    specs[0].links[0].closeAt = 1;
    specs[0].links[0].buffered = false;
    ActionLinks::Begin({1}, 0, false, true);
    assert(ActionLinks::Input(9, false).claimed);
    ActionLinks::ObserveTime({1}, 0, .6f, 2);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 0);  // Early press was claimed but not buffered.
    assert(ActionLinks::Input(9, false, GameControl::kNone, ActionLinks::InputPhase::kUp).claimed);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 0);  // Key-up does not trigger the link.
    ActionLinks::ObserveTime({1}, 0, 1.1f, 2);
    ActionLinks::Update(.01f);
    assert(ActionLinks::Input(9, false).claimed);
    ActionLinks::Update(.01f);
    assert(runners[1][1].starts == 0);
    ActionLinks::ResetOnLoad();
    assert(!ActionLinks::Input(9, false).claimed);

    // Pending pair cleanup retains ownership even after the source entry ends.
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    ActionLinks::End({1}, 0);
    assert(ActionLinks::Input(9, false).claimed);
    assert(ActionLinks::Input(9, false, GameControl::kNone, ActionLinks::InputPhase::kUp).claimed);
    assert(!ActionLinks::Input(10, false).claimed);
    ActionLinks::Update(8.1f);
    assert(!ActionLinks::Input(9, false).claimed);
    Setup("", false);
    ActionLinks::Begin({2}, 0, false, false);
    assert(!ActionLinks::Input(9, false).claimed);  // NPC links do not own player input.
    Setup("", false);
    specs[0].links[0].gamepad = 8;
    ActionLinks::Begin({1}, 0, false, true);
    assert(ActionLinks::Input(8, true, GameControl::kNone, ActionLinks::InputPhase::kUp).claimed);
    assert(!ActionLinks::Input(8, false).claimed);
    assert(!ActionLinks::Input(0, false).claimed);
    // A game control (0.12.292): any device's press of that control, and only that control, is the transition's.
    Setup("", false);
    specs[0].links[0].key = 0;
    specs[0].links[0].control = GameControl::kJump;
    ActionLinks::Begin({1}, 0, false, true);
    {
        const auto keyboard = ActionLinks::Input(57, false, GameControl::kJump);
        assert(keyboard.claimed && keyboard.taken);
    }
    assert(ActionLinks::Input(32768, true, GameControl::kJump).taken);
    assert(!ActionLinks::Input(57, false).claimed);                        // The same key without the control.
    assert(!ActionLinks::Input(42, false, GameControl::kSprint).claimed);  // Another control.
    Setup("");
    specs[0].links[0].action = "OtherPair";
    PairRootRuntime::busy = true;
    Press();
    Release();
    assert(runners[1][3].starts == 0 && ActionLinks::HasPendingTransition({1}));
    PairRootRuntime::busy = false;
    ActionLinks::Update(.01f);
    assert(runners[1][3].starts == 1 && !ActionLinks::HasPendingTransition({1}));
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    Release();
    assert(Actions::requestSeeds.size() == 2 && Actions::requestSeeds[0] != 0 &&
           Actions::requestSeeds[0] == Actions::requestSeeds[1]);
    const auto previousSeed = Actions::requestSeeds[0];
    Setup("");
    specs[0].links[0].action = "OtherPair";
    Press();
    Release();
    assert(Actions::requestSeeds.size() == 2 && Actions::requestSeeds[0] != previousSeed &&
           Actions::requestSeeds[0] == Actions::requestSeeds[1]);
    // An event QTE's result in a pair (0.12.264): the pair hands both over from either role.
    Setup();
    ActionLinks::Begin({1}, 0, true, true);
    assert(ActionLinks::RequestHandoff({1}, 1, 2));
    ActionLinks::Update(0.01f);
    assert(runners[1][1].starts == 1 && runners[2][2].starts == 1 && PairedSession::handoffs == 1);
    Setup();
    ActionLinks::Begin({1}, 0, true, false);  // the NPC leads, the player is the victim
    assert(ActionLinks::RequestHandoff({2}, 1, 2));
    ActionLinks::Update(0.01f);
    assert(runners[2][1].starts == 1 && runners[1][2].starts == 1);
    Setup();
    ActionLinks::Begin({1}, 0, true, false);
    assert(ActionLinks::RequestHandoff({2}, -1, 1));  // only the partner named: it leaves, the player is released
    ActionLinks::Update(0.01f);
    assert(runners[1][1].starts == 1 && runners[2][1].starts == 0);
    Setup();
    ActionLinks::Begin({1}, 0, true, true);
    PairedSession::status.phase = PairedSession::Phase::kIdle;
    assert(!ActionLinks::RequestHandoff({1}, 1, 2));  // no pair: the caller starts the player's action itself
    Setup();
    assert(!ActionLinks::RequestHandoff({3}, 1, 2));  // not in this pair
    Setup();  // a pair without connections (no link entry): the session names its action (0.12.265)
    specs[0].links.clear();
    ActionLinks::Begin({1}, 0, true, false);
    assert(ActionLinks::RequestHandoff({2}, 1, 2));
    ActionLinks::Update(0.01f);
    assert(runners[2][1].starts == 1 && runners[1][2].starts == 1);
    Setup();
    ActionLinks::Begin({1}, 0, true, true);
    assert(ActionLinks::RequestHandoff({1}, 1, 2));
    ActionLinks::ResetOnLoad();
    ActionLinks::Update(0.01f);
    assert(runners[1][1].starts == 0);  // a load drops a request
    // Charge (10-30). on="end" goes at the end; on="release" once its key is up, a state: let go before the window
    // opens, it goes as it opens. An NPC holds until a forced release (a loop's maxHold). An end or forced release
    // whose destination cannot start ends its source; a player's release that cannot start leaves it playing.
    const auto charge = [](ActionLinkSpec link) {
        Setup("", false);
        HeldKeys::Get().Reset();
        specs[0].clips = {0};
        specs[1].clips = {0};
        link.action = "A";
        specs[0].links = {link};
    };
    using HeldSource = HeldKeys::Source;
    const HeldKeys::Key g{HeldSource::kKey, 34};
    {
        ActionLinkSpec end;
        end.onEnd = true;
        charge(end);
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0);
        assert(ActionLinks::ReachedEnd({1}, 0));
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 1 && runners[1][0].exits == 0);
        Setup("", false);
        ActionLinks::Begin({1}, 0, false, true);
        assert(!ActionLinks::ReachedEnd({1}, 0) && !ActionLinks::ForceRelease({1}, 0));  // a key transition only
    }
    {
        ActionLinkSpec release;
        release.onRelease = true;
        release.openAt = 1.0f;
        charge(release);
        HeldKeys::Get().Press(g, 0);
        HeldKeys::Get().SetChain(g, 0);
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::ObserveTime({1}, 0, 0.5f);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0);  // held
        HeldKeys::Get().Release(g, 0.5f);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0);  // let go before the window opens
        ActionLinks::ObserveTime({1}, 0, 1.0f);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 1);  // it goes as the window opens
    }
    {
        ActionLinkSpec release;
        release.onRelease = true;
        release.key = 34;  // its own key, not the one that started the action
        charge(release);
        HeldKeys::Get().Press(g, 0);
        ActionLinks::Begin({1}, 0, false, true);
        assert(!ActionLinks::Input(34, false).claimed);  // a release transition takes no press
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0);
        HeldKeys::Get().Release(g, 0.3f);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 1);
    }
    {
        ActionLinkSpec release;
        release.onRelease = true;
        charge(release);
        ActionLinks::Begin({1}, 0, false, false);  // an NPC: no key
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0);
        assert(ActionLinks::ForceRelease({1}, 0));
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 1);
    }
    {
        ActionLinkSpec end;
        end.onEnd = true;
        charge(end);
        runners[1][1].preflight = false;
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::ReachedEnd({1}, 0);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0 && runners[1][0].exits == 1);  // the source ends as an exit would
        ActionLinkSpec release;
        release.onRelease = true;
        charge(release);  // no key holds: the player's release goes at once
        runners[1][1].preflight = false;
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0 && runners[1][0].exits == 0);  // a release that cannot go: plays on
        charge(release);
        runners[1][1].preflight = false;
        ActionLinks::Begin({1}, 0, false, false);
        ActionLinks::ForceRelease({1}, 0);
        ActionLinks::Update(0.01f);
        assert(runners[1][0].exits == 1);  // a forced one (a loop's maxHold): the source ends
    }
    // on="move" (10-31): a movement key's press as a key transition takes its key's, buffered before the window; a key
    // held as the window opens counts as buffered. The card reads the direction held, else the one pressed. An NPC's
    // never goes.
    {
        constexpr int kNone = 4;
        ActionLinkSpec move;
        move.onMove = true;
        move.openAt = 0.5f;
        // In a charge: the key that started the action (g) is down.
        const auto begin = [&](ActionLinkSpec link, int direction) {
            charge(link);
            HeldKeys::Get().Press(g, 0.0f);
            HeldKeys::Get().SetChain(g, 0.0f);
            HeldKeys::Get().SetMoveDirection(direction);
            ActionLinks::Begin({1}, 0, false, true);
            ActionLinks::ObserveTime({1}, 0, 0.1f, 1.0f);
            ActionLinks::Update(0.01f);
        };
        const auto at = [](float time, int direction) {
            HeldKeys::Get().SetMoveDirection(direction);
            ActionLinks::ObserveTime({1}, 0, time, 1.0f);
            ActionLinks::Update(0.01f);
        };
        // The short press that started it is up before the window: no second one.
        begin(move, kNone);
        assert(!ActionLinks::Input(9, false).claimed);  // no key of its own
        at(0.6f, kNone);
        assert(runners[1][1].starts == 0);
        // A tap before the window (buffered) goes as it opens, with the tapped direction for the card.
        begin(move, kNone);
        at(0.2f, 2);
        at(0.3f, kNone);
        at(0.4f, kNone);
        assert(runners[1][1].starts == 0);  // not open yet
        at(0.6f, kNone);
        assert(runners[1][1].starts == 1 && Actions::resolvedMovement == 2);
        // Held through the window's opening (the key that started it, still down): goes, reading it.
        begin(move, 3);
        at(0.4f, 3);
        assert(runners[1][1].starts == 0);
        at(0.6f, 3);
        assert(runners[1][1].starts == 1 && Actions::resolvedMovement == 3);
        // A press inside the open window goes at once, reading the direction held.
        begin(move, kNone);
        at(0.6f, kNone);
        assert(runners[1][1].starts == 0);
        at(0.7f, 0);
        assert(runners[1][1].starts == 1 && Actions::resolvedMovement == 0);
        // Without the buffer: a key held as the window opens does not go, a fresh press in it does.
        auto unbuffered = move;
        unbuffered.buffered = false;
        begin(unbuffered, 1);
        at(0.6f, 1);
        at(0.7f, 1);
        assert(runners[1][1].starts == 0);
        at(0.75f, kNone);
        at(0.8f, 1);
        assert(runners[1][1].starts == 1);
        // A tap before an unbuffered window is not kept.
        begin(unbuffered, kNone);
        at(0.2f, 2);
        at(0.3f, kNone);
        at(0.6f, kNone);
        assert(runners[1][1].starts == 0);
        // A closed window takes nothing.
        auto closing = move;
        closing.closeAt = 0.8f;
        begin(closing, kNone);
        at(0.85f, 2);
        assert(runners[1][1].starts == 0);
        // An NPC's never goes.
        charge(move);
        HeldKeys::Get().SetMoveDirection(0);
        ActionLinks::Begin({1}, 0, false, false);
        at(0.6f, 0);
        assert(runners[1][1].starts == 0);
        // Outside a charge (its key up, as a dodge's tapped key): no movement key goes, and a buffered one is dropped.
        begin(move, 3);
        HeldKeys::Get().Release(g, 0.2f);
        at(0.6f, 3);
        at(0.7f, kNone);
        at(0.8f, 2);
        assert(runners[1][1].starts == 0);
        begin(move, kNone);
        at(0.2f, 2);
        at(0.3f, kNone);
        HeldKeys::Get().Release(g, 0.35f);
        at(0.4f, kNone);
        HeldKeys::Get().Press(g, 0.45f);
        at(0.6f, kNone);
        assert(runners[1][1].starts == 0);
        // A loop's window opens again every cycle: a press in the cycle goes then.
        begin(move, kNone);
        at(0.6f, kNone);
        at(0.95f, kNone);
        at(0.05f, kNone);  // cycle 2
        at(0.3f, 1);
        assert(runners[1][1].starts == 0);
        at(0.6f, 1);
        assert(runners[1][1].starts == 1 && Actions::resolvedMovement == 1);
        HeldKeys::Get().SetMoveDirection(-1);
    }
    // The same action again (10-31): its runner restarts the clip; a loop moving the same way plays on.
    {
        ActionLinkSpec self;
        self.onMove = true;
        self.action = "Pair";
        charge(self);
        specs[0].links[0].action = "Pair";
        HeldKeys::Get().Press(g, 0.0f);
        HeldKeys::Get().SetChain(g, 0.0f);
        HeldKeys::Get().SetMoveDirection(2);
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::Update(0.01f);
        assert(runners[1][0].restarts == 1 && runners[1][0].starts == 0 && runners[1][0].exits == 0);
        charge(self);
        specs[0].links[0].action = "Pair";
        specs[0].loop.enabled = true;
        HeldKeys::Get().Press(g, 0.0f);
        HeldKeys::Get().SetChain(g, 0.0f);
        HeldKeys::Get().SetMoveDirection(2);
        ActionLinks::Begin({1}, 0, false, true);
        ActionLinks::Update(0.01f);
        assert(runners[1][0].restarts == 0 && runners[1][0].exits == 0);
        // A key transition into a loop's own action restarts it.
        ActionLinkSpec key;
        key.key = 9;
        key.action = "Pair";
        charge(key);
        specs[0].links[0].action = "Pair";
        specs[0].loop.enabled = true;
        ActionLinks::Begin({1}, 0, false, true);
        assert(ActionLinks::Input(9, false).taken);
        ActionLinks::Update(0.01f);
        assert(runners[1][0].restarts == 1);
        HeldKeys::Get().SetMoveDirection(-1);
    }
    // press="tap|double|hold" (1.0.8): one key carries a transition of each kind, told apart as a start's key is.
    {
        using Phase = ActionLinks::InputPhase;
        using HeldKeys::Source;
        const HeldKeys::Key held{Source::kKey, 9};
        ActionLinks::SetPressTiming({0.2f, 0.25f});
        const auto kinds = [] {
            Setup("", false);
            specs[0].clips = {0};
            specs[1].clips = {0};
            specs[2].clips = {0};
            ActionLinkSpec twice, once, long_;
            twice.key = once.key = long_.key = 9;
            twice.press = PressKinds::Press::kDouble;
            twice.action = "A";
            once.press = PressKinds::Press::kTap;
            once.action = "B";
            long_.press = PressKinds::Press::kHold;
            long_.action = "B";
            specs[0].links = {twice, once, long_};
            HeldKeys::Get().Reset();
            ActionLinks::Begin({1}, 0, false, true);
        };
        float now = 10;
        const auto down = [&] {
            HeldKeys::Get().Press(held, now);
            return ActionLinks::Input(9, false, GameControl::kNone, Phase::kDown, now);
        };
        const auto up = [&] {
            HeldKeys::Get().Release(held, now);
            return ActionLinks::Input(9, false, GameControl::kNone, Phase::kUp, now);
        };
        const auto frames = [&](float seconds) {
            for (float t = 0; t < seconds - 1e-4f; t += 0.01f) {
                now += 0.01f;
                ActionLinks::Update(0.01f);
            }
        };
        // Two quick presses: the double goes at the second press, and the first alone went nowhere.
        kinds();
        auto first = down();
        assert(first.claimed && first.kept && !first.taken);
        frames(0.05f);
        up();
        frames(0.05f);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 0);
        assert(down().kept);
        frames(0.02f);
        assert(runners[1][1].starts == 1 && runners[1][2].starts == 0);
        // One short press: the tap goes once the double window has run out, not before.
        kinds();
        down();
        frames(0.05f);
        up();
        frames(0.2f);
        assert(runners[1][2].starts == 0);
        frames(0.1f);
        assert(runners[1][2].starts == 1 && runners[1][1].starts == 0);
        // A press held: the hold goes at the hold time, without its release.
        kinds();
        down();
        frames(0.15f);
        assert(runners[1][2].starts == 0);
        frames(0.1f);
        assert(runners[1][2].starts == 1 && runners[1][1].starts == 0);
        // A key already down when the action began is not a press of it: its release goes nowhere.
        kinds();
        HeldKeys::Get().Press(held, now);
        up();
        frames(0.4f);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 0);
        // A leaving source (its exit sent, its clip still blending): no transition goes; the double is handed to the
        // input sink, once, for what the key starts when pressed that way.
        kinds();
        runners[1][0].leaving = true;
        down();
        frames(0.05f);
        up();
        frames(0.05f);
        down();
        frames(0.02f);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 0);
        // The first press at once, for the starts on a key's press; then the double it turned out to be.
        const auto forwards = ActionLinks::TakeForwards();
        assert(forwards.size() == 2 && forwards[0].key == held && forwards[0].press == PressKinds::Press::kDown);
        assert(forwards[1].key == held && forwards[1].press == PressKinds::Press::kDouble);
        assert(ActionLinks::TakeForwards().empty());
        // A start took that first press: it is told apart no further (no tap follows its release).
        kinds();
        runners[1][0].leaving = true;
        down();
        ActionLinks::DropPress(held);
        frames(0.05f);
        up();
        frames(0.4f);
        assert(ActionLinks::TakeForwards().size() == 1);
        // The source ended while a press was told apart (a move cancel without a blend): the press lives on and
        // goes to the key's starts as the kind it turns out to be. A tap:
        kinds();
        down();
        frames(0.05f);
        ActionLinks::End({1}, 0);
        assert(up().claimed);
        frames(0.2f);
        assert(ActionLinks::TakeForwards().empty());
        frames(0.1f);
        auto orphaned = ActionLinks::TakeForwards();
        assert(orphaned.size() == 1 && orphaned[0].key == held && orphaned[0].press == PressKinds::Press::kTap);
        assert(orphaned[0].downAt < now - 0.3f);
        // A hold, at its hold time counted from the press:
        kinds();
        down();
        frames(0.1f);
        ActionLinks::End({1}, 0);
        frames(0.05f);
        assert(ActionLinks::TakeForwards().empty());
        frames(0.1f);
        orphaned = ActionLinks::TakeForwards();
        assert(orphaned.size() == 1 && orphaned[0].press == PressKinds::Press::kHold);
        // A double whose second press comes after the end; nothing follows it, and a later press is a new one.
        kinds();
        down();
        frames(0.05f);
        up();
        ActionLinks::End({1}, 0);
        frames(0.05f);
        assert(down().claimed);
        orphaned = ActionLinks::TakeForwards();
        assert(orphaned.size() == 1 && orphaned[0].press == PressKinds::Press::kDouble);
        frames(0.05f);
        up();
        frames(0.4f);
        assert(ActionLinks::TakeForwards().empty());
        assert(!down().claimed);
        up();
        // A press already settled when the source ended is not carried, and loading drops one that is.
        kinds();
        down();
        frames(0.3f);
        ActionLinks::End({1}, 0);
        frames(0.4f);
        assert(ActionLinks::TakeForwards().empty());
        up();
        kinds();
        down();
        ActionLinks::End({1}, 0);
        ActionLinks::ResetOnLoad();
        frames(0.4f);
        assert(ActionLinks::TakeForwards().empty());
        up();
        // A double alone on a game control: its presses are kept from the game, a single one goes nowhere.
        Setup("", false);
        specs[0].clips = {0};
        specs[1].clips = {0};
        specs[0].links[0].key = 0;
        specs[0].links[0].control = GameControl::kJump;
        specs[0].links[0].press = PressKinds::Press::kDouble;
        HeldKeys::Get().Reset();
        ActionLinks::Begin({1}, 0, false, true);
        const HeldKeys::Key jump{Source::kControl, static_cast<std::uint32_t>(GameControl::kJump)};
        HeldKeys::Get().Press(jump, now);
        assert(ActionLinks::Input(57, false, GameControl::kJump, Phase::kDown, now).kept);
        HeldKeys::Get().Release(jump, now);
        ActionLinks::Input(57, false, GameControl::kJump, Phase::kUp, now);
        frames(0.4f);
        assert(runners[1][1].starts == 0);
        HeldKeys::Get().Press(jump, now);
        ActionLinks::Input(57, false, GameControl::kJump, Phase::kDown, now);
        frames(0.05f);
        HeldKeys::Get().Release(jump, now);
        ActionLinks::Input(57, false, GameControl::kJump, Phase::kUp, now);
        frames(0.05f);
        HeldKeys::Get().Press(jump, now);
        assert(ActionLinks::Input(57, false, GameControl::kJump, Phase::kDown, now).kept);
        frames(0.02f);
        assert(runners[1][1].starts == 1);
        HeldKeys::Get().Reset();
    }
    {
        // Part actions (body=, 11-20 charge): a part source hands a full-body destination its start and blends out
        // over that action's enter blend; a full-body source exits for a part destination; a part's ending
        // transition and a part destination go to PartRunner, never a runner of the part action.
        const auto partSetup = [](bool sourcePart, bool targetPart) {
            Setup("", false);
            PartRunner::calls = {};
            specs[0].part = sourcePart;
            specs[1].part = targetPart;
            specs[1].enterBlend = 0.4f;
            runners[1][0].state = ActionRunner::State::kActive;
        };
        partSetup(true, false);
        Press();
        assert(runners[1][1].starts == 1 && runners[1][0].exits == 0);
        assert(PartRunner::calls.ends == 1 && PartRunner::calls.endAction == 0 && PartRunner::calls.endBlend == 0.4f);
        partSetup(false, true);
        Press();
        assert(runners[1][0].exits == 1 && runners[1][1].starts == 0);
        assert(PartRunner::calls.links == 1 && PartRunner::calls.linkSource == 0 && PartRunner::calls.linkTarget == 1);
        partSetup(false, true);
        PartRunner::calls.allow = false;  // the part layer refuses: the full-body source plays on
        Press();
        assert(runners[1][0].exits == 0 && PartRunner::calls.links == 0);
        partSetup(true, true);
        Press();
        assert(PartRunner::calls.links == 1 && runners[1][0].exits == 0 && runners[1][1].starts == 0);
        partSetup(true, false);
        specs[0].links[0] = {};
        specs[0].links[0].key = 9;
        specs[0].links[0].end = true;
        Press();
        assert(PartRunner::calls.ends == 1 && runners[1][0].exits == 0);
    }
    {
        // on="npc" (1.1.0): an NPC's own choice as its window opens, read with its combat target as the partner; the
        // first transition whose checks hold goes, once per opening. The player never takes one. And cooldowns.
        const auto npcSetup = [] {
            Setup("", false);
            Actions::refusedFlows.clear();
            specs[0].clips = {0};
            specs[1].clips = {0};
            specs[2].clips = {0};
            ActionLinkSpec power;
            power.action = "A";
            power.onNpc = true;
            power.openEvent = "WinOpen";
            power.openAt = -1;  // opened by its event only, as the parser writes it
            ActionLinkSpec light = power;
            light.action = "B";
            specs[0].links = {power, light};
            RE::actors[1].combat = true;
            RE::actors[1].runtime.currentCombatTarget = {2};
        };
        const auto open = [](bool player) {
            ActionLinks::Begin({1}, 0, false, player);
            ActionLinks::ObserveEvent({1}, RE::BSFixedString("WinOpen"));
            ActionLinks::Update(0.01f);
        };
        npcSetup();
        Actions::refusedFlows = {1};  // the power's checks do not hold
        ActionLinks::Begin({1}, 0, false, false);
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 0);  // its window is not open yet
        ActionLinks::ObserveEvent({1}, RE::BSFixedString("WinOpen"));
        ActionLinks::Update(0.01f);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 1);
        assert(Actions::resolvedPartner == RE::ActorHandle{2});
        ActionLinks::Update(0.01f);
        assert(runners[1][2].starts == 1);  // once per opening
        npcSetup();
        open(true);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 0);  // the player never takes one
        npcSetup();
        RE::actors[1].combat = false;
        open(false);
        assert(runners[1][1].starts == 0 && runners[1][2].starts == 0);  // out of combat: none
        npcSetup();
        specs[0].links.resize(1);
        specs[0].links[0].cooldown = 2.0f;
        open(false);
        open(false);
        assert(runners[1][1].starts == 1);  // again within its cooldown: not taken
        ActionLinks::Update(2.5f);
        open(false);
        assert(runners[1][1].starts == 2);
        // bufferFrom (1.1.0): an event before the window counts only from that clip time. The engine's power event of a
        // held press that already chained the hit comes 0.25 s in and is dropped; a later one goes as the window opens.
        {
            npcSetup();
            specs[0].links.resize(1);
            specs[0].links[0] = {};
            specs[0].links[0].action = "A";
            specs[0].links[0].event = "Power";
            specs[0].links[0].openEvent = "PowerOpen";
            specs[0].links[0].openAt = -1;
            specs[0].links[0].bufferFrom = 0.35f;
            const auto run = [](float at) {
                ActionLinks::Begin({1}, 0, false, true);
                ActionLinks::ObserveTime({1}, 0, at);
                ActionLinks::ObserveEvent({1}, RE::BSFixedString("Power"));
                ActionLinks::ObserveTime({1}, 0, 0.7f);
                ActionLinks::ObserveEvent({1}, RE::BSFixedString("PowerOpen"));
                ActionLinks::Update(0.01f);
            };
            run(0.25f);
            assert(runners[1][1].starts == 0);  // dropped
            run(0.45f);
            assert(runners[1][1].starts == 1);  // buffered, goes as the window opens
        }
        // A source on its way out claims no event: an NPC's request as the clip ends becomes a start.
        npcSetup();
        specs[0].links.resize(1);
        specs[0].links[0] = {};
        specs[0].links[0].action = "A";
        specs[0].links[0].event = "attackStart";
        ActionLinks::Begin({1}, 0, false, false);
        assert(ActionLinks::ClaimsEvent({1}, RE::BSFixedString("attackStart")));
        runners[1][0].leaving = true;
        assert(!ActionLinks::ClaimsEvent({1}, RE::BSFixedString("attackStart")));
    }
    TestReceipts();
    std::cout << "Production ActionLinks scenarios passed\n";
}
