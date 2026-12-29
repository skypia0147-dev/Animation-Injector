#include "XmlV2.h"
#include "runtime/ActionSpec.h"
#include "runtime/PairedRig.h"
#include "runtime/CarrySpec.h"
#include "runtime/LadderSpec.h"
#include "runtime/BodyPart.h"
#include "runtime/SignalNames.h"
#include "ConditionFlowXml.h"
#include "Cards.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

// One pass from the AnimationSet document (format 6, docs/설계-형식6-조건카드.md) to runtime declarations: every
// element is validated and then read into its ActionSpec fields; starts and condition cards become the actions'
// triggers and selecting programs (Cards.h). Times keep their textual forms ("@seconds",
// "@end-seconds", "event") between the two steps so that numbers convert exactly as the
// declaration loader always has (strtof and pugixml's as_float on the author's text).
namespace AnimationInjector::XmlV2 {
namespace {
using Node = pugi::xml_node;
using Names = std::initializer_list<std::string_view>;
std::string get(Node n, const char* key, const char* fallback = "") { return n.attribute(key).as_string(fallback); }
bool has(Names names, std::string_view value) { return std::find(names.begin(), names.end(), value) != names.end(); }
std::string lower(std::string value) {
    for (char& c : value) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return value;
}
// The element as the author wrote it: its path and id.
std::string where(Node n) { return n.path() + (n.attribute("id") ? " [" + get(n, "id") + "]" : ""); }
[[noreturn]] void fail(Node n, const std::string& reason) { throw std::runtime_error(where(n) + ": " + reason); }
// What a condition card holds (a start's, a transition's or a QTE result's).
const Names kCardParts = {"Check", "And", "Or", "Row", "True", "False"};
void shape(Node n, Names attrs, Names children = {}) {
    for (auto a : n.attributes())
        if (!has(attrs, a.name())) fail(n, "Unknown attribute '" + std::string(a.name()) + "'");
    for (auto c : n.children()) {
        if (c.type() == pugi::node_element && !has(children, c.name())) fail(c, "Unsupported element");
        if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata)
            fail(n, "Text inside the element is not allowed");
    }
}
Node one(Node n, const char* name) {
    auto c = n.child(name);
    if (c && c.next_sibling(name)) fail(c, "Duplicate element");
    return c;
}
std::string required(Node n, const char* key) {
    auto s = get(n, key);
    if (s.empty()) fail(n, std::string(key) + " value is required");
    return s;
}
void identifier(Node n, const std::string& s) {
    auto letter = [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    if (s.empty() || s.size() > 64 || !letter(s[0]) || !std::all_of(s.begin(), s.end(), [&](unsigned char c) {
            return letter(c) || (c >= '0' && c <= '9') || c == '_';
        }))
        fail(n, "An ID must start with a letter and use up to 64 letters, digits or underscores: " + s);
}
double numeric(Node n, std::string_view value, double max = 600, double min = 0) {
    double v = 0;
    auto [end, ec] = std::from_chars(value.data(), value.data() + value.size(), v);
    if (value.empty() || ec != std::errc{} || end != value.data() + value.size() || !std::isfinite(v) || v < min ||
        v > max)
        fail(n, "Number out of range or malformed: " + std::string(value));
    return v;
}
void num(Node n, const char* key, double max = 600, double min = 0) {
    if (n.attribute(key)) numeric(n, get(n, key), max, min);
}
void boolean(Node n, const char* key) {
    if (n.attribute(key) && !has({"true", "false"}, get(n, key))) fail(n, std::string(key) + " must be true or false");
}
void choice(Node n, const char* key, Names values) {
    if (n.attribute(key) && !has(values, get(n, key)))
        fail(n, std::string(key) + " value is not supported: " + get(n, key));
}
void eventName(Node n, const std::string& name) {
    if (name.empty() || name.size() > 256 || name.find_first_of("@|\r\n\t") != std::string::npos)
        fail(n, "Invalid event name: " + name);
    // runtime/AnnotationCommands.h: "AI" carries annotation commands (AI.CamShake|strength|duration).
    if (lower(name) == "ai")
        fail(n, "AI is the event name reserved for annotation commands (0.12.274): AI.CamShake|strength|duration");
}
void clip(Node n, const std::string& name) {
    auto s = lower(name);
    std::replace(s.begin(), s.end(), '\\', '/');
    if (s.empty() || s.size() > 1024 || s[0] == '/' || s.find(':') != std::string::npos || !s.ends_with(".hkx"))
        fail(n, "A relative HKX path is required: " + name);
    // The engine opens animation files through narrow code-page paths: a name outside printable ASCII is
    // never found. Letters, digits and the symbols Windows allows in names are accepted.
    for (const unsigned char c : name)
        if (c < 0x20 || c > 0x7E || std::strchr("*?\"<>|", c))
            fail(n, "HKX paths use only ASCII letters, digits and symbols (the game cannot find other characters): " +
                        name);
    std::size_t begin = 0;
    while (begin < s.size()) {
        auto end = s.find('/', begin);
        auto part = s.substr(begin, end - begin);
        if (part == ".." || part.empty()) fail(n, "Parent or empty path parts cannot be used");
        if (end == std::string::npos) break;
        begin = end + 1;
    }
}
std::vector<std::string> list(const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < s.size()) {
        auto end = s.find(',', start);
        auto value = s.substr(start, end - start);
        while (!value.empty() && value.front() == ' ') value.erase(0, 1);
        while (!value.empty() && value.back() == ' ') value.pop_back();
        out.push_back(value);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}
std::vector<std::string> eventList(Node n, const char* attr) {
    auto text = required(n, attr);
    std::vector<std::string> result;
    std::set<std::string> seen;
    std::size_t start = 0;
    do {
        auto end = text.find(',', start);
        auto value = text.substr(start, end == std::string::npos ? end : end - start);
        auto first = value.find_first_not_of(" ");
        auto last = value.find_last_not_of(" ");
        value = first == std::string::npos ? "" : value.substr(first, last - first + 1);
        if (value.empty() || value.size() > 64 ||
            std::any_of(value.begin(), value.end(), [](unsigned char c) { return c < 32 || c == 127; }))
            fail(n, "invalid event list item (1..64 characters)");
        if (seen.insert(lower(value)).second) result.push_back(value);
        if (end == std::string::npos) break;
        start = end + 1;
    } while (true);
    return result;
}

// "@0.35" → 0.35 (from the start), "@end" → 0 (the end), "@end-0.05" → 0.05 (before the end). An event
// name returns false.
bool ParseAt(const char* text, float& time, bool& relativeToEnd) {
    if (!text || text[0] != '@') return false;
    const char* t = text + 1;
    if (_strnicmp(t, "end", 3) == 0) {
        relativeToEnd = true;
        const char* rest = t + 3;
        time = (*rest == '-') ? std::fabs(std::strtof(rest + 1, nullptr)) : 0.0f;
        return true;
    }
    relativeToEnd = false;
    time = std::strtof(t, nullptr);
    return true;
}
// vanilla:Attack → the native event name substrings its cancel window inherits. The character graph's jumps are
// JumpStandingStart and JumpDirectionalStart (0_master, 11-01): "jumpStart" matched neither.
// A seconds time read as a clock time or an event: Recovery, QTE, Cost, CarryRelease.
void ReadMoment(const std::string& text, std::string& event, float& at) {
    float t;
    bool relative;
    if (ParseAt(text.c_str(), t, relative)) {
        if (!relative) at = t;
    } else
        event = text;
}
// On/off slot (Rotate, IFrame, HyperArmor).
void ReadSlot(SlotWindow& w, const std::string& on, const std::string& off) {
    w.enabled = true;
    float t;
    bool relative;
    if (ParseAt(on.c_str(), t, relative)) {
        if (!relative) w.onAt = t;
    } else
        w.onEvent = on;
    if (ParseAt(off.c_str(), t, relative)) {
        w.offAt = t;
        w.offRel = relative;
    } else
        w.offEvent = off;
}
enum class Basis { Seconds, End, Either };
std::string clock(Node n, const std::string& s, Basis basis) {
    const bool end = s == "end" || s.starts_with("end-");
    if (end) {
        if (basis == Basis::Seconds) fail(n, "The current runtime does not support an end-based time here");
        if (s != "end") numeric(n, s.substr(4));
    } else {
        if (basis == Basis::End) fail(n, "The current runtime supports only an end-based time here");
        numeric(n, s);
    }
    return "@" + s;
}
std::string time(Node n, const char* name, Basis basis, const char* def = nullptr) {
    const auto s = def ? get(n, name, def) : required(n, name);
    const bool event = s.starts_with("event:");
    std::string out;
    if (event) {
        out = s.substr(6);
        eventName(n, out);
    } else
        out = clock(n, s, basis);
    return out;
}
// A clip time in seconds (or from the end where `basis` allows), never an event: an event moment of a
// function is a global EventRegistry entry (format 3 on).
std::string seconds(Node n, const char* name, Basis basis, const char* def = nullptr) {
    const auto s = def ? get(n, name, def) : required(n, name);
    if (s.starts_with("event:"))
        fail(n, std::string(name) + ": event timing is set with an event feature in EventRegistry");
    return clock(n, s, basis);
}
template<class T, std::size_t N>
T Pick(const std::pair<std::string_view, T> (&table)[N], std::string_view value, T fallback) {
    for (const auto& [name, v] : table)
        if (name == value) return v;
    return fallback;
}
const std::pair<std::string_view, EventOp> kOps[] = {{"hide", EventOp::kHide}, {"show", EventOp::kShow},
    {"cost", EventOp::kCost}, {"shake", EventOp::kShake}, {"stopVelocity", EventOp::kStopVelocity},
    {"timeOn", EventOp::kTimeOn}, {"timeOff", EventOp::kTimeOff}, {"iframeOn", EventOp::kIFrameOn},
    {"iframeOff", EventOp::kIFrameOff}, {"armorOn", EventOp::kArmorOn}, {"armorOff", EventOp::kArmorOff},
    {"rotateOn", EventOp::kRotateOn}, {"rotateOff", EventOp::kRotateOff}, {"cancel", EventOp::kCancel},
    {"fireArrow", EventOp::kFireArrow}, {"ragdoll", EventOp::kRagdoll}, {"strike", EventOp::kStrike},
    {"sound", EventOp::kSound}, {"globalSet", EventOp::kGlobalSet}, {"modEvent", EventOp::kModEvent},
    {"gripHold", EventOp::kGripHold}, {"gripRelease", EventOp::kGripRelease}, {"animEvent", EventOp::kAnimEvent},
    {"attackDataOn", EventOp::kAttackDataOn}, {"attackDataOff", EventOp::kAttackDataOff},
    {"graphSet", EventOp::kGraphSet}};
// <Do op="magic" action> (11-01): one function for a spell, the action says what it does.
const std::pair<std::string_view, EventOp> kMagicActions[] = {
    {"cast", EventOp::kMagicCast}, {"add", EventOp::kMagicAdd}, {"remove", EventOp::kMagicRemove}};
const std::pair<std::string_view, EventTarget> kTargets[] = {{"both", EventTarget::kBoth},
    {"player", EventTarget::kPlayer}, {"initiator", EventTarget::kInitiator}, {"receiver", EventTarget::kReceiver}};
// Where a <Do> stands (0.12.281): a registered event's function holds what it acts with (op, a spell, a ragdoll's
// direction); an action's <EventValues> the numbers it runs with there; a clip-time effect both. A registered
// function may also hold numbers (1.1.0): its defaults, for a sender whose action gives none (a clip another mod's
// action plays, swapped in by OAR).
enum class DoUse { kRegistry, kValues, kTimed };
constexpr std::initializer_list<const char*> kNumbers = {"delay", "stamina", "magicka", "health", "strength",
    "duration", "factor", "ease", "damage", "force", "ratio", "amount", "radius", "angle", "up", "down", "edge",
    "volume", "value", "number"};
// What a sound, a global and a mod event act with (0.12.296): a registered event's function holds them.
constexpr std::initializer_list<const char*> kOpKinds = {"file", "bone", "restore", "name", "text", "measure"};
// A strike's settings that say whom it hits and how (StrikeSpec.h): a registered event's function holds them.
constexpr std::initializer_list<const char*> kStrikeKinds = {"pick", "hit", "hand", "block", "reaction", "without"};
// What a real hit brings along, each named in a strike's `without` to leave it out (0.12.294).
constexpr Names kStrikeExtras = {"enchantment", "poison", "perks", "impact", "hitEvent"};
// A strike (0.12.293): whom it hits and how from `pick`·`hit`·`hand`·`block`, its numbers from the rest.
void strikeSpec(Node e, DoUse use, StrikeSpec& s) {
    choice(e, "pick", {"partner", "combatTarget", "crosshair", "area"});
    choice(e, "hit", {"hostile", "all"});
    choice(e, "hand", {"right", "left", "both"});
    choice(e, "block", {"vanilla", "ignore"});
    choice(e, "reaction", {"none", "stagger", "push"});
    num(e, "ratio", 100);
    num(e, "amount", 100000);
    num(e, "radius", 5000);
    num(e, "angle", 360, 1);
    num(e, "up", 5000);
    num(e, "down", 5000);
    num(e, "edge", 1);
    if (e.attribute("ratio") && e.attribute("amount"))
        fail(e, "a strike takes either ratio (weapon damage ratio) or amount (fixed damage), not both");
    const auto pick = get(e, "pick", "combatTarget");
    if (use != DoUse::kValues && pick != "area")
        for (const char* n : {"radius", "angle", "up", "down", "edge", "hit"})
            if (e.attribute(n)) fail(e, std::string(n) + " is used with pick=\"area\" only");
    // After the damage (0.12.294): a stagger's strength (0~1) or a push's force (0~20).
    const auto reaction = get(e, "reaction", "none");
    if (use != DoUse::kValues) {
        if (e.attribute("strength") && reaction != "stagger")
            fail(e, "a strike's strength is the strength of reaction=\"stagger\"");
        if (e.attribute("force") && reaction != "push") fail(e, "a strike's force is the force of reaction=\"push\"");
    }
    if (e.attribute("strength") && e.attribute("strength").as_float(0) > 1.0f)
        fail(e, "a strike's strength (stagger strength) is 0 to 1");
    const std::string without = get(e, "without");
    for (std::size_t at = 0; at <= without.size();) {
        const auto end = std::min(without.find(',', at), without.size());
        const auto name = without.substr(at, end - at);
        if (!name.empty() && !has(kStrikeExtras, name))
            fail(e, "without takes enchantment, poison, perks, impact and hitEvent: " + name);
        if (name == "enchantment") s.enchantment = false;
        if (name == "poison") s.poison = false;
        if (name == "perks") s.perks = false;
        if (name == "impact") s.impact = false;
        if (name == "hitEvent") s.hitEvent = false;
        at = end + 1;
    }
    s.reaction = reaction == "stagger" ? StrikeSpec::Reaction::kStagger
                 : reaction == "push"  ? StrikeSpec::Reaction::kPush
                                       : StrikeSpec::Reaction::kNone;
    auto value = [&](const char* n, float fallback) {
        const float v = e.attribute(n).as_float(fallback);
        return std::isfinite(v) ? v : fallback;
    };
    s.pick = pick == "partner"     ? StrikeSpec::Pick::kPartner
             : pick == "crosshair" ? StrikeSpec::Pick::kCrosshair
             : pick == "area"      ? StrikeSpec::Pick::kArea
                                   : StrikeSpec::Pick::kCombatTarget;
    s.hostileOnly = get(e, "hit", "hostile") != "all";
    const auto hand = get(e, "hand", "right");
    s.hand = hand == "left"   ? StrikeSpec::Hand::kLeft
             : hand == "both" ? StrikeSpec::Hand::kBoth
                              : StrikeSpec::Hand::kRight;
    s.block = get(e, "block", "vanilla") == "ignore" ? StrikeSpec::Block::kIgnore : StrikeSpec::Block::kVanilla;
    s.base = e.attribute("amount") ? StrikeSpec::Base::kFixed : StrikeSpec::Base::kWeapon;
    s.ratio = std::clamp(value("ratio", 1.0f), 0.0f, 100.0f);
    s.amount = std::clamp(value("amount", 10.0f), 0.0f, 100000.0f);
    s.radius = std::clamp(value("radius", 150.0f), 0.0f, 5000.0f);
    s.angle = std::clamp(value("angle", 60.0f), 1.0f, 360.0f);
    s.up = std::clamp(value("up", 150.0f), 0.0f, 5000.0f);
    s.down = std::clamp(value("down", 60.0f), 0.0f, 5000.0f);
    s.edge = std::clamp(value("edge", 1.0f), 0.0f, 1.0f);
    s.duration = std::clamp(value("duration", 0.0f), 0.0f, 30.0f);
    s.stagger = std::clamp(value("strength", 0.5f), 0.0f, 1.0f);
    s.force = std::clamp(value("force", 5.0f), 0.0f, static_cast<float>(RagdollPush::kMaxForce));
}
EventFunctionSpec eventFunction(Node e, DoUse use) {
    const bool timed = use == DoUse::kTimed;
    // A window's span (11-02): a registered function's own `duration`, 0~60 seconds; elsewhere duration is a shake's.
    const auto opName = get(e, "op");
    const bool window = opName == "iframeOn" || opName == "armorOn" || opName == "rotateOn" || opName == "timeOn" ||
                        opName == "attackDataOn";
    if (use == DoUse::kValues) {
        for (const char* n : {"plugin", "form", "direction", "target", "from", "at"})
            if (e.attribute(n))
                fail(e,
                    std::string(n) +
                        ": <EventValues> holds values only (0.12.281). The spell and the ragdoll direction are set in the event registration");
        if (e.attribute("view") || (e.attribute("hand") && get(e, "op").starts_with("grip")))
            fail(e, "A grip's hand and view are set in the event registration");
        for (const char* n : kStrikeKinds)
            if (e.attribute(n))
                fail(e, std::string(n) +
                            ": a strike's target and method (pick, hit, hand, block) are set in the event registry");
        for (const char* n : kOpKinds)
            if (e.attribute(n))
                fail(e,
                    std::string(n) +
                        ": a sound's file and bone, a global's restore, a mod event's name and text, and a resource cost's unit are set in the event registry");
        shape(e, {"op", "action", "delay", "stamina", "magicka", "health", "strength", "duration", "factor", "ease",
                     "damage", "force", "ratio", "amount", "radius", "angle", "up", "down", "edge", "volume", "value",
                     "number"});
    }
    // A registered event's function changes the actor that sent the event (0.12.273); a pair's clip-time effect
    // names the role it changes (both actors play the clip, so no role sends it).
    if (timed)
        shape(e, {"at", "op", "action", "target", "plugin", "form", "delay", "stamina", "magicka", "health", "strength",
                     "duration", "factor", "damage", "direction", "force", "pick", "hit", "hand", "block", "ratio",
                     "amount", "radius", "angle", "up", "down", "edge", "reaction", "without", "file", "bone", "volume",
                     "value", "restore", "name", "text", "number", "measure", "ease", "view"});
    else if (use == DoUse::kRegistry)
        shape(e, {"op", "action", "plugin", "form", "direction", "pick", "hit", "hand", "block", "reaction", "without",
                     "file", "bone", "restore", "name", "text", "measure", "duration", "view", "delay", "stamina",
                     "magicka", "health", "strength", "factor", "ease", "damage", "force", "ratio", "amount", "radius",
                     "angle", "up", "down", "edge", "volume", "value", "number"});
    const auto op = required(e, "op");
    choice(e, "op",
        {"hide", "show", "magic", "cost", "shake", "stopVelocity", "timeOn", "timeOff", "iframeOn", "iframeOff",
            "armorOn", "armorOff", "rotateOn", "rotateOff", "cancel", "fireArrow", "ragdoll", "strike", "sound",
            "globalSet", "modEvent", "gripHold", "gripRelease", "animEvent", "attackDataOn", "attackDataOff",
            "graphSet"});
    choice(e, "action", {"cast", "add", "remove"});
    if (op == "magic")
        required(e, "action");
    else if (e.attribute("action"))
        fail(e, "action is for magic only");
    choice(e, "target", {"both", "player", "initiator", "receiver"});
    choice(e, "bone", {"spine", "head", "rightHand", "leftHand", "root"});
    choice(e, "restore", {"end"});
    // A cost's amounts as values or as percent of each maximum (10-31).
    choice(e, "measure", {"value", "percent"});
    if (e.attribute("measure") && get(e, "op") != "cost") fail(e, "measure is for cost only");
    if (get(e, "measure") == "percent")
        for (const char* n : {"stamina", "magicka", "health"}) num(e, n, 100);
    num(e, "volume", 1);
    num(e, "delay", 60);
    num(e, "stamina", 100000);
    num(e, "magicka", 100000);
    num(e, "health", 100000);
    num(e, "strength", 10);
    if (window && use != DoUse::kRegistry && e.attribute("duration"))
        fail(e, "A window's duration (span) is set in the event registry");
    if (use == DoUse::kRegistry && e.attribute("duration") && !window)
        fail(e, "A registered duration is the span of iframeOn·armorOn·rotateOn·timeOn·attackDataOn (a shake's or a "
                "strike's duration goes in <EventValues>)");
    num(e, "duration", window ? 60 : 30);
    num(e, "factor", 5, 0.05);
    num(e, "ease", 2);
    if (e.attribute("ease") && get(e, "op") != "timeOn") fail(e, "ease is for timeOn only");
    choice(e, "direction", {"down", "up", "forward", "backward", "left", "right"});
    num(e, "force", RagdollPush::kMaxForce);
    std::string form = get(e, "form");
    // An action's values for a cost or a time scale are what those functions run with: they must be given.
    if (use == DoUse::kValues && op == "cost" && !e.attribute("stamina") && !e.attribute("magicka") &&
        !e.attribute("health"))
        fail(e, "cost needs stamina, magicka or health");
    if (use == DoUse::kValues && op == "timeOn" && !e.attribute("factor")) fail(e, "timeOn needs factor");
    if (use == DoUse::kValues) {
        // The registry's spell and ragdoll direction are its own: nothing to read here.
    } else if (op == "magic" || op == "globalSet" || (op == "sound" && !e.attribute("file"))) {
        const auto plugin = required(e, "plugin");
        required(e, "form");
        if (plugin.find_first_of("/\\:") != std::string::npos) fail(e, "plugin takes a file name only");
        if (form.starts_with("0x") || form.starts_with("0X")) form.erase(0, 2);
        if (form.empty() || form.size() > 8 ||
            !std::all_of(form.begin(), form.end(), [](unsigned char c) { return std::isxdigit(c) != 0; }))
            fail(e, "form must be a hexadecimal ID");
    } else if (e.attribute("plugin") || e.attribute("form"))
        fail(e, "plugin and form are for magic, sound and globalSet only");
    // A shot fires when its event or clip time comes (0.12.303): the arrow leaves with no draw, `damage` percent of
    // a full draw's damage (1~1000, default 100).
    if (op == "fireArrow") {
        num(e, "damage", 1000, 1);
        if (e.attribute("delay")) fail(e, "fireArrow takes no delay (it fires right at its event or clip time)");
    } else if (e.attribute("damage"))
        fail(e, "damage is used only by fireArrow");
    if (op != "ragdoll" && e.attribute("direction")) fail(e, "direction is used by ragdoll only");
    if (op != "ragdoll" && op != "strike" && e.attribute("force")) fail(e, "force is used by ragdoll and strike only");
    // A sound, a global and a mod event (0.12.296).
    if (op == "sound") {
        if (use != DoUse::kValues && e.attribute("file") && (e.attribute("plugin") || e.attribute("form")))
            fail(e, "sound takes either file (a sound file) or plugin and form (a registered sound), not both");
        if (use != DoUse::kValues && !e.attribute("file") && !e.attribute("plugin"))
            fail(e, "sound needs file (a sound file) or plugin and form (a registered sound)");
        const std::string path = get(e, "file");
        if (path.find(':') != std::string::npos || path.starts_with("\\") || path.starts_with("/") ||
            path.find("..") != std::string::npos)
            fail(e, "sound's file is a path under Data (sound\\fx\\…\\a.wav)");
    } else if (e.attribute("file") || e.attribute("bone") || e.attribute("volume"))
        fail(e, "file, bone and volume are used by sound only");
    if (op != "globalSet" && op != "graphSet" && e.attribute("value"))
        fail(e, "value is used by globalSet and graphSet only");
    if (op != "globalSet" && e.attribute("restore")) fail(e, "restore is used by globalSet only");
    if (op == "modEvent") {
        if (use != DoUse::kValues && get(e, "name").empty()) fail(e, "modEvent needs a name");
    } else if (op == "animEvent") {
        // The event the actor's graph would have sent (1.1.0): a name only.
        if (use != DoUse::kValues && get(e, "name").empty()) fail(e, "animEvent needs a name");
        if (e.attribute("text") || e.attribute("number")) fail(e, "text and number are used by modEvent only");
    } else if (op == "attackDataOn") {
        // The race's attack data by its event name (1.1.0), over the action's own until attackDataOff.
        const auto name = get(e, "name");
        if (use != DoUse::kValues &&
            (name.empty() || name.size() > 64 || name.find_first_of(" \t|") != std::string::npos))
            fail(e,
                "attackDataOn needs a name: the attack data's event name (attackStart, attackStartLeftHand, bashStart)");
        if (e.attribute("text") || e.attribute("number")) fail(e, "text and number are used by modEvent only");
    } else if (op == "graphSet") {
        // A variable a <VariableRegistry> registers (1.2.0), set to `value` as its registered type.
        if (use != DoUse::kValues) {
            if (!GraphVariables::ValidName(get(e, "name")))
                fail(e, "graphSet needs a name: a registered graph variable (1–64 letters, digits or underscores)");
            required(e, "value");
        } else if (e.attribute("value"))
            fail(e, "graphSet's value is the registry's: what it writes");
        if (e.attribute("text") || e.attribute("number")) fail(e, "text and number are used by modEvent only");
    } else if (e.attribute("name") || e.attribute("text") || e.attribute("number"))
        fail(e, "name is used by modEvent, animEvent, attackDataOn and graphSet; text and number by modEvent only");
    // A hold of a hand's attachment bone (1.0.9): which hands (required where the registry or a clip time says what
    // it acts with) and which views (default third person). A release lets go at once.
    const bool grip = op == "gripHold" || op == "gripRelease";
    if (grip) {
        if (use != DoUse::kValues) required(e, "hand");
        choice(e, "hand", {"right", "left", "both"});
        choice(e, "view", {"third", "first", "both"});
    } else if (e.attribute("view"))
        fail(e, "view is used only with gripHold and gripRelease");
    if (op != "strike")
        for (const char* n : {"pick", "hit", "hand", "block", "ratio", "amount", "radius", "angle", "up", "down",
                 "edge", "reaction", "without"})
            if (e.attribute(n) && !(grip && std::string_view(n) == "hand"))
                fail(e, std::string(n) + " is used by strike only");
    auto number = [](pugi::xml_attribute attr, float fallback, float maximum) {
        const float value = attr.as_float(fallback);
        return std::isfinite(value) ? std::clamp(value, 0.0f, maximum) : fallback;
    };
    EventFunctionSpec f;
    f.op = op == "magic" ? Pick(kMagicActions, get(e, "action"), EventOp::kMagicCast)
                         : Pick(kOps, op, EventOp::kMagicCast);
    // A registered event's function changes its sender; a clip-time effect without a target changes both actors.
    f.target = timed ? Pick(kTargets, get(e, "target", "both"), EventTarget::kBoth) : EventTarget::kSender;
    f.delay = number(e.attribute("delay"), 0, 60);
    f.plugin = get(e, "plugin");
    f.form = form;
    if (op == "ragdoll") {
        const auto direction = get(e, "direction", "down");
        for (std::size_t i = 0; i < RagdollPush::kNames.size(); ++i)
            if (RagdollPush::kNames[i] == direction) f.direction = static_cast<RagdollPush::Direction>(i);
        if (e.attribute("force")) f.force = number(e.attribute("force"), 1, RagdollPush::kMaxForce);
    }
    if (op == "fireArrow") f.arrowDamage = e.attribute("damage").as_float(100.0f) / 100.0f;
    if (op == "strike") strikeSpec(e, use, f.strike);
    if (op == "sound") {
        f.file = get(e, "file");
        f.bone = get(e, "bone", "spine");
        f.volume = number(e.attribute("volume"), 1.0f, 1.0f);
    }
    if (op == "globalSet" || op == "graphSet") {
        const float value = e.attribute("value").as_float(0.0f);
        f.value = std::isfinite(value) ? value : 0.0f;
        f.restore = get(e, "restore") == "end";
    }
    if (grip) {
        ParseGrip(kGripHands, get(e, "hand", "right"), f.gripHand);
        ParseGrip(kGripViews, get(e, "view", "third"), f.gripView);
    }
    if (op == "modEvent") {
        f.name = get(e, "name");
        f.text = get(e, "text");
        const float n = e.attribute("number").as_float(0.0f);
        f.number = std::isfinite(n) ? n : 0.0f;
    }
    if (op == "animEvent" || op == "attackDataOn" || op == "graphSet") f.name = get(e, "name");
    f.stamina = number(e.attribute("stamina"), 0, 100000);
    f.magicka = number(e.attribute("magicka"), 0, 100000);
    f.health = number(e.attribute("health"), 0, 100000);
    f.costPercent = get(e, "measure") == "percent";
    f.strength = number(e.attribute("strength"), 1, 10);
    if (window)
        f.span = number(e.attribute("duration"), 0, 60);
    else
        f.duration = number(e.attribute("duration"), 0.5f, 30);
    f.factor = std::max(0.05f, number(e.attribute("factor"), 1, 5));
    f.ease = number(e.attribute("ease"), 0, 2);
    if (use == DoUse::kRegistry)
        for (const char* n : kNumbers)
            if (e.attribute(n) && !(window && std::string_view(n) == "duration")) f.registryValues = true;
    return f;
}
RecoverySpec recoveryDeclaration(Node r) {
    shape(r, {"at", "blend"});
    num(r, "blend", 5);
    RecoverySpec out;
    out.enabled = true;
    ReadMoment(time(r, "at", Basis::Seconds), out.event, out.at);
    out.move = true;  // movement input ends the action; sprint and jump do not
    out.sprint = false;
    out.jump = false;
    out.blend = r.attribute("blend").as_float(-1.0f);
    return out;
}
// A connection read once the pair's own settings are known (partnerTo needs a pair).
struct LinkDeclaration {
    std::string to, partnerTo, event;
    std::uint32_t key = 0, gamepad = 0;        // the key transition's key (an <Inputs> name resolved, or written here)
    GameControl control = GameControl::kNone;  // or a game control (0.12.292)
    bool partner = false;
    pugi::xml_attribute blend;
    std::string mode, open, close;
    bool timed = false;
    bool onEnd = false, onRelease = false, onMove = false;  // charge (10-30): on="end" / "release" / "move"
    PressKinds::Press press = PressKinds::Press::kDown;     // how its key is pressed (1.0.8)
    bool end = false;                                       // end="true": ends the action, no destination (1.0.8)
    bool onNpc = false;                                     // on="npc": an NPC's own choice (1.1.0)
    float bufferFrom = 0.0f;                                // bufferFrom="seconds": buffered from then (1.1.0)
    float cooldown = 0.0f;                                  // cooldown="seconds" (1.1.0)
};
// The window of a vanilla transition or a Transition: buffered/window/always and its open and close times. No
// from, until or buffer = always (the whole clip).
struct WindowTimes {
    std::string mode, open, close;
    bool timed = false;
};
struct InputInfo {
    Node node;
    std::uint32_t key = 0;                     // DX scan code (+256 mouse)
    std::uint32_t gamepad = 0;                 // the engine's gamepad button code
    GameControl control = GameControl::kNone;  // a game control instead of a key and button (0.12.292)
    bool hasKey = false;
};
// Where a key is given: an <Inputs> name (input="…") or the key itself (key="G" gamepad="A").
struct KeyRef {
    std::string input;  // the <Inputs> name, if one was used
    std::uint32_t key = 0, gamepad = 0;
    GameControl control = GameControl::kNone;
    bool given = false;
};
// Gamepad buttons by name: the engine's codes for the device (the d-pad and buttons are XInput masks, the
// triggers 9 and 10). The editor's button list uses the same names.
constexpr std::pair<const char*, std::uint32_t> kGamepadButtons[] = {{"Up", 0x1}, {"Down", 0x2}, {"Left", 0x4},
    {"Right", 0x8}, {"Start", 0x10}, {"Back", 0x20}, {"LS", 0x40}, {"RS", 0x80}, {"LB", 0x100}, {"RB", 0x200},
    {"A", 0x1000}, {"B", 0x2000}, {"X", 0x4000}, {"Y", 0x8000}, {"LT", 9}, {"RT", 10}};
struct Compiler {
    KeyResolver resolve;
    std::map<std::string, std::string> actions;
    std::set<std::string> singleActions;
    std::map<std::string, PairedRig::Kind> actionRigs;  // an Action's rig (creature actions, 11-05), a Pair's initiator
    std::set<std::string> putdownActions;               // Actions a Carry names as its putdown
    std::set<std::string> partActions;  // Actions with body= (runtime/BodyPart.h): no pair, QTE or partner goes to one
    View fileView = View::kThird;       // <AnimationSet view> (runtime/ViewSpec.h)
    std::map<std::string, InputInfo> inputs;
    std::set<std::string> actionIds, inputIds;
    std::vector<std::string> declared;  // every Action/Pair id in document order
    std::vector<bool> pairs;            // declared[i] is a Pair
    Cards::Shared shared;               // the root's <Condition id> cards
    std::set<std::string> taken;        // action and start ids (lower case), for the selecting actions' names
    // Selecting actions a transition or a QTE result goes through (T5), after the document's actions.
    struct Trailing {
        std::string id;
        Cards::Compiled compiled;
    };
    std::vector<Trailing> trailing;
    std::map<std::string, std::string> made;         // their ids -> "pair" or "action"
    std::map<std::string, std::string> byCondition;  // a shared card -> the selecting action holding it alone
    // An event QTE result's action (0.12.249): the registry is read before the actions, so it is checked after them.
    std::vector<std::pair<Node, std::string>> eventQteTargets;
    // The file's place among the loaded files (its AnimationSet's id, Settings.cpp): the runtime names an action
    // "<qualifier>_<id>", so two files' actions never meet whatever ids their authors chose. Empty: the ids as written.
    std::string qualifier;
    std::string global(const std::string& id) const {
        return qualifier.empty() || id.empty() ? id : qualifier + "_" + id;
    }
    // Every action a file names is one of its own (actionRef, Cards): each such name gets the file's qualifier.
    void qualify(ActionSpec& s) const {
        s.id = global(s.id);
        for (auto& a : s.flowActions) a = global(a);
        for (auto& l : s.links) {
            l.action = global(l.action);
            l.partnerAction = global(l.partnerAction);
        }
        qualify(s.qtes);
        s.carry.putdownAction = global(s.carry.putdownAction);
        for (auto& p : s.flow.predicates)
            for (auto& name : p.actionNames) name = global(name);
    }
    void qualify(std::vector<QteSpec>& qtes) const {
        for (auto& q : qtes)
            for (auto& r : q.results) {
                r.to = global(r.to);
                r.partnerTo = global(r.partnerTo);
            }
    }
    // A key the runtime will use: a table name or code:<1..265>. The resolver reports
    // unknown names as 0 or as a value above 265 (UINT32_MAX in the DLL); both fail here,
    // so a typo cannot become a key code that no input event ever matches.
    std::uint32_t keyCode(Node n, const std::string& value) {
        if (value.starts_with("code:")) {
            const auto v = numeric(n, value.substr(5), 265, 1);
            if (std::floor(v) != v) fail(n, "A key code must be an integer");
            return static_cast<std::uint32_t>(v);
        }
        if (value.empty() || value == "None" ||
            !std::all_of(value.begin(), value.end(), [](unsigned char ch) { return std::isalnum(ch) != 0; }) ||
            (value.size() > 1 && std::isdigit(static_cast<unsigned char>(value[0]))) || !resolve)
            fail(n, "Unknown key name: " + value);
        const auto code = resolve(value.c_str());
        if (code < 1 || code > 265) fail(n, "Unknown key name: " + value);
        return code;
    }
    // Empty and None mean "no keyboard or mouse key" where a gamepad button may be used instead.
    std::uint32_t optionalKeyCode(Node n, const std::string& value) {
        return value.empty() || value == "None" ? 0 : keyCode(n, value);
    }
    // A gamepad button: a name (kGamepadButtons) or code:<1..65535>; 0 when the attribute is absent.
    std::uint32_t gamepadCode(Node n, const char* attr = "gamepad") {
        if (!n.attribute(attr)) return 0;
        const auto value = get(n, attr);
        for (const auto& [name, code] : kGamepadButtons)
            if (_stricmp(value.c_str(), name) == 0) return code;
        if (value.starts_with("code:")) {
            const auto v = numeric(n, value.substr(5), 65535, 1);
            if (std::floor(v) != v) fail(n, "A pad button code must be an integer");
            return static_cast<std::uint32_t>(v);
        }
        fail(n, "Unknown pad button: " + value +
                    " (A B X Y LB RB LT RT LS RS Start Back Up Down Left Right or code:number)");
    }
    // A game control by its RE::UserEvents name (0.12.292): every device's binding at once.
    GameControl gameControl(Node n) {
        const auto value = get(n, "control");
        const auto control = ParseGameControl(value);
        if (control == GameControl::kNone) {
            std::string names;
            for (int i = 1; i < kGameControlCount; ++i) (names += ' ') += kGameControlNames[i];
            fail(n, "Unknown game control: " + value + " (" + names.substr(1) + ")");
        }
        return control;
    }
    // input="<Inputs name>", key=/gamepad= or control= (a game control) written here; only one of them.
    KeyRef keyRef(Node n) {
        KeyRef r;
        const bool named = n.attribute("input"), direct = n.attribute("key") || n.attribute("gamepad"),
                   control = n.attribute("control");
        if (named + direct + control > 1) fail(n, "Write only one of input, key/gamepad or control");
        if (named) {
            inputRef(n);
            r.input = get(n, "input");
            const auto& in = inputs.at(r.input);
            r.key = in.hasKey ? in.key : 0;
            r.gamepad = in.gamepad;
            r.control = in.control;
        } else if (direct) {
            r.key = optionalKeyCode(n, get(n, "key"));
            r.gamepad = gamepadCode(n);
            if (!r.key && !r.gamepad) fail(n, "A key or pad button is required");
        } else if (control)
            r.control = gameControl(n);
        r.given = named || direct || control;
        return r;
    }
    void inputRef(Node n, const char* attr = "input") {
        if (n.attribute(attr) && !inputs.contains(get(n, attr))) fail(n, "Undefined input: " + get(n, attr));
    }
    void actionRef(Node n, const char* attr) {
        if (!actions.contains(required(n, attr))) fail(n, "Undefined action: " + get(n, attr));
    }
    void input(Node n) {
        shape(n, {"id", "key", "gamepad", "control"});
        auto id = required(n, "id");
        identifier(n, id);
        if (!inputIds.insert(lower(id)).second) fail(n, "Duplicate input ID");
        InputInfo info{n};
        if (n.attribute("control")) {
            if (n.attribute("key") || n.attribute("gamepad"))
                fail(n, "control is not written together with key or gamepad");
            info.control = gameControl(n);
            inputs.emplace(id, info);
            return;
        }
        if (auto key = n.attribute("key")) {
            info.key = keyCode(n, key.value());
            info.hasKey = true;
        }
        info.gamepad = gamepadCode(n);
        if (!n.attribute("key") && !info.gamepad) fail(n, "A key, pad button or control is needed");
        inputs.emplace(id, info);
    }
    // One <QTE>: an action's (links: its transitions are collected there) or an event's (no links: started by
    // its event, 0.12.248).
    QteSpec qte(Node q, Node owner, bool pair, std::set<std::string>& qteIds, std::vector<LinkDeclaration>* links) {
        if (!links) {
            // Started by its event (0.12.248): at once, for the player, with no action to go to.
            shape(q,
                {"id", "key", "gamepad", "speed", "successWindow", "perfectWindow", "scale", "x", "y", "anchor",
                    "delay", "reducedMotion", "hidden", "type", "pressCount", "perfectBefore", "control", "stopEvent",
                    "feedback", "channel", "design"},
                {"Success", "Failure", "Perfect", "Input"});
        } else
            shape(q,
                {"id", "at", "key", "gamepad", "inputOwner", "eventSource", "speed", "successWindow", "perfectWindow",
                    "scale", "x", "y", "anchor", "delay", "reducedMotion", "hidden", "type", "pressCount",
                    "perfectBefore", "control", "stopEvent", "replaceActive", "feedback", "group", "channel", "design"},
                {"Success", "Failure", "Perfect", "Input"});
        if (get(q, "group").size() > 128) fail(q, "QTE group name is too long");
        // Channels run together (runtime Qte::kChannels = 4).
        num(q, "channel", 3);
        if (q.attribute("channel") && q.attribute("channel").as_double() != q.attribute("channel").as_uint())
            fail(q, "channel must be an integer");
        if (q.attribute("control")) gameControl(q);
        boolean(q, "replaceActive");
        num(q, "feedback", 10, .05);
        if (q.attribute("stopEvent")) {
            const auto stop = required(q, "stopEvent");
            eventName(q, stop);
            if (std::any_of(stop.begin(), stop.end(), [](unsigned char c) { return c <= 32 || c == 60 || c == 62; }))
                fail(q, "invalid stopEvent");
        }
        if (q.attribute("control") && get(q, "type") == "keySequence")
            fail(q, "control input does not support keySequence");
        choice(q, "anchor", {"screen", "center", "topLeft", "topRight", "bottomLeft", "bottomRight"});
        choice(q, "type", {"splitArc", "timingBar", "rotatingNeedle", "holdRelease", "rapidPress", "keySequence"});
        // A splitArc's look (0.12.246): the shrinking circle or the converging lines.
        choice(q, "design", {"circle", "converge"});
        if (q.attribute("design") && get(q, "type", "splitArc") != "splitArc")
            fail(q, "design is for type=\"splitArc\"");
        num(q, "pressCount", 100, 1);
        num(q, "perfectBefore", 1);
        if (q.attribute("pressCount") && q.attribute("pressCount").as_double() != q.attribute("pressCount").as_uint())
            fail(q, "pressCount must be an integer");
        auto id = required(q, "id");
        identifier(q, id);
        if (!qteIds.insert(lower(id)).second) fail(q, "duplicate QTE id");
        num(q, "speed", 10, .1);
        num(q, "successWindow", .5, .001);
        num(q, "perfectWindow", .5);
        if (q.attribute("perfectWindow").as_float(.026f) > q.attribute("successWindow").as_float(.085f))
            fail(q, "perfectWindow exceeds successWindow");
        const double minPosition = get(q, "anchor", "screen") == "screen" ? 0 : -1;
        num(q, "scale", 4, .25);
        num(q, "x", 1, minPosition);
        num(q, "y", 1, minPosition);
        num(q, "delay", 10);
        boolean(q, "reducedMotion");
        boolean(q, "hidden");
        choice(q, "inputOwner", {"player", "self", "partner"});
        choice(q, "eventSource", {"self", "partner", "both"});
        if (!pair &&
            (get(q, "inputOwner") == "partner" || get(q, "eventSource") != "" && get(q, "eventSource") != "self"))
            fail(q, "partner QTE requires Pair");
        QteSpec qte;
        if (links)
            ReadMoment(time(q, "at", Basis::Seconds), qte.event, qte.at);
        else
            qte.at = 0;
        // control and keySequence replace the single key, so it is neither read nor validated
        // there (the Grapple migration writes key="LMB" beside control="rightAttack").
        const bool keyUsed = get(q, "control").empty() && get(q, "type") != "keySequence";
        // E is the default only when the attribute is absent; key="" means gamepad only.
        const std::string keyName = q.attribute("key") ? q.attribute("key").value() : "E";
        const auto code = keyUsed ? optionalKeyCode(q, keyName) : 0u;
        const auto pad = gamepadCode(q);
        if (keyUsed && !code && !pad) fail(q, "QTE requires a valid key or gamepad button");
        qte.key = code;
        unsigned inputCount = 0;
        bool allKeys = true, allPads = true;
        for (auto input : q.children("Input")) {
            shape(input, {"key", "gamepad"});
            const auto inputCode = optionalKeyCode(input, get(input, "key"));
            const auto inputPad = gamepadCode(input);
            allKeys &= inputCode != 0;
            allPads &= inputPad != 0;
            if (!inputCode && !inputPad) fail(input, "Input requires a valid key or gamepad button");
            if (qte.sequenceCount < qte.sequence.size()) qte.sequence[qte.sequenceCount++] = {inputCode, inputPad};
            ++inputCount;
        }
        if (get(q, "type") == "keySequence") {
            if (inputCount < 2 || inputCount > 8 || (!allKeys && !allPads))
                fail(q, "keySequence requires 2-8 Inputs and a complete keyboard/mouse or gamepad sequence");
        } else if (inputCount)
            fail(q, "Input children require keySequence");
        int result = 0;
        for (const char* name : {"Success", "Failure", "Perfect"}) {
            auto& outcome = qte.results[result++];
            auto r = one(q, name);
            outcome.recipient = r.attribute("recipient").as_string("self");
            outcome.soundPlugin = r.attribute("soundPlugin").as_string();
            outcome.soundForm = r.attribute("soundForm").as_string();
            outcome.event = r.attribute("event").as_string();
            if (!r) continue;
            if (links)
                shape(
                    r, {"event", "recipient", "to", "partnerTo", "condition", "soundPlugin", "soundForm"}, kCardParts);
            else
                shape(r, {"event", "to", "partnerTo", "condition", "soundPlugin", "soundForm"}, kCardParts);
            if (r.attribute("soundPlugin") || r.attribute("soundForm")) {
                required(r, "soundPlugin");
                const auto form = required(r, "soundForm");
                auto digits = std::string_view(form);
                if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
                if (digits.empty() || digits.size() > 8 ||
                    digits.find_first_not_of("0123456789abcdefABCDEF") != std::string_view::npos)
                    fail(r, "invalid soundForm");
            }
            choice(r, "recipient", {"self", "partner", "both"});
            if (!links && Cards::HasCard(r)) {
                // An event QTE's result through a condition card (T5): the action it picks starts at once.
                if (r.attribute("event")) fail(r, "choose event OR to");
                if (r.attribute("partnerTo")) fail(r, "partnerTo is written only with to (an action)");
                outcome.to = through(r, "QTE_" + id + "_" + name);
                eventQteTargets.emplace_back(r, outcome.to);
                continue;
            }
            if (links && Cards::HasCard(r)) {
                // Through a condition card (T5): the result's event starts the selecting action that holds it.
                if (r.attribute("event")) fail(r, "choose event OR to");
                if (r.attribute("recipient")) fail(r, "transition recipient is fixed to the initiator");
                if (r.attribute("partnerTo")) fail(r, "partnerTo is written only with to (an action)");
                const auto event = "AI_" + global(get(owner, "id")) + "_QTE_" + id + "_" + name;
                LinkDeclaration link;
                link.event = event;
                link.to = through(r, get(owner, "id") + "_" + id + "_" + name);
                links->push_back(std::move(link));
                outcome.event = event;
                continue;
            }
            if (r.attribute("to") && r.attribute("event")) fail(r, "choose event OR to");
            if (!pair && get(r, "recipient") != "" && get(r, "recipient") != "self")
                fail(r, "partner result requires Pair");
            if (r.attribute("event")) eventName(r, required(r, "event"));
            if (r.attribute("partnerTo") && !r.attribute("to")) fail(r, "partnerTo requires to");
            if (r.attribute("to") && !links) {
                // An event's QTE starts the action itself: at once, or once the engine hands a body getting up
                // back (runtime/GetUpHandoff).
                outcome.to = required(r, "to");
                eventQteTargets.emplace_back(r, outcome.to);
                // Asked during a pair (0.12.264), the partner goes to its own ordinary action.
                if (r.attribute("partnerTo")) {
                    outcome.partnerTo = required(r, "partnerTo");
                    eventQteTargets.emplace_back(r, outcome.partnerTo);
                }
            } else if (r.attribute("to")) {
                actionRef(r, "to");
                if (partActions.contains(get(r, "to")))
                    fail(r, "A QTE result cannot go to a part action (body): " + get(r, "to"));
                if (r.attribute("recipient")) fail(r, "transition recipient is fixed to the initiator");
                if (r.attribute("partnerTo")) {
                    actionRef(r, "partnerTo");
                    if (!pair || actions.at(get(r, "to")) == "pair" || actions.at(get(r, "partnerTo")) == "pair")
                        fail(r, "partnerTo requires pair to two ordinary actions");
                    if (partActions.contains(get(r, "partnerTo")))
                        fail(r,
                            "A part action (body) cannot be the partner's (partnerTo) action: " + get(r, "partnerTo"));
                }
                // The result sends this event; a connection on it starts the destination.
                const auto event = "AI_" + global(get(owner, "id")) + "_QTE_" + id + "_" + name;
                LinkDeclaration link;
                link.event = event;
                link.to = get(r, "to");
                link.partner = static_cast<bool>(r.attribute("partnerTo"));
                link.partnerTo = get(r, "partnerTo");
                links->push_back(std::move(link));
                outcome.event = event;
            }
        }
        qte.type = ParseQteType(get(q, "type", "splitArc"));
        qte.pressCount = q.attribute("pressCount").as_uint(10);
        qte.perfectBefore = q.attribute("perfectBefore").as_float(.5f);
        qte.id = id;
        qte.gamepad = pad;
        qte.eventSource = get(q, "eventSource", "self");
        // Unset, a pair QTE started by one actor's event is that actor's (0.12.263): the role whose clip sends the
        // event is the role that sees the prompt. A timed QTE or one heard from both stays the player's in any role.
        qte.inputOwner = get(q, "inputOwner",
            pair && !qte.event.empty() && qte.eventSource != "both" ? qte.eventSource.c_str() : "player");
        qte.speed = q.attribute("speed").as_float(1);
        qte.successWindow = q.attribute("successWindow").as_float(.085f);
        qte.perfectWindow = q.attribute("perfectWindow").as_float(.026f);
        qte.scale = q.attribute("scale").as_float(1);
        qte.anchor = ParseQteAnchor(get(q, "anchor", "screen"));
        const float origin = qte.anchor == QteAnchor::Screen ? .5f : 0;
        qte.x = q.attribute("x").as_float(origin);
        qte.y = q.attribute("y").as_float(origin);
        qte.delay = q.attribute("delay").as_float(0);
        qte.reducedMotion = q.attribute("reducedMotion").as_bool(false);
        qte.hidden = q.attribute("hidden").as_bool(false);
        qte.control = get(q, "control");
        qte.stopEvent = get(q, "stopEvent");
        qte.replaceActive = q.attribute("replaceActive").as_bool();
        qte.feedback = q.attribute("feedback").as_float(1.35f);
        qte.channel = static_cast<std::uint8_t>(std::min(3u, q.attribute("channel").as_uint(0)));
        qte.design = get(q, "design", "circle") == "converge" ? QteDesign::Converge : QteDesign::Circle;
        return qte;
    }
    // <EventRegistry>: every event name of the file, with its functions (none: the name is only registered
    // in the graphs, for an action's window, QTE or trigger).
    void registry(Node r, const std::string& sourceName, std::vector<EventRuleSpec>& out) {
        shape(r, {}, {"Event"});
        std::set<std::string> names;
        for (auto e : r.children("Event")) {
            shape(e, {"name"}, {"Do", "QTE"});
            const auto name = required(e, "name");
            eventName(e, name);
            if (!names.insert(lower(name)).second) fail(e, "Registered the same event twice: " + name);
            EventRuleSpec rule;
            rule.name = name;
            rule.source = sourceName;
            for (auto d : e.children("Do")) rule.functions.push_back(eventFunction(d, DoUse::kRegistry));
            if (rule.functions.size() > 64) fail(e, "Up to 64 features per event");
            std::set<std::string> qteIds;
            for (auto q : e.children("QTE")) rule.qtes.push_back(qte(q, {}, false, qteIds, nullptr));
            if (rule.qtes.size() > 4) fail(e, "Up to 4 QTEs per event");
            out.push_back(std::move(rule));
        }
        if (out.size() > 4096) fail(r, "Up to 4096 event registrations per file");
    }
    // <EventValues> (0.12.281): the numbers this action's or pair's clip runs registered functions with. Which
    // registry function each one gives numbers to is matched once every file is read (EventValuesMatch.h).
    std::vector<EventValuesSpec> eventValues(Node n) {
        shape(n, {}, {"Event"});
        std::vector<EventValuesSpec> out;
        std::set<std::string> names;
        for (auto e : n.children("Event")) {
            shape(e, {"name"}, {"Do"});
            const auto name = required(e, "name");
            eventName(e, name);
            if (!names.insert(lower(name)).second) fail(e, "Values written twice for the same event: " + name);
            EventValuesSpec values;
            values.event = name;
            for (auto d : e.children("Do")) values.functions.push_back(eventFunction(d, DoUse::kValues));
            if (values.functions.empty()) fail(e, "The event has no value: write <Do op=\"…\" …/>");
            if (values.functions.size() > 64) fail(e, "Up to 64 features per event");
            out.push_back(std::move(values));
        }
        return out;
    }
    // from, until and buffer on a <Transition> (its shape is checked by the caller).
    WindowTimes window(Node n) {
        boolean(n, "buffer");
        // from: the clip start unless written; until: the clip end unless written.
        WindowTimes out;
        out.mode = get(n, "buffer", "true") == "true" ? "buffered" : "window";
        out.open = time(n, "from", Basis::Either, "0");
        out.close = time(n, "until", Basis::Either, "end");
        out.timed = true;
        auto a = get(n, "from", "0"), b = get(n, "until", "end");
        // An end-based from (12-08) closes at an end-based time after it, or at the end.
        const auto beforeEnd = [&](const std::string& s) { return s == "end" ? 0.0 : numeric(n, s.substr(4)); };
        if (a.starts_with("end")) {
            if (!b.starts_with("end")) fail(n, "An end-based from needs an end-based until (or none)");
            if (beforeEnd(a) <= beforeEnd(b)) fail(n, "Open must come before close");
        } else if (!a.starts_with("event:") && !b.starts_with("event:") && !b.starts_with("end") &&
                   numeric(n, a) >= numeric(n, b))
            fail(n, "Open must come before close");
        return out;
    }
    // Clip-time functions (<Do at>) and the camera restore (<Camera>), written directly in the action; a pair's
    // interruptOnHit.
    void features(Node n, PairFeatureSpec& out, bool pair) {
        boolean(n, "interruptOnHit");
        const auto c = one(n, "Camera");
        if (!c && !n.child("Do") && !n.attribute("interruptOnHit")) return;
        out.enabled = true;
        if (c) {
            shape(c, {"reset", "restore", "timeout"});
            choice(c, "restore", {"end", "event"});
            num(c, "timeout", 60, 0.1);
            if (c.attribute("reset")) eventName(c, required(c, "reset"));
            out.cameraReset = get(c, "reset");
            out.cameraRestoreOnEnd = get(c, "restore", "end") != "event";
            const float timeout = c.attribute("timeout").as_float(10.0f);
            out.cameraTimeout = std::isfinite(timeout) ? std::clamp(timeout, 0.1f, 60.0f) : 10.0f;
        }
        out.interruptOnThirdPartyHit = n.attribute("interruptOnHit").as_bool(false);
        for (auto d : n.children("Do")) {
            if (!pair) {
                // An ordinary action's clip-time function acts on the actor playing it (0.12.274).
                if (d.attribute("target") || d.attribute("from"))
                    fail(d,
                        "An ordinary action's clip-time function applies to the actor playing it: no target or from");
                const auto op = get(d, "op");
                if (!op.empty() &&
                    !has({"hide", "show", "magic", "shake", "stopVelocity", "ragdoll", "strike", "sound", "globalSet",
                             "modEvent", "fireArrow", "gripHold", "gripRelease", "animEvent", "graphSet"},
                        op))
                    fail(d,
                        "Not a clip-time function of an ordinary action: " + op +
                            " (invulnerability, hyper armor, rotation, cost and time scale are IFrame, HyperArmor, Rotate, Cost "
                            "and TimeScale; cancel is pair-only)");
            } else if (get(d, "op") == "fireArrow")
                fail(d, "Firing an arrow is only for ordinary actions (Action) the player plays");
            TimedEffectSpec timed;
            timed.at = static_cast<float>(numeric(d, required(d, "at"), 600));
            timed.function = eventFunction(d, DoUse::kTimed);
            timed.at = d.attribute("at").as_float(timed.at);
            out.timed.push_back(std::move(timed));
        }
    }
    // One <Action>/<Pair> (format 6): its clip and features. The start that is its own (T1) is applied by the
    // caller, which then Finalizes it.
    ActionSpec action(Node n, const std::string& sourceName) {
        const bool pair = std::string_view(n.name()) == "Pair";
        shape(n,
            {"id", "clip", "view", "otherView", "air", "attack", "enter", "block", "lostBlend", "reorient",
                "interruptOnHit", "loop", "maxHold", "rig", "body", "facing", "signal", "optional", "guard", "speed",
                "speedStart", "aimPitch"},
            {"Exit", "Rotate", "IFrame", "HyperArmor", "TimeScale", "Cost", "MoveCancel", "Transition", "FindPartner",
                "Carry", "QTE", "CarryRelease", "EventValues", "Do", "Camera"});
        if (!pair) {
            for (const char* only : {"lostBlend", "reorient", "interruptOnHit"})
                if (n.attribute(only)) fail(n, std::string(only) + " is a pair-only attribute");
            if (n.child("FindPartner") || n.child("Carry")) fail(n, "This element does not fit the action kind");
        }
        // Only the putdown Action a Carry names; the Carry checks that it has this slot.
        // A part action (body=, runtime/BodyPart.h): the upper body or one arm over the locomotion, third person,
        // never a state of the root machine. What it may declare is listed in BodyPart.h.
        if (n.attribute("facing")) {
            if (get(n, "facing") != "legs" && get(n, "facing") != "camera")
                fail(n, "facing is legs or camera: " + get(n, "facing"));
            if (get(n, "body") != "upper") fail(n, "facing is used only on an upper body part action (body=\"upper\")");
        }
        if (n.attribute("body")) {
            const auto part = ParseBodyPart(get(n, "body"));
            if (!part) fail(n, "body is one of upper, rightArm, leftArm, lower: " + get(n, "body"));
            if (pair) fail(n, "body is for ordinary actions (Action) only");
            if (n.attribute("rig") && PairedRig::FromName(get(n, "rig")) != PairedRig::Kind::kCharacter)
                fail(n, "body is for character actions only");
            if (putdownActions.contains(get(n, "id"))) fail(n, "A carry's putdown action takes no body");
            if (n.attribute("view") && get(n, "view") != "third")
                fail(n, "A part action (body) plays in third person (view=\"third\") only");
            for (const char* attr : {"otherView", "air", "attack", "block"})
                if (n.attribute(attr)) fail(n, std::string("A part action (body) takes no ") + attr + " is not used");
            for (const char* child : {"IFrame", "HyperArmor", "TimeScale", "Cost", "QTE", "Camera", "CarryRelease"})
                if (auto c = n.child(child))
                    fail(c, std::string("A part action (body) takes no <") + child + "> is not used");
            // A lower action takes the movement (12-01 user requests: a turn's long settle cut by the movement keys,
            // and the turn turnable), so it alone takes a move cancel, at a clip time, and a Rotate window (the engine
            // locks the turn while it drives the movement, as in a full-body action; runtime/PartRunner.cpp).
            if (auto c = n.child("MoveCancel")) {
                if (*part != BodyPart::kLower)
                    fail(c, "A part action (body) takes <MoveCancel> only on the lower body (body=\"lower\")");
                else if (std::string_view(c.attribute("at").value()).starts_with("event:"))
                    fail(c, "A lower action's <MoveCancel> takes at in seconds from the clip's start (at=\"0.7\")");
            }
            if (auto c = n.child("Rotate")) {
                if (*part != BodyPart::kLower)
                    fail(c, "A part action (body) takes <Rotate> only on the lower body (body=\"lower\")");
                else if (c.attribute("locked"))
                    fail(c, "A lower action's <Rotate> takes from and until (no locked)");
            }
            // Its transitions are a full-body action's (charge 11-20: start, hold and release each on its own part),
            // but it plays while moving: a movement key's press is not a transition of it.
            for (auto t : n.children("Transition")) {
                if (get(t, "on") == "move")
                    fail(
                        t, "A part action (body) plays while moving, so it takes no movement transition (on=\"move\")");
                if (t.attribute("blend"))
                    fail(t,
                        "A part action's (body) transition takes no blend (the destination's enter blend carries it)");
            }
        }
        if (auto r = one(n, "CarryRelease"); r && !putdownActions.contains(get(n, "id")))
            fail(r, "CarryRelease is used only in the Action that a Carry's putdown points to");
        if (pair && (n.child("Rotate") || n.child("IFrame") || n.child("HyperArmor") || n.child("TimeScale") ||
                        n.child("Cost")))
            fail(n, "A pair role function must be declared as <Do at>");
        ActionSpec s;
        s.id = get(n, "id");
        s.localId = s.id;
        s.source = sourceName;
        // Whose graph plays it (11-05): a creature's own action plays in that creature's graph, its clip read from
        // the creature's actor folder. A pair's rig is its initiator (11-05 phase 2); its clip stays relative to the
        // character's folder (both roles read the one paired HKX), its partner is FindPartner rig.
        if (n.attribute("rig")) {
            s.rig = PairedRig::FromName(get(n, "rig"));
            if (s.rig == PairedRig::Kind::kUnsupported) fail(n, "Unknown skeleton: " + get(n, "rig"));
        }
        const bool creature = s.rig != PairedRig::Kind::kCharacter;
        // An OAR signal (runtime/Signals.h): a character's own action, full-body or part.
        if (n.attribute("signal")) {
            const auto name = get(n, "signal");
            if (pair) fail(n, "signal is for ordinary actions (Action) only");
            if (creature) fail(n, "signal is only for human (character) actions");
            if (!Signals::ValidName(name)) fail(n, "A signal name uses 1–32 letters, digits or underscores: " + name);
            s.signal = Signals::VariableName(name);
        }
        if (creature && pair) {
            if (n.child("Carry")) fail(n.child("Carry"), "Carry is only for pairs a human starts");
            // A creature's pair partners a character only, for now: creature to creature is untested.
            if (auto t = n.child("FindPartner");
                t && t.attribute("rig") && PairedRig::FromName(get(t, "rig")) != PairedRig::Kind::kCharacter)
                fail(t, "The partner of a pair a creature starts can only be a human (character)");
        }
        if (creature) {
            if (putdownActions.contains(s.id)) fail(n, "A carry's putdown action must be a human (character) action");
            for (const char* human : {"view", "otherView", "air", "attack"})
                if (n.attribute(human)) fail(n, std::string(human) + " is only for human (character) actions");
            for (const char* human : {"QTE", "Camera", "CarryRelease"})
                if (n.child(human)) fail(n.child(human), std::string(human) + " is only for human (character) actions");
            for (auto d : n.children("Do"))
                for (const char* op : {"hide", "show", "fireArrow"})
                    if (get(d, "op") == op)
                        fail(d, std::string("op=\"") + op + "\" is only for human (character) actions");
        }
        // The camera view (runtime/ViewSpec.h): the file's unless written here. Pairs, carries and a carry's
        // putdown play in third person whatever the file says. A pair may be written first or both (1.0.8): in first
        // person the player plays its first-person copy; a carry stays third.
        const bool carries = (pair && n.child("Carry")) || putdownActions.contains(get(n, "id"));
        s.view.view = pair || carries ? View::kThird : fileView;
        if (n.attribute("view")) {
            const auto view = ParseView(get(n, "view"));
            if (!view) fail(n, "view is one of third, first and both");
            if (carries && *view != View::kThird)
                fail(n, "Carries (put-downs included) play in third person only (view=\"third\")");
            s.view.view = *view;
        }
        // The player's start in the view the action does not play in (1.0.8; firstPerson until then).
        if (n.attribute("otherView")) {
            const auto start = ParseOtherViewStart(get(n, "otherView"));
            if (!start) fail(n, "otherView is block or switch");
            if (s.view.view == View::kBoth)
                fail(n, "otherView is used only on actions of one view (view=\"third\" or \"first\")");
            // A first-person pair starts in first person only: its partner's side has no switch.
            if (pair && s.view.view == View::kFirst) fail(n, "otherView is not used on a first-person pair");
            s.view.otherView = *start;
        }
        if (n.attribute("body")) {
            s.body = *ParseBodyPart(get(n, "body"));
            s.view.view = View::kThird;
            s.faceCamera = get(n, "facing") == "camera";
        }
        {
            auto f = required(n, "clip");
            clip(n, f);
            ClipVariant v;
            v.file = f;
            s.clips.push_back(std::move(v));
        }
        // A block reaction (1.2.4): it carries the guard of the block it starts from (runtime/ActionRunner TakeGuard).
        boolean(n, "guard");
        s.guard = n.attribute("guard").as_bool(false);
        if (s.guard && (pair || creature || n.attribute("body")))
            fail(n, "guard is for a character's ordinary full-body actions (Action, no body or rig)");
        // An optional clip (1.1.0, runtime/ClipPresence.h): left out when no file is installed for it.
        boolean(n, "optional");
        s.optional = n.attribute("optional").as_bool(false);
        if (s.optional &&
            (pair || n.attribute("body") ||
                (n.attribute("rig") && PairedRig::FromName(get(n, "rig")) != PairedRig::Kind::kCharacter)))
            fail(n, "optional is for a character's ordinary full-body actions (Action, no body or rig)");
        // speed="graph float variable" (1.1.7, ActionSpec.h): the clip plays at that variable's value.
        if (n.attribute("speed")) {
            s.speed = get(n, "speed");
            const bool name = !s.speed.empty() && s.speed.size() <= 64 &&
                              std::all_of(s.speed.begin(), s.speed.end(),
                                  [](unsigned char c) { return std::isalnum(c) || c == '_'; });
            if (!name) fail(n, "speed is a graph variable name (letters, digits, _): " + s.speed);
            if (pair || n.attribute("body") ||
                (n.attribute("rig") && PairedRig::FromName(get(n, "rig")) != PairedRig::Kind::kCharacter))
                fail(n, "speed is for a character's ordinary full-body actions (Action, no body or rig)");
        }
        if (n.attribute("speedStart")) {
            if (!n.attribute("speed")) fail(n, "speedStart goes with speed");
            num(n, "speedStart", 10, 0.05);
            s.hasSpeedStart = true;
            s.speedStart = n.attribute("speedStart").as_float(1.0f);
        }
        // aimPitch="degrees" (1.2.0, ActionSpec.h): the upper body follows the player's look up and down.
        if (n.attribute("aimPitch")) {
            if (pair || n.attribute("body") || creature)
                fail(n, "aimPitch is for a character's ordinary full-body actions (Action, no body or rig)");
            if (s.view.view == View::kFirst)
                fail(n, "aimPitch is for actions that play in third person (view=\"third\" or \"both\")");
            num(n, "aimPitch", 60, 1);
            s.aimPitch = n.attribute("aimPitch").as_float(0.0f);
        }
        // Charge (10-30): a loop plays on until a transition, a move cancel or its maxHold (ActionSpec.h LoopSpec).
        boolean(n, "loop");
        s.loop.enabled = n.attribute("loop").as_bool(false);
        if (n.attribute("maxHold") && !s.loop.enabled) fail(n, "maxHold goes with loop=\"true\"");
        if (s.loop.enabled) {
            if (pair || putdownActions.contains(s.id)) fail(n, "loop is for ordinary actions only");
            num(n, "maxHold", 600, 0.1);
            s.loop.maxHold = n.attribute("maxHold").as_float(s.loop.maxHold);
            // A part loop plays on until it is ended (crossed arms): maxHold only when written, or by default (3 s)
            // when a charge's release goes from it (on="release").
            if (s.Part() && !n.attribute("maxHold")) {
                bool release = false;
                for (auto t : n.children("Transition")) release |= get(t, "on") == "release";
                if (!release) s.loop.maxHold = 0.0f;
            }
        }
        // Every root input is declared on every action, without changing its ID.
        for (const auto& [id, info] : inputs)
            s.inputs.push_back({id, info.hasKey ? info.key : 0, info.gamepad, info.control});
        s.trigger.key = 0;  // no key of its own: a start gives it one (T1)
        // The HKX's own nature, on every way in: whether it plays in the air.
        choice(n, "air", {"both", "only"});
        s.condition.inAir = get(n, "air") == "both" ? 1 : get(n, "air") == "only" ? 2 : 0;
        // While it plays, these vanilla events are blocked; a start's block while it can start is the start's.
        if (n.attribute("block")) {
            s.suppress.events = eventList(n, "block");
            s.suppress.when = SuppressSpec::When::kActive;
        }
        if (n.attribute("attack")) {
            auto data = required(n, "attack");
            eventName(n, data);
            s.attack.enabled = true;
            s.attack.data = data;
        }
        num(n, "enter", 5);
        s.enterBlend = n.attribute("enter").as_float(-1.0f);
        {
            // The Exit trigger: seconds before the clip's end, or an annotation event.
            std::string at = "@end-0.05", event;
            if (auto e = one(n, "Exit")) {
                shape(e, {"at", "blend"});
                // A loop has no end to exit before: it ends by a transition, a move cancel or its maxHold.
                if (s.loop.enabled && e.attribute("at")) fail(e, "a loop has no end: no Exit at");
                s.exitAtSet = static_cast<bool>(e.attribute("at"));
                num(e, "blend", 5);
                auto t = time(e, "at", Basis::End, "end-0.05");
                if (t.starts_with("@"))
                    at = t;
                else {
                    at.clear();
                    event = t;
                }
                s.exitBlend = e.attribute("blend").as_float(-1.0f);
            }
            float t;
            bool relative;
            if (ParseAt(at.c_str(), t, relative)) s.exitTriggerBeforeEnd = relative ? t : -1.0f;
            if (!event.empty()) {
                s.events.exit = event;
                s.exitTriggerBeforeEnd = -1.0f;
            }
            if (s.loop.enabled) s.exitTriggerBeforeEnd = -1.0f;  // no exit trigger in a clip that plays on
        }
        for (auto name : {"Rotate", "IFrame", "HyperArmor"})
            if (auto slot = one(n, name)) {
                auto& window = std::string_view(name) == "Rotate"   ? s.rotate
                               : std::string_view(name) == "IFrame" ? s.iframe
                                                                    : s.hyperArmor;
                if (std::string_view(name) == "Rotate" && slot.attribute("locked")) {
                    shape(slot, {"locked"});
                    boolean(slot, "locked");
                    s.rotationLocked = slot.attribute("locked").as_bool(false);
                    // locked="false" still makes rotation a slot for the whole clip
                    if (!s.rotationLocked) ReadSlot(window, "@0", "@end");
                    continue;
                }
                shape(slot, {"from", "until"});
                const auto on = seconds(slot, "from", Basis::Seconds, "0");
                const auto off = seconds(slot, "until", Basis::Either, "end");
                ReadSlot(window, on, off);
            }
        // The time scale window (11-01): the player's global time multiplier, eased over `ease` real seconds.
        if (auto slot = one(n, "TimeScale")) {
            shape(slot, {"from", "until", "factor", "ease"});
            required(slot, "factor");
            num(slot, "factor", 5, 0.05);
            num(slot, "ease", 2);
            const auto on = seconds(slot, "from", Basis::Seconds, "0");
            const auto off = seconds(slot, "until", Basis::Either, "end");
            ReadSlot(s.timeScale, on, off);
            s.timeFactor = std::clamp(slot.attribute("factor").as_float(1.0f), 0.05f, 5.0f);
            s.timeEase = std::clamp(slot.attribute("ease").as_float(0.0f), 0.0f, 2.0f);
        }
        std::vector<LinkDeclaration> links;  // QTE results first, then transitions, in document order
        std::set<std::string> qteIds;
        for (auto q : n.children("QTE")) s.qtes.push_back(qte(q, n, pair, qteIds, &links));
        if (auto c = one(n, "Cost")) {
            shape(c, {"at", "stamina", "magicka", "health", "measure"});
            choice(c, "measure", {"value", "percent"});
            s.cost.percent = get(c, "measure") == "percent";
            for (const char* r : {"stamina", "magicka", "health"}) num(c, r, s.cost.percent ? 100 : 100000);
            s.cost.enabled = true;
            ReadMoment(seconds(c, "at", Basis::Seconds, "0"), s.cost.event, s.cost.at);
            s.cost.stamina = c.attribute("stamina").as_float(0.0f);
            s.cost.magicka = c.attribute("magicka").as_float(0.0f);
            s.cost.health = c.attribute("health").as_float(0.0f);
        }
        if (auto r = one(n, "CarryRelease")) {
            shape(r, {"at"});
            s.carryRelease.enabled = true;
            ReadMoment(time(r, "at", Basis::Seconds), s.carryRelease.event, s.carryRelease.at);
        }
        if (auto r = one(n, "MoveCancel")) s.recovery = recoveryDeclaration(r);
        if (auto v = one(n, "EventValues")) s.eventValues = eventValues(v);
        // The backstop when the clip never reports its length (it never started): 3 s, a pair's 30 s. Not written
        // in XML since 1.1.7 (`safety` was read and nobody set it; the editor never wrote it).
        if (pair) s.safetyDuration = 30.0f;
        // Clip-time functions and the camera restore (0.12.260 any action, 0.12.274 an ordinary action's on the
        // actor playing it); third-party interruption stays a pair's.
        features(n, s.pairFeatures, pair);
        if (pair) {
            auto& paired = s.paired;
            paired.enabled = true;
            if (auto t = one(n, "FindPartner")) {
                shape(t, {"range", "angle", "rig"});
                num(t, "range", 10000, 0.001);
                num(t, "angle", 360, 0.001);
                if (t.attribute("rig") && PairedRig::FromName(get(t, "rig")) == PairedRig::Kind::kUnsupported)
                    fail(t, "Unknown target skeleton: " + get(t, "rig"));
                paired.targetRig = PairedRig::FromName(get(t, "rig", "character"));
                paired.range = t.attribute("range").as_float(150.0f);
                paired.angle = t.attribute("angle").as_float(60.0f);
            }
            if (n.attribute("lostBlend")) {
                numeric(n, get(n, "lostBlend"), 5, 0.01);
                const float lossBlend = n.attribute("lostBlend").as_float(-1.0f);
                paired.lossBlend =
                    std::isfinite(lossBlend) && lossBlend > 0.0f ? std::clamp(lossBlend, 0.01f, 5.0f) : -1.0f;
            }
            // A pair played from behind turns neither actor to face the other (the editor sets it from the HKX).
            boolean(n, "reorient");
            s.paired.reorientSupport = n.attribute("reorient").as_bool(true);
            if (auto c = one(n, "Carry")) carry(c, n, s);
        }
        std::set<std::string> bindings;
        std::set<std::string> immediateKeys, pressedKeys;  // keys with a press="down" transition, with another kind
        for (auto t : n.children("Transition")) {
            shape(t,
                Names{"to", "condition", "partnerTo", "input", "key", "gamepad", "control", "event", "blend", "from",
                    "until", "buffer", "on", "press", "end", "cooldown", "bufferFrom"},
                kCardParts);
            LinkDeclaration connect;
            KeyRef key;
            {
                boolean(t, "end");
                if (t.attribute("end").as_bool(false)) {
                    // It goes nowhere (1.0.8): its trigger ends the action through its own exit.
                    if (t.attribute("to") || Cards::HasCard(t))
                        fail(t, "an ending transition (end=\"true\") takes no to and no condition card");
                    if (t.attribute("blend") || t.attribute("partnerTo"))
                        fail(t,
                            "an ending transition (end=\"true\") takes no blend and no partnerTo (the exit blend is <Exit blend>)");
                    if (pair) fail(t, "an ending transition (end=\"true\") is used only on an ordinary action");
                    if (get(t, "on") == "end") fail(t, "an ending transition (end=\"true\") does not take on=\"end\"");
                    connect.end = true;
                } else if (Cards::HasCard(t)) {
                    // Through a condition card (T5): to the selecting action that holds it.
                    if (t.attribute("blend"))
                        fail(t,
                            "A transition through a condition card cannot have blend (not supported by the runtime)");
                    if (t.attribute("partnerTo")) fail(t, "partnerTo is written only with to (an action)");
                    connect.to = through(t, get(n, "id") + "_Transition");
                } else {
                    actionRef(t, "to");
                    connect.to = get(t, "to");
                    // A part action (body=) and a full-body one go to each other (charge 11-20); a pair does not.
                    if (partActions.contains(connect.to) && pair)
                        fail(t, "A pair cannot transition to a part action (body): " + connect.to);
                    if (s.Part() && actions.at(connect.to) == "pair")
                        fail(t, "A part action (body) cannot transition to a pair: " + connect.to);
                    if (partActions.contains(connect.to) && t.attribute("blend"))
                        fail(t, "A transition to a part action (body) takes no blend (its enter blend carries it)");
                    if (const auto found = actionRigs.find(connect.to);
                        found != actionRigs.end() && !PairedRig::SharesAssets(found->second, s.rig))
                        fail(t, "Cannot transition to an action of another skeleton (rig): " + connect.to);
                    num(t, "blend", 5);
                    if (t.attribute("blend") &&
                        (pair || get(n, "id") == get(t, "to") || !singleActions.contains(get(t, "to"))))
                        fail(t, "Transition blend is supported only for an ordinary single HKX destination");
                    if (t.attribute("partnerTo")) {
                        actionRef(t, "partnerTo");
                        if (!pair || actions.at(get(t, "to")) == "pair" || actions.at(get(t, "partnerTo")) == "pair")
                            fail(t, "partnerTo is set only on a link from a pair to ordinary actions on both sides");
                        // The partner plays it: its rig is the pair's partner's.
                        if (const auto found = actionRigs.find(get(t, "partnerTo"));
                            found != actionRigs.end() && !PairedRig::SharesAssets(found->second, s.paired.targetRig))
                            fail(t, "partnerTo must be an action of the partner's skeleton (FindPartner rig): " +
                                        get(t, "partnerTo"));
                        connect.partner = true;
                        connect.partnerTo = get(t, "partnerTo");
                        if (partActions.contains(connect.partnerTo))
                            fail(t, "A part action (body) cannot be the partner's (partnerTo) action: " +
                                        connect.partnerTo);
                    }
                }
                connect.blend = t.attribute("blend");
                key = keyRef(t);
                // Charge (10-30): on="end" goes at this action's end, on="release" once its key is up (its own key,
                // or the key that started the action).
                choice(t, "on", {"end", "release", "move", "npc"});
                const auto on = get(t, "on");
                if (on.empty()) {
                    if (key.given == static_cast<bool>(t.attribute("event")))
                        fail(t, "A Transition needs a key (input, key/gamepad or control) or an event");
                } else {
                    if (t.attribute("event")) fail(t, "a transition with on takes no event");
                    if (pair) fail(t, "on (end, charge end, move) transitions are for ordinary actions only");
                    if (t.attribute("buffer") && on != "move")
                        fail(t, "an end or charge end transition takes no buffer");
                    if (on == "end") {
                        if (key.given || t.attribute("from") || t.attribute("until"))
                            fail(t, "an on=\"end\" transition takes no key, from or until");
                        if (s.loop.enabled) fail(t, "a loop has no end: no on=\"end\" transition");
                        if (std::any_of(links.begin(), links.end(), [](const LinkDeclaration& l) { return l.onEnd; }))
                            fail(t, "one on=\"end\" transition per action");
                        connect.onEnd = true;
                    } else if (on == "move") {
                        // A movement key's press (10-31), buffered as a key's: no key of its own.
                        if (key.given) fail(t, "a move transition (on=\"move\") takes no key");
                        connect.onMove = true;
                    } else if (on == "npc") {
                        // An NPC's own choice (1.1.0): the runtime reads its checks as its window opens.
                        if (key.given) fail(t, "an NPC's transition (on=\"npc\") takes no key");
                        if (s.Part()) fail(t, "an NPC's transition (on=\"npc\") is for full-body actions");
                        connect.onNpc = true;
                    } else
                        connect.onRelease = true;
                }
                if (t.attribute("event")) {
                    eventName(t, required(t, "event"));
                    connect.event = get(t, "event");
                }
                // How the key is pressed (1.0.8), as a start's: told apart by the running action's own classifier.
                choice(t, "press", {"down", "tap", "double", "hold"});
                const auto press = get(t, "press", "down");
                connect.press = press == "tap"      ? PressKinds::Press::kTap
                                : press == "double" ? PressKinds::Press::kDouble
                                : press == "hold"   ? PressKinds::Press::kHold
                                                    : PressKinds::Press::kDown;
                if (t.attribute("press") && (!key.given || !on.empty()))
                    fail(t,
                        "press is only for transitions that press a key, pad button or game control (not for event or on transitions)");
            }
            // No from, until or buffer: the whole clip.
            WindowTimes times;
            if (t.attribute("from") || t.attribute("until") || t.attribute("buffer")) times = window(t);
            if (t.attribute("event")) {
                auto signature = "event:" + get(t, "event");
                if (!bindings.insert(signature).second) fail(t, "Several links on the same event are ambiguous");
            } else if (key.given && !t.attribute("on")) {
                // A key's press, once per key (a release transition reads the key's state, any number of windows).
                std::vector<std::string> channels;
                if (key.key) channels.push_back("key:" + std::to_string(key.key));
                if (key.gamepad) channels.push_back("pad:" + std::to_string(key.gamepad));
                if (key.control != GameControl::kNone)
                    channels.push_back("control:" + std::string(GameControlName(key.control)));
                // One transition of each kind per key (1.0.8). A press="down" one goes the moment the key goes down,
                // before any other kind could be told apart: it stands alone on its key.
                const bool immediate = connect.press == PressKinds::Press::kDown;
                for (auto& channel : channels) {
                    if (!bindings.insert(channel + "|" + get(t, "press", "down")).second)
                        fail(t, "Duplicate links on the same key are ambiguous");
                    const bool mixed = immediate ? pressedKeys.contains(channel) : immediateKeys.contains(channel);
                    if (mixed)
                        fail(t,
                            "A key's on-press (press=\"down\") transition cannot be used with another press kind on that key: it "
                            "fires first, the moment the key goes down; use tap");
                    (immediate ? immediateKeys : pressedKeys).insert(channel);
                }
            }
            // bufferFrom (1.1.0): a press or event before the window counts only from this clip time.
            if (t.attribute("bufferFrom")) {
                num(t, "bufferFrom", 600);
                const auto on = get(t, "on");
                if (on == "end" || on == "release" || on == "npc")
                    fail(t, "bufferFrom is for transitions on a key, an event or a movement key");
                if (!t.attribute("from") || get(t, "buffer", "true") != "true")
                    fail(t, "bufferFrom goes with a buffered window that opens later (from)");
                connect.bufferFrom = t.attribute("bufferFrom").as_float(0.0f);
            }
            // cooldown (1.1.0): game seconds before the same actor may take this transition again.
            if (t.attribute("cooldown")) {
                num(t, "cooldown", 600);
                if (connect.end) fail(t, "an ending transition (end=\"true\") takes no cooldown");
                connect.cooldown = t.attribute("cooldown").as_float(0.0f);
            }
            connect.key = key.key;
            connect.gamepad = key.gamepad;
            connect.control = key.control;
            if (!key.given) connect.press = PressKinds::Press::kDown;
            connect.mode = times.mode;
            connect.open = times.open;
            connect.close = times.close;
            connect.timed = times.timed;
            links.push_back(std::move(connect));
        }
        for (const auto& l : links) {
            ActionLinkSpec next;
            next.blend = l.blend.as_float(-1.0f);
            next.action = l.to;
            next.partnerAction = l.partnerTo;
            if (l.partner && (next.partnerAction.empty() || !s.paired.enabled)) continue;
            next.event = l.event;
            next.key = l.key;
            next.gamepad = l.gamepad;
            next.control = l.control;
            next.onEnd = l.onEnd;
            next.onRelease = l.onRelease;
            next.onMove = l.onMove;
            next.onNpc = l.onNpc;
            next.cooldown = l.cooldown;
            next.bufferFrom = l.bufferFrom;
            next.press = l.press;
            next.end = l.end;
            next.buffered = (l.mode.empty() ? std::string("buffered") : l.mode) == "buffered";
            auto timing = [&](const std::string& text, bool close, std::string& event, float& at) {
                float value;
                bool relative;
                at = -1;
                if (ParseAt(text.c_str(), value, relative) && std::isfinite(value)) {
                    at = value;
                    if (relative) (close ? next.closeRelativeToEnd : next.openRelativeToEnd) = true;
                } else
                    event = text;
            };
            if (l.timed) {
                timing(l.open, false, next.openEvent, next.openAt);
                timing(l.close, true, next.closeEvent, next.closeAt);
            }
            if ((next.action.empty() && !next.end) ||
                (next.event.empty() && !next.key && !next.gamepad && next.control == GameControl::kNone &&
                    !next.onEnd && !next.onRelease && !next.onMove && !next.onNpc))
                continue;
            s.links.push_back(std::move(next));
        }
        // Charge (10-30): an on="end" transition takes the Exit point; the exit trigger is not made (the runner asks
        // ActionLinks::ReachedEnd there instead).
        if (std::any_of(s.links.begin(), s.links.end(), [](const ActionLinkSpec& l) { return l.onEnd; })) {
            if (s.exitTriggerBeforeEnd < 0)
                fail(n, "an on=\"end\" transition is only for an action that ends at a time (Exit at=\"end-…\")");
            s.endLinkAt = s.exitTriggerBeforeEnd;
            s.exitTriggerBeforeEnd = -1.0f;
        }
        // A loop has no end: nothing closes some seconds before it.
        if (s.loop.enabled) {
            for (const auto* w : {&s.rotate, &s.iframe, &s.hyperArmor, &s.timeScale})
                if (w->enabled && w->offRel && w->offAt > 0) fail(n, "a loop has no end: no end-… time");
        }
        return s;
    }
    // A pair's <Carry> (the carrier lifts its partner, puts it down by a key through a one-actor putdown Action).
    void carry(Node c, Node n, ActionSpec& s) {
        shape(c, {"bone", "targetRoot", "putdown", "input", "key", "gamepad", "control", "target", "part", "weapon"},
            {"Hold", "Fix"});
        // A drawn weapon: sheathed (default) or sheathe (put away with no animation as the lift starts).
        choice(c, "weapon", {"sheathed", "sheathe"});
        for (auto key : {"bone", "targetRoot"})
            if (!ValidCarryBone(required(c, key)))
                fail(c, "A bone name must be 1 to 256 bytes without leading or trailing spaces or control characters");
        // Carry stage 3: how the target is held after the lift.
        choice(c, "target", {"pose", "physics"});
        if (c.attribute("part")) {
            if (get(c, "target", "pose") != "physics") fail(c, "part is used only with target=\"physics\"");
            if (!ValidCarryBone(get(c, "part")))
                fail(c, "A bone name must be 1 to 256 bytes without leading or trailing spaces or control characters");
        }
        // The carrier alone puts the target down: a plain one-actor Action that only the carry starts (no start
        // names it, T1), with one CarryRelease moment (docs/설계-운반-래그돌-내려놓기.md).
        const auto putdown = required(c, "putdown");
        actionRef(c, "putdown");
        auto destination = n.parent().find_child_by_attribute("Action", "id", putdown.c_str());
        if (!destination || !singleActions.contains(putdown))
            fail(c, "putdown must be a one-actor Action with no start input or condition card");
        if (!destination.child("CarryRelease"))
            fail(c, "The putdown Action needs a release moment <CarryRelease at=\"...\"/>");
        const auto key = keyRef(c);
        if (!key.given) fail(c, "A carry needs a put-down key (input, key/gamepad or control)");
        auto& carry = s.carry;
        carry.enabled = true;
        carry.bone = get(c, "bone");
        carry.targetRoot = get(c, "targetRoot");
        carry.putdownAction = putdown;
        carry.key = key.key ? key.key : 0xFFFFFFFF;
        carry.gamepad = key.gamepad;
        carry.control = key.control;
        carry.mode = get(c, "target", "pose") == "physics" ? CarryTargetMode::kPhysics : CarryTargetMode::kPose;
        carry.part = get(c, "part");
        const auto weapon = get(c, "weapon", "sheathed");
        carry.weapon = weapon == "sheathe" ? CarryWeapon::kSheathe : CarryWeapon::kSheathed;
        // The moment the target is fixed to the carrier bone during the lift (seconds only).
        if (auto f = one(c, "Fix")) {
            shape(f, {"at"});
            numeric(f, required(f, "at"));
            carry.fixAt = f.attribute("at").as_float(-1.0f);
        }
        // Carrier upper-body hold pose (carry stage 2).
        if (auto h = one(c, "Hold")) {
            shape(h, {"blendIn", "blendOut"}, {"Bone"});
            num(h, "blendIn", 5);
            num(h, "blendOut", 5);
            auto& hold = carry.hold;
            hold.pose = "lift-end";
            hold.blendIn = h.attribute("blendIn").as_float(0.2f);
            hold.blendOut = h.attribute("blendOut").as_float(0.2f);
            std::set<std::string> names;
            bool positive = false;
            for (auto b : h.children("Bone")) {
                shape(b, {"name", "weight"});
                const auto name = required(b, "name");
                if (!ValidCarryBone(name))
                    fail(b,
                        "A bone name must be 1 to 256 bytes without leading or trailing spaces or control characters");
                if (!names.insert(lower(name)).second) fail(b, "The same bone is given twice: " + name);
                num(b, "weight", 1);
                positive |= !b.attribute("weight") || b.attribute("weight").as_double() > 0;
                hold.bones.push_back({name, b.attribute("weight").as_float(1.0f)});
            }
            if (!positive) fail(h, "At least one Bone with a weight above 0 is required");
        }
    }

    // ---- Starts (docs/설계-형식6-조건카드.md 2.3, T1-T7) ----
    void startShape(Node st) {
        shape(st,
            {"id", "to", "condition", "input", "key", "gamepad", "control", "event", "actor", "target", "range",
                "angle", "press", "cooldown", "block", "blockWhen", "combat", "every"},
            kCardParts);
        num(st, "cooldown");
        choice(st, "blockWhen", {"startable", "active", "both"});
        if (st.attribute("blockWhen") && !st.attribute("block")) fail(st, "blockWhen goes together with block");
        if (!Cards::HasCard(st) && !st.attribute("to"))
            fail(st, "A start needs to (an action), condition (a shared condition card) or a condition card");
    }
    // A start's trigger, cooldown and block on the action it holds: the HKX's own (T1) or a selecting one (T3, T4).
    // `pair`: what it starts is a Pair (a combat target is a pair's).
    void applyStart(ActionSpec& s, Node st, bool pair) {
        auto& trigger = s.trigger;
        const auto key = keyRef(st);
        // A combat start (1.1.0): an NPC in combat asks it every `every` seconds, with no key or event.
        choice(st, "combat", {"npc"});
        const bool combatStart = static_cast<bool>(st.attribute("combat"));
        if (static_cast<int>(key.given) + static_cast<int>(static_cast<bool>(st.attribute("event"))) +
                static_cast<int>(combatStart) !=
            1)
            fail(st, "Give only one of a key (input, key/gamepad or control), an event or combat=\"npc\"");
        if (st.attribute("every") && !combatStart) fail(st, "every is used only with combat=\"npc\"");
        if (combatStart) {
            if (pair) fail(st, "A combat start (combat=\"npc\") starts ordinary actions only");
            for (const char* a : {"actor", "target", "range", "angle", "press", "block"})
                if (st.attribute(a))
                    fail(st, std::string("A combat start (combat=\"npc\") takes no ") + a +
                                 " (its target is the NPC's combat target)");
            num(st, "every", 60, 0.1);
            trigger.onCombat = true;
            trigger.every = st.attribute("every").as_float(0.5f);
        }
        trigger.inputId = key.input;
        trigger.key = key.key;
        trigger.gamepad = key.gamepad;
        trigger.control = key.control;
        // A start choosing among non-pair actions (0.12.299: a selecting one whose card plays no Pair) reads its
        // conditions on a target too: the nearest actor ahead (range, angle) or the combat target, key or event.
        const bool choosing = !pair && !s.flow.nodes.empty();
        if (st.attribute("event")) {
            eventName(st, required(st, "event"));
            trigger.onEvent = get(st, "event");
        } else if (st.attribute("actor"))
            fail(st, "actor is used only on an event start");
        else if (st.attribute("target") && !choosing)
            fail(st,
                "target is used only on an event start or a condition-card start that chooses among ordinary actions");
        // An event start plays on the actor that sent the event, the player or an NPC alike (1.1.1, user decision
        // 12-01). `actor` (player, npc or both) from older XML is read and ignored: who may start it is a condition
        // (<Check kind="actorType" option="player"/>).
        choice(st, "target", {"nearest", "combatTarget"});
        const bool combat = get(st, "target") == "combatTarget";
        if (combat && !choosing && (!pair || !st.attribute("event")))
            fail(st,
                "combatTarget can be used only on a pair's event start or a condition-card start that chooses among ordinary actions");
        if ((st.attribute("range") || st.attribute("angle")) && (!choosing || combat))
            fail(st,
                "range and angle are only for the actor ahead of a condition-card start that chooses among ordinary actions");
        num(st, "range", 2000);
        num(st, "angle", 360);
        trigger.combatTarget = combat;
        trigger.frontTarget = choosing && !combat;
        trigger.targetRange = st.attribute("range").as_float(trigger.targetRange);
        trigger.targetAngle = st.attribute("angle").as_float(trigger.targetAngle);
        if (trigger.targetRange <= 0.0f || trigger.targetAngle <= 0.0f)
            fail(st, "range and angle must be greater than 0");
        // How the key is pressed (10-30, runtime/PressKinds.h). A menu control opens its menu the moment it goes
        // down, before anything could wait: only down there.
        choice(st, "press", {"down", "tap", "double", "hold"});
        const auto press = get(st, "press", "down");
        trigger.press = press == "tap"      ? PressKinds::Press::kTap
                        : press == "double" ? PressKinds::Press::kDouble
                        : press == "hold"   ? PressKinds::Press::kHold
                                            : PressKinds::Press::kDown;
        if (trigger.press != PressKinds::Press::kDown) {
            if (!key.given) fail(st, "press is only for starts on a key, a pad button or a game control");
            if (key.control == GameControl::kWait || key.control == GameControl::kFavorites ||
                key.control == GameControl::kTweenMenu)
                fail(st,
                    "a game control that opens a menu (wait, favorites, tweenMenu) opens it as it goes down: press=\"down\" only");
        }
        if (st.attribute("cooldown")) s.condition.cooldown = st.attribute("cooldown").as_float(0.0f);
        if (st.attribute("block")) {
            const auto events = eventList(st, "block");
            const auto when = get(st, "blockWhen", "startable");
            const auto parsed = when == "active" ? SuppressSpec::When::kActive
                                : when == "both" ? SuppressSpec::When::kBoth
                                                 : SuppressSpec::When::kStartable;
            if (!s.suppress.events.empty()) {
                // The HKX's while-playing block and its own start's block of the same events: both at once.
                if (events != s.suppress.events || parsed != SuppressSpec::When::kStartable)
                    fail(st,
                        "To use the HKX's while-playing block and the start's block together, they must be the same events");
                s.suppress.when = SuppressSpec::When::kBoth;
            } else {
                s.suppress.events = events;
                s.suppress.when = parsed;
            }
        }
    }
    // A selecting action (T3-T6): no clip, it picks by its card; its start's settings if a start holds it.
    ActionSpec selecting(
        const std::string& id, const Cards::Compiled& compiled, Node start, const std::string& sourceName) {
        const bool pair = compiled.playsPair;
        ActionSpec s;
        s.id = id;
        s.localId = id;
        s.source = sourceName;
        s.view.view = pair ? View::kThird : fileView;
        for (const auto& [name, info] : inputs)
            s.inputs.push_back({name, info.hasKey ? info.key : 0, info.gamepad, info.control});
        s.trigger.key = 0;
        s.condition.inAir = 1;           // the picked HKX's air rule decides (T6)
        s.exitTriggerBeforeEnd = 0.05f;  // as every action's default Exit
        s.flowActions = declared;
        s.flow = compiled.program;
        if (pair) {
            s.paired.enabled = true;
            s.safetyDuration = 30.0f;
        }
        if (start) applyStart(s, start, pair);
        return s;
    }
    std::string fresh(const std::string& base) {
        std::string id = base.substr(0, 64);
        for (int i = 2; taken.contains(lower(id)); ++i) {
            const auto suffix = std::to_string(i);
            id = base.substr(0, 64 - suffix.size()) + suffix;
        }
        taken.insert(lower(id));
        return id;
    }
    Cards::Compiled card(Node owner) {
        Cards::Compiled out;
        std::string error;
        if (!Cards::Compile(owner, declared, pairs, shared, out, error)) throw std::runtime_error(error);
        return out;
    }
    // T5: the selecting action a transition or a QTE result going through a card reaches (one per shared card).
    std::string through(Node owner, const std::string& base) {
        const bool sharedOnly = owner.attribute("condition") && !owner.first_child();
        const auto name = get(owner, "condition");
        if (sharedOnly)
            if (auto it = byCondition.find(name); it != byCondition.end()) return it->second;
        const auto id = fresh(sharedOnly ? name + "_Flow" : base);
        auto compiled = card(owner);
        made.emplace(id, compiled.playsPair ? "pair" : "action");
        trailing.push_back({id, std::move(compiled)});
        if (sharedOnly) byCondition[name] = id;
        return id;
    }
};
// A name made from a start's trigger for its selecting action: letters, digits and _ only (it names graph events).
std::string triggerName(Node st) {
    std::string raw = get(st, "event");
    if (raw.empty()) raw = get(st, "key");
    if (raw.empty()) raw = get(st, "gamepad");
    if (raw.empty()) raw = get(st, "control");
    if (raw.empty()) raw = get(st, "input");
    std::string out = "Start_";
    for (const unsigned char c : raw) out += std::isalnum(c) ? static_cast<char>(c) : '_';
    return out;
}
// <Locomotion><Tree weapon use/><Except set/><Walk speed blend/><Run speed blend/><Start set blend/></Locomotion>
// (runtime/LadderSpec.h). One <Tree> per weapon kind, one <Except> and one <Start> per set, one <Walk>, one <Run>. An empty <Locomotion/> is every set.
LocomotionSpec Locomotion(Node locomotion, const std::string& sourceName) {
    shape(locomotion, {}, {"Tree", "Except", "Walk", "Run", "Start"});
    LocomotionSpec spec;
    spec.declared = true;
    spec.sourceName = sourceName;
    for (auto t : locomotion.children("Tree")) {
        shape(t, {"weapon", "use"});
        const auto weapon = ParseTreeWeapon(required(t, "weapon"));
        if (!weapon) fail(t, "weapon is 2HW or H2H: " + get(t, "weapon"));
        const auto use = ParseTreeUse(required(t, "use"));
        if (!use) fail(t, "use is own or 2HM: " + get(t, "use"));
        if (*use == TreeUse::kShared && !TreeKindOf(*weapon).sharedAllowed)
            fail(t, "use=\"2HM\" is for weapon=\"2HW\" only");
        auto& tree = spec.trees[static_cast<std::size_t>(*weapon)];
        if (tree.use != TreeUse::kVanilla) fail(t, "The same weapon is named twice: " + get(t, "weapon"));
        tree.use = *use;
        tree.sourceName = sourceName;
    }
    for (auto e : locomotion.children("Except")) {
        shape(e, {"set"});
        const auto set = ParseLadderSet(required(e, "set"));
        if (!set)
            fail(e,
                "set is one of 1HM, 2HM, 2HW, H2H, Bow, CrossBow, Magic, MagicCast, Sheathed, Sneak, Block1HM, Block2HM, Block2HW, BlockH2H, BlockBow, BlockSneak: " +
                    get(e, "set"));
        auto& excepted = spec.except[static_cast<std::size_t>(*set)];
        if (excepted) fail(e, "The same set is left out twice: " + get(e, "set"));
        excepted = true;
    }
    const auto gait = [&](const char* name, float& speed, float& blend) {
        bool read = false;
        for (auto g : locomotion.children(name)) {
            shape(g, {"speed", "blend"});
            if (read) fail(g, std::string("One <") + name + "> only");
            read = true;
            speed = static_cast<float>(numeric(g, required(g, "speed"), 1000, 1));
            if (g.attribute("blend")) blend = static_cast<float>(numeric(g, get(g, "blend"), 2, 0));
        }
    };
    gait("Walk", spec.walkSpeed, spec.walkBlend);
    gait("Run", spec.runSpeed, spec.runBlend);
    for (auto s : locomotion.children("Start")) {
        shape(s, {"set", "blend"});
        const auto set = ParseLadderSet(required(s, "set"));
        if (!set || !StartSet(*set))
            fail(s, "set is one of 1HM, 2HM, 2HW, H2H, Bow, CrossBow, Magic: " + get(s, "set"));
        auto& start = spec.starts[static_cast<std::size_t>(*set)];
        if (start.declared) fail(s, "The same set has two <Start>: " + get(s, "set"));
        if (!spec.Applies(*set))
            fail(s, "This set has no tree of its own (<Tree use=\"own\">) or is left out (<Except>): " + get(s, "set"));
        // A start file is made for one walking and one running speed.
        if (spec.walkSpeed <= 0.0f || spec.runSpeed <= 0.0f) fail(s, "<Start> needs <Walk> and <Run>");
        start.declared = true;
        if (s.attribute("blend")) start.blend = static_cast<float>(numeric(s, get(s, "blend"), 2, 0));
    }
    return spec;
}
// <VariableRegistry><Variable name type source/></VariableRegistry> (runtime/GraphVariables.h, 1.1.0).
std::vector<GraphVariables::Registered> Variables(Node registry, const std::string& sourceName) {
    shape(registry, {}, {"Variable"});
    std::vector<GraphVariables::Registered> out;
    std::set<std::string> names;
    for (auto v : registry.children("Variable")) {
        shape(v, {"name", "type", "source"});
        GraphVariables::Registered r;
        r.name = required(v, "name");
        if (!GraphVariables::ValidName(r.name))
            fail(v, "A variable name uses 1–64 letters, digits or underscores: " + r.name);
        if (!names.insert(lower(r.name)).second) fail(v, "Registered the same variable twice: " + r.name);
        const auto type = required(v, "type");
        if (!has({"bool", "int", "float"}, type)) fail(v, "type is bool, int or float: " + type);
        r.type = type == "bool"    ? GraphVariables::Type::kBool
                 : type == "float" ? GraphVariables::Type::kFloat
                                   : GraphVariables::Type::kInt;
        if (v.attribute("source")) {
            const auto source = get(v, "source");
            if (source != "moveInput" && source != "strafeInput" && source != "foot")
                fail(v, "source value is not supported: " + source + " (moveInput, strafeInput, foot)");
            if (r.type != GraphVariables::Type::kInt) fail(v, "source=\"" + source + "\" needs type=\"int\"");
            r.source = source == "moveInput"     ? GraphVariables::Source::kMoveInput
                       : source == "strafeInput" ? GraphVariables::Source::kStrafeInput
                                                 : GraphVariables::Source::kFoot;
        }
        r.file = sourceName;
        out.push_back(std::move(r));
    }
    if (out.empty()) fail(registry, "The variable registry is empty: write <Variable name=\"…\" type=\"…\"/>");
    if (out.size() > 256) fail(registry, "Up to 256 variable registrations per file");
    return out;
}
bool CompileFormat6(const pugi::xml_document& source, const std::string& sourceName, std::vector<ActionSpec>& output,
    std::vector<EventRuleSpec>& events, LocomotionSpec& locomotionOutput,
    std::vector<GraphVariables::Registered>& variablesOutput, std::string& mod, std::string& error,
    KeyResolver resolveKey, std::string_view qualifier) {
    error.clear();
    try {
        auto root = source.document_element();
        std::size_t roots = 0;
        for (auto n : source.children())
            if (n.type() == pugi::node_element) ++roots;
        if (roots != 1) fail(root, "There must be one root element");
        if (std::string_view(root.name()) != "AnimationSet") fail(root, "An AnimationSet root is required");
        if (get(root, "version") != "6") fail(root, "Only format 6 (version=\"6\") is read");
        shape(root, {"version", "id", "view"},
            {"Inputs", "EventRegistry", "VariableRegistry", "Start", "Condition", "Action", "Pair", "Locomotion"});
        identifier(root, required(root, "id"));
        Compiler c{resolveKey};
        c.qualifier = std::string(qualifier);
        if (root.attribute("view")) {
            const auto view = ParseView(get(root, "view"));
            if (!view) fail(root, "view is one of third, first and both");
            c.fileView = *view;
        }
        if (auto inputs = one(root, "Inputs")) {
            shape(inputs, {}, {"Input"});
            for (auto i : inputs.children("Input")) c.input(i);
        }
        // Names first: actions, starts and shared cards, so that cards and starts can name any of them.
        std::set<std::string> conditionIds;
        for (auto a : root.children()) {
            const std::string kind = a.name();
            if (a.type() != pugi::node_element) continue;
            if (kind == "Action" || kind == "Pair") {
                auto id = required(a, "id");
                identifier(a, id);
                if (!c.taken.insert(lower(id)).second) fail(a, "Duplicate ID: " + id);
                if (kind == "Action") c.singleActions.insert(id);
                if (kind == "Action" && a.attribute("body")) c.partActions.insert(id);
                c.actionRigs[id] =
                    a.attribute("rig") ? PairedRig::FromName(get(a, "rig")) : PairedRig::Kind::kCharacter;
                if (auto carry = a.child("Carry"); kind == "Pair" && carry.attribute("putdown"))
                    c.putdownActions.insert(get(carry, "putdown"));
                c.actions.emplace(id, kind == "Pair" ? "pair" : "action");
                c.declared.push_back(id);
                c.pairs.push_back(kind == "Pair");
            } else if (kind == "Start" && a.attribute("id")) {
                const auto id = get(a, "id");
                identifier(a, id);
                if (!c.taken.insert(lower(id)).second) fail(a, "Duplicate ID: " + id);
            } else if (kind == "Condition") {
                shape(a, {"id"}, kCardParts);
                const auto id = required(a, "id");
                identifier(a, id);
                if (!conditionIds.insert(lower(id)).second) fail(a, "Duplicate condition card ID: " + id);
                c.shared.emplace(id, a);
            }
        }
        std::vector<EventRuleSpec> registry;
        if (auto r = one(root, "EventRegistry")) c.registry(r, sourceName, registry);
        LocomotionSpec locomotion;
        if (auto l = one(root, "Locomotion")) locomotion = Locomotion(l, sourceName);
        std::vector<GraphVariables::Registered> variables;
        if (auto v = one(root, "VariableRegistry")) variables = Variables(v, sourceName);
        // Ways into each action (T2): starts, transitions, QTE results, card rows and carry putdowns that name it.
        std::map<std::string, int> ways;
        auto count = [&](Node n, const char* attr) {
            if (const auto v = get(n, attr); !v.empty()) ++ways[lower(v)];
        };
        auto walk = [&](auto&& self, Node at) -> void {
            for (auto x : at.children()) {
                if (x.type() != pugi::node_element) continue;
                if (has({"Start", "Transition", "Success", "Failure", "Perfect", "Row", "True", "False"}, x.name())) {
                    count(x, "to");
                    count(x, "partnerTo");
                } else if (std::string_view(x.name()) == "Carry")
                    count(x, "putdown");
                self(self, x);
            }
        };
        walk(walk, root);
        // Where each start goes (T1-T4).
        struct Plan {
            Node start;
            std::string id;  // a selecting action's (T3, T4); empty: the start is the HKX's own (T1)
            Cards::Compiled compiled;
        };
        std::vector<Plan> plans;
        std::map<std::string, Node> attached;  // action id (lower) -> its own start
        for (auto st : root.children("Start")) {
            c.startShape(st);
            Plan p{st};
            const bool card = Cards::HasCard(st);
            const auto to = get(st, "to");
            if (!card) {
                c.actionRef(st, "to");
                if (c.putdownActions.contains(to))
                    fail(st, "A carry's putdown action is not started by a start: " + to);
                const bool held = st.attribute("cooldown").as_float(0.0f) > 0.0f;
                const bool onlyWay = ways[lower(to)] == 1;
                if (!attached.contains(lower(to)) && (!held || onlyWay)) {
                    attached[lower(to)] = st;
                    plans.push_back(std::move(p));
                    continue;
                }
            } else if (!to.empty() && c.putdownActions.contains(to))
                fail(st, "A carry's putdown action is not started by a start: " + to);
            p.id = st.attribute("id") ? get(st, "id") : c.fresh(card ? triggerName(st) : to + "_Start");
            p.compiled = c.card(st);
            plans.push_back(std::move(p));
        }
        // The actions in document order (T7): each HKX with the start that is its own, each selecting action at
        // its start's place, then the ones transitions and QTE results go through.
        std::vector<ActionSpec> actions;
        auto finish = [&](ActionSpec&& s) {
            // The last action finished names one of this file's (the editor's choice too): a name of another
            // file's action would be a different action once both are qualified.
            for (const auto& p : s.flow.predicates)
                for (const auto& name : p.actionNames)
                    if (!c.actions.contains(name))
                        fail(root, "a previous action condition names actions of this file only: " + name);
            c.qualify(s);
            s.Finalize();
            if (s.paired.enabled && s.enterBlend < 0) s.enterBlend = 0.2f;
            actions.push_back(std::move(s));
        };
        std::size_t plan = 0;
        for (auto n : root.children()) {
            const std::string_view kind = n.name();
            if (kind == "Action" || kind == "Pair") {
                auto s = c.action(n, sourceName);
                if (auto it = attached.find(lower(get(n, "id"))); it != attached.end())
                    c.applyStart(s, it->second, kind == "Pair");
                finish(std::move(s));
            } else if (kind == "Start") {
                auto& p = plans[plan++];
                if (!p.id.empty()) finish(c.selecting(p.id, p.compiled, p.start, sourceName));
            }
        }
        for (auto& t : c.trailing) finish(c.selecting(t.id, t.compiled, {}, sourceName));
        for (const auto& [node, to] : c.eventQteTargets) {
            const auto it = c.actions.find(to);
            const auto made = c.made.find(to);
            const auto kind = it != c.actions.end() ? it->second : made != c.made.end() ? made->second : "";
            if (kind.empty()) fail(node, "Undefined action: " + to);
            if (kind != "action") fail(node, "An event QTE's to points only to ordinary actions: " + to);
        }
        if ((c.declared.empty() && registry.empty() && locomotion.Empty() && variables.empty()) ||
            actions.size() > 1024)
            fail(root,
                "It needs 1–1024 actions, an event registry, a variable registry or locomotion ladders (Locomotion) "
                "(a start or transition that chooses by conditions counts as one each)");
        mod = get(root, "id");
        output.insert(output.end(), std::make_move_iterator(actions.begin()), std::make_move_iterator(actions.end()));
        for (auto& r : registry) c.qualify(r.qtes);
        events.insert(events.end(), std::make_move_iterator(registry.begin()), std::make_move_iterator(registry.end()));
        locomotionOutput = std::move(locomotion);
        variablesOutput.insert(variablesOutput.end(), std::make_move_iterator(variables.begin()),
            std::make_move_iterator(variables.end()));
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}
}
bool Compile(const pugi::xml_document& source, const std::string& sourceName, std::vector<ActionSpec>& output,
    std::vector<EventRuleSpec>& events, std::string& mod, std::string& error, KeyResolver resolveKey,
    std::string_view qualifier) {
    LocomotionSpec locomotion;
    std::vector<GraphVariables::Registered> variables;
    return CompileFormat6(source, sourceName, output, events, locomotion, variables, mod, error, resolveKey, qualifier);
}
bool Compile(const pugi::xml_document& source, const std::string& sourceName, std::vector<ActionSpec>& output,
    std::vector<EventRuleSpec>& events, LocomotionSpec& locomotion, std::string& mod, std::string& error,
    KeyResolver resolveKey, std::string_view qualifier) {
    std::vector<GraphVariables::Registered> variables;
    return CompileFormat6(source, sourceName, output, events, locomotion, variables, mod, error, resolveKey, qualifier);
}
bool Compile(const pugi::xml_document& source, const std::string& sourceName, std::vector<ActionSpec>& output,
    std::vector<EventRuleSpec>& events, LocomotionSpec& locomotion, std::vector<GraphVariables::Registered>& variables,
    std::string& mod, std::string& error, KeyResolver resolveKey, std::string_view qualifier) {
    return CompileFormat6(source, sourceName, output, events, locomotion, variables, mod, error, resolveKey, qualifier);
}
bool Compile(const pugi::xml_document& source, const std::string& sourceName, std::vector<ActionSpec>& output,
    std::string& mod, std::string& error, KeyResolver resolveKey, std::string_view qualifier) {
    std::vector<EventRuleSpec> events;
    return Compile(source, sourceName, output, events, mod, error, resolveKey, qualifier);
}
}
