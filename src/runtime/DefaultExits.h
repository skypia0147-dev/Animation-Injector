#pragma once
#include "runtime/ActionSpec.h"
#include <algorithm>
#include <string>
#include <unordered_map>
#include <vector>

namespace AnimationInjector {
// A whole-body action without <Exit at> (12-16 user decision): its Exit point is the blend it leaves with before the
// clip's end, so the clip it leaves plays on to its end while the next one comes in. Until then the point was 0.05 s
// before the end and a clip played once held its last pose through the rest of the blend: a 0.3 s blend stood still
// for 0.25 s before the next action showed. The blend is the one that point starts: an on="end" transition's (its
// own, else its destination's enter, as core/GraphInjector.cpp builds it), else <Exit blend>. An unwritten blend is
// the graph's own effect, whose length the declarations do not know: such a point stays 0.05 s. A part action ends by
// its own rule (runtime/PartRunner.cpp). Returns how many points moved.
inline int ResolveDefaultExits(std::vector<ActionSpec>& specs, const std::unordered_map<std::string, int>& ids) {
    constexpr float kLeast = 0.05f;
    int moved = 0;
    for (auto& spec : specs) {
        if (spec.exitAtSet || spec.Part() || spec.loop.enabled) continue;
        if (spec.endLinkAt >= 0.0f) {
            const auto link = std::find_if(
                spec.links.begin(), spec.links.end(), [](const ActionLinkSpec& l) { return l.onEnd && !l.end; });
            float blend = -1.0f;
            if (link != spec.links.end()) {
                const auto to = ids.find(link->action);
                const ActionSpec* dst = to != ids.end() ? &specs[to->second] : nullptr;
                if (link->blend >= 0.0f)
                    blend = link->blend;
                else if (dst && dst->Part())
                    blend = spec.exitBlend;  // a part comes in while this action leaves by its exit blend
                else if (dst && dst->enterBlend >= 0.0f)
                    blend = dst->enterBlend;
                else if (dst && dst->CreatureAction())
                    blend = 0.2f;  // a creature action's unwritten enter (core/GraphInjector.cpp)
            }
            if (blend > kLeast) {
                spec.endLinkAt = blend;
                ++moved;
            }
        } else if (spec.exitTriggerBeforeEnd >= 0.0f && spec.exitBlend > kLeast) {
            spec.exitTriggerBeforeEnd = spec.exitBlend;
            ++moved;
        }
    }
    return moved;
}
}
