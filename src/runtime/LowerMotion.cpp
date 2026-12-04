#include "runtime/LowerMotion.h"
#include "runtime/PairMotionMath.h"

#include <atomic>
#include <mutex>
#include <numbers>
#include <unordered_map>

namespace AnimationInjector::LowerMotion {
namespace {
struct Clip {
    std::vector<PairMotionMath::Key> translation, rotation;
    std::vector<std::string> events;  // lowered annotation texts that are events (no motion command)
};
struct Playing {
    int action = -1;
    float now = 0.0f, before = 0.0f, w = 0.0f;
    RE::NiPoint3 carry;
};

std::mutex g_lock;
std::unordered_map<int, Clip> g_clips;             // by action, read once
std::unordered_map<RE::FormID, Playing> g_actors;  // the actors a lower action weighs on
std::unordered_map<RE::FormID, MoveHold> g_holds;  // the actors whose locomotion is kept
std::atomic_int g_holdCount{0};
void CountHolds() { g_holdCount.store(static_cast<int>(g_holds.size()), std::memory_order_release); }

std::string Lower(std::string_view s) {
    std::string out(s);
    for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// The actor's lower action and its clip (under g_lock); false when there is none or it weighs nothing.
bool Find(RE::FormID actor, Playing& playing, const Clip*& clip) {
    const auto it = g_actors.find(actor);
    if (it == g_actors.end() || !(it->second.w > 0.0f)) return false;
    const auto c = g_clips.find(it->second.action);
    if (c == g_clips.end()) return false;
    playing = it->second;
    clip = &c->second;
    return true;
}
}  // namespace

void NoteClip(int action, const RE::hkaAnimation* animation) {
    if (action < 0 || !animation) return;
    {
        std::scoped_lock guard(g_lock);
        if (g_clips.contains(action)) return;
    }
    Clip clip;
    for (const auto& track : animation->annotationTracks)
        for (const auto& note : track.annotations) {
            const char* text = note.text.c_str();
            if (!text) continue;
            PairMotionMath::Key key;
            bool rotation = false;
            if (PairMotionMath::Parse(text, note.time, key, rotation))
                (rotation ? clip.rotation : clip.translation).push_back(key);
            else
                clip.events.push_back(Lower(text));
        }
    PairMotionMath::Sort(clip.translation);
    PairMotionMath::Sort(clip.rotation);
    logger::info("[LowerMotion] action {}: {} translation and {} rotation keys, {} events", action,
        clip.translation.size(), clip.rotation.size(), clip.events.size());
    std::scoped_lock guard(g_lock);
    g_clips.try_emplace(action, std::move(clip));
}

void Set(RE::FormID actor, int action, float now, float before, float w, const RE::NiPoint3& carry) {
    std::scoped_lock guard(g_lock);
    g_actors[actor] = {action, now, before, std::clamp(w, 0.0f, 1.0f), {carry.x, carry.y, 0.0f}};
}

void Clear(RE::FormID actor) {
    std::scoped_lock guard(g_lock);
    g_actors.erase(actor);
}

void Translation(RE::FormID actor, bool end, RE::NiPoint3& translation) {
    std::scoped_lock guard(g_lock);
    Playing p;
    const Clip* clip = nullptr;
    if (!Find(actor, p, clip)) return;
    const float t = end ? p.now : p.before;
    const auto key = PairMotionMath::Sample(clip->translation, t);
    const float keep = (1.0f - p.w) * t;
    translation.x = p.carry.x * keep + key.x * p.w;
    translation.y = p.carry.y * keep + key.y * p.w;
    translation.z = key.z * p.w;
}

void Rotation(RE::FormID actor, bool end, RE::NiQuaternion& rotation) {
    std::scoped_lock guard(g_lock);
    Playing p;
    const Clip* clip = nullptr;
    if (!Find(actor, p, clip)) return;
    const float half =
        PairMotionMath::Sample(clip->rotation, end ? p.now : p.before).z * std::numbers::pi_v<float> / 360.0f;
    // Toward the clip's yaw on the shortest arc (Ni order w, x, y, z).
    RE::NiQuaternion to{std::cos(half), 0.0f, 0.0f, std::sin(half)};
    if (rotation.w * to.w + rotation.x * to.x + rotation.y * to.y + rotation.z * to.z < 0.0f)
        to = {-to.w, -to.x, -to.y, -to.z};
    RE::NiQuaternion out{rotation.w + (to.w - rotation.w) * p.w, rotation.x + (to.x - rotation.x) * p.w,
        rotation.y + (to.y - rotation.y) * p.w, rotation.z + (to.z - rotation.z) * p.w};
    const float length = std::sqrt(out.w * out.w + out.x * out.x + out.y * out.y + out.z * out.z);
    if (length > 1e-6f) rotation = {out.w / length, out.x / length, out.y / length, out.z / length};
}

bool DropsFootEvent(RE::FormID actor, std::string_view event) {
    if (event.size() < 4 || _strnicmp(event.data(), "Foot", 4) != 0) return false;
    std::scoped_lock guard(g_lock);
    Playing p;
    const Clip* clip = nullptr;
    if (!Find(actor, p, clip) || p.w < 0.5f) return false;
    const auto lowered = Lower(event);
    return std::find(clip->events.begin(), clip->events.end(), lowered) == clip->events.end();
}

void HoldMove(RE::FormID actor, float speed) {
    std::scoped_lock guard(g_lock);
    g_holds[actor].Begin(speed);
    CountHolds();
}

void LetGoMove(RE::FormID actor) {
    if (g_holdCount.load(std::memory_order_acquire) <= 0) return;
    std::scoped_lock guard(g_lock);
    const auto it = g_holds.find(actor);
    if (it != g_holds.end()) it->second.LetGo();
}

void ReleaseMove(RE::FormID actor) {
    if (g_holdCount.load(std::memory_order_acquire) <= 0) return;
    std::scoped_lock guard(g_lock);
    const auto it = g_holds.find(actor);
    if (it == g_holds.end()) return;
    it->second.Release();
    if (it->second.Done()) g_holds.erase(it);
    CountHolds();
}

bool TakeMoveStop(RE::FormID actor) {
    if (g_holdCount.load(std::memory_order_acquire) <= 0) return false;
    std::scoped_lock guard(g_lock);
    const auto it = g_holds.find(actor);
    if (it == g_holds.end()) return false;
    const bool kept = it->second.kept;
    g_holds.erase(it);
    CountHolds();
    return kept;
}

bool KeepsMoveEvent(RE::FormID actor, const RE::BSFixedString& event) {
    if (g_holdCount.load(std::memory_order_acquire) <= 0) return false;
    static const RE::BSFixedString start{"moveStart"}, stop{"moveStop"};
    const bool stops = event == stop;
    if (!stops && event != start) return false;
    std::scoped_lock guard(g_lock);
    const auto it = g_holds.find(actor);
    if (it == g_holds.end()) return false;
    const bool keeps = stops ? it->second.Stop() : it->second.Start();
    if (it->second.Done()) g_holds.erase(it);
    CountHolds();
    if (keeps) logger::debug("[LowerMotion] {:08X} {} kept from the graph", actor, event.c_str());
    return keeps;
}

bool HeldSpeed(RE::FormID actor, float& speed) {
    if (g_holdCount.load(std::memory_order_acquire) <= 0) return false;
    std::scoped_lock guard(g_lock);
    const auto it = g_holds.find(actor);
    if (it == g_holds.end() || !it->second.holding) return false;
    speed = it->second.speed;
    return true;
}

void Reset() {
    std::scoped_lock guard(g_lock);
    g_actors.clear();
    g_holds.clear();
    CountHolds();
}

}  // namespace AnimationInjector::LowerMotion
