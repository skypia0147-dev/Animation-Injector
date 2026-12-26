#pragma once
#include "runtime/GripSpec.h"
#include "runtime/QteSpec.h"
#include "runtime/RagdollPush.h"
#include "runtime/StrikeSpec.h"
#include <cstdint>
#include <string>
#include <vector>

// XML format 3 event registry, without engine headers (parser, checker and tests).
//
//   <EventRegistry>
//     <Event name="Grapple_Stom">
//       <Do op="magic" action="cast" plugin="FH_Grapple.esp" form="80B"/>
//     </Event>
//     <Event name="Grapple_CamShake" values="1.5|0.5 3.0|1.0">...</Event>
//   </EventRegistry>
//
// An event name means the same functions in every animation and every declaration file: any actor
// whose graph sends it runs them, whether or not one of our actions plays (the global event registry plan in docs/, 0.12.222).
namespace AnimationInjector {
enum class EventOp : std::uint8_t {
    kHide,  // weapon and shield nodes (lasting until kShow)
    kShow,
    // <Do op="magic" action="cast|add|remove"> (11-01): a spell cast once at the actor itself; added (an ability or
    // a disease stays on, lasting until kMagicRemove; any other spell is cast instead of learned); removed (ours and
    // one the actor had).
    kMagicCast,
    kMagicAdd,
    kMagicRemove,
    kCost,          // damage stamina / magicka once
    kShake,         // camera shake, player only
    kStopVelocity,  // clear the character controller's velocity once
    kTimeOn,        // global time multiplier, player only (lasting until kTimeOff)
    kTimeOff,
    kIFrameOn,  // ghost + invulnerable (lasting until kIFrameOff)
    kIFrameOff,
    kArmorOn,  // ignore stagger (lasting until kArmorOff)
    kArmorOff,
    kRotateOn,  // the graph's rotation variable (lasting until kRotateOff)
    kRotateOff,
    kCancel,     // ends the sender's pair
    kFireArrow,  // a bow shot with no draw, at full power toward the crosshair, player only
    kRagdoll,    // push into the engine's ragdoll once; a pair's role first leaves the pair's physics hold
    kStrike,     // hit chosen actors with the engine's damage, the changed actor as attacker (StrikeSpec.h)
    kSound,      // play a sound file or a registered sound at one of the actor's bones (0.12.296)
    kGlobalSet,  // set a global's value; restore="end" gives the old one back when the run ends (0.12.296)
    kModEvent,   // send an SKSE mod event (name, text, number, the actor) to Papyrus (0.12.296)
    // A hand's attachment bone held at its value at this moment, past the clip (1.0.9, GripSpec.h), until
    // kGripRelease or an automatic release (sheathing, that hand's equipment change, death, ragdoll, load).
    kGripHold,
    kGripRelease,
    // An animation event `name` handed to the actor as if its graph had sent it (1.1.0): the engine's own handlers
    // run, e.g. AttackWinStart / AttackWinEnd open and close the window in which a vanilla NPC asks for its next
    // attack (a clip of another moveset carries only its own window events, MCO_WinOpen and MCO_WinClose).
    kAnimEvent,
    // The actor's attack data becomes its race's attack data `name` (1.1.0, runtime/AttackDataLayer.h), over the one
    // its action named, until kAttackDataOff, the end of the clip that sent it, a span, or the engine's next change.
    // A clip an animation replacer swapped in names its own this way (a left-hand swing in one moveset).
    kAttackDataOn,
    kAttackDataOff,
    // A registered graph variable `name` set to `value` on the actor (1.2.0), as its <VariableRegistry> type: bool
    // (value 0 = false), int or float. Kept by the graph (and the save) until the next write: a mod's own state an
    // Open Animation Replacer condition reads, with no plugin file and no spell.
    kGraphSet,
    // A block the actor holds stays up through an animation that is not the block's own (1.2.4), until kGuardOff:
    // the engine's block ends as soon as such an animation has taken the graph over, while the key is still down.
    // It never raises a guard the actor does not hold.
    kGuardOn,
    kGuardOff,
};
// The actors a function changes. A registered event's function changes its sender (kSender, 0.12.273). A pair's
// clip-time effect names a role (0.12.275): kInitiator started the pair, kReceiver is the actor it was started on
// (the engine calls that one the "lead" of a paired idle, so the names avoid lead/support), kBoth is both and
// kPlayer the player's role. An ordinary action's clip-time effect changes the actor playing it.
enum class EventTarget : std::uint8_t { kSender, kBoth, kPlayer, kInitiator, kReceiver };

// One <Do>. Settings an op does not read stay at their defaults. A registry function holds what it acts with
// (a spell's plugin and form, a ragdoll's direction); the numbers it runs with come from the <EventValues> of the
// action or pair playing on the sender, else its defaults (0.12.281).
struct EventFunctionSpec {
    EventOp op = EventOp::kMagicCast;
    // A registry function always changes the event's sender (0.12.273); only a pair's clip-time effect sets a
    // target (initiator, receiver, both or player, 0.12.275).
    EventTarget target = EventTarget::kSender;
    float delay = 0.0f;                                                // seconds of game time; cancelled by a load
    std::string plugin, form;                                          // magic, kSound, kGlobalSet (form: local hex id)
    RagdollPush::Direction direction = RagdollPush::Direction::kDown;  // kRagdoll
    float force = -1.0f;                                               // kRagdoll: <0 = the direction's default
    float stamina = 0.0f, magicka = 0.0f, health = 0.0f;               // kCost
    bool costPercent = false;                // kCost: the amounts are percent of each maximum (the registry's, 10-31)
    float strength = 1.0f, duration = 0.5f;  // kShake (an annotation's own numbers: AI.CamShake)
    float factor = 1.0f;                     // kTimeOn
    float ease = 0.0f;                       // kTimeOn: real seconds to reach `factor`, and back when it ends
    // A window's on (iframeOn, armorOn, rotateOn, timeOn, guardOn; 11-02): seconds it stays on, then it ends; 0 = until its
    // off. Game seconds, a time scale's real ones. The registry's, as what it acts with.
    float span = 0.0f;
    float arrowDamage = 1.0f;  // kFireArrow: multiplier on a full draw's damage (percent / 100)
    StrikeSpec strike;         // kStrike
    // kSound: `file` (a path under Data, a .wav or .xwm) or `plugin`·`form` (a sound descriptor), at `bone`
    // (spine, head, rightHand, leftHand, root), `volume` 0~1.
    std::string file, bone;
    float volume = 1.0f;
    // kGlobalSet: `plugin`·`form` (a global) set to `value`; `restore` = back to the value before when the run ends.
    // kGraphSet: the variable `name` set to `value`.
    float value = 0.0f;
    bool restore = false;
    // kModEvent: an SKSE mod event `name` with `text` and `number`, sent as the actor's. kAnimEvent: `name` only.
    // kAttackDataOn: `name` is the race's attack data (its event name: attackStart, attackStartLeftHand, bashStart).
    std::string name, text;
    float number = 0.0f;
    // kGripHold / kGripRelease: which hands and views (the registry's, what it acts with).
    GripHand gripHand = GripHand::kRight;
    GripView gripView = GripView::kThird;
    // A registered function that holds numbers itself (1.1.0): they are its defaults, run for a sender whose action
    // gives no <EventValues> for it (cost and timeOn run then too). An action's values replace them all.
    bool registryValues = false;
    bool operator==(const EventFunctionSpec&) const = default;
};

// A window's on function: the ones that may stay on for a span.
constexpr bool WindowOn(EventOp op) {
    return op == EventOp::kIFrameOn || op == EventOp::kArmorOn || op == EventOp::kRotateOn || op == EventOp::kTimeOn ||
           op == EventOp::kAttackDataOn || op == EventOp::kGuardOn;
}
// Ops that run only with an action's numbers (0.12.281): skipped, and logged, when the sender's action gives none.
constexpr bool NeedsValues(EventOp op) { return op == EventOp::kCost || op == EventOp::kTimeOn; }

// `registry` (op, target, plugin, form, direction) run with `values`' delay and numbers.
inline EventFunctionSpec WithValues(const EventFunctionSpec& registry, const EventFunctionSpec& values) {
    EventFunctionSpec out = values;
    out.op = registry.op;
    out.target = registry.target;
    out.plugin = registry.plugin;
    out.form = registry.form;
    out.direction = registry.direction;
    // A strike's registry holds whom it hits and how (pick, hostility, hand, block); the values its numbers.
    // A sound's file and bone, a global's restore, a mod event's name and text are the registry's (0.12.296).
    out.file = registry.file;
    out.bone = registry.bone;
    out.restore = registry.restore;
    out.costPercent = registry.costPercent;
    out.span = registry.span;
    out.name = registry.name;
    out.text = registry.text;
    if (registry.op == EventOp::kGraphSet) out.value = registry.value;  // what it writes, not a number to tune
    out.gripHand = registry.gripHand;
    out.gripView = registry.gripView;
    out.strike.pick = registry.strike.pick;
    out.strike.hostileOnly = registry.strike.hostileOnly;
    out.strike.hand = registry.strike.hand;
    out.strike.block = registry.strike.block;
    out.strike.reaction = registry.strike.reaction;
    out.strike.enchantment = registry.strike.enchantment;
    out.strike.poison = registry.strike.poison;
    out.strike.perks = registry.strike.perks;
    out.strike.impact = registry.strike.impact;
    out.strike.hitEvent = registry.strike.hitEvent;
    out.registryValues = false;
    return out;
}

// One <Event> of an action's or pair's <EventValues> (0.12.281): the numbers the registry's functions of `event`
// take while it plays on the actor sending the event.
struct EventValuesSpec {
    std::string event;
    std::vector<EventFunctionSpec> functions;  // op, delay and numbers only
};

// One <Event>: a name and its functions. No functions: the name is only registered in the graphs
// (an event an action uses for a window, a QTE or a trigger).
struct EventRuleSpec {
    std::string name;
    std::vector<EventFunctionSpec> functions;
    std::string source;  // declaration file, for logs
    // QTEs the event starts for the player (0.12.248): no HKX, asked at once, kept through a ragdoll. They
    // hear the name sent into the player's graph (the engine's Ragdoll request) as well as sent out of it.
    std::vector<QteSpec> qtes;
};
// A clip-time effect (<Effects><Do at="seconds" .../>), run by the same executor: a pair's on the roles it
// names, an ordinary action's (0.12.274) on the actor playing it.
struct TimedEffectSpec {
    float at = 0.0f;  // seconds from the clip's start
    EventFunctionSpec function;
};
}
