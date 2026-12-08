#pragma once
#include "runtime/ConditionFlow.h"
#include "core/GroundPolicy.h"
#include "runtime/GameControls.h"
#include <pugixml.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace AnimationInjector::ConditionFlowXml {
enum class Test {
    kAir,
    kWeaponDrawn,
    kCombat,
    kAlive,
    kSpace,
    kGround,
    kMagicEffect,
    kGlobal,
    kEquippedType,
    kAttackState,
    kSneaking,
    kFemale,
    kRig,
    kRace,
    kActorType,
    kResource,
    kEssential,
    kProtected,
    kActorStatus,
    kRelationship,
    kFaction,
    kDistance,
    kRelativeAngle,
    kHeightDifference,
    kBlocking,
    kSprinting,
    kSwimming,
    kMounted,
    kLineOfSight,
    kScale,
    kScaleRatio,
    kHeight,
    kEquippedKeyword,
    kWornKeyword,
    kKeyword,
    kPerk,
    kSpell,
    kChance,
    kInterior,
    kLocation,
    kMovementDirection,
    // On the back or on the front (0.12.253, option back|front): runtime/LyingSide.h
    kLying,
    // 0.12.296. The last of our actions the subject finished (runtime/ActionHistory.h): actions, within, ended.
    kPreviousAction,
    // In the air, rising or falling (option), and optionally how far it has fallen (compare, value).
    kFalling,
    // The ground's slope under the subject in degrees (compare, value), downhill, uphill or either way it faces.
    kSlope,
    // An actor value by name, or the level (option), current or base (measure), compared (compare, value).
    kActorValue,
    // The game's hour, 0~24 (compare, value; a range may wrap past midnight).
    kGameHour,
    // The current weather's class (option pleasant|cloudy|rainy|snow).
    kWeather,
    // 10-29. The last weapon hit the subject received (runtime/HitHistory.h): option normal|power|bash|sneak|blocked,
    // within (seconds since, absent = any time).
    kHitReceived,
    // 10-30, charge. How long the key that started the player's action was held, in seconds (compare, value):
    // ConditionValues::Request::heldTime. The player only, like movementDirection.
    kHeldTime,
    // 11-07. One of these animation events (events, sent to the graph or sent by it) reached the subject within the
    // last `within` seconds (runtime/EventHistory.h): a sprint stop right after a sprint attack's attackStop.
    kRecentEvent,
    // 11-22. The foot that last touched the ground (option left|right): of the two foot events, FootLeft and FootRight,
    // the one that reached the subject last (runtime/EventHistory.h). A stop clip for each foot on moveStop.
    kFoot,
    // 1.1.0. A graph variable of the subject (variable, type bool|int|float) compared (compare, value; a bool reads
    // 0 or 1). Every variable a check names is added to the third-person character graphs (runtime/GraphVariables.h),
    // so a clip's annotation (Payload Interpreter's @SGVI) can set it.
    kGraphVariable,
    // 12-08. Whether the player holds this game control now (control; HeldKeys). Not the player: false, an NPC
    // holds no key. MCO's charge loop is entered only while the attack is still held.
    kHeld
};
enum class EquippedType {
    kBow,
    kCrossbow,
    kSword,
    kDagger,
    kAxe,
    kMace,
    kGreatsword,
    kBattleaxe,
    kWarhammer,
    kStaff,
    kShield,
    kSpell,
    kTorch,
    kUnarmed
};
enum class AttackState {
    kNone,
    kDraw,
    kSwing,
    kHit,
    kNextAttack,
    kFollowThrough,
    kBash,
    kBowDraw,
    kBowAttached,
    kBowDrawn,
    kBowReleasing,
    kBowReleased,
    kBowNextAttack,
    kBowFollowThrough
};
enum class Subject { kSelf, kPartner };
struct Predicate {
    Test test = Test::kAlive;
    bool leftHand = false;
    EquippedType equippedType = EquippedType::kUnarmed;
    AttackState attackState = AttackState::kNone;
    Subject subject = Subject::kSelf;
    float distance = 0;
    // A room or ground check's direction from the actor's current heading (0.12.299: measured where it stands, for
    // no particular action).
    float direction = 0;
    GroundPolicy::Limits ground;
    std::string plugin;
    std::uint32_t form = 0;
    // A keyword check named by its editor ID (keyword=) instead of plugin and form: keywords keep their editor ID in
    // game, unlike most forms. `keywordForm` is the keyword found once the game data is loaded (ActionRegistry), 0
    // until then or when no loaded plugin has it. `keywordMissing` is set once the game data is loaded and no plugin
    // has it (1.1.0): nothing can carry such a keyword, so the check is false rather than unavailable.
    std::string keyword;
    std::uint32_t keywordForm = 0;
    bool keywordMissing = false;
    float equals = 1;
    std::string option;
    std::string compare = "le";
    // resource: current|percent, actorValue: current|base. distance (1.1.0): "reach" measures the gap past the
    // subject's attack reach (the distance less that reach and the other actor's bound radius); else the distance.
    std::string measure = "current";
    // kGraphVariable (1.1.0): its name and type ("bool", "int" or "float").
    std::string variable, variableType;
    // held: the game control.
    GameControl control = GameControl::kNone;
    float value = 0, upper = 0;
    // kPreviousAction: the action ids as written, their indices once every declaration is loaded
    // (runtime/ActionRegistry.cpp), the seconds since it ended (< 0 = any) and how it ended. kHitReceived: within.
    std::vector<std::string> actionNames;
    std::vector<int> actions;
    // kRecentEvent: the event names as written, their history ids once every declaration is loaded. kFoot: FootLeft
    // and FootRight, in that order.
    std::vector<std::string> eventNames;
    std::vector<int> events;
    float within = -1.0f;
    std::string ended = "any";
};
struct Program {
    std::vector<ConditionFlow::Node> nodes;
    std::vector<Predicate> predicates;
    std::vector<std::string> nodeIds;
    int entry = ConditionFlow::absent;
};
// One <Check> (subject defaults to self). Atomic: on failure `output` is left as it was and `error` holds the path and
// the reason.
bool ReadCheck(pugi::xml_node check, Predicate& output, std::string& error);
// A check that takes several values (0.12.301): `type`, `state` or `option` as a comma list, true when any value
// holds. The attribute that may list values for a condition kind, or null.
const char* MultiValueKey(std::string_view kind);
// One <Check> as one predicate per value (one for a single value). Atomic like ReadCheck.
bool ReadChecks(pugi::xml_node check, std::vector<Predicate>& output, std::string& error);
}
