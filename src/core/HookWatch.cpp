#include "PCH.h"
#include "core/HookWatch.h"

#include <TlHelp32.h>
#include <mutex>

#pragma comment(lib, "version.lib")  // GetFileVersionInfoW for plugins without an SKSEPlugin_Version export

namespace AnimationInjector::HookWatch {

namespace {
struct Place {
    std::string label;
    std::uintptr_t address = 0;
    std::size_t size = 0;  // bytes noted at address
    bool slot = false;     // a vtable entry (a pointer), not code
    std::array<std::uint8_t, 8> bytes{};
};
std::mutex mutex;
std::vector<Place> places;
bool checked = false;

bool Readable(std::uintptr_t a_address, std::size_t a_size) {
    MEMORY_BASIC_INFORMATION info{};
    if (!::VirtualQuery(reinterpret_cast<const void*>(a_address), &info, sizeof(info))) return false;
    if (info.State != MEM_COMMIT || (info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return a_address + a_size <= reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
}

// Through the jumps a hook leaves in front of its function (an SKSE trampoline entry is jmp [rip+0] and the address).
std::uintptr_t Follow(std::uintptr_t a_at) {
    for (int hop = 0; hop < 6 && Readable(a_at, 12); ++hop) {
        const auto* code = reinterpret_cast<const std::uint8_t*>(a_at);
        if (code[0] == 0xE9) {
            std::int32_t rel = 0;
            std::memcpy(&rel, code + 1, sizeof(rel));
            a_at = a_at + 5 + rel;
        } else if (code[0] == 0xFF && code[1] == 0x25) {
            std::int32_t disp = 0;
            std::memcpy(&disp, code + 2, sizeof(disp));
            const auto cell = a_at + 6 + disp;
            if (!Readable(cell, sizeof(std::uintptr_t))) break;
            std::memcpy(&a_at, reinterpret_cast<const void*>(cell), sizeof(a_at));
        } else if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xE0) {
            std::memcpy(&a_at, code + 2, sizeof(a_at));
        } else {
            break;
        }
    }
    return a_at;
}

HMODULE ModuleAt(std::uintptr_t a_address) {
    HMODULE module = nullptr;
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(a_address), &module))
        return nullptr;
    return module;
}

std::string FileName(HMODULE a_module) {
    wchar_t path[MAX_PATH];
    const auto length = ::GetModuleFileNameW(a_module, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return "?";
    const auto name = std::filesystem::path(std::wstring_view(path, length)).filename().u8string();
    return std::string(name.begin(), name.end());
}

HMODULE Self() {
    static const HMODULE self = ModuleAt(reinterpret_cast<std::uintptr_t>(&Follow));
    return self;
}

// Where the bytes at a noted place lead now.
std::uintptr_t TargetOf(const Place& a_place) {
    std::uintptr_t target = 0;
    const auto* code = reinterpret_cast<const std::uint8_t*>(a_place.address);
    if (a_place.slot) {
        std::memcpy(&target, code, sizeof(target));
    } else if (code[0] == 0xE8 || code[0] == 0xE9) {
        std::int32_t rel = 0;
        std::memcpy(&rel, code + 1, sizeof(rel));
        target = a_place.address + 5 + rel;
    } else if (code[0] == 0xFF && (code[1] == 0x15 || code[1] == 0x25)) {
        std::int32_t disp = 0;
        std::memcpy(&disp, code + 2, sizeof(disp));
        const auto cell = a_place.address + 6 + disp;
        if (Readable(cell, sizeof(target))) std::memcpy(&target, reinterpret_cast<const void*>(cell), sizeof(target));
    }
    return target ? Follow(target) : 0;
}

std::string VersionOf(HMODULE a_module, const std::wstring& a_path) {
    // SKSE's own record of the plugin (every AE-style plugin exports it).
    if (const auto* data =
            reinterpret_cast<const SKSE::PluginVersionData*>(::GetProcAddress(a_module, "SKSEPlugin_Version"));
        data && Readable(reinterpret_cast<std::uintptr_t>(data), sizeof(SKSE::PluginVersionData)))
        return data->GetPluginVersion().string(".");
    DWORD handle = 0;
    const auto size = ::GetFileVersionInfoSizeW(a_path.c_str(), &handle);
    if (!size) return "?";
    std::vector<std::byte> block(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!::GetFileVersionInfoW(a_path.c_str(), 0, size, block.data()) ||
        !::VerQueryValueW(block.data(), L"\\", reinterpret_cast<void**>(&info), &length) || !info)
        return "?";
    return fmt::format("{}.{}.{}.{}", HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
        HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS));
}
}  // namespace

std::string Owner(std::uintptr_t a_address) {
    const auto module = ModuleAt(Follow(a_address));
    return module ? FileName(module) : "code outside any module";
}

void Note(std::string_view a_label, std::uintptr_t a_address, std::size_t a_size) {
    if (!a_address || !a_size || a_size > 8) return;
    Place place{std::string(a_label), a_address, a_size, false};
    std::memcpy(place.bytes.data(), reinterpret_cast<const void*>(a_address), a_size);
    std::lock_guard lock(mutex);
    places.push_back(std::move(place));
}

void NoteSlotAt(std::string_view a_label, std::uintptr_t a_slot) {
    if (!a_slot) return;
    Place place{std::string(a_label), a_slot, sizeof(std::uintptr_t), true};
    std::memcpy(place.bytes.data(), reinterpret_cast<const void*>(a_slot), place.size);
    std::lock_guard lock(mutex);
    places.push_back(std::move(place));
}

void Check(std::string_view a_when) {
    std::lock_guard lock(mutex);
    if (checked) return;
    checked = true;
    const auto base = REL::Module::get().base();
    std::size_t ours = 0, layered = 0, others = 0;
    for (const auto& place : places) {
        if (std::memcmp(place.bytes.data(), reinterpret_cast<const void*>(place.address), place.size) == 0) {
            ++ours;
            continue;
        }
        const auto target = TargetOf(place);
        const auto module = target ? ModuleAt(target) : nullptr;
        if (module && module == Self()) {
            ++layered;  // another hook of ours on the same place, written later: it calls this one
            continue;
        }
        ++others;
        logger::info("[HookWatch] {} at 0x{:X}{}: rewritten after ours, now goes to {} first (ours runs only if it "
                     "passes the call on)",
            place.label, place.address - base, place.slot ? " (vtable slot)" : "",
            module ? FileName(module) : "code outside any module");
    }
    logger::info("[HookWatch] {}: {} hook places checked, {} as we wrote them, {} under a later hook of ours, {} "
                 "rewritten by another plugin",
        a_when, places.size(), ours, layered, others);
}

void LogPlugins() {
    const HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        logger::info("[Plugins] the module list could not be read");
        return;
    }
    std::vector<std::string> entries;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (auto ok = ::Module32FirstW(snapshot, &entry); ok; ok = ::Module32NextW(snapshot, &entry)) {
        std::wstring path = entry.szExePath;
        std::wstring lower = path;
        std::transform(lower.begin(), lower.end(), lower.begin(), ::towlower);
        if (lower.find(L"\\skse\\plugins\\") == std::wstring::npos) continue;
        const auto stem = std::filesystem::path(path).stem().u8string();
        entries.push_back(fmt::format("{} {}", std::string(stem.begin(), stem.end()), VersionOf(entry.hModule, path)));
    }
    ::CloseHandle(snapshot);
    std::sort(entries.begin(), entries.end(), [](const std::string& a, const std::string& b) {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
            [](unsigned char x, unsigned char y) { return std::tolower(x) < std::tolower(y); });
    });
    std::string list;
    for (const auto& text : entries) list += (list.empty() ? "" : ", ") + text;
    logger::info("[Plugins] {} SKSE plugins: {}", entries.size(), list);
}

}  // namespace AnimationInjector::HookWatch
