#include "runtime/ActionLinks.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ActionRunner.h"
#include "runtime/PairedSession.h"
#include "runtime/PartRunner.h"
#include "core/PairRootRuntime.h"
#include "runtime/HeldKeys.h"
#include <mutex>

namespace AnimationInjector::ActionLinks {
namespace {
std::mutex mutex;
struct RouteEvent {
    int target;
    RE::BSFixedString enter, air;
};
struct Window {
    std::vector<RouteEvent> routes;
    int target = -1, partnerTarget = -1;
    ActionLinkSpec spec;
    RE::BSFixedString event, open, close, enter, airEnter;
    bool opened = false, closed = false, pressed = false;
    // on="move" (10-31): a movement press kept for the window (buffered), and the direction it goes with.
    int moveBuffered = -1, moveDirection = -1;
    int pressDirection = -1;  // a tap, double or hold took it: the direction of its first press
    int index = -1;           // its link in the source's spec (a cooldown's key, 1.1.0)
    bool npcAsked = false;    // on="npc" (1.1.0): its checks were read since the window opened
    std::uint64_t seed = 0;   // the rolls of its checks once HoldsExit read them: the window reads the same ones
    Receipts::Slip receipt;   // of the event that pressed it (runtime/Receipts.h)
    // The press is gone, for this reason.
    void Unpress(Receipts::Reason reason) {
        pressed = false;
        Receipts::Note(receipt, reason);
        receipt.reset();
    }
};
// One key of a source that has tap, double or hold transitions: its presses are told apart as a start's are.
struct KeyPress {
    HeldKeys::Key key;
    PressKinds::Classifier classifier;
    float downAt = 0;  // when the press being told apart went down (the first of a double)
    // The movement direction then: its transition's card reads that one, as a start's press does. A tap is told
    // apart a quarter second after its release, when the movement key may be up (11-11 in-game: a tap with a side
    // key went to the back dodge).
    int direction = -1;
    bool down = false;
};
struct Entry {
    RE::ActorHandle actor;
    int action;
    bool paired, player;
    float time = 0, duration = 0;
    // Charge (10-30): the runner reached its Exit point (an on="end" transition goes), or a loop's maxHold made its
    // key count as released (an on="release" one goes, an NPC's too).
    bool ended = false, released = false;
    int moveSeen = -1;  // the player's movement direction last frame (a new press is a change to a direction)
    std::vector<Window> windows;
    std::vector<KeyPress> presses;
    RE::ActorHandle partner;
};
struct Pending {
    RE::ActorHandle actor;
    int source, target;
    bool paired;
    PairedSession::Ticket ticket;
    float age = 0;
    RE::ActorHandle partner;
    int partnerTarget = -1;
    RE::BSFixedString enter, airEnter;
    bool player = false;
    std::uint32_t key = 0, gamepad = 0;
    GameControl control = GameControl::kNone;
    RE::BSFixedString event;  // an event transition's event, claimed while its destination waits (ClaimsEvent)
    int flow = -1;
    bool explicitBlend = false;
    // Charge: an on="end" transition, or a forced release, whose destination cannot start leaves its source as an
    // exit would (it has no other end).
    bool exitOnFail = false;
    bool onMove = false;
    bool end = false;  // <Transition end="true">: ends its source, no destination (target -1)
    ConditionValues::Request conditionRequest;
    std::vector<RouteEvent> routes;
    int link = -1;          // the source's link it came from (1.1.0)
    float cooldown = 0.0f;  // that link's cooldown, started once it goes
    Receipts::Slip receipt;
};
// Transitions on cooldown (1.1.0): an actor took this link of this source, and may again once `clock` reaches `until`.
struct Cooldown {
    RE::ActorHandle actor;
    int action, link;
    float until;
};
std::vector<Cooldown> cooldowns;
// The mutex is held.
bool CoolingDown(RE::ActorHandle actor, int action, int link, float now) {
    return std::any_of(cooldowns.begin(), cooldowns.end(),
        [&](const Cooldown& c) { return c.actor == actor && c.action == action && c.link == link && now < c.until; });
}
std::vector<Entry> entries;
std::vector<Pending> pending;
std::vector<Pending> requested;  // RequestHandoff: started on the next Update like a pressed window
PressKinds::Timing timing;
std::vector<Forward> forwards;  // presses of a leaving source, for the input sink (TakeForwards)
// A press still being told apart when its source ended (a move cancel without a blend ends it at once, 11-11
// in-game: the tap that was to chain a dodge went nowhere). It is told apart to its end, then goes to the starts
// on its key as a leaving source's does.
struct Orphan {
    RE::ActorHandle actor;
    KeyPress press;
    PressKinds::Kinds kinds;
};
std::vector<Orphan> orphans;
float clock = 0;  // game seconds, the input sink's clock (Input brings it, Update adds the frames between)
// A key transition told apart by how its key is pressed (press="tap|double|hold").
bool Presses(const Window& w) {
    return w.spec.press != PressKinds::Press::kDown && !w.spec.onEnd && !w.spec.onRelease && !w.spec.onMove &&
           (w.spec.key || w.spec.gamepad || w.spec.control != GameControl::kNone);
}
// The key such a window answers to: its game control, else the key or pad button.
bool OnKey(const Window& w, HeldKeys::Key key) {
    using HeldKeys::Source;
    if (key.source == Source::kControl)
        return w.spec.control != GameControl::kNone && static_cast<std::uint32_t>(w.spec.control) == key.code;
    if (w.spec.control != GameControl::kNone || !key.code) return false;
    return (key.source == Source::kPad ? w.spec.gamepad : w.spec.key) == key.code;
}
// The kinds a press of this key could still become: a closed window takes none, unless `closed` counts them too.
PressKinds::Kinds KindsOf(const Entry& e, HeldKeys::Key key, bool closed = false) {
    PressKinds::Kinds kinds;
    for (const auto& w : e.windows)
        if (Presses(w) && OnKey(w, key) && (closed || !w.closed)) {
            kinds.tap |= w.spec.press == PressKinds::Press::kTap;
            kinds.dbl |= w.spec.press == PressKinds::Press::kDouble;
            kinds.hold |= w.spec.press == PressKinds::Press::kHold;
        }
    return kinds;
}
// The source is on its way out (its exit or recovery sent, its clip still blending): no transition can leave it,
// but it holds its keys until its clip is gone.
// A press before the window opens is kept for it (buffered), from bufferFrom on (1.1.0).
bool Buffers(const Entry& e, const Window& w) { return w.spec.buffered && e.time >= w.spec.bufferFrom; }
bool Leaving(const Entry& e) {
    auto actor = e.actor.get();
    auto* runner = actor ? Actions::RunnerFor(actor.get(), e.action, false) : nullptr;
    return runner && runner->Leaving();
}
// The press goes to the starts on its key, as that kind (the input sink takes it: TakeForwards).
void Send(const KeyPress& press, PressKinds::Press kind) {
    forwards.push_back({press.key, kind, press.downAt, press.direction});
}
// The press turned out to be of this kind: its transitions take it as a key transition takes a press (an open
// window, or a buffered one before it opens).
void Went(Entry& e, const KeyPress& press, PressKinds::Press kind) {
    // A leaving source's goes to the starts instead: a double tap that ends just after a dodge handed movement back
    // starts the next dodge (11-11 in-game: 6 of 11 such doubles went nowhere).
    if (Leaving(e)) {
        Send(press, kind);
        logger::debug("[Connect] '{}' is leaving: key {}:{} pressed as kind {} goes to its starts",
            Actions::Spec(e.action).id, static_cast<int>(press.key.source), press.key.code, static_cast<int>(kind));
        return;
    }
    bool taken = false;
    for (auto& w : e.windows)
        if (Presses(w) && w.spec.press == kind && OnKey(w, press.key) && !w.closed && (w.opened || Buffers(e, w))) {
            w.pressed = true;
            w.pressDirection = press.direction;
            taken = true;
        }
    // Its key is now the one an on="release" transition waits for, from its first press.
    if (taken) HeldKeys::Get().SetChain(press.key, press.downAt);
    logger::debug("[Connect] '{}' key {}:{} pressed as kind {} taken={}", Actions::Spec(e.action).id,
        static_cast<int>(press.key.source), press.key.code, static_cast<int>(kind), taken);
}
// One input event of a press being told apart; `went` gets the kind it turned out to be. `first`: a new press (its
// time and movement direction are the ones its transition or start reads); `kept`: ours, kept from the game.
struct Stepped {
    bool kept = false, first = false;
};
template<class F>
Stepped Step(KeyPress& press, InputPhase phase, PressKinds::Kinds kinds, F&& went) {
    Stepped out;
    if (phase == InputPhase::kDown) {
        out.first = !press.classifier.Waiting();
        const auto step = press.classifier.Down(clock, kinds, press.key.source == HeldKeys::Source::kControl, timing);
        press.down = true;
        if (out.first) {
            press.downAt = clock;
            press.direction = HeldKeys::Get().MoveDirection();
        }
        if (step.outcome == PressKinds::Outcome::kDouble) went(PressKinds::Press::kDouble);
        // Ours while it waits or went as a double; a press no kind could take is left alone.
        out.kept = step.outcome == PressKinds::Outcome::kDouble || press.classifier.Waiting();
    } else if (phase == InputPhase::kUp) {
        press.down = false;
        if (press.classifier.Up(clock, timing).outcome == PressKinds::Outcome::kTap) went(PressKinds::Press::kTap);
    } else
        out.kept = press.classifier.Keeps();
    return out;
}
// Time passed: a hold reached, or a tap whose double window ran out.
template<class F>
void Settle(KeyPress& press, F&& went) {
    // Its release came while no input reached here (a menu): the key is up, as HeldKeys saw.
    if (press.down && !HeldKeys::Get().Held(press.key)) {
        press.down = false;
        if (press.classifier.Up(clock, timing).outcome == PressKinds::Outcome::kTap) went(PressKinds::Press::kTap);
    }
    const auto outcome = press.classifier.Tick(clock, timing);
    if (outcome == PressKinds::Outcome::kHold)
        went(PressKinds::Press::kHold);
    else if (outcome == PressKinds::Outcome::kTap)
        went(PressKinds::Press::kTap);
}
const RE::BSFixedString& Synced() {
    static RE::BSFixedString name("bIsSynced");
    return name;
}
const RE::BSFixedString& Driven() {
    static RE::BSFixedString name("bAnimationDriven");
    return name;
}
// Whether a window is open as its source starts: no opening event, and no opening time after the start (an
// end-based one, from="end-0.12", waits for the clip's length, 12-08).
bool OpenFromStart(const ActionLinkSpec& spec) {
    return spec.openEvent.empty() && !spec.openRelativeToEnd && spec.openAt <= 0;
}
// Whether an on="release" transition's key is still down (runtime/HeldKeys.h): its own key, pad button or game
// control, else the key that started the player's action. No key at all counts as released.
bool KeyHeld(const ActionLinkSpec& spec) {
    using HeldKeys::Source;
    auto& held = HeldKeys::Get();
    if (spec.key || spec.gamepad || spec.control != GameControl::kNone)
        return (spec.key && held.Held({Source::kKey, spec.key})) ||
               (spec.gamepad && held.Held({Source::kPad, spec.gamepad})) ||
               (spec.control != GameControl::kNone &&
                   held.Held({Source::kControl, static_cast<std::uint32_t>(spec.control)}));
    const auto chain = held.Chain();
    return chain && held.Held(*chain);
}
}
void Begin(RE::ActorHandle actor, int action, bool paired, bool player, RE::ActorHandle partner) {
    std::lock_guard lock(mutex);
    std::erase_if(entries, [&](const Entry& e) { return e.actor == actor && e.action == action; });
    const auto& links = Actions::Spec(action).links;
    if (links.empty()) return;
    Entry entry{actor, action, paired, player};
    // A movement key already down is held, not pressed: it goes as a buffered press would (on="move").
    const int direction = HeldKeys::Get().MoveDirection();
    entry.moveSeen = direction >= 0 && direction < 4 ? direction : -1;
    entry.partner = paired ? partner : RE::ActorHandle{};
    for (const auto& spec : links) {
        if (spec.flowParent >= 0) continue;
        Window w;
        w.spec = spec;
        w.index = static_cast<int>(&spec - links.data());
        w.enter = RE::BSFixedString(spec.enterEvent.c_str());
        w.airEnter = RE::BSFixedString(spec.airEnterEvent.c_str());
        // An ending transition goes nowhere: only its trigger and window are kept.
        if (spec.end) {
            if (paired) continue;
            w.event = RE::BSFixedString(spec.event.c_str());
            w.open = RE::BSFixedString(spec.openEvent.c_str());
            w.close = RE::BSFixedString(spec.closeEvent.c_str());
            w.opened = OpenFromStart(spec);
            entry.windows.push_back(std::move(w));
            continue;
        }
        w.target = Actions::IndexOf(spec.action);
        if (w.target < 0) {
            logger::warn("[Connect] '{}' missing target '{}'", Actions::Spec(action).id, spec.action);
            continue;
        }
        if (spec.blend >= 0 &&
            (paired || Actions::Spec(action).clips.size() != 1 || Actions::Spec(w.target).paired.enabled ||
                Actions::Spec(w.target).clips.size() != 1)) {
            logger::warn("[Connect] explicit blend requires distinct single ordinary actions; link ignored");
            continue;
        }
        if (!spec.partnerAction.empty()) {
            w.partnerTarget = Actions::IndexOf(spec.partnerAction);
            if (!paired || w.partnerTarget < 0 || Actions::Spec(w.target).paired.enabled ||
                Actions::Spec(w.partnerTarget).paired.enabled) {
                logger::warn("[Connect] '{}' partnerTo requires two valid ordinary destination actions",
                    Actions::Spec(action).id);
                continue;
            }
        }
        for (const auto& route : links)
            if (route.flowParent == static_cast<int>(&spec - links.data()))
                if (const int i = Actions::IndexOf(route.action); i >= 0)
                    w.routes.push_back({i, RE::BSFixedString(route.enterEvent.c_str()),
                        RE::BSFixedString(route.airEnterEvent.c_str())});
        w.event = RE::BSFixedString(spec.event.c_str());
        w.open = RE::BSFixedString(spec.openEvent.c_str());
        w.close = RE::BSFixedString(spec.closeEvent.c_str());
        w.opened = OpenFromStart(spec);
        entry.windows.push_back(std::move(w));
    }
    entries.push_back(std::move(entry));
}
bool RequestHandoff(RE::ActorHandle actor, int target, int partnerTarget) {
    if (target < 0 && partnerTarget < 0) return false;
    const auto status = PairedSession::ReadStatus();
    if (status.phase == PairedSession::Phase::kIdle) return false;
    RE::ActorHandle other;
    if (status.initiator.actor == actor)
        other = status.target.actor;
    else if (status.target.actor == actor)
        other = status.initiator.actor;
    else
        return false;
    // Only the partner moves on: it is the one leaving for an action, the other one released.
    if (target < 0) {
        std::swap(actor, other);
        std::swap(target, partnerTarget);
    }
    std::lock_guard lock(mutex);
    // The pair's Connect entry when it has one. A pair without connections has none (0.12.265, Grapple's suplex:
    // the request was refused and the player's action was turned away by the running pair); the session names
    // the action then.
    const auto e = std::find_if(entries.begin(), entries.end(),
        [&](const Entry& e) { return e.paired && (e.actor == actor || e.actor == other); });
    const int source = e != entries.end() ? e->action : status.action;
    if (source < 0) return false;
    Pending item{actor, source, target, true};
    item.partnerTarget = partnerTarget;
    item.player = e != entries.end() && e->player;
    requested.push_back(item);
    return true;
}
void End(RE::ActorHandle actor, int action) {
    std::lock_guard lock(mutex);
    for (const auto& e : entries)
        if (e.actor == actor && e.action == action && e.player)
            for (const auto& press : e.presses)
                if (press.classifier.Waiting()) {
                    std::erase_if(orphans, [&](const Orphan& o) { return o.press.key == press.key; });
                    // A closed window's kind too: the press now goes to the key's starts.
                    orphans.push_back({actor, press, KindsOf(e, press.key, true)});
                    logger::debug("[Connect] '{}' ended while key {}:{} was being told apart: the press lives on",
                        Actions::Spec(action).id, static_cast<int>(press.key.source), press.key.code);
                }
    std::erase_if(entries, [&](const Entry& e) { return e.actor == actor && e.action == action; });
}
void ObserveTime(RE::ActorHandle actor, int action, float time, float duration) {
    if (!std::isfinite(time) || time < 0) return;
    std::lock_guard lock(mutex);
    for (auto& e : entries)
        if (e.actor == actor && e.action == action) {
            // A loop's clip time went back to its start (moving charge, 10-30): its windows open and close again.
            if (time + 1e-4f < e.time)
                for (auto& w : e.windows) {
                    w.Unpress(Receipts::Reason::kWindowClosed);
                    w.closed = w.npcAsked = false;
                    w.opened = OpenFromStart(w.spec);
                    w.moveBuffered = -1;
                }
            e.time = time;
            if (std::isfinite(duration) && duration > 0) e.duration = duration;
        }
}
void ObserveEvent(RE::ActorHandle actor, const RE::BSFixedString& event, const Receipts::Slip& receipt) {
    std::lock_guard lock(mutex);
    for (auto& e : entries)
        if (e.actor == actor || (actor && e.paired && e.partner == actor))
            for (auto& w : e.windows) {
                if (!w.spec.closeEvent.empty() && event == w.close) {
                    w.closed = true;
                    w.Unpress(Receipts::Reason::kWindowClosed);
                }
                if (!w.spec.openEvent.empty() && event == w.open && !w.closed) w.opened = true;
                if (w.spec.event.empty() || event != w.event) continue;
                const bool takes = !w.closed && (w.opened || Buffers(e, w));
                if (takes) w.pressed = true;
                // An ending transition starts no action: there is nothing to tell of it.
                if (!receipt || w.spec.end) continue;
                Receipts::Offer(receipt);
                if (!takes) {
                    Receipts::Note(receipt, w.closed ? Receipts::Reason::kWindowClosed : Receipts::Reason::kTooEarly);
                    continue;
                }
                Receipts::Replace(w.receipt, receipt);
                if (!w.opened) Receipts::Buffered(receipt);
            }
    // The transition it asks for already goes: its destination waits for the source to finish.
    if (receipt && std::any_of(pending.begin(), pending.end(),
                       [&](const Pending& p) { return p.actor == actor && !p.event.empty() && event == p.event; })) {
        Receipts::Offer(receipt);
        Receipts::Note(receipt, Receipts::Reason::kReplaced);
    }
}
bool ClaimsEvent(RE::ActorHandle actor, const RE::BSFixedString& event) {
    if (!actor || event.empty()) return false;
    std::lock_guard lock(mutex);
    for (const auto& e : entries)
        if (e.actor == actor || (e.paired && e.partner == actor)) {
            // A source on its way out (its exit sent, its clip blending out) takes nothing more (1.1.0): the event is a
            // new start's, which waits for the source to finish (an NPC's next attack asked as the clip ends).
            if (!e.paired)
                if (auto owner = e.actor.get())
                    if (const auto runner = Actions::RunnerRef(owner.get(), e.action); runner && runner->Leaving())
                        continue;
            for (const auto& w : e.windows)
                if (!w.spec.event.empty() && event == w.event) return true;
        }
    return std::any_of(pending.begin(), pending.end(),
        [&](const Pending& p) { return p.actor == actor && !p.event.empty() && event == p.event; });
}
void SetPressTiming(PressKinds::Timing value) {
    std::lock_guard lock(mutex);
    timing = value;
}
void DropPress(HeldKeys::Key key) {
    std::lock_guard lock(mutex);
    for (auto& e : entries)
        for (auto& press : e.presses)
            if (press.key == key) {
                press.classifier.Reset();
                press.down = false;
            }
    std::erase_if(orphans, [&](const Orphan& o) { return o.press.key == key; });
}
std::vector<Forward> TakeForwards() {
    std::lock_guard lock(mutex);
    return std::exchange(forwards, {});
}
InputResult Input(std::uint32_t code, bool gamepad, GameControl control, InputPhase phase, float now) {
    std::lock_guard lock(mutex);
    InputResult result;
    if (!code && control == GameControl::kNone) return result;
    if (now >= 0) clock = now;
    const bool down = phase == InputPhase::kDown;
    using HeldKeys::Source;
    const HeldKeys::Key keys[]{
        {Source::kControl, static_cast<std::uint32_t>(control)}, {gamepad ? Source::kPad : Source::kKey, code}};
    const auto matches = [&](std::uint32_t key, std::uint32_t pad, GameControl own) {
        return own != GameControl::kNone ? own == control : code && (gamepad ? pad : key) == code;
    };
    for (auto& e : entries)
        if (e.player)
            for (auto& w : e.windows) {
                // An end or release transition's key is not pressed into it (runtime/HeldKeys.h reads it).
                if (w.spec.onEnd || w.spec.onRelease || w.spec.onMove ||
                    !matches(w.spec.key, w.spec.gamepad, w.spec.control))
                    continue;
                // A closed window rejects the press; it must not turn into a new start.
                result.claimed = true;
                if (Presses(w)) continue;  // told apart below, by its key
                if (down && !w.closed && (w.opened || Buffers(e, w))) {
                    w.pressed = true;
                    result.taken = true;
                }
            }
    // Keys with tap, double or hold transitions (1.0.8): one classifier each, as a start's key has.
    for (auto& e : entries) {
        if (!e.player) continue;
        for (const auto key : keys) {
            if (!key.code) continue;
            if (!std::any_of(
                    e.windows.begin(), e.windows.end(), [&](const Window& w) { return Presses(w) && OnKey(w, key); }))
                continue;
            auto press =
                std::find_if(e.presses.begin(), e.presses.end(), [&](const KeyPress& p) { return p.key == key; });
            if (press == e.presses.end()) press = e.presses.insert(e.presses.end(), KeyPress{key});
            const auto step =
                Step(*press, phase, KindsOf(e, key), [&](PressKinds::Press kind) { Went(e, *press, kind); });
            // A leaving source: the starts that go the moment their key goes down see the press now.
            if (step.first && Leaving(e)) Send(*press, PressKinds::Press::kDown);
            result.kept |= step.kept;
        }
    }
    // A press whose source ended while it was told apart: its second press and its release still come here.
    std::erase_if(orphans, [](const Orphan& o) { return !o.press.classifier.Waiting(); });
    for (auto& o : orphans)
        for (const auto key : keys)
            if (key.code && o.press.key == key) {
                result.claimed = true;
                result.kept |= Step(o.press, phase, o.kinds, [&](PressKinds::Press kind) { Send(o.press, kind); }).kept;
            }
    // Source cleanup can finish before a queued destination becomes ready.
    for (const auto& p : pending)
        if (p.player && matches(p.key, p.gamepad, p.control)) result.claimed = true;
    return result;
}
void Update(float delta) {
    if (!std::isfinite(delta) || delta < 0) return;
    std::vector<Pending> starts;
    std::vector<Pending> waiting;
    // on="npc" (1.1.0): an NPC's transitions whose windows opened this frame, one group per source in file order.
    std::vector<std::vector<Pending>> npcGroups;
    {
        std::lock_guard lock(mutex);
        clock += delta;
        std::erase_if(cooldowns, [](const Cooldown& c) { return clock >= c.until; });
        // Presses being told apart: a hold reached, or a tap whose double window ran out. A press that went no way
        // is dropped (a game control's is not handed to the game late: the running action has the key).
        for (auto& e : entries)
            for (auto& press : e.presses) Settle(press, [&](PressKinds::Press kind) { Went(e, press, kind); });
        for (auto& o : orphans) Settle(o.press, [&](PressKinds::Press kind) { Send(o.press, kind); });
        std::erase_if(orphans, [](const Orphan& o) { return !o.press.classifier.Waiting(); });
        for (auto& e : entries) {
            if (std::any_of(pending.begin(), pending.end(), [&](const Pending& p) { return p.actor == e.actor; }))
                continue;
            // The player's movement direction now (MoveDir 0..3), -1 with no movement key (MoveDir::kNone 4).
            const int direction = HeldKeys::Get().MoveDirection();
            const int moving = direction >= 0 && direction < 4 ? direction : -1;
            bool took = false;
            for (auto& w : e.windows) {
                const float close = w.spec.closeRelativeToEnd
                                        ? (e.duration > 0 ? std::max(0.0f, e.duration - w.spec.closeAt) : -1.0f)
                                        : w.spec.closeAt;
                if (w.spec.closeAt >= 0 && close >= 0 && e.time >= close) {
                    w.closed = true;
                    w.Unpress(Receipts::Reason::kWindowClosed);
                }
                const float open = w.spec.openRelativeToEnd
                                       ? (e.duration > 0 ? std::max(0.0f, e.duration - w.spec.openAt) : -1.0f)
                                       : w.spec.openAt;
                if (w.spec.openAt >= 0 && open >= 0 && e.time >= open && !w.closed) w.opened = true;
                // Charge (10-30): the end reached, or the key up while the window is open. "Up" is a state, not a
                // moment: a key let go before the window opened goes the moment it opens.
                if (w.opened && !w.closed && !w.pressed &&
                    ((w.spec.onEnd && e.ended) || (w.spec.onRelease && (e.released || (e.player && !KeyHeld(w.spec))))))
                    w.pressed = true;
                // on="move" (user request 10-31): a movement key's press as a key transition takes its key's, buffered
                // before the window as a key is; a key held as the window opens counts as buffered too. Its card
                // reads the direction held now, else the one pressed (a tap may be up by then). Only in a charge: while
                // the key that started the action is down (user decision 10-31; a dodge chains on its own key).
                if (w.spec.onMove && e.player && !w.closed && !w.pressed && !HeldKeys::Get().ChainHeld())
                    w.moveBuffered = -1;
                else if (w.spec.onMove && e.player && !w.closed && !w.pressed) {
                    if (moving >= 0 && moving != e.moveSeen && (w.opened || Buffers(e, w))) w.moveBuffered = moving;
                    const int held = moving >= 0 && Buffers(e, w) ? moving : -1;
                    if (w.opened && (w.moveBuffered >= 0 || held >= 0)) {
                        w.moveDirection = held >= 0 ? held : w.moveBuffered;
                        w.moveBuffered = -1;
                        w.pressed = true;
                    }
                }
                if (w.opened && !w.closed && w.pressed) {
                    // Taken again too soon (cooldown, 1.1.0): the press goes nowhere.
                    if (w.spec.cooldown > 0 && CoolingDown(e.actor, e.action, w.index, clock)) {
                        w.Unpress(Receipts::Reason::kCooldown);
                        continue;
                    }
                    Pending item{e.actor, e.action, w.target, e.paired};
                    item.link = w.index;
                    item.cooldown = w.spec.cooldown;
                    took = true;
                    item.exitOnFail = w.spec.onEnd || (w.spec.onRelease && e.released);
                    item.onMove = w.spec.onMove;
                    item.end = w.spec.end;
                    item.conditionRequest.seed = std::exchange(w.seed, 0);
                    if (w.spec.onMove) item.conditionRequest.CaptureMovement(w.moveDirection);
                    if (w.pressDirection >= 0) item.conditionRequest.CaptureMovement(w.pressDirection);
                    w.pressDirection = -1;
                    item.partnerTarget = w.partnerTarget;
                    item.player = e.player;
                    item.key = w.spec.key;
                    item.gamepad = w.spec.gamepad;
                    item.control = w.spec.control;
                    item.event = w.event;
                    item.enter = w.enter;
                    item.airEnter = w.airEnter;
                    item.routes = w.routes;
                    item.explicitBlend = w.spec.blend >= 0;
                    item.receipt = std::exchange(w.receipt, {});
                    starts.push_back(std::move(item));
                    w.pressed = false;
                    break;
                }
            }
            e.moveSeen = moving;
            // An NPC's own choice (on="npc", 1.1.0): once each time its window opens, unless another transition went
            // this frame. Its checks are read below, out of the lock, with the NPC's combat target as the partner.
            if (!took && !e.player && !e.paired) {
                std::vector<Pending> group;
                for (auto& w : e.windows) {
                    if (!w.spec.onNpc || !w.opened || w.closed || w.npcAsked) continue;
                    w.npcAsked = true;
                    if (w.spec.cooldown > 0 && CoolingDown(e.actor, e.action, w.index, clock)) continue;
                    Pending item{e.actor, e.action, w.target, false};
                    item.enter = w.enter;
                    item.airEnter = w.airEnter;
                    item.routes = w.routes;
                    item.explicitBlend = w.spec.blend >= 0;
                    item.link = w.index;
                    item.cooldown = w.spec.cooldown;
                    group.push_back(std::move(item));
                }
                if (!group.empty()) npcGroups.push_back(std::move(group));
            }
        }
        waiting.swap(pending);
        starts.insert(starts.end(), requested.begin(), requested.end());
        requested.clear();
    }
    // An NPC's choice: the first transition whose checks hold goes (read with its combat target as the partner).
    for (auto& group : npcGroups) {
        auto actor = group.front().actor.get();
        if (!actor || !actor->Is3DLoaded() || actor->IsDead() || !actor->IsInCombat()) continue;
        const RE::ActorHandle target = actor->GetActorRuntimeData().currentCombatTarget;
        const auto other = target.get();
        if (!other || other->IsDead() || !other->Is3DLoaded()) continue;
        for (auto& item : group) {
            item.partner = target;
            const int selected = Actions::ResolveFlow(actor.get(), item.target, target, false, &item.conditionRequest);
            logger::debug("[NpcChoice] actor={:08X} '{}' link {} -> '{}' {}", actor->GetFormID(),
                Actions::Spec(item.source).id, item.link, Actions::Spec(item.target).id,
                selected >= 0 ? "goes" : "checks do not hold");
            if (selected < 0) continue;
            item.receipt = Receipts::Open(actor->GetFormID(), {}, Receipts::Source::kSelf);
            starts.push_back(std::move(item));
            break;
        }
    }
    for (auto& start : starts)
        // Moved out: its receipt ends with it, so what became of it is told in the order it happened.
        if (auto item = std::move(start); auto actor = item.actor.get()) {
            if (!actor->Is3DLoaded()) continue;
            // An end or forced-release transition that does not go ends its source (runtime/HeldKeys.h).
            bool handled = false;
            // What became of its event, and of those that still wait in the source's other windows once it goes
            // (their windows may end with the source below, so their receipts are held here).
            bool asked = false;  // the destination was asked for: a refusal is the graph's
            bool waits = false;  // the destination starts once the source has finished (below)
            struct Told {
                const Pending& item;
                const bool &handled, &asked, &waits;
                std::vector<Receipts::Slip> others;
                ~Told() {
                    if (!handled)
                        Receipts::Note(
                            item.receipt, asked ? Receipts::Reason::kRefused : Receipts::Reason::kConditions);
                    else if (!waits && !item.end)
                        Receipts::Started(item.receipt, item.target, item.source);
                    if (handled)
                        for (const auto& other : others) Receipts::Note(other, Receipts::Reason::kReplaced);
                }
            } told{item, handled, asked, waits, {}};
            {
                std::lock_guard lock(mutex);
                for (const auto& e : entries)
                    if (e.actor == item.actor && e.action == item.source)
                        for (const auto& w : e.windows)
                            if (w.receipt && w.receipt != item.receipt) told.others.push_back(w.receipt);
            }
            struct ExitOnFail {
                const Pending& item;
                RE::Actor* actor;
                const bool& handled;
                ~ExitOnFail() {
                    if (!item.exitOnFail || handled) return;
                    if (Actions::Spec(item.source).Part())
                        PartRunner::EndAction(actor, item.source, "its end or release transition did not go");
                    else if (auto* source = Actions::RunnerFor(actor, item.source, false))
                        source->ExitForLink();
                    logger::debug("[Connect] '{}' end/release transition did not go; source exits",
                        Actions::Spec(item.source).id);
                }
            } exitOnFail{item, actor.get(), handled};
            // A transition that went starts its cooldown (1.1.0).
            struct CooldownOnGo {
                const Pending& item;
                const bool& handled;
                ~CooldownOnGo() {
                    if (!handled || item.cooldown <= 0 || item.link < 0) return;
                    std::lock_guard lock(mutex);
                    std::erase_if(cooldowns, [&](const Cooldown& c) {
                        return c.actor == item.actor && c.action == item.source && c.link == item.link;
                    });
                    cooldowns.push_back({item.actor, item.source, item.link, clock + item.cooldown});
                }
            } cooldownOnGo{item, handled};
            // <Transition end="true">: the source leaves through its own exit, with its exit blend.
            if (item.end) {
                auto* runner = Actions::RunnerFor(actor.get(), item.source, false);
                handled = Actions::Spec(item.source).Part()
                              ? PartRunner::EndAction(actor.get(), item.source, "its ending transition")
                              : runner && runner->ExitForLink();
                logger::debug("[Connect] actor={:08X} '{}' ending transition: exit requested={}", actor->GetFormID(),
                    Actions::Spec(item.source).id, handled);
                continue;
            }
            if (item.paired) {
                if (!PairedSession::TryGetTicket(item.actor, item.ticket)) continue;
                const auto participants = PairedSession::ReadStatus();
                item.partner = participants.initiator.actor == item.actor ? participants.target.actor
                                                                          : participants.initiator.actor;
                if (item.partnerTarget >= 0) {
                    const auto status = PairedSession::ReadStatus();
                    if (!(status.ticket == item.ticket)) continue;
                    // Capture the participant of this ticket; never search for a new target.
                    if (status.initiator.actor == item.actor)
                        item.partner = status.target.actor;
                    else if (status.target.actor == item.actor)
                        item.partner = status.initiator.actor;
                    else
                        continue;
                    auto partner = item.partner.get();
                    item.partnerTarget = Actions::ResolveFlow(partner.get(), item.partnerTarget, item.actor);
                    if (item.partnerTarget < 0 || Actions::Spec(item.partnerTarget).paired.enabled) continue;
                    auto* destination = partner && partner.get() != actor.get()
                                            ? Actions::RunnerFor(partner.get(), item.partnerTarget, true)
                                            : nullptr;
                    if (!destination || !destination->CanRequestLink()) {
                        logger::debug("[Connect] partnerTo='{}' preflight=false; source continues",
                            Actions::Spec(item.partnerTarget).id);
                        continue;
                    }
                }
            }
            item.flow = item.target;
            item.partner = Actions::CaptureTarget(actor.get(), item.target, item.partner);
            const int selected =
                Actions::ResolveFlow(actor.get(), item.target, item.partner, false, &item.conditionRequest);
            if (selected < 0) continue;
            if (!item.routes.empty()) {
                const auto route = std::find_if(
                    item.routes.begin(), item.routes.end(), [&](const auto& r) { return r.target == selected; });
                if (route != item.routes.end()) {
                    item.enter = route->enter;
                    item.airEnter = route->air;
                    item.target = selected;
                } else if (!item.explicitBlend && Actions::Spec(selected).paired.enabled) {
                    item.enter = {};
                    item.airEnter = {};
                    item.target = selected;
                } else
                    continue;
            }
            if (selected != item.target) {
                // Custom transition events were injected for the original destination only.
                if (item.enter != RE::BSFixedString{} || item.airEnter != RE::BSFixedString{}) continue;
                item.target = selected;
            }
            // A part action at either end (body=, runtime/PartRunner.h, 11-20): not a state of the root machine.
            //   to a part action      PartRunner::Link: its layer crosses to it (the same layer, itself again too),
            //                         or it starts on its own layer; a full-body source exits first.
            //   part -> full body     the full-body action starts as a start would; the part layer blends out over
            //                         its enter blend.
            if (Actions::Spec(item.source).Part() || Actions::Spec(item.target).Part()) {
                if (item.paired || Actions::Spec(item.target).paired.enabled) continue;
                if (Actions::Spec(item.target).Part()) {
                    if (!PartRunner::CanLink(actor.get(), item.source, item.target)) {
                        logger::debug("[Connect] target='{}' (part) preflight=false; source continues",
                            Actions::Spec(item.target).id);
                        continue;
                    }
                    if (!Actions::Spec(item.source).Part()) {
                        auto* source = Actions::RunnerFor(actor.get(), item.source, false);
                        if (!source || !source->ExitForLink()) continue;
                    }
                    asked = true;
                    handled = PartRunner::Link(actor.get(), item.source, item.target);
                } else {
                    auto* destination = Actions::RunnerFor(actor.get(), item.target, true);
                    asked = true;
                    handled = destination && destination->Request();
                    if (handled) {
                        const float blend = Actions::Spec(item.target).enterBlend;
                        PartRunner::EndAction(actor.get(), item.source, "a transition to a full-body action",
                            blend >= 0.0f ? blend : -1.0f);
                    }
                }
                logger::debug("[Connect] actor={:08X} '{}' -> '{}' (part) accepted={}", actor->GetFormID(),
                    Actions::Spec(item.source).id, Actions::Spec(item.target).id, handled);
                continue;
            }
            // The same action again (10-31): its clip restarts through the graph's self-transition. A loop moving the
            // same way plays on (a moving charge keeps its cycle).
            if (!item.paired && item.target == item.source) {
                auto* runner = Actions::RunnerFor(actor.get(), item.source, false);
                if (item.onMove && Actions::Spec(item.source).loop.enabled)
                    handled = true;
                else {
                    asked = true;
                    handled = runner && runner->RestartLinked(item.enter, item.airEnter);
                }
                continue;
            }
            auto* destination = Actions::RunnerFor(actor.get(), item.target, true);
            if (Actions::Spec(item.target).paired.enabled &&
                (item.partnerTarget >= 0 || !destination || !destination->CanRequestPairLink(item.partner)))
                continue;
            if (!destination || !destination->CanRequestLink()) {
                logger::debug("[Connect] target='{}' preflight=false; source continues", Actions::Spec(item.target).id);
                continue;
            }
            if (!item.paired && !Actions::Spec(item.target).paired.enabled &&
                Actions::Spec(item.source).clips.size() == 1 && Actions::Spec(item.target).clips.size() == 1) {
                auto* source = Actions::RunnerFor(actor.get(), item.source, false);
                asked = true;
                const bool accepted = source && destination->RequestLinked(*source, item.enter, item.airEnter);
                logger::debug("[DirectLink] actor={:08X} from={} to={} requested={}", actor->GetFormID(), item.source,
                    item.target, accepted);
                handled = accepted;
                continue;
            }
            {
                std::lock_guard lock(mutex);
                for (auto& entry : entries)
                    if (entry.actor == item.actor && entry.action == item.source)
                        for (auto& window : entry.windows) {
                            window.closed = true;
                            window.Unpress(Receipts::Reason::kReplaced);
                        }
            }
            // Paired -> ordinary links transfer in this update. The previous sync
            // clips can finish later, but must not delay or restore over new runners.
            if (item.paired && !Actions::Spec(item.target).paired.enabled) {
                auto partner = item.partner.get();
                auto* partnerRunner = item.partnerTarget >= 0 && partner
                                          ? Actions::RunnerFor(partner.get(), item.partnerTarget, true)
                                          : nullptr;
                if (item.partnerTarget >= 0 && (!partnerRunner || !partnerRunner->CanRequestLink())) continue;
                if (!PairedSession::BeginOrdinaryHandoff(item.ticket, item.actor, item.target, item.partnerTarget))
                    continue;
                // Permission is scoped to these exact destinations and closed even
                // when the second request fails after the first has entered.
                const bool conditions = destination->CanRequest() && (!partnerRunner || partnerRunner->CanRequest());
                const bool partnerAccepted = conditions && partnerRunner && partnerRunner->Request();
                const bool actorAccepted = conditions && (!partnerRunner || partnerAccepted) && destination->Request();
                if (partnerAccepted && !actorAccepted) partnerRunner->ExitForLink();
                PairedSession::CompleteOrdinaryHandoff(item.ticket, item.actor, actorAccepted, partnerAccepted);
                handled = actorAccepted;
                logger::debug(
                    "[Connect] immediate pair->ordinary actor={:08X} to='{}' accepted={} partnerTo={} accepted={} idleWait=0",
                    actor->GetFormID(), Actions::Spec(item.target).id, actorAccepted, item.partnerTarget,
                    partnerAccepted);
                continue;
            }
            bool accepted = false;
            if (item.paired) {
                accepted = PairedSession::TryGetTicket(item.actor, item.ticket);
                if (accepted) PairedSession::Cancel(item.ticket);
            } else if (auto* runner = Actions::RunnerFor(actor.get(), item.source, false))
                accepted = runner->ExitForLink();
            logger::debug("[Connect] actor={:08X} '{}' -> '{}' transitionRequested={}", actor->GetFormID(),
                Actions::Spec(item.source).id, Actions::Spec(item.target).id, accepted);
            asked = true;
            handled = waits = accepted;
            if (accepted) waiting.push_back(item);
        }
    std::vector<Pending> remaining;
    for (auto& next : waiting) {
        auto item = std::move(next);
        item.age += delta;
        auto actor = item.actor.get();
        if (!actor || !actor->Is3DLoaded() || actor->IsDead() || actor->IsInRagdollState() || item.age > 8) continue;
        bool ready = false;
        if (item.paired) {
            const auto status = PairedSession::ReadStatus();
            if (!(status.ticket == item.ticket)) continue;
            if (status.phase == PairedSession::Phase::kIdle) {
                if (status.lastEnd != PairedSession::EndReason::kCancelled || !status.initiator.graphStateRestored ||
                    !status.target.graphStateRestored)
                    continue;
                ready = !PairRootRuntime::Busy(item.ticket);
            }
        } else {
            auto* source = Actions::RunnerFor(actor.get(), item.source, false);
            bool synced = false, driven = false;
            ready = (!source || source->GetState() == ActionRunner::State::kIdle) &&
                    actor->GetGraphVariableBool(Synced(), synced) && !synced &&
                    actor->GetGraphVariableBool(Driven(), driven) && !driven;
        }
        if (!ready) {
            Receipts::Buffered(item.receipt);
            remaining.push_back(item);
            continue;
        }
        if (item.flow >= 0) {
            const int selected =
                Actions::ResolveFlow(actor.get(), item.flow, item.partner, false, &item.conditionRequest);
            if (selected < 0) {
                Receipts::Note(item.receipt, Receipts::Reason::kConditions);
                logger::debug("[Connect] recheck actor={:08X} flow='{}' result=stop age={:.3f}", actor->GetFormID(),
                    Actions::Spec(item.flow).id, item.age);
                continue;
            }
            if (selected != item.target) {
                // Bound graph transition events and paired ordinary handoffs
                // cannot be retargeted after their source has been released.
                if (item.partnerTarget >= 0 || item.enter != RE::BSFixedString{} ||
                    item.airEnter != RE::BSFixedString{}) {
                    Receipts::Note(item.receipt, Receipts::Reason::kConditions);
                    continue;
                }
                logger::debug("[Connect] recheck actor={:08X} previous='{}' selected='{}' partner={:08X} age={:.3f}",
                    actor->GetFormID(), Actions::Spec(item.target).id, Actions::Spec(selected).id,
                    item.partner.get() ? item.partner.get()->GetFormID() : 0, item.age);
                item.target = selected;
            }
        }
        auto* runner = Actions::RunnerFor(actor.get(), item.target, true);
        const bool accepted = runner && (runner->Spec().paired.enabled ? (runner->ValidPairedTarget(item.partner) &&
                                                                             runner->RequestPaired(item.partner))
                                                                       : runner->Request());
        if (accepted)
            Receipts::Started(item.receipt, item.target, item.source);
        else
            Receipts::Note(item.receipt, Receipts::Reason::kRefused);
        logger::debug("[Connect] target='{}' accepted={} transitionTime={:.3f}", Actions::Spec(item.target).id,
            accepted, item.age);
    }
    {
        std::lock_guard lock(mutex);
        pending.insert(pending.end(), remaining.begin(), remaining.end());
    }
}
bool ReachedEnd(RE::ActorHandle actor, int action) {
    std::lock_guard lock(mutex);
    for (auto& e : entries)
        if (e.actor == actor && e.action == action &&
            std::any_of(
                e.windows.begin(), e.windows.end(), [](const Window& w) { return w.spec.onEnd && !w.closed; })) {
            e.ended = true;
            return true;
        }
    return false;
}
bool HoldsExit(RE::ActorHandle actor, int action) {
    struct Armed {
        int target;
        ConditionValues::Request request;
    };
    std::vector<Armed> armed;
    {
        std::lock_guard lock(mutex);
        for (auto& e : entries)
            if (e.actor == actor && e.action == action && !e.paired && e.duration > 0)
                for (auto& w : e.windows) {
                    if (!w.spec.openRelativeToEnd || !w.pressed || w.opened || w.closed || w.target < 0) continue;
                    Armed item{w.target};
                    item.request.seed = w.seed;
                    item.request.Ensure();
                    w.seed = item.request.seed;
                    if (w.pressDirection >= 0) item.request.CaptureMovement(w.pressDirection);
                    armed.push_back(std::move(item));
                }
    }
    if (armed.empty()) return false;
    const auto owner = actor.get();
    if (!owner || !owner->Is3DLoaded()) return false;
    return std::any_of(armed.begin(), armed.end(), [&](Armed& item) {
        const auto partner = Actions::CaptureTarget(owner.get(), item.target);
        return Actions::ResolveFlow(owner.get(), item.target, partner, false, &item.request) >= 0;
    });
}
bool ForceRelease(RE::ActorHandle actor, int action) {
    std::lock_guard lock(mutex);
    for (auto& e : entries)
        if (e.actor == actor && e.action == action &&
            std::any_of(
                e.windows.begin(), e.windows.end(), [](const Window& w) { return w.spec.onRelease && !w.closed; })) {
            e.released = true;
            return true;
        }
    return false;
}
void ResetOnLoad() {
    std::lock_guard lock(mutex);
    entries.clear();
    cooldowns.clear();
    pending.clear();
    requested.clear();
    forwards.clear();
    orphans.clear();
}
void Cancel(RE::ActorHandle actor) {
    if (!actor) return;
    std::lock_guard lock(mutex);
    std::erase_if(entries, [&](const Entry& e) { return e.actor == actor || (e.paired && e.partner == actor); });
    std::erase_if(pending, [&](const Pending& p) { return p.actor == actor || p.partner == actor; });
    std::erase_if(requested, [&](const Pending& p) { return p.actor == actor || p.partner == actor; });
    std::erase_if(orphans, [&](const Orphan& o) { return o.actor == actor; });
}
bool HasPendingTransition(RE::ActorHandle actor) {
    std::lock_guard lock(mutex);
    return std::any_of(pending.begin(), pending.end(), [&](const Pending& item) {
        return item.actor == actor ||
               (item.partner == actor && (item.partnerTarget >= 0 || Actions::Spec(item.target).paired.enabled));
    });
}

}
