#ifdef NDEBUG
#undef NDEBUG
#endif
#include "core/YieldRule.h"
#include "runtime/SignalNames.h"
#include <cassert>
#include <iostream>

// The transitions of other mods in 1HM_Behavior as their graphs carry them, and the events taken from them (12-12).
int main() {
    using namespace AnimationInjector::YieldRule;
    using Names = std::set<std::string>;
    constexpr int kLocal = 0x800, kOff = 0x100, kNested = 0x2000;
    // Dodge - MCO: standing at once, in an attack on conditions and windows.
    const std::vector<Transition> dmcoAttack{{470, "Dodge", 0, true}, {470, "Dodge", 0x1, true}};
    assert(Select({}, dmcoAttack, {{470, "Dodge", kOff, false}}) == Names{"Dodge"});
    // TK Dodge RE: wildcards without a condition.
    assert((Select({{600, "TKDodgeLeft", kLocal | kOff}, {601, "TKDodgeBack", kLocal | kOff | kNested}}, {}, {}) ==
            Names{"TKDodgeLeft", "TKDodgeBack"}));
    // TUDM: standing once at once, once in a window.
    assert(Select({}, {{480, "RollStart", 0x2, true}},
               {{480, "RollStart", 0x1, true}, {480, "RollStart", kOff, false}}) == Names{"RollStart"});
    // Not taken: the vanilla's own, ours, Precision's recoil, one that asks for something first (Maxsu), a skill only
    // taken standing (HKS), an attack's own event, a disabled one.
    assert(Select({{460, "EndAnimatedCamera", kLocal | kOff}, {470, "AI_X_Exit", kLocal | kOff},
                      {471, "pa_AI_X", kLocal | kOff}, {472, "Collision_Recoil", kLocal | kOff},
                      {473, "Maxsu_GuardBreakStart", kLocal, true}, {474, "Off", kLocal | kOff | 0x20}},
        {{475, "MCO_EndAnimation", 0, false}}, {{476, "SkillStartA", kOff, false}})
            .empty());
    // The stagger signal, whose actions no dodge ends: the variable as a spec carries it, without case.
    using namespace AnimationInjector::Signals;
    assert(IsStagger(VariableName("Staggered")) && IsStagger("bai_staggered"));
    assert(!IsStagger("") && !IsStagger("Staggered") && !IsStagger(VariableName("Staggered2")));
    // A block ends an attack from 0.2 s after the attack key on, whichever attack of the combo plays.
    assert(!BlockEnds(5.0f, 5.0f) && !BlockEnds(5.19f, 5.0f));
    assert(BlockEnds(5.21f, 5.0f) && BlockEnds(9.0f, 5.0f) && BlockEnds(5.0f, std::nullopt));
    std::cout << "yield rule passed\n";
}
