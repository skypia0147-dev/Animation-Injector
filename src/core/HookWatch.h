#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Who else hooks where we do, written to the log so a report from another load order says it without a test build.
//
// Every hook notes the bytes it wrote (a call site's call, a vtable slot, an entry jump). At the first game load,
// once every plugin has installed its hooks, Check compares them: a place another plugin rewrote after ours now goes
// to that plugin first, and ours runs only if it passes the call on. Owner names the plugin behind a jump.
namespace AnimationInjector::HookWatch {

// The module whose code runs at a_address, after the jumps a hook leaves in front of it (rel32 jmp, jmp [rip+disp],
// mov rax, imm64 / jmp rax): "SkyrimSE.exe", a plugin's file name, or "code outside any module".
std::string Owner(std::uintptr_t a_address);

// Remember the a_size bytes a hook just wrote at a_address (5 or 6 for a call, 5 for an entry jump).
void Note(std::string_view a_label, std::uintptr_t a_address, std::size_t a_size);
// The same for a vtable slot: the pointer at a_slot, just written by write_vfunc.
void NoteSlotAt(std::string_view a_label, std::uintptr_t a_slot);
// a_table's entry a_index (a REL::Relocation over the vtable). A template so the test builds, whose REL stubs have
// no address(), take tests/hook_watch_stub/core/HookWatch.h instead and never instantiate it.
template<class Table>
void NoteSlot(std::string_view a_label, const Table& a_table, std::size_t a_index) {
    NoteSlotAt(a_label, a_table.address() + a_index * sizeof(std::uintptr_t));
}

// Compare each noted place with what was written there; log every place rewritten since, and one summary line.
// Once per launch: later calls do nothing.
void Check(std::string_view a_when);

// The SKSE plugins in the process (modules loaded from an SKSE\Plugins folder) with their versions, one line.
void LogPlugins();

}  // namespace AnimationInjector::HookWatch
