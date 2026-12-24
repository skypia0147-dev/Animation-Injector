#include "declarations/ConditionFlowXml.h"
#include "runtime/ConditionValues.h"
#include <cstdlib>
#include <iostream>
#include <cstdio>
#include <limits>
#include <source_location>
using namespace AnimationInjector;
// A <Check> of a single value.
bool ReadOne(pugi::xml_node check, ConditionFlowXml::Predicate& out, std::string& error) {
    std::vector<ConditionFlowXml::Predicate> read;
    if (!ConditionFlowXml::ReadChecks(check, read, error) || read.size() != 1) return false;
    out = std::move(read[0]);
    return true;
}
void Check(bool v, std::source_location at = std::source_location::current()) {
    if (v) return;
    std::fprintf(stderr, "check failed at line %u\n", static_cast<unsigned>(at.line()));
    std::abort();
}
bool Read(const std::string& attrs) {
    pugi::xml_document doc;
    doc.load_string(("<Check " + attrs + "/>").c_str());
    ConditionFlowXml::Predicate p;
    std::string error;
    return ReadOne(doc.document_element(), p, error);
}
// The engine test a check reads (11-01: several kinds became options of one).
ConditionFlowXml::Test TestOf(const std::string& attrs) {
    pugi::xml_document doc;
    doc.load_string(("<Check " + attrs + "/>").c_str());
    ConditionFlowXml::Predicate p;
    std::string error;
    Check(ReadOne(doc.document_element(), p, error));
    return p.test;
}
int main() {
    for (const char* value : {"forward", "back", "left", "right", "none"})
        Check(Read(std::string("kind='movementDirection' option='") + value + "'"));
    Check(!Read("kind='movementDirection'"));
    Check(!Read("kind='movementDirection' option='diagonal'"));
    Check(!Read("kind='movementDirection' option='left' value='1'"));
    Check(!Read("kind='movementDirection' option='left' subject='partner'"));
    // The same whoever is asked: a partner subject is a file error, never a check that fails without a partner.
    for (const char* attrs : {"kind='chance' value='20'", "kind='gameHour' compare='ge' value='18'",
             "kind='weather' option='rainy'", "kind='global' plugin='Test.esp' form='803' equals='1'",
             "kind='movementDirection' option='left'", "kind='space' distance='250' direction='selfForward'",
             "kind='ground' direction='selfForward' distance='0'"}) {
        Check(Read(attrs) && Read(std::string(attrs) + " subject='self'"));
        Check(!Read(std::string(attrs) + " subject='partner'"));
    }
    ConditionValues::Request movement;
    movement.CaptureMovement(2);
    auto pendingMovement = movement;
    pendingMovement.CaptureMovement(3);
    Check(pendingMovement.movementDirection == 2);
    ConditionValues::Request newMovement;
    newMovement.CaptureMovement(3);
    Check(newMovement.movementDirection == 3);
    // An event trigger's sprint flag is taken when the event arrives and survives the queue.
    ConditionValues::Request sprint;
    Check(!sprint.sprintingCaptured);
    sprint.CaptureSprinting(true);
    auto queuedSprint = sprint;
    queuedSprint.CaptureSprinting(false);
    Check(queuedSprint.sprintingCaptured && queuedSprint.sprinting);
    for (const char* kind : {"child", "lineOfSight", "interior"})
        for (const char* subject : {"self", "partner"})
            Check(Read(std::string("kind='") + kind + "' subject='" + subject + "'"));
    // 11-01: the states are actorStatus options, essential and protected protection's, falling air's; the old
    // kinds are gone.
    for (const char* kind : {"essential", "protected", "blocking", "sprinting", "swimming", "mounted", "sneaking",
             "weaponDrawn", "combat", "falling"})
        Check(!Read(std::string("kind='") + kind + "'"));
    for (const char* option : {"essential", "protected"})
        for (const char* subject : {"self", "partner"})
            Check(Read(std::string("kind='protection' option='") + option + "' subject='" + subject + "'"));
    Check(!Read("kind='protection'"));
    Check(!Read("kind='protection' option='immortal'"));
    {
        using T = ConditionFlowXml::Test;
        Check(TestOf("kind='protection' option='essential'") == T::kEssential);
        Check(TestOf("kind='protection' option='protected'") == T::kProtected);
        Check(TestOf("kind='actorStatus' option='weaponDrawn'") == T::kWeaponDrawn);
        Check(TestOf("kind='actorStatus' option='combat'") == T::kCombat);
        Check(TestOf("kind='actorStatus' option='sneaking'") == T::kSneaking);
        Check(TestOf("kind='actorStatus' option='blocking'") == T::kBlocking);
        Check(TestOf("kind='actorStatus' option='sprinting'") == T::kSprinting);
        Check(TestOf("kind='actorStatus' option='swimming'") == T::kSwimming);
        Check(TestOf("kind='actorStatus' option='mounted'") == T::kMounted);
        Check(TestOf("kind='actorStatus' option='ragdoll'") == T::kActorStatus);
        Check(TestOf("kind='child'") == T::kActorStatus);
        Check(TestOf("kind='air' option='any'") == T::kAir);
        Check(TestOf("kind='air' option='falling'") == T::kFalling);
        // Several states in one check: each its own test.
        pugi::xml_document doc;
        doc.load_string("<Check kind='actorStatus' option='weaponDrawn,staggered,combat'/>");
        std::vector<ConditionFlowXml::Predicate> read;
        std::string error;
        Check(ConditionFlowXml::ReadChecks(doc.document_element(), read, error));
        Check(read.size() == 3 && read[0].test == T::kWeaponDrawn && read[1].test == T::kActorStatus &&
              read[1].option == "staggered" && read[2].test == T::kCombat);
    }
    for (const char* kind : {"race", "faction", "keyword", "wornKeyword", "perk", "spell", "location"}) {
        const auto prefix = std::string("kind='") + kind + "'";
        Check(Read(prefix + " plugin='Skyrim.esm' form='123'"));
        Check(!Read(prefix));
        Check(!Read(prefix + " plugin='Skyrim.esm' form='FF123456'"));
    }
    Check(Read("kind='equippedKeyword' option='either' plugin='Skyrim.esm' form='123'"));
    for (const char* value : {"character", "creature", "chicken", "draugr", "wolf"})
        Check(Read(std::string("kind='rig' option='") + value + "'"));
    Check(!Read("kind='rig' option='unknown'"));
    for (const char* value : {"player", "npc", "animal", "creature", "undead", "daedra", "dwarven", "dragon"})
        Check(Read(std::string("kind='actorType' option='") + value + "'"));
    Check(!Read("kind='actorType' option='pc'"));
    for (const char* value : {"ragdoll", "recovering", "bleedingOut", "killmove", "paired", "staggered", "blocking",
             "sprinting", "swimming", "mounted", "sneaking", "weaponDrawn", "combat"})
        Check(Read(std::string("kind='actorStatus' option='") + value + "'"));
    Check(!Read("kind='actorStatus' option='child'"));
    Check(!Read("kind='child' option='child'"));
    Check(Read("kind='relationship' option='hostile'"));
    Check(Read("kind='relationship' option='teammate'"));
    for (const char* kind : {"distance", "relativeAngle", "heightDifference", "scale", "scaleRatio", "height"})
        for (const char* comparison : {"lt", "le", "eq", "ge", "gt", "range"}) {
            const auto prefix = std::string("kind='") + kind + "' compare='" + comparison + "' value='20'";
            Check(Read(prefix + (std::string_view(comparison) == "range" ? " upper='30'" : "")));
        }
    for (const char* value : {"health", "stamina", "magicka"})
        for (const char* measure : {"current", "percent"})
            Check(Read(std::string("kind='resource' option='") + value + "' measure='" + measure +
                       "' compare='le' value='20'"));
    for (const char* attrs : {"kind='resource' option='health' measure='percent' compare='le' value='101'",
             "kind='relativeAngle' compare='le' value='181'", "kind='distance' compare='range' value='20' upper='10'",
             "kind='distance' compare='le' value='nan'", "kind='distance' compare='le' value='10' upper='20'",
             "kind='alive' compare='le' value='10'", "kind='chance' value='101'", "kind='chance' value='-1'",
             "kind='chance' value='30' compare='le'", "kind='rig' option='character' form='123'",
             "kind='resource' option='health' compare='le' value='20'"})
        Check(!Read(attrs));
    Check(Read("kind='chance' value='0'"));
    Check(Read("kind='chance' value='100'"));
    using ConditionValues::Compare;
    Check(Compare(20, "le", 20, 0));
    Check(!Compare(20, "lt", 20, 0));
    Check(Compare(20, "ge", 20, 0));
    Check(Compare(20, "range", 20, 30));
    Check(Compare(30, "range", 20, 30));
    Check(!Compare(31, "range", 20, 30));
    Check(!Compare(std::numeric_limits<double>::quiet_NaN(), "le", 20, 0));
    ConditionValues::Request request;
    const bool first = request.Chance(1, 2, 30);
    auto queued = request;
    for (int i = 0; i < 100; ++i) Check(queued.Chance(1, 2, 30) == first);
    Check(!queued.Chance(1, 2, 0));
    Check(queued.Chance(1, 2, 100));
    // Asked both ways (1.2.3): the certain ones keep their answer.
    queued.roll = ConditionValues::Request::Roll::kFail;
    Check(!queued.Chance(1, 2, 99) && queued.Chance(1, 2, 100));
    queued.roll = ConditionValues::Request::Roll::kPass;
    Check(queued.Chance(1, 2, 1) && !queued.Chance(1, 2, 0));
    queued.roll = ConditionValues::Request::Roll::kSeeded;
    int hits = 0;
    for (int i = 0; i < 10000; ++i) {
        ConditionValues::Request next;
        hits += next.Chance(1, 2, 30);
    }
    Check(hits > 2700 && hits < 3300);

    // 0.12.296: previous action, falling, slope, actor value, game hour, weather.
    Check(Read("kind='previousAction' actions='A,B' within='0.8' ended='completed'"));
    Check(Read("kind='previousAction' actions='A'"));
    Check(!Read("kind='previousAction'"));
    Check(!Read("kind='previousAction' actions='A' within='700'"));
    Check(!Read("kind='previousAction' actions='A' ended='half'"));
    Check(!Read("kind='slope' actions='A' option='any' compare='ge' value='10'"));
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='previousAction' actions='A, ,B' within='1.5' ended='cancelled'/>");
        ConditionFlowXml::Predicate pr;
        std::string error;
        Check(ReadOne(doc.document_element(), pr, error));
        Check(pr.test == ConditionFlowXml::Test::kPreviousAction && pr.actionNames.size() == 3 &&
              pr.actionNames[0] == "A" && pr.within == 1.5f && pr.ended == "cancelled");
    }
    // 11-07: an animation event reached the subject within some seconds (a sprint stop right after a sprint attack);
    // attacking is an actor status read from the attack state.
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='recentEvent' events='attackStop, ,attackPowerStop' within='0.5' not='true'/>");
        ConditionFlowXml::Predicate pr;
        std::string error;
        Check(ReadOne(doc.document_element(), pr, error));
        Check(pr.test == ConditionFlowXml::Test::kRecentEvent && pr.eventNames.size() == 2 &&
              pr.eventNames[0] == "attackStop" && pr.eventNames[1] == "attackPowerStop" && pr.within == 0.5f);
    }
    Check(Read("kind='recentEvent' events='attackStop' within='0.5' subject='partner'"));
    Check(!Read("kind='recentEvent' events='attackStop'"));               // within is required
    Check(!Read("kind='recentEvent' events='attackStop' within='0'"));    // a window of no time
    Check(!Read("kind='recentEvent' events='attackStop' within='700'"));  // past 600 seconds
    Check(!Read("kind='recentEvent' within='0.5'"));                      // no event
    Check(!Read("kind='recentEvent' events=',' within='0.5'"));
    Check(!Read("kind='recentEvent' events='attack Stop' within='0.5'"));
    Check(!Read("kind='recentEvent' events='attackStop' within='0.5' option='any'"));
    Check(!Read("kind='recentEvent' events='attackStop' within='0.5' actions='A'"));
    Check(!Read("kind='previousAction' actions='A' events='attackStop'"));
    Check(!Read("kind='hitReceived' option='power' events='attackStop'"));
    Check(Read("kind='actorStatus' option='attacking'"));
    Check(TestOf("kind='actorStatus' option='attacking'") == ConditionFlowXml::Test::kActorStatus);
    // 11-22: the foot that last touched the ground, from the two foot events.
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='foot' option='right' not='true'/>");
        ConditionFlowXml::Predicate pr;
        std::string error;
        Check(ReadOne(doc.document_element(), pr, error));
        Check(pr.test == ConditionFlowXml::Test::kFoot && pr.option == "right" && pr.eventNames.size() == 2 &&
              pr.eventNames[0] == "FootLeft" && pr.eventNames[1] == "FootRight");
    }
    Check(Read("kind='foot' option='left'"));
    Check(!Read("kind='foot'"));  // which foot is required
    Check(!Read("kind='foot' option='both'"));
    Check(!Read("kind='foot' option='left' within='0.5'"));
    Check(!Read("kind='foot' option='left' events='FootLeft'"));
    Check(!Read("kind='foot' option='left' value='1'"));
    // 1.1.0: a graph variable of the subject, compared; any number (an int may be below 0).
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='graphVariable' variable='MCO_nextattack' type='int' compare='eq' value='2'/>");
        ConditionFlowXml::Predicate pr;
        std::string error;
        Check(ReadOne(doc.document_element(), pr, error));
        Check(pr.test == ConditionFlowXml::Test::kGraphVariable && pr.variable == "MCO_nextattack" &&
              pr.variableType == "int" && pr.compare == "eq" && pr.value == 2.0f);
    }
    Check(Read("kind='graphVariable' variable='bIsBlocking' type='bool' compare='eq' value='1' subject='partner'"));
    Check(Read("kind='graphVariable' variable='Speed' type='float' compare='range' value='-5' upper='300'"));
    Check(!Read("kind='graphVariable' type='int' compare='eq' value='1'"));                  // no variable
    Check(!Read("kind='graphVariable' variable='A' compare='eq' value='1'"));                // no type
    Check(!Read("kind='graphVariable' variable='A' type='string' compare='eq' value='1'"));  // an unknown type
    Check(!Read("kind='graphVariable' variable='A B' type='int' compare='eq' value='1'"));   // a space in the name
    Check(!Read("kind='graphVariable' variable='A' type='int'"));                            // no comparison
    // compare="exists" (1.1.0): whether the graph has the variable at all, with no value; never added to the graph.
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='graphVariable' variable='MCO_IsPowerAttacking' type='bool' compare='exists'/>");
        ConditionFlowXml::Predicate pr;
        std::string error;
        Check(ReadOne(doc.document_element(), pr, error));
        Check(pr.test == ConditionFlowXml::Test::kGraphVariable && pr.compare == "exists");
    }
    Check(Read("kind='graphVariable' variable='A' type='bool' compare='exists' not='true'"));
    Check(!Read("kind='graphVariable' variable='A' type='bool' compare='exists' value='1'"));
    Check(!Read("kind='graphVariable' variable='A' compare='exists'"));                   // a type still
    Check(!Read("kind='resource' option='stamina' measure='current' compare='exists'"));  // graph variables only
    Check(!Read("kind='resource' option='stamina' measure='current' compare='ge' value='1' variable='A'"));
    Check(!Read("kind='resource' option='stamina' measure='current' compare='ge' value='1' type='int'"));
    // 1.1.0: a distance past the subject's attack reach, below 0 inside it.
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='distance' measure='reach' compare='range' value='-20' upper='80'/>");
        ConditionFlowXml::Predicate pr;
        std::string error;
        Check(ReadOne(doc.document_element(), pr, error));
        Check(pr.test == ConditionFlowXml::Test::kDistance && pr.measure == "reach" && pr.value == -20.0f);
    }
    Check(Read("kind='distance' compare='le' value='200'"));
    Check(!Read("kind='distance' compare='ge' value='-1'"));                   // a plain distance is not below 0
    Check(!Read("kind='distance' measure='percent' compare='le' value='1'"));  // reach is its one measure
    Check(!Read("kind='relativeAngle' measure='reach' compare='le' value='30'"));
    // 10-29: the last weapon hit received, of a kind, optionally within some seconds; the subject or its partner.
    for (const char* option : {"normal", "power", "bash", "sneak", "blocked"})
        Check(Read(std::string("kind='hitReceived' option='") + option + "'"));
    Check(Read("kind='hitReceived' option='power' within='0.5' subject='partner'"));
    Check(!Read("kind='hitReceived'"));
    Check(!Read("kind='hitReceived' option='heavy'"));
    Check(!Read("kind='hitReceived' option='power' within='700'"));
    Check(!Read("kind='hitReceived' option='power' ended='completed'"));
    Check(!Read("kind='hitReceived' option='power' value='1'"));
    Check(!Read("kind='weather' option='rainy' within='1'"));
    {
        pugi::xml_document doc;
        doc.load_string("<Check kind='hitReceived' option='power,bash' within='0.4'/>");
        std::vector<ConditionFlowXml::Predicate> read;
        std::string error;
        Check(ConditionFlowXml::ReadChecks(doc.document_element(), read, error));
        Check(read.size() == 2 && read[0].test == ConditionFlowXml::Test::kHitReceived && read[0].option == "power" &&
              read[1].option == "bash" && read[1].within == 0.4f);
    }
    Check(Read("kind='air' option='any'"));
    Check(Read("kind='air' option='falling'"));
    Check(Read("kind='air' option='rising'"));
    Check(Read("kind='air' option='falling' compare='ge' value='200'"));
    Check(!Read("kind='air'"));
    Check(!Read("kind='air' option='down'"));
    Check(!Read("kind='air' option='any' compare='ge' value='200'"));
    for (const char* option : {"downhill", "uphill", "any"})
        Check(Read(std::string("kind='slope' option='") + option + "' compare='ge' value='25'"));
    Check(!Read("kind='slope' option='any' compare='ge' value='91'"));
    Check(!Read("kind='slope' option='any'"));
    Check(Read("kind='actorValue' option='OneHanded' compare='ge' value='50'"));
    Check(Read("kind='actorValue' option='level' compare='range' value='10' upper='30'"));
    Check(Read("kind='actorValue' option='OneHanded' measure='base' compare='gt' value='100'"));
    // 11-01: health, magicka and stamina are the resource check's.
    for (const char* option : {"Health", "Magicka", "Stamina"})
        Check(!Read(std::string("kind='actorValue' option='") + option + "' compare='gt' value='100'"));
    Check(!Read("kind='actorValue' option='Luck' compare='ge' value='1'"));
    Check(!Read("kind='actorValue' option='OneHanded' measure='percent' compare='ge' value='1'"));
    Check(Read("kind='gameHour' compare='range' value='20' upper='5'"));
    Check(Read("kind='gameHour' compare='ge' value='18'"));
    Check(!Read("kind='gameHour' compare='ge' value='25'"));
    Check(!Read("kind='slope' option='any' compare='range' value='30' upper='10'"));
    for (const char* option : {"pleasant", "cloudy", "rainy", "snow"})
        Check(Read(std::string("kind='weather' option='") + option + "'"));
    Check(!Read("kind='weather' option='storm'"));
    std::cout << "Extended condition parser, comparisons, request probability: passed\n";
}
