#include "PCH.h"
#include "runtime/SprintHit.h"

#include "core/CallSite.h"
#include "runtime/ActionRegistry.h"

namespace AnimationInjector::SprintHit {
namespace {
using Populate = void (*)(RE::HitData*, RE::Actor*, RE::Actor*, RE::InventoryEntryData*, bool);

// More calls than this would be a different engine (1.6.1170 has a handful); the rest are left as they are.
constexpr std::size_t kMaxSites = 16;
std::array<std::uintptr_t, kMaxSites> g_original{};
std::array<std::uintptr_t, kMaxSites> g_site{};

void Run(std::size_t index, RE::HitData* hit, RE::Actor* aggressor, RE::Actor* target, RE::InventoryEntryData* weapon,
    bool leftHand) {
    auto* state = aggressor ? aggressor->AsActorState() : nullptr;
    const bool lend = state && !state->IsSprinting() && Actions::StartedSprintingFor(aggressor);
    if (lend) state->actorState1.sprinting = 1;
    reinterpret_cast<Populate>(g_original[index])(hit, aggressor, target, weapon, leftHand);
    if (!lend) return;
    state->actorState1.sprinting = 0;
    logger::debug("[SprintHit] {:08X} -> {:08X}: counted as sprinting for the hit (+0x{:X}): damage {:.2f}{}",
        aggressor->GetFormID(), target ? target->GetFormID() : 0, g_site[index] - REL::Module::get().base(),
        hit ? hit->totalDamage : 0.0f, hit && hit->flags.all(RE::HitData::Flag::kCritical) ? ", critical" : "");
}

template<std::size_t I>
void Thunk(RE::HitData* hit, RE::Actor* aggressor, RE::Actor* target, RE::InventoryEntryData* weapon, bool leftHand) {
    Run(I, hit, aggressor, target, weapon, leftHand);
}

template<std::size_t... I>
constexpr std::array<Populate, kMaxSites> MakeThunks(std::index_sequence<I...>) {
    return {&Thunk<I>...};
}
constexpr auto kThunks = MakeThunks(std::make_index_sequence<kMaxSites>{});
}  // namespace

void Install() {
    const auto populate = REL::Relocation<std::uintptr_t>{RELOCATION_ID(42832, 44001)}.address();
    const auto& text = REL::Module::get().segment(REL::Segment::textx);
    const auto begin = text.address();
    const auto end = begin + text.size();
    logger::info("[SprintHit] looking for calls to HitData::Populate in {:.1f} MB of the game's code",
        static_cast<double>(text.size()) / (1024.0 * 1024.0));
    std::vector<std::uintptr_t> sites;
    for (auto at = begin; at + 5 <= end; ++at) {
        if (*reinterpret_cast<const std::uint8_t*>(at) != 0xE8) continue;
        std::int32_t rel = 0;
        std::memcpy(&rel, reinterpret_cast<const void*>(at + 1), sizeof(rel));
        if (at + 5 + static_cast<std::intptr_t>(rel) == populate) sites.push_back(at);
    }
    std::size_t written = 0;
    for (const auto site : sites) {
        DWORD64 imageBase = 0;
        const auto* entry = ::RtlLookupFunctionEntry(site, &imageBase, nullptr);
        if (!entry) {
            logger::warn("[SprintHit] +0x{:X}: not inside a known function; not hooked", site - imageBase);
            continue;
        }
        const auto function = imageBase + entry->BeginAddress;
        if (!CallSite::Verify(function, site, "HitData::Populate caller").ok) continue;
        if (written == kMaxSites) {
            logger::warn("[SprintHit] more than {} calls; +0x{:X} not hooked", kMaxSites, site - imageBase);
            continue;
        }
        g_site[written] = site;
        g_original[written] = SKSE::GetTrampoline().write_call<5>(site, kThunks[written]);
        logger::info(
            "[SprintHit] hooked the call at +0x{:X} (function +0x{:X})", site - imageBase, function - imageBase);
        ++written;
    }
    logger::info("[SprintHit] HitData::Populate: {} calls found, written={}", sites.size(), written);
}

}  // namespace AnimationInjector::SprintHit
