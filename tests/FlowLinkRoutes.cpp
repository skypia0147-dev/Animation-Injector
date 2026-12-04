#include "runtime/FlowLinkRoutes.h"
#include "runtime/PairFeatureSpec.h"
#include <iostream>
#include <stdexcept>

struct Spec {
    std::string id;
    struct {
        bool enabled = false;
    } paired;
    std::vector<int> clips{0};
    struct {
        std::vector<AnimationInjector::ConditionFlow::Node> nodes;
    } flow;
    std::vector<std::string> flowActions;
    std::vector<AnimationInjector::ActionLinkSpec> links;
};
void Expect(bool ok, const char* what) {
    if (!ok) throw std::runtime_error(what);
}
int main() {
    using namespace AnimationInjector;
    std::vector<Spec> specs(6);
    for (int i = 0; i < 6; ++i) specs[i].id = "A" + std::to_string(i);
    ActionLinkSpec link;
    link.action = "A1";
    link.blend = .7f;
    specs[0].links.push_back(link);
    specs[1].flowActions = {"A0", "A1", "A2", "A3", "A4"};
    for (int i : {0, 1, 2, 2, 3, 4}) {
        ConditionFlow::Node node;
        node.kind = ConditionFlow::Kind::kAction;
        node.action = i;
        specs[1].flow.nodes.push_back(node);
    }
    specs[3].paired.enabled = true;
    specs[4].clips.push_back(1);
    // A5: the same flow from a second source, and two direct transitions into A2 (default blend, own blend), and an
    // ending transition (no destination).
    link.blend = .7f;
    specs[5].links.push_back(link);
    ActionLinkSpec direct;
    direct.action = "A2";
    specs[5].links.push_back(direct);
    direct.blend = .25f;
    specs[5].links.push_back(direct);
    ActionLinkSpec ending;
    ending.end = true;
    ending.enterEvent = "AI_A5_Link3";
    specs[5].links.push_back(ending);
    ExpandFlowLinkRoutes(specs);

    // Routes: one per distinct ordinary candidate, the source itself included (10-31: a transition into the same
    // action restarts it).
    Expect(specs[0].links.size() == 4, "deduplication or unsupported destination filtering failed");
    for (int i = 0; i <= 2; ++i) {
        const auto& route = specs[0].links[i + 1];
        Expect(route.action == "A" + std::to_string(i) && route.flowParent == 0 && route.blend == .7f,
            "candidate transition binding failed");
    }
    Expect(specs[0].links[0].flowParent == -1 && specs[0].links[0].action == "A1", "source input mutated");

    // Shared events (1.1.5): one per (destination, blend, into itself), whatever the source.
    Expect(specs[0].links[1].enterEvent == "AI_A0_LinkSelf", "a transition into itself has its own event");
    Expect(specs[0].links[2].enterEvent == "AI_A1_LinkIn" && specs[0].links[0].enterEvent == "AI_A1_LinkIn",
        "the flow transition and its candidate into the same destination with one blend share an event");
    Expect(specs[0].links[3].enterEvent == "AI_A2_LinkIn", "candidate event named by its destination");
    Expect(specs[5].links.size() == 7, "second source's routes");
    Expect(specs[5].links[4].enterEvent == "AI_A0_LinkIn", "A5 into A0 is not a self-transition");
    Expect(specs[5].links[6].enterEvent == "AI_A2_LinkIn" && specs[5].links[6].blend == .7f,
        "two sources into one destination with one blend share an event");
    Expect(specs[5].links[1].enterEvent == "AI_A2_LinkIn2", "the destination's own blend is another entry");
    Expect(specs[5].links[2].enterEvent == "AI_A2_LinkIn3", "another explicit blend is another entry");
    Expect(specs[5].links[3].enterEvent == "AI_A5_Link3", "an ending transition keeps its name");
    for (const auto& s : specs)
        for (const auto& l : s.links)
            if (!l.end) Expect(l.airEnterEvent == l.enterEvent + "Air", "air event follows the ground event");
    std::size_t names = 0;
    std::vector<std::string> seen;
    for (const auto& s : specs)
        for (const auto& l : s.links)
            if (!l.end && std::find(seen.begin(), seen.end(), l.enterEvent) == seen.end()) seen.push_back(l.enterEvent);
    names = seen.size();
    Expect(names == 6, "6 distinct entries (A0 self, A0, A1, A2 ×3)");
    std::cout << "Candidate routes, shared enter events per destination/blend/self, deduplication and destination "
                 "filtering passed\n";
}
