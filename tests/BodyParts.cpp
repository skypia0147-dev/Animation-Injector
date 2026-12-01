// Part actions (body=, runtime/BodyPart.h, docs/설계-상체레이어.md): what the parser reads and what it refuses.
#include "Settings.h"
#include "declarations/XmlV2.h"
#include "runtime/BodyPart.h"
#include "runtime/EventRegistrySpec.h"
#include <iostream>
#include <stdexcept>

using namespace AnimationInjector;
namespace {
unsigned checks = 0;
void Check(bool b, const char* text) {
    ++checks;
    if (!b) throw std::runtime_error(text);
}
struct Parsed {
    bool ok = false;
    std::vector<ActionSpec> actions;
    std::string error;
    const ActionSpec* Find(const std::string& id) const {
        for (const auto& a : actions)
            if (a.id == "Test_" + id || a.id == id) return &a;
        return nullptr;
    }
};
Parsed Parse(const std::string& body) {
    const std::string xml = "<AnimationSet version='6' id='Test'>" + body + "</AnimationSet>";
    pugi::xml_document doc;
    doc.load_string(xml.c_str());
    Parsed p;
    std::vector<EventRuleSpec> events;
    std::string mod;
    p.ok = XmlV2::Compile(doc, "test.xml", p.actions, events, mod, p.error, Declarations::ResolveKeyName);
    return p;
}
bool Rejected(const std::string& body, const char* says = nullptr) {
    const auto p = Parse(body);
    if (p.ok) return false;
    return !says || p.error.find(says) != std::string::npos;
}
const std::string kStart = "<Start key='G' to='Drink'/>";
std::string Part(const std::string& attrs, const std::string& children = {}) {
    return kStart + "<Action id='Drink' clip='Animations\\Drink.hkx' " + attrs + ">" + children + "</Action>";
}
}  // namespace

int main() {
    try {
        // The four parts, read; no body is the whole body.
        for (const auto& [text, part] :
            std::initializer_list<std::pair<const char*, BodyPart>>{{"upper", BodyPart::kUpper},
                {"rightArm", BodyPart::kRightArm}, {"leftArm", BodyPart::kLeftArm}, {"lower", BodyPart::kLower}}) {
            const auto p = Parse(Part(std::string("body='") + text + "'"));
            Check(p.ok, p.error.c_str());
            const auto* a = p.Find("Drink");
            Check(a && a->body == part && a->Part(), "body read");
            Check(a->view.view == View::kThird, "a part action plays in third person");
        }
        {
            const auto p = Parse(Part(""));
            Check(p.ok && p.Find("Drink") && !p.Find("Drink")->Part(), "no body: the whole body");
        }
        Check(LayerOf(BodyPart::kUpper) == 0 && LayerOf(BodyPart::kRightArm) == 1 && LayerOf(BodyPart::kLeftArm) == 2 &&
                  LayerOf(BodyPart::kLower) == 3 && LayerOf(BodyPart::kWhole) == -1,
            "layer indices");
        // The graph's stacking, bottom first: the lower body under the upper body under the arms (1.1.1).
        Check(kStackOrder[0] == 3 && kStackOrder[1] == 0 && kStackOrder[2] == 1 && kStackOrder[3] == 2,
            "stacking: lower, upper, right arm, left arm");
        Check(!Parse(Part("body='lower' facing='camera'")).ok, "facing is the upper body's only");
        // A lower action's move cancel (12-01): seconds only; the other parts take none.
        {
            const auto p = Parse(Part("body='lower'", "<MoveCancel at='0.7' blend='0.15'/>"));
            Check(p.ok, p.error.c_str());
            const auto* a = p.Find("Drink");
            Check(a && a->recovery.enabled && a->recovery.at > 0.69f && a->recovery.at < 0.71f &&
                      a->recovery.blend > 0.14f && a->recovery.blend < 0.16f,
                "a lower move cancel at 0.7, blend 0.15");
            Check(
                Rejected(Part("body='lower'", "<MoveCancel at='event:Go'/>"), "in seconds"), "a lower one on an event");
            Check(Rejected(Part("body='lower'", "<MoveCancel at='end-0.2'/>")), "a lower one from the end");
            Check(Rejected(Part("body='rightArm'", "<MoveCancel at='0.7'/>"), "only on the lower body"),
                "an arm's move cancel");
        }
        // A lower action's Rotate window (12-01): from and until; the other parts take none, nor locked.
        {
            const auto p = Parse(Part("body='lower'", "<Rotate from='0.1' until='end-0.2'/>"));
            Check(p.ok, p.error.c_str());
            const auto* a = p.Find("Drink");
            Check(a && a->rotate.enabled && a->rotate.onAt > 0.09f && a->rotate.onAt < 0.11f && a->rotate.offRel &&
                      a->rotate.offAt > 0.19f && a->rotate.offAt < 0.21f,
                "a lower Rotate from 0.1 until end-0.2");
            const auto whole = Parse(Part("body='lower'", "<Rotate/>"));
            Check(whole.ok && whole.Find("Drink")->rotate.onAt == 0.0f && whole.Find("Drink")->rotate.offRel,
                "a lower Rotate over the whole clip");
            Check(Rejected(Part("body='lower'", "<Rotate locked='true'/>"), "no locked"), "a lower locked Rotate");
            Check(Rejected(Part("body='upper'", "<Rotate/>"), "only on the lower body"), "an upper Rotate");
        }

        // A loop plays on until it is ended: maxHold only when written, or its default with a release transition.
        {
            const auto p = Parse(Part("body='upper' loop='true'"));
            Check(
                p.ok && p.Find("Drink")->loop.enabled && p.Find("Drink")->loop.maxHold == 0.0f, "loop without maxHold");
            const auto q = Parse(Part("body='upper' loop='true' maxHold='4'"));
            Check(q.ok && q.Find("Drink")->loop.maxHold == 4.0f, "loop with maxHold");
            const auto r = Parse(Part("body='upper' loop='true'", "<Transition to='Drink' on='release'/>"));
            Check(r.ok && r.Find("Drink")->loop.maxHold == 3.0f, "a charge hold keeps the default maxHold");
        }
        // What a part action may declare: enter blend, Exit by time, clip-time Do, transitions as a full body's.
        {
            const auto p = Parse(Part("body='rightArm' enter='0.2'",
                "<Exit at='end-0.2' blend='0.4'/><Do at='0.5' op='sound' file='sound\\fx\\a.wav'/>"
                "<Transition key='H' end='true'/><Transition key='J' end='true' on='release'/>"));
            Check(p.ok, p.error.c_str());
            const auto* a = p.Find("Drink");
            Check(a->enterBlend == 0.2f && a->exitBlend == 0.4f && a->pairFeatures.timed.size() == 1, "allowed parts");
            Check(a->links.size() == 2 && a->links[0].end && a->links[1].onRelease, "end transitions");
        }

        // facing (11-23): camera on the upper body; legs is the default.
        {
            const auto p = Parse(Part("body='upper' facing='camera'"));
            Check(p.ok && p.Find("Drink")->faceCamera, "facing camera read");
            const auto q = Parse(Part("body='upper' facing='legs'"));
            Check(q.ok && !q.Find("Drink")->faceCamera, "facing legs read");
            Check(!Parse(Part("body='upper'")).Find("Drink")->faceCamera, "facing defaults to the legs");
            Check(Rejected(Part("body='rightArm' facing='camera'"), "facing"), "facing on an arm");
            Check(Rejected(Part("facing='camera'"), "facing"), "facing on a full-body action");
            Check(Rejected(Part("body='upper' facing='screen'"), "facing"), "an unknown facing");
        }

        // OAR signals (runtime/Signals.h): the variable bAI_<name>, on a full-body or a part action.
        {
            const auto p = Parse(Part("signal='Charge'"));
            Check(p.ok && p.Find("Drink")->signal == "bAI_Charge", "a full-body action's signal");
            const auto q = Parse(Part("body='upper' signal='MyBow_Aim_2'"));
            Check(q.ok && q.Find("Drink")->signal == "bAI_MyBow_Aim_2", "a part action's signal");
            Check(Parse(Part("")).Find("Drink")->signal.empty(), "no signal by default");
            Check(Rejected(Part("signal=''"), "signal name"), "an empty signal");
            Check(Rejected(Part("signal='Charge-1'"), "signal name"), "a signal with a dash");
            Check(Rejected(Part("signal='" + std::string(33, 'a') + "'"), "signal name"), "a 33-letter signal");
            Check(!Rejected(Part("signal='" + std::string(32, 'a') + "'")), "a 32-letter signal");
            Check(Rejected("<Start key='G' to='Throw'/><Pair id='Throw' clip='Animations\\Throw.hkx' signal='Charge'/>",
                      "signal is for ordinary actions"),
                "a pair's signal");
            Check(Rejected(kStart + "<Action id='Drink' rig='wolf' clip='animations\\Howl.hkx' signal='Charge'/>",
                      "signal is only for human"),
                "a creature action's signal");
            // The loader's qualifier (a second file of the same set id) does not change the variable.
            const std::string xml =
                "<AnimationSet version='6' id='Test'>" + Part("signal='Charge'") + "</AnimationSet>";
            pugi::xml_document doc;
            doc.load_string(xml.c_str());
            std::vector<ActionSpec> actions;
            std::vector<EventRuleSpec> events;
            std::string mod, error;
            Check(
                XmlV2::Compile(doc, "test.xml", actions, events, mod, error, Declarations::ResolveKeyName, "Test_2") &&
                    actions.size() == 1 && actions[0].signal == "bAI_Charge",
                "the qualified set's variable");
        }

        // Refused.
        Check(Rejected(Part("body='legs'"), "body is one of upper"), "unknown part");
        Check(Rejected(kStart + "<Pair id='Drink' clip='Animations\\Drink.hkx' body='upper'/>"), "a pair");
        Check(Rejected(Part("body='upper' view='first'"), "third person"), "first person");
        Check(Rejected(Part("body='upper' view='both'"), "third person"), "both views");
        for (const char* attr : {"otherView='block'", "air='both'", "attack='attackStart'", "block='attackStart'"})
            Check(Rejected(Part(std::string("body='upper' ") + attr), "part action"), "a state's attribute");
        for (const char* child : {"<Rotate/>", "<IFrame/>", "<HyperArmor/>", "<Cost stamina='5'/>",
                 "<TimeScale factor='0.5'/>", "<MoveCancel/>"})
            Check(Rejected(Part("body='upper'", child), "part action"), "a state's feature");
        Check(Rejected(Part("body='upper'", "<Transition key='H' end='true' on='move'/>"), "movement transition"),
            "on move");
        Check(Rejected(Part("body='upper'", "<Transition key='H' to='Other' blend='0.2'/>") +
                           "<Action id='Other' clip='Animations\\Other.hkx'/>",
                  "blend"),
            "a part transition's blend");
        Check(Rejected(Part("body='upper'", "<Exit at='DrinkDone'/>")), "an Exit on an event (no action has one)");

        // Transitions as a full body's (charge 11-20): a start and hold on the upper body, the release standing.
        {
            const auto p = Parse(
                "<Start key='G' press='hold' to='ChargeStart'/>"
                "<Action id='ChargeStart' clip='Animations\\CS.hkx' body='upper'><Transition to='ChargeHold' on='end'/>"
                "</Action>"
                "<Action id='ChargeHold' clip='Animations\\CH.hkx' body='upper' loop='true'>"
                "<Transition to='Release' on='release'/><Transition key='H' end='true'/></Action>"
                "<Action id='Release' clip='Animations\\R.hkx'/>");
            Check(p.ok, p.error.c_str());
            const auto* start = p.Find("ChargeStart");
            const auto* hold = p.Find("ChargeHold");
            Check(start && start->Part() && start->links.size() == 1 && start->links[0].onEnd, "a part on=\"end\"");
            Check(hold && hold->loop.maxHold == 3.0f && hold->links.size() == 2 && hold->links[0].onRelease &&
                      hold->links[1].end,
                "a part hold: release and end");
            Check(p.Find("Release") && !p.Find("Release")->Part(), "the release on the whole body");
        }
        // Keys, events, press kinds and cards from a part action; a full-body action to a part one.
        {
            const auto p =
                Parse(Part("body='rightArm'",
                          "<Transition key='H' press='hold' to='Other'/><Transition event='Wave' to='Other'/>"
                          "<Transition key='J'><True to='Swing'/></Transition>") +
                      "<Action id='Other' clip='Animations\\Other.hkx' body='leftArm'/>"
                      "<Action id='Swing' clip='Animations\\Swing.hkx'>"
                      "<Transition key='K' to='Drink'/></Action>");
            Check(p.ok, p.error.c_str());
            Check(p.Find("Drink")->links.size() == 3, "a part action's transitions");
            Check(p.Find("Swing")->links.size() == 1, "a full-body action to a part one");
        }
        // Not with a pair, either way.
        Check(Rejected(kStart + "<Action id='Drink' clip='Animations\\Drink.hkx' body='upper'>"
                                "<Transition key='H' to='Throw'/></Action>"
                                "<Pair id='Throw' clip='Animations\\Throw.hkx'/>",
                  "cannot transition to a pair"),
            "a part action to a pair");
        Check(Rejected(kStart + "<Action id='Drink' clip='Animations\\Drink.hkx' body='upper'/>"
                                "<Start key='K' to='Throw'/><Pair id='Throw' clip='Animations\\Throw.hkx'>"
                                "<Transition key='H' to='Drink'/></Pair>",
                  "A pair cannot transition to a part action"),
            "a pair to a part action");
        std::cout << "BodyParts: " << checks << " checks passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "BodyParts FAILED after " << checks << " checks: " << e.what() << "\n";
        return 1;
    }
}
