#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What became of an event sent to an NPC (api/AnimationInjectorAPI.h, 1.2.4). A receipt travels with the event: the
// queued start and the transition window that took it hold it. It says "started" once, or, when its last holder is
// gone, "dropped" with the most telling reason noted on the way, so no path can leave an event undecided or decide it
// twice. Without a listener there are no receipts: every function takes a null one. No engine types (unit tests).
namespace AnimationInjector::Receipts {
// The values of api/AnimationInjectorAPI.h (checked in api/PluginAPI.cpp).
enum class Outcome : std::uint32_t { kStarted = 1, kBuffered = 2, kDropped = 3 };
enum class Reason : std::uint32_t {
    kNone = 0,
    kTooEarly = 1,
    kWindowClosed = 2,
    kConditions = 3,
    kCooldown = 4,
    kReplaced = 5,
    kInterrupted = 6,
    kRefused = 7,
    kReset = 8,
};
enum class Source : std::uint32_t { kSend = 1, kEvent = 2, kSelf = 3 };

struct Record {
    std::uint32_t npc = 0;
    std::uint64_t id = 0;
    std::string event;
    int action = -1, from = -1;
    Outcome outcome = Outcome::kDropped;
    Reason reason = Reason::kNone;
    Source source = Source::kEvent;
    float waited = 0.0f;
    bool vanilla = false;
};

class Receipt;
using Slip = std::shared_ptr<Receipt>;

namespace detail {
struct Ledger {
    std::mutex mutex;  // a leaf: nothing is called and no receipt ends while it is held
    std::vector<Record> out;
    double clock = 0.0;  // game seconds
    int resetting = 0;
    std::atomic<std::uint64_t> nextId{1};
    std::atomic_bool listening{false};
};
// Never destroyed: a receipt kept in a static of another file may end after this one would.
inline Ledger& Get() {
    static auto* ledger = new Ledger;
    return *ledger;
}
// Several starts and windows may take one event: the reason told is of the one that came closest to starting.
inline int Rank(Reason reason) {
    switch (reason) {
    case Reason::kReset: return 7;
    case Reason::kRefused: return 6;
    case Reason::kReplaced: return 5;
    case Reason::kCooldown: return 4;
    case Reason::kConditions: return 3;
    case Reason::kWindowClosed: return 2;
    case Reason::kTooEarly: return 1;
    default: return 0;  // its holder ended without a word: interrupted
    }
}
}

class Receipt {
public:
    Receipt(std::uint32_t npc, std::uint64_t id, std::string_view event, Source source, double sentAt)
        : _npc(npc), _id(id), _event(event), _source(source), _sentAt(sentAt) {}
    Receipt(const Receipt&) = delete;
    Receipt& operator=(const Receipt&) = delete;
    ~Receipt() {
        auto& ledger = detail::Get();
        std::lock_guard lock(ledger.mutex);
        // Nothing listened to it, or the NPC's own choice that came to nothing: there is nothing to tell.
        if (_final || !_offered || _source == Source::kSelf) return;
        if (ledger.resetting) _reason = Reason::kReset;
        Push(ledger, Outcome::kDropped, _reason == Reason::kNone ? Reason::kInterrupted : _reason);
    }
    std::uint64_t Id() const { return _id; }
    bool Offered() const {
        std::lock_guard lock(detail::Get().mutex);
        return _offered;
    }
    void Offer() {
        std::lock_guard lock(detail::Get().mutex);
        _offered = true;
    }
    void Vanilla(bool accepted) {
        std::lock_guard lock(detail::Get().mutex);
        _vanilla = accepted;
    }
    void Discard() {
        std::lock_guard lock(detail::Get().mutex);
        _final = true;
    }
    void Note(Reason reason) {
        std::lock_guard lock(detail::Get().mutex);
        if (detail::Rank(reason) > detail::Rank(_reason)) _reason = reason;
    }
    void Buffered() {
        auto& ledger = detail::Get();
        std::lock_guard lock(ledger.mutex);
        if (_final || _source == Source::kSelf || std::exchange(_buffered, true)) return;
        Push(ledger, Outcome::kBuffered, Reason::kNone);
    }
    void Started(int action, int from) {
        auto& ledger = detail::Get();
        std::lock_guard lock(ledger.mutex);
        if (std::exchange(_final, true)) return;
        Push(ledger, Outcome::kStarted, Reason::kNone, action, from);
    }

private:
    void Push(detail::Ledger& ledger, Outcome outcome, Reason reason, int action = -1, int from = -1) const {
        ledger.out.push_back({_npc, _id, _event, action, from, outcome, reason, _source,
            static_cast<float>(ledger.clock - _sentAt), _vanilla});
    }
    std::uint32_t _npc;
    std::uint64_t _id;
    std::string _event;
    Source _source;
    double _sentAt;
    Reason _reason = Reason::kNone;
    bool _offered = false, _buffered = false, _final = false, _vanilla = false;
};

inline bool Listening() { return detail::Get().listening.load(std::memory_order_acquire); }
inline void SetListening(bool on) { detail::Get().listening.store(on, std::memory_order_release); }
// Null while nobody listens, unless the sender itself waits for the id.
inline Slip Open(std::uint32_t npc, std::string_view event, Source source) {
    if (!Listening() && source != Source::kSend) return {};
    auto& ledger = detail::Get();
    double now = 0.0;
    {
        std::lock_guard lock(ledger.mutex);
        now = ledger.clock;
    }
    return std::make_shared<Receipt>(npc, ledger.nextId.fetch_add(1), event, source, now);
}
// A start or a transition of the NPC listens to it.
inline void Offer(const Slip& slip) {
    if (slip) slip->Offer();
}
inline void Note(const Slip& slip, Reason reason) {
    if (slip) slip->Note(reason);
}
inline void Buffered(const Slip& slip) {
    if (slip) slip->Buffered();
}
inline void Started(const Slip& slip, int action, int from = -1) {
    if (slip) slip->Started(action, from);
}
// `held` now waits for `next`'s event: the one that waited there before is replaced. An event the graph gives back
// (no receipt) leaves the one that waits.
inline void Replace(Slip& held, const Slip& next) {
    if (!next || held == next) return;
    Note(held, Reason::kReplaced);
    held = next;
}
inline void Tick(float delta) {
    auto& ledger = detail::Get();
    std::lock_guard lock(ledger.mutex);
    ledger.clock += delta;
}
inline std::vector<Record> Take() {
    auto& ledger = detail::Get();
    std::lock_guard lock(ledger.mutex);
    return std::exchange(ledger.out, {});
}
// Receipts that end within it were dropped by a load.
struct ResetScope {
    ResetScope() { Add(1); }
    ~ResetScope() { Add(-1); }
    ResetScope(const ResetScope&) = delete;
    ResetScope& operator=(const ResetScope&) = delete;

private:
    static void Add(int step) {
        auto& ledger = detail::Get();
        std::lock_guard lock(ledger.mutex);
        ledger.resetting += step;
    }
};
}  // namespace AnimationInjector::Receipts
