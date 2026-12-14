#pragma once
#include <cstdint>
#include "PCH.h"

namespace AnimationInjector::PairedStartHooks {

// The calls inside the engine's paired start: Start (NativePairAlignment aligns the two actors around it), GetMark
// (each role's authored mark) and TryMoveTo (the attacker's placement goes to the pivot goal).
void Install();
// The paired request whose native start runs on this thread while alive (log lines, NativeMove).
class Attempt {
public:
    // chained: both actors left a pair together just before (a pair-to-pair transition); the alignment then
    // does not probe the attacker's path (a condition card's space check is the author's own).
    Attempt(std::uint64_t request, bool chained);
    ~Attempt();
    Attempt(const Attempt&) = delete;
    Attempt& operator=(const Attempt&) = delete;

private:
    std::uint64_t previous;
    bool previousChained;
};

}
