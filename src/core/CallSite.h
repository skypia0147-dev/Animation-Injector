#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

// Verification of a rel32 call site before a hook is written over it, and where such sites are.
//
// A site is found where it is (an engine function and an offset in it), not by what it calls: another plugin that
// hooked the call first has changed what it calls, and a hook that required the engine's own function there would
// leave the game without ours. A call that leaves the game's code is that plugin's hook, and ours chains to it.
namespace AnimationInjector::CallSite {

struct Site {
    bool ok = false;             // safe to write a 5-byte call here
    std::uintptr_t address = 0;  // the call instruction
    std::uintptr_t target = 0;   // where the call goes now
    bool foreign = false;        // target is outside the game's code: another plugin already hooks this site
};

// a_function: first byte of the engine function that contains the site. Logs the reason when it refuses.
Site Verify(std::uintptr_t a_function, std::uintptr_t a_site, const char* a_label);

// A known place of a call: an engine function and the call's offset in it, per runtime (ID 0 or offset -1: not a place
// on that runtime; a list can hold places of one runtime only, where the runtimes split the code differently).
struct Place {
    std::uint64_t se = 0, ae = 0;  // Address Library IDs of the function
    std::ptrdiff_t seOffset = -1, aeOffset = -1;
};

// The calls to a_target to hook. The known places are taken when every one of them holds a whole call that goes to
// a_target or out of the game's code (another plugin's hook of it). When this runtime has no known places, or one of
// them does not fit (another build), only a_search's calls are taken: it finds calls that still go to a_target, so a
// call another plugin has already hooked is missed. Calls a_search finds that are not known places are added either
// way. Logs one line saying which way the sites were found and where they are.
std::vector<Site> Locate(std::span<const Place> a_known, std::uintptr_t a_target,
    const std::function<std::vector<std::uintptr_t>()>& a_search, const char* a_label);

// Calls to a_target inside the function that starts at a_function (its unwind range), decoded instruction by
// instruction. Empty when the function cannot be read whole.
std::vector<std::uintptr_t> CallsIn(std::uintptr_t a_function, std::uintptr_t a_target);

}  // namespace AnimationInjector::CallSite
