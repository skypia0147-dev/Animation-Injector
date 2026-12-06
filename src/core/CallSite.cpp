#include "PCH.h"
#include "core/CallSite.h"
#include "core/CallSiteShape.h"
#include "core/HookWatch.h"

namespace AnimationInjector::CallSite {

namespace {
bool InGame(std::uintptr_t a_address) {
    const auto& text = REL::Module::get().segment(REL::Segment::textx);
    return a_address >= text.address() && a_address < text.address() + text.size();
}

// Verify without logging: a_reason says why it refused, a_note why it was accepted on weaker evidence.
Site Inspect(std::uintptr_t a_function, std::uintptr_t a_site, const char*& a_reason, const char*& a_note) {
    a_reason = a_note = nullptr;
    const auto shape = Classify(a_function, a_site);
    if (shape == Shape::kNotCall) {
        a_reason = "no call instruction starts here (different game build?)";
        return {};
    }
    if (shape == Shape::kUndecodable) {
        // The decoder could not walk the function, which says nothing about the site. Keep the old check.
        if (*reinterpret_cast<const std::uint8_t*>(a_site) != 0xE8) {
            a_reason = "not a call";
            return {};
        }
        a_note = "function could not be decoded; site checked by its first byte only";
    }
    std::int32_t rel = 0;
    std::memcpy(&rel, reinterpret_cast<const void*>(a_site + 1), sizeof(rel));
    Site site;
    site.address = a_site;
    site.target = a_site + 5 + static_cast<std::intptr_t>(rel);
    site.foreign = !InGame(site.target);
    if (!site.foreign) {
        // An engine call goes to the first byte of a function. Leaf functions have no unwind entry.
        DWORD64 imageBase = 0;
        const auto* entry = ::RtlLookupFunctionEntry(site.target, &imageBase, nullptr);
        if (entry && imageBase + entry->BeginAddress != site.target) {
            a_reason = "call lands inside a function (different game build?)";
            return {};
        }
    }
    site.ok = true;
    return site;
}

std::string Where(const std::vector<Site>& a_sites) {
    const auto base = REL::Module::get().base();
    std::string text;
    for (const auto& site : a_sites)
        text += fmt::format("{}0x{:X}{}", text.empty() ? "" : " ", site.address - base,
            site.foreign ? "*" + HookWatch::Owner(site.target) : std::string());
    return text;
}
}  // namespace

Site Verify(std::uintptr_t a_function, std::uintptr_t a_site, const char* a_label) {
    const char* reason = nullptr;
    const char* note = nullptr;
    const auto site = Inspect(a_function, a_site, reason, note);
    if (reason)
        logger::error("[Hook] {} +0x{:X}: {}; not hooked", a_label, a_site - a_function, reason);
    else if (note)
        logger::warn("[Hook] {} +0x{:X}: {}", a_label, a_site - a_function, note);
    return site;
}

std::vector<Site> Locate(std::span<const Place> a_known, std::uintptr_t a_target,
    const std::function<std::vector<std::uintptr_t>()>& a_search, const char* a_label) {
    const bool ae = REL::Module::IsAE(), se = REL::Module::IsSE();
    std::vector<std::pair<std::uintptr_t, Fit>> known;
    std::vector<Site> inspected;
    const char* missing = nullptr;
    for (const auto& place : a_known) {
        const auto id = ae ? place.ae : se ? place.se : 0;
        const auto offset = ae ? place.aeOffset : se ? place.seOffset : -1;
        if (!id || offset < 0) continue;  // a place of another runtime

        const auto function = REL::Relocation<std::uintptr_t>{REL::ID(id)}.address();
        const char* reason = nullptr;
        const char* note = nullptr;
        const auto site = Inspect(function, function + offset, reason, note);
        const auto fit = Judge(site.ok, !site.foreign, site.target, a_target);
        known.emplace_back(function + offset, fit);
        inspected.push_back(site);
        if (fit == Fit::kNone) {
            missing = "they do not fit this build";
            break;
        }
    }
    if (!missing && known.empty()) missing = "none known for this runtime";
    if (missing) known.clear();
    const auto searched = a_search ? a_search() : std::vector<std::uintptr_t>{};
    std::vector<Site> sites;
    for (const auto address : Choose(known, searched)) {
        const auto found =
            std::find_if(inspected.begin(), inspected.end(), [&](const Site& s) { return s.address == address; });
        if (found != inspected.end() && !missing) {
            sites.push_back(*found);
            continue;
        }
        // A searched call goes to a_target by how it was found.
        sites.push_back({true, address, a_target, false});
    }
    const auto chained = std::count_if(sites.begin(), sites.end(), [](const Site& s) { return s.foreign; });
    if (missing)
        logger::info("[Hook] {}: known places: {}; {} found by what they call (a call another plugin hooked first "
                     "is not among them) at {}",
            a_label, missing, sites.size(), Where(sites));
    else
        logger::info("[Hook] {}: {} at known places{} at {} (*name = that plugin's hook, ours goes in front of it)",
            a_label, sites.size(), chained ? fmt::format(", {} hooked by another plugin first", chained) : "",
            Where(sites));
    return sites;
}

std::vector<std::uintptr_t> CallsIn(std::uintptr_t a_function, std::uintptr_t a_target) {
    DWORD64 imageBase = 0;
    const auto* entry = ::RtlLookupFunctionEntry(a_function, &imageBase, nullptr);
    if (!entry || imageBase + entry->BeginAddress != a_function) return {};
    const auto end = imageBase + entry->EndAddress;
    if (!InGame(a_function) || !InGame(end - 1) || end <= a_function || end - a_function > 0x10000) return {};
    std::vector<std::uintptr_t> sites;
    // Decode instruction boundaries within the PE unwind range. Embedded E8
    // bytes in operands must never be mistaken for native call sites.
    for (auto at = a_function; at < end;) {
        hde64s ins{};
        const auto length = hde64_disasm(reinterpret_cast<const void*>(at), &ins);
        if (!length || (ins.flags & F_ERROR) || at + length > end) return {};
        if (length == 5 && ins.opcode == 0xE8 && at + length + static_cast<std::int32_t>(ins.imm.imm32) == a_target)
            sites.push_back(at);
        at += length;
    }
    return sites;
}

}  // namespace AnimationInjector::CallSite
