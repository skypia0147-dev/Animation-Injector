#pragma once
#include <cstdint>
#include <cstring>
#include <type_traits>

// The one way a hook is written: what was there goes into a_original first, the game's code or table second.
//
// "original = trampoline.write_call(...)" does it the other way round: the call goes to our thunk before the
// assignment is made, and another thread that takes it in between calls a null original. The hooks of kDataLoaded are
// written while the game's jobs already run graphs (the main menu's Autoplay ones), and that is a crash at startup
// (12-29, crash log: SheathSync's pose copy, RIP 0). tests/HookWrites.cmake refuses the other way in src.
namespace AnimationInjector::HookWrite {

template<class Original>
void Keep(Original& a_original, std::uintptr_t a_previous) {
    if constexpr (std::is_pointer_v<Original>)
        a_original = reinterpret_cast<Original>(a_previous);
    else
        a_original = a_previous;
}

// The entry a_index of a vtable (a REL::Relocation over it).
template<class Table, class Thunk, class Original>
void Slot(Table& a_table, std::size_t a_index, Thunk a_thunk, Original& a_original) {
    const auto at = a_table.address() + a_index * sizeof(std::uintptr_t);
    Keep(a_original, *reinterpret_cast<const std::uintptr_t*>(at));
    a_table.write_vfunc(a_index, a_thunk);
}

// The 5-byte call (E8 rel32) at a_site, checked by the caller (core/CallSite.h).
template<class Thunk, class Original>
void Call(std::uintptr_t a_site, Thunk a_thunk, Original& a_original) {
    std::int32_t rel = 0;
    std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), sizeof(rel));
    Keep(a_original, a_site + 5 + static_cast<std::intptr_t>(rel));
    SKSE::GetTrampoline().write_call<5>(a_site, a_thunk);
}

}  // namespace AnimationInjector::HookWrite
