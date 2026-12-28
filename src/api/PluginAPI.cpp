#include "PCH.h"
#include "api/PluginAPI.h"
#include "runtime/ActionRegistry.h"
#include "../../api/AnimationInjectorAPI.h"
#include <mutex>

namespace AnimationInjector::PluginAPI {
namespace {
namespace Api = AnimationInjectorAPI;
template<class A, class B>
constexpr bool Same(A a, B b) {
    return static_cast<std::uint32_t>(a) == static_cast<std::uint32_t>(b);
}
static_assert(Same(Api::Outcome::kStarted, Receipts::Outcome::kStarted) &&
              Same(Api::Outcome::kBuffered, Receipts::Outcome::kBuffered) &&
              Same(Api::Outcome::kDropped, Receipts::Outcome::kDropped));
static_assert(
    Same(Api::Reason::kNone, Receipts::Reason::kNone) && Same(Api::Reason::kTooEarly, Receipts::Reason::kTooEarly) &&
    Same(Api::Reason::kWindowClosed, Receipts::Reason::kWindowClosed) &&
    Same(Api::Reason::kConditions, Receipts::Reason::kConditions) &&
    Same(Api::Reason::kCooldown, Receipts::Reason::kCooldown) &&
    Same(Api::Reason::kReplaced, Receipts::Reason::kReplaced) &&
    Same(Api::Reason::kInterrupted, Receipts::Reason::kInterrupted) &&
    Same(Api::Reason::kRefused, Receipts::Reason::kRefused) && Same(Api::Reason::kReset, Receipts::Reason::kReset));
static_assert(Same(Api::Source::kSend, Receipts::Source::kSend) &&
              Same(Api::Source::kEvent, Receipts::Source::kEvent) && Same(Api::Source::kSelf, Receipts::Source::kSelf));
static_assert(sizeof(Api::Result) == 64);

struct Entry {
    Api::Listener listener;
    void* user;
    bool operator==(const Entry&) const = default;
};
std::mutex g_lock;  // never held while a listener runs: it may add, remove or send
std::vector<Entry> g_listeners;
bool Added(const Entry& entry) {
    std::lock_guard lock(g_lock);
    return std::find(g_listeners.begin(), g_listeners.end(), entry) != g_listeners.end();
}

// The Send running on this thread: the notify hook gives its receipt back here. Taken by the first event that is its
// own, so an event sent from within is not it.
struct Sending {
    RE::Actor* npc;
    const RE::BSFixedString& event;
    Receipts::Slip slip;
    bool taken = false;
};
thread_local Sending* t_sending = nullptr;

class Interface final : public Api::IVAnimationInjector1 {
public:
    bool AddListener(Api::Listener listener, void* user) noexcept override {
        if (!listener) return false;
        std::lock_guard lock(g_lock);
        const Entry entry{listener, user};
        if (std::find(g_listeners.begin(), g_listeners.end(), entry) != g_listeners.end()) return false;
        g_listeners.push_back(entry);
        Receipts::SetListening(true);
        logger::info("[PluginAPI] listener added ({} now)", g_listeners.size());
        return true;
    }
    bool RemoveListener(Api::Listener listener, void* user) noexcept override {
        std::lock_guard lock(g_lock);
        if (!std::erase(g_listeners, Entry{listener, user})) return false;
        Receipts::SetListening(!g_listeners.empty());
        logger::info("[PluginAPI] listener removed ({} now)", g_listeners.size());
        return true;
    }
    std::uint64_t Send(RE::Actor* npc, const char* event) noexcept override {
        if (!npc || !event || !*event || npc->IsPlayerRef()) return 0;
        const RE::BSFixedString name{event};
        Sending sending{npc, name};
        auto* outer = std::exchange(t_sending, &sending);
        npc->NotifyAnimationGraph(name);
        t_sending = outer;
        return sending.slip && sending.slip->Offered() ? sending.slip->Id() : 0;
    }
};
Interface g_interface;
}

Receipts::Slip Open(RE::Actor* actor, const RE::BSFixedString& event) {
    auto* sending = t_sending;
    const bool sent = sending && !sending->taken && sending->npc == actor && sending->event == event;
    if (sent) sending->taken = true;
    if ((!sent && !Receipts::Listening()) || !actor || actor->IsPlayerRef() || !Actions::ListensTo(event)) return {};
    auto slip =
        Receipts::Open(actor->GetFormID(), event.c_str(), sent ? Receipts::Source::kSend : Receipts::Source::kEvent);
    if (sent) sending->slip = slip;
    return slip;
}

void Deliver() {
    const auto records = Receipts::Take();
    if (records.empty()) return;
    std::vector<Entry> listeners;
    {
        std::lock_guard lock(g_lock);
        listeners = g_listeners;
    }
    for (const auto& r : records) {
        const auto name = [](int action) { return action >= 0 ? Actions::Spec(action).id.c_str() : ""; };
        Api::Result result{};
        result.size = sizeof(result);
        result.npc = r.npc;
        result.id = r.id;
        result.event = r.event.c_str();
        result.action = name(r.action);
        result.from = name(r.from);
        result.outcome = static_cast<Api::Outcome>(r.outcome);
        result.reason = static_cast<Api::Reason>(r.reason);
        result.source = static_cast<Api::Source>(r.source);
        result.waited = r.waited;
        result.vanilla = r.vanilla ? 1u : 0u;
        logger::debug(
            "[PluginAPI] #{} npc={:08X} event='{}' outcome={} reason={} source={} action='{}' from='{}' waited={:.3f} "
            "vanilla={}",
            r.id, r.npc, r.event, static_cast<int>(r.outcome), static_cast<int>(r.reason), static_cast<int>(r.source),
            result.action, result.from, r.waited, r.vanilla);
        for (const auto& entry : listeners)
            if (Added(entry)) entry.listener(result, entry.user);
    }
}
}  // namespace AnimationInjector::PluginAPI

extern "C" __declspec(dllexport) void* RequestPluginAPI(AnimationInjectorAPI::Version version) {
    using AnimationInjector::PluginAPI::g_interface;
    if (version != AnimationInjectorAPI::Version::kV1) return nullptr;
    return static_cast<AnimationInjectorAPI::IVAnimationInjector1*>(&g_interface);
}
