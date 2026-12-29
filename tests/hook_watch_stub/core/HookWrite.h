#pragma once
#include <cstddef>

// Test builds whose REL stubs hold no game memory: the stub's own write_vfunc gives the original.
namespace AnimationInjector::HookWrite {
template<class Table, class Thunk, class Original>
void Slot(Table& a_table, std::size_t a_index, Thunk a_thunk, Original& a_original) {
    a_original = a_table.write_vfunc(a_index, a_thunk);
}
}  // namespace AnimationInjector::HookWrite
