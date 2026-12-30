// The default Exit point (12-16 user decision, runtime/DefaultExits.h): without <Exit at> a whole-body action starts
// leaving its blend before the clip's end, so the blend ends with the clip and the clip never holds its last pose.
#include "Settings.h"
#include "declarations/XmlV2.h"
#include "runtime/DefaultExits.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace AnimationInjector;
namespace {
unsigned checks = 0;
void Check(bool b, const char* text) {
    ++checks;
    if (!b) throw std::runtime_error(text);
}
bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }
struct Loaded {
    std::vector<ActionSpec> actions;
    const ActionSpec& operator[](const char* local) const {
        for (const auto& a : actions)
            if (a.localId == local) return a;
        throw std::runtime_error(std::string("no action ") + local);
    }
};
Loaded Load(const std::string& body) {
    const std::string xml = "<AnimationSet version='6' id='Test'>" + body + "</AnimationSet>";
    pugi::xml_document doc;
    doc.load_string(xml.c_str());
    Loaded l;
    std::vector<EventRuleSpec> events;
    std::string mod, error;
    if (!XmlV2::Compile(doc, "test.xml", l.actions, events, mod, error, Declarations::ResolveKeyName))
        throw std::runtime_error("compile: " + error);
    std::unordered_map<std::string, int> ids;
    for (int i = 0; i < static_cast<int>(l.actions.size()); ++i) ids.try_emplace(l.actions[i].id, i);
    ResolveDefaultExits(l.actions, ids);
    return l;
}
}

int main() {
    try {
        const auto l = Load(R"(
<Start key='G' to='Blend'/>
<Action id='Blend' clip='a\Blend.hkx'><Exit blend='0.3'/></Action>
<Action id='Written' clip='a\Written.hkx'><Exit at='end-0.05' blend='0.3'/></Action>
<Action id='NoBlend' clip='a\NoBlend.hkx'/>
<Action id='Short' clip='a\Short.hkx'><Exit blend='0.02'/></Action>
<Action id='Event' clip='a\Event.hkx'><Exit at='event:MyEnd' blend='0.3'/></Action>
<Action id='Chain' clip='a\Chain.hkx'><Transition to='Next' on='end' blend='0.4'/><Exit blend='0.2'/></Action>
<Action id='ChainEnter' clip='a\ChainEnter.hkx'><Transition to='Next' on='end'/><Exit blend='0.2'/></Action>
<Action id='ChainWritten' clip='a\ChainWritten.hkx'><Transition to='Next' on='end' blend='0.4'/><Exit at='end-0.1'/></Action>
<Action id='Next' clip='a\Next.hkx' enter='0.25'><Exit blend='0.3'/></Action>
<Action id='Charge' clip='a\Charge.hkx'><Transition to='Next' event='Charged' from='end-0.12'/><Exit blend='0.3'/></Action>
<Action id='Early' clip='a\Early.hkx'><Transition to='Next' event='Charged' from='end-0.5'/><Exit blend='0.3'/></Action>
<Action id='Upper' clip='a\Upper.hkx' body='upper'><Exit blend='0.4'/></Action>
)");
        // An unwritten Exit at: the blend before the end.
        Check(Near(l["Blend"].exitTriggerBeforeEnd, 0.3f), "Exit blend 0.3 leaves 0.3 s before the end");
        Check(Near(l["Next"].exitTriggerBeforeEnd, 0.3f), "an action entered by a transition leaves the same way");
        // A written one stays as written.
        Check(Near(l["Written"].exitTriggerBeforeEnd, 0.05f), "a written Exit at stays");
        Check(l["Event"].exitTriggerBeforeEnd < 0.0f, "an event exit has no timed point");
        // No blend written (the graph's own) or one under 0.05: 0.05 s, as before.
        Check(Near(l["NoBlend"].exitTriggerBeforeEnd, 0.05f), "an unwritten blend keeps 0.05");
        Check(Near(l["Short"].exitTriggerBeforeEnd, 0.05f), "a blend under 0.05 keeps 0.05");
        // on="end": the transition's blend, else its destination's enter; a written Exit at stays.
        Check(Near(l["Chain"].endLinkAt, 0.4f), "on=end goes its own blend before the end");
        Check(Near(l["ChainEnter"].endLinkAt, 0.25f), "on=end without a blend goes the destination's enter before");
        Check(Near(l["ChainWritten"].endLinkAt, 0.1f), "on=end with a written Exit at stays");
        // A transition whose window opens after the Exit point (1.2.6): the point stays, but the clip fires no exit of
        // its own there, the runner does, once it knows the transition is not to go.
        Check(Near(l["Charge"].exitTriggerBeforeEnd, 0.3f) && l["Charge"].LateLink(), "a window at end-0.12 is late");
        Check(l["Charge"].ClipExitTrigger() < 0.0f, "no exit trigger in a clip with a late transition");
        Check(!l["Early"].LateLink() && Near(l["Early"].ClipExitTrigger(), 0.3f), "a window before the Exit is not");
        Check(Near(l["Blend"].ClipExitTrigger(), 0.3f), "no transition: the clip fires its exit");
        // A part action ends by its own rule.
        Check(Near(l["Upper"].exitTriggerBeforeEnd, 0.05f), "a part action keeps its Exit point");
    } catch (const std::exception& e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        return 1;
    }
    std::cout << "DefaultExits: " << checks << " checks passed\n";
    return 0;
}
