// The engine's string pool bucket of a name (core/StringPoolWatch.h), against buckets read from the game:
// 2026-12 crash logs (69201 walked bucket 0xE54C for the first name) and the 1.6.1170 hash table in memory.
#include "core/StringPoolWatch.h"
#include <iostream>
#include <stdexcept>

int main() {
    using AnimationInjector::StringPoolWatch::Hash;
    const auto expect = [](bool ok, const char* what) {
        if (!ok) throw std::runtime_error(what);
    };
    expect(Hash("AI_MyAnimationSet_Unarmed_P_BlockHit_6_Link0_Candidate28") == 0xE54C, "crash log bucket");
    expect(Hash("AI_MyAnimationSet_Unarmed_P_BlockHit_6_Link0_Candidate27Air") == 0x2A6E, "table read from 1.6.1170");
    expect(Hash("ai_myanimationset_unarmed_p_blockhit_6_link0_candidate28") == 0xE54C, "a-z upper-cased");
    expect(Hash("") == 0, "empty");
    std::cout << "String pool bucket hash passed\n";
}
