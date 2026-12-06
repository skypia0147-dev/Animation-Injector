#pragma once
#include <hde64.h>
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

// What sits at a fixed offset inside an engine function, judged by decoding whole instructions from the
// function's first byte. A lone 0xE8 byte proves nothing: on a build where the function moved, that byte can be
// part of another instruction's operand, and writing a call over it corrupts the function.
namespace AnimationInjector::CallSite {

enum class Shape {
    kCall,         // an instruction starts at the site and it is a 5-byte rel32 call
    kNotCall,      // the site is inside another instruction, or the instruction there is something else
    kUndecodable,  // the decoder gave up before or at the site: no evidence either way
};

inline Shape Classify(std::uintptr_t a_function, std::uintptr_t a_site) {
    if (a_site < a_function || a_site - a_function > 0x10000) return Shape::kNotCall;
    auto at = a_function;
    while (at < a_site) {
        hde64s ins{};
        const auto size = hde64_disasm(reinterpret_cast<const void*>(at), &ins);
        if (!size || (ins.flags & F_ERROR)) return Shape::kUndecodable;
        at += size;
    }
    if (at != a_site) return Shape::kNotCall;
    hde64s ins{};
    const auto size = hde64_disasm(reinterpret_cast<const void*>(at), &ins);
    if (!size || (ins.flags & F_ERROR)) return Shape::kUndecodable;
    return size == 5 && ins.opcode == 0xE8 ? Shape::kCall : Shape::kNotCall;
}

// What a known place holds, for a call that should go to a_expected.
enum class Fit {
    kEngine,   // a whole call to a_expected
    kForeign,  // a whole call out of the game's code: another plugin hooked this call first
    kNone,     // not this call: no whole call here, or one to another engine function (another build)
};
inline Fit Judge(bool a_wholeCall, bool a_inGame, std::uintptr_t a_target, std::uintptr_t a_expected) {
    if (!a_wholeCall) return Fit::kNone;
    if (!a_inGame) return Fit::kForeign;
    return a_target == a_expected ? Fit::kEngine : Fit::kNone;
}

// The sites to hook: the known places when there are some and every one fits, then the searched calls that are not
// among them. a_known holds (address, fit) in the order of the known places.
inline std::vector<std::uintptr_t> Choose(
    const std::vector<std::pair<std::uintptr_t, Fit>>& a_known, const std::vector<std::uintptr_t>& a_searched) {
    std::vector<std::uintptr_t> sites;
    const bool fits = !a_known.empty() && std::none_of(a_known.begin(), a_known.end(),
                                              [](const auto& k) { return k.second == Fit::kNone; });
    if (fits)
        for (const auto& k : a_known) sites.push_back(k.first);
    for (const auto address : a_searched)
        if (std::find(sites.begin(), sites.end(), address) == sites.end()) sites.push_back(address);
    return sites;
}

}  // namespace AnimationInjector::CallSite
