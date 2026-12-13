#pragma once
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

// Which events of another mod end an action of ours (1.1.9, core/ActionYield.h), without engine headers.
namespace AnimationInjector::YieldRule {
// The vanilla 1hm_behavior has 461 events. Nemesis, Pandora and prebuilt graphs append theirs, so a later id is a
// mod's. Both ends are checked first: a graph numbered another way gives nothing.
inline constexpr int kVanillaEvents = 461;
inline constexpr std::string_view kFirstEvent = "recoilStop";
inline constexpr std::string_view kLastEvent = "EndAnimatedCamera";

struct Transition {
    int event = -1;
    std::string name;
    int flags = 0;
    bool condition = false;
};
// Taken whenever it is asked: no condition in the way, no event window.
inline bool Free(const Transition& t) {
    constexpr int kIntervals = 0x1 | 0x2, kDisabled = 0x20, kDisableCondition = 0x100;
    if (t.flags & (kIntervals | kDisabled)) return false;
    return !t.condition || (t.flags & kDisableCondition);
}
// A mod's event the vanilla attack gives way to (a wildcard of 1HM_Behavior, or a transition of its AttackState, whose
// own conditions and windows are the mod's cancel timing and are not read) and that the standing actor takes whenever
// asked, so it plays once the attack has left. Precision's recoil off a wall is a hit's answer, not a request.
inline std::set<std::string> Select(const std::vector<Transition>& wildcards, const std::vector<Transition>& attack,
    const std::vector<Transition>& ready) {
    std::set<std::string> chosen;
    const auto candidate = [](const Transition& t) {
        return t.event >= kVanillaEvents && !t.name.empty() && t.name != "Collision_Recoil" &&
               !t.name.starts_with("AI_") && !t.name.starts_with("pa_AI_");
    };
    for (const auto& t : wildcards)
        if (candidate(t) && Free(t)) chosen.insert(t.name);
    for (const auto& t : attack) {
        if (!candidate(t)) continue;
        for (const auto& r : ready)
            if (r.event == t.event && Free(r)) chosen.insert(t.name);
    }
    return chosen;
}
// The player's block during an attack ([Input] bBlockCancel): at any time of it, but for a block pressed with the attack
// key or right after it, which is a try at both keys together (2026-12-13 user decision). The time counts from the key,
// not from the attack's start: a combo's next attack plays long after the press that asked for it.
inline constexpr float kBlockAfterAttackKey = 0.2f;
inline bool BlockEnds(float now, std::optional<float> attackPressedAt) {
    return !attackPressedAt || now - *attackPressedAt >= kBlockAfterAttackKey;
}
}
