#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Test builds whose REL stubs cannot say where a hook was written: the hook record (src/core/HookWatch.h) does
// nothing. Put this folder ahead of src in the target's include directories.
namespace AnimationInjector::HookWatch {
inline std::string Owner(std::uintptr_t) { return {}; }
inline void Note(std::string_view, std::uintptr_t, std::size_t) {}
inline void NoteSlotAt(std::string_view, std::uintptr_t) {}
template<class Table>
void NoteSlot(std::string_view, const Table&, std::size_t) {}
inline void Check(std::string_view) {}
inline void LogPlugins() {}
}  // namespace AnimationInjector::HookWatch
