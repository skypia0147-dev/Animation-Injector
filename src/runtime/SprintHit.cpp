#include "PCH.h"
#include "runtime/SprintHit.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"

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

// The calls to HitData::Populate where they are, so a call another plugin hooked first stays in (ours calls theirs):
// SE 1.5.97 (Steamless image) and AE 1.6.1170 (the running game). The runtimes split the callers differently.
constexpr CallSite::Place kCalls[]{
    {37606, 0, 0xB6, -1},
    {37673, 0, 0x1B7, -1},
    {37674, 0, 0xEB, -1},
    {42830, 0, 0x83, -1},
    {0, 38559, -1, 0xB6},
    {0, 43999, -1, 0x83},
    {0, 44007, -1, 0x11D},
    {0, 38627, -1, 0x1C6},
    {0, 38628, -1, 0x110},
};

// Every call to Populate in the game's code that still goes to it.
std::vector<std::uintptr_t> Search(std::uintptr_t a_populate) {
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
        if (at + 5 + static_cast<std::intptr_t>(rel) != a_populate) continue;
        DWORD64 imageBase = 0;
        const auto* entry = ::RtlLookupFunctionEntry(at, &imageBase, nullptr);
        if (!entry) {
            logger::warn("[SprintHit] +0x{:X}: not inside a known function; not hooked", at - imageBase);
            continue;
        }
        if (CallSite::Verify(imageBase + entry->BeginAddress, at, "HitData::Populate caller").ok) sites.push_back(at);
    }
    return sites;
}
}  // namespace

void Install() {
    const auto populate = REL::Relocation<std::uintptr_t>{RELOCATION_ID(42832, 44001)}.address();
    const auto sites = CallSite::Locate(kCalls, populate, [&] { return Search(populate); }, "SprintHit Populate");
    std::size_t written = 0;
    for (const auto& site : sites) {
        if (written == kMaxSites) {
            logger::warn("[SprintHit] more than {} calls; +0x{:X} not hooked", kMaxSites,
                site.address - REL::Module::get().base());
            continue;
        }
        g_site[written] = site.address;
        HookWrite::Call(site.address, kThunks[written], g_original[written]);
        HookWatch::Note("SprintHit Populate call", site.address, 5);
        ++written;
    }
    logger::info("[SprintHit] HitData::Populate: {} calls found, written={}", sites.size(), written);
}

}  // namespace AnimationInjector::SprintHit
