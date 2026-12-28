// api/AnimationInjectorAPI.h as another plugin includes it: before and after <Windows.h>, beside a complete RE::Actor.
#ifdef AI_WINDOWS_FIRST
#include <Windows.h>
#endif
#include "../api/AnimationInjectorAPI.h"
#ifndef AI_WINDOWS_FIRST
#include <Windows.h>
#endif
#include <cstddef>
#include <cstdio>

namespace Api = AnimationInjectorAPI;
// The layout other plugins are built with: a change here breaks them.
static_assert(sizeof(Api::Result) == 64);
static_assert(offsetof(Api::Result, npc) == 4 && offsetof(Api::Result, id) == 8 && offsetof(Api::Result, event) == 16);
static_assert(offsetof(Api::Result, action) == 24 && offsetof(Api::Result, from) == 32);
static_assert(offsetof(Api::Result, outcome) == 40 && offsetof(Api::Result, reason) == 44);
static_assert(offsetof(Api::Result, source) == 48 && offsetof(Api::Result, waited) == 52);
static_assert(offsetof(Api::Result, vanilla) == 56);

int main() {
    // No runtime in this process: no interface.
    if (Api::Request()) return 1;
    std::puts("API header passed");
    return 0;
}
