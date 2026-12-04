#include "PCH.h"
#include "core/StringPoolWatch.h"
#include "runtime/ActionRegistry.h"
#include <algorithm>
#include <chrono>
#include <mutex>
#include <unordered_set>

namespace AnimationInjector::StringPoolWatch {
namespace {
using Entry = RE::BSStringPool::Entry;
// 1.6.1170 69201 takes locks[hash & 0x1F] (of the table's 32) for a bucket.
constexpr std::uint32_t kLockMask = 0x1F;
constexpr int kMaxDepth = 1 << 16;
constexpr std::size_t kText = 96;

struct Damage {
    int depth = 0;              // links followed before the bad one (0 = the bucket's head)
    std::uintptr_t holder = 0;  // the entry holding the bad link (0 = the bucket's head)
    std::uintptr_t value = 0;   // the bad link
    std::uintptr_t guess = 0;   // the link rounded up to 8 bytes: the entry it most likely was
    char holderText[kText]{};
    char guessText[kText]{};
    bool fault = false;  // reading the chain faulted
};

bool Plausible(std::uintptr_t p) { return p >= 0x10000 && p < 0x0000'8000'0000'0000ull && (p & 7) == 0; }

// SEH only: no object with a destructor in these.
void CopyText(std::uintptr_t a_entry, char* a_out) {
    __try {
        const auto* e = reinterpret_cast<const Entry*>(a_entry);
        if (e->_flags & Entry::kWide) {
            strcpy_s(a_out, kText, "(wide)");
            return;
        }
        const auto* text = reinterpret_cast<const char*>(e + 1);
        std::size_t i = 0;
        for (; i + 1 < kText && text[i]; ++i) a_out[i] = text[i];
        a_out[i] = 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        strcpy_s(a_out, kText, "(unreadable)");
    }
}
// True when the chain from `a_head` has a link that is no entry address. `a_visited` counts the entries read.
bool Walk(Entry* a_head, Damage& a_damage, std::size_t& a_visited) {
    __try {
        auto at = reinterpret_cast<std::uintptr_t>(a_head);
        std::uintptr_t holder = 0;
        for (int depth = 0; at && depth < kMaxDepth; ++depth) {
            if (!Plausible(at)) {
                a_damage.depth = depth;
                a_damage.holder = holder;
                a_damage.value = at;
                return true;
            }
            ++a_visited;
            holder = at;
            at = reinterpret_cast<std::uintptr_t>(reinterpret_cast<const Entry*>(at)->_left);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        a_damage.fault = true;
        return true;
    }
}
// Whether `a_entry` is in the chain from `a_head`.
bool Contains(Entry* a_head, std::uintptr_t a_entry) {
    __try {
        auto at = reinterpret_cast<std::uintptr_t>(a_head);
        for (int depth = 0; at && depth < kMaxDepth && Plausible(at); ++depth) {
            if (at == a_entry) return true;
            at = reinterpret_cast<std::uintptr_t>(reinterpret_cast<const Entry*>(at)->_left);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

struct State {
    bool prepared = false;
    bool enabled = false;
    std::vector<std::uint16_t> buckets;  // ordered by lock, then bucket
    std::size_t names = 0;
    std::unordered_set<std::uint16_t> reported;
    std::uint64_t walks = 0;
};
std::mutex g_mutex;
State g;

std::vector<std::string_view> OurNames() {
    std::vector<std::string_view> names;
    for (const auto* list : {&Actions::AllEventNames(), &Actions::RegistryEventNames()})
        for (const auto& n : *list)
            if (!n.empty()) names.emplace_back(n);
    return names;
}

void Prepare() {
    g.prepared = true;
    if (!REL::Module::IsAE()) {
        logger::info("[StringPool] watch off: the pool's buckets are confirmed on 1.6.1170 only");
        return;
    }
    auto* table = RE::BucketTable::GetSingleton();
    const auto names = OurNames();
    if (!table || names.empty()) return;
    // The hash is confirmed on the pool itself: one of our names must be in the bucket it computes.
    const RE::BSFixedString probe{std::string(names.front()).c_str()};
    const auto entry = reinterpret_cast<std::uintptr_t>(probe.c_str()) - sizeof(Entry);
    const auto bucket = Hash(names.front());
    bool found;
    {
        RE::BSSpinLockGuard guard(table->locks[bucket & kLockMask]);
        found = Contains(table->buckets[bucket], entry);
    }
    if (!found) {
        logger::warn("[StringPool] watch off: '{}' is not in bucket {:04X}", names.front(), bucket);
        return;
    }
    std::unordered_set<std::uint16_t> set;
    for (const auto n : names) set.insert(Hash(n));
    g.buckets.assign(set.begin(), set.end());
    std::sort(g.buckets.begin(), g.buckets.end(),
        [](std::uint16_t a, std::uint16_t b) { return std::pair(a & kLockMask, a) < std::pair(b & kLockMask, b); });
    g.names = names.size();
    g.enabled = true;
}

void Report(std::uint16_t a_bucket, const Damage& a_damage, const char* a_where) {
    std::string ours;
    std::size_t count = 0;
    for (const auto n : OurNames())
        if (Hash(n) == a_bucket && ++count <= 4) ours += (ours.empty() ? "'" : ", '") + std::string(n) + "'";
    if (a_damage.fault) {
        logger::error("[StringPool] bucket {:04X} unreadable while loading '{}' (our names: {}{})", a_bucket, a_where,
            ours, count > 4 ? fmt::format(" and {} more", count - 4) : "");
        return;
    }
    logger::error(
        "[StringPool] damaged link in bucket {:04X} while loading '{}': entry {:X} '{}' (link {}) points to {:X}; "
        "the entry at {:X} is '{}' (our names in the bucket: {}{}). The engine crashes on the next name looked up "
        "past it.",
        a_bucket, a_where, a_damage.holder, a_damage.holder ? a_damage.holderText : "(bucket head)", a_damage.depth,
        a_damage.value, a_damage.guess, a_damage.guess ? a_damage.guessText : "(no entry address)", ours,
        count > 4 ? fmt::format(" and {} more", count - 4) : "");
}
}

void Check(const char* a_where) {
    std::unique_lock lock(g_mutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    if (!g.prepared) Prepare();
    if (!g.enabled) return;
    auto* table = RE::BucketTable::GetSingleton();
    if (!table) return;
    const auto start = std::chrono::steady_clock::now();
    std::vector<std::pair<std::uint16_t, Damage>> found;
    std::size_t visited = 0;
    for (std::size_t i = 0; i < g.buckets.size();) {
        const auto group = g.buckets[i] & kLockMask;
        RE::BSSpinLockGuard guard(table->locks[group]);
        for (; i < g.buckets.size() && (g.buckets[i] & kLockMask) == group; ++i) {
            const auto b = g.buckets[i];
            Damage d;
            if (!g.reported.contains(b) && Walk(table->buckets[b], d, visited)) found.emplace_back(b, d);
        }
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const char* where = a_where ? a_where : "(none)";
    // Texts are read outside the locks: the entries may go meanwhile, which only makes them unreadable.
    for (auto& [bucket, damage] : found) {
        if (damage.holder) CopyText(damage.holder, damage.holderText);
        damage.guess = (damage.value + 7) & ~std::uintptr_t{7};
        if (Plausible(damage.guess))
            CopyText(damage.guess, damage.guessText);
        else
            damage.guess = 0;
        g.reported.insert(bucket);
        Report(bucket, damage, where);
    }
    if (++g.walks == 1)
        logger::info("[StringPool] watching {} buckets of {} names: first walk {} entries in {:.2f} ms ('{}')",
            g.buckets.size(), g.names, visited, ms, where);
    else
        logger::debug("[StringPool] walk #{} {:.2f} ms ({} entries, '{}')", g.walks, ms, visited, where);
}
}
