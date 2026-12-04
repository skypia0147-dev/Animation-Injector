#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>
#include "runtime/ConditionFlow.h"

namespace AnimationInjector {
// Called once after declarations are finalized, before graph construction.
//
// 1. A transition into a condition flow gets a route per candidate destination (flowParent = the transition).
// 2. Every transition of an ordinary single-clip action into an ordinary single-clip action then takes the enter
//    event of its destination, one per (destination, blend, into itself): the graph entry is a wildcard into the
//    destination with that blend, the same whatever the source (1.1.5). A transition used to have its own event, a
//    flow candidate one per source × candidate: Dynamic Block Hit's 76 actions, each into a 76-way flow, made 11,552
//    names that every character graph registers on every load (2026-12 crash report: the engine's string pool walked
//    a damaged bucket while taking one of them).
template<class Specs>
void ExpandFlowLinkRoutes(Specs& actions) {
    const auto ordinary = [](const auto& s) { return !s.paired.enabled && s.clips.size() == 1; };
    const auto find = [&](const std::string& id) {
        return std::find_if(actions.begin(), actions.end(), [&](const auto& s) { return s.id == id; });
    };
    for (auto& source : actions) {
        if (!ordinary(source)) continue;
        const auto count = source.links.size();
        for (std::size_t j = 0; j < count; ++j) {
            const auto original = source.links[j];
            const auto host = find(original.action);
            if (host == actions.end() || host->flow.nodes.empty()) continue;
            std::vector<std::string> visited;
            for (const auto& node : host->flow.nodes) {
                if (node.kind != ConditionFlow::Kind::kAction || node.action < 0 ||
                    node.action >= static_cast<int>(host->flowActions.size()))
                    continue;
                const auto& name = host->flowActions[node.action];
                if (std::find(visited.begin(), visited.end(), name) != visited.end()) continue;
                visited.push_back(name);
                auto dest = find(name);
                if (dest == actions.end() || !ordinary(*dest)) continue;
                auto route = original;
                route.action = name;
                route.flowParent = static_cast<int>(j);
                source.links.push_back(std::move(route));
            }
        }
    }
    // Shared enter events. The key's blend is the transition's own (-1 = the destination's); a transition into its
    // own action is a self-transition in the graph, a different entry. Numbered per destination in declaration order.
    std::unordered_map<std::string, bool> ordinaryIds;  // id -> an ordinary single-clip action
    for (const auto& s : actions) ordinaryIds.try_emplace(s.id, ordinary(s));
    std::map<std::tuple<std::string, std::uint32_t, bool>, std::string> names;
    std::map<std::pair<std::string, bool>, int> numbered;  // (destination, into itself) -> names given
    for (auto& source : actions) {
        if (!ordinary(source)) continue;
        for (auto& link : source.links) {
            if (link.action.empty()) continue;  // an ending transition goes nowhere
            const auto dest = ordinaryIds.find(link.action);
            if (dest == ordinaryIds.end() || !dest->second) continue;
            const bool self = link.action == source.id;
            const auto blend = std::bit_cast<std::uint32_t>(link.blend < 0 ? -1.0f : link.blend);
            auto [named, added] = names.try_emplace({link.action, blend, self});
            if (added) {
                const int k = ++numbered[{link.action, self}];
                named->second =
                    "AI_" + link.action + (self ? "_LinkSelf" : "_LinkIn") + (k > 1 ? std::to_string(k) : "");
            }
            link.enterEvent = named->second;
            link.airEnterEvent = named->second + "Air";
        }
    }
}
}
