#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>

// AI.SheathSyncOn / AI.SheathSyncOff, without engine headers (tests). docs/설계-칼집싱크.md
//   SheathSyncOn|bone|node|blend   from this time the scabbard goes, over `blend` seconds, to where the clip has it
//                                  beside the weapon in the hand. bone = the scabbard's (kBones); node = only on an
//                                  actor whose scabbard hangs there (HangsAt), empty = on every actor
//   SheathSyncOff|blend            from this time it goes back, over `blend` seconds, to the actor's own place
// Both are read from the playing clip's annotations with their times: no event, no XML.
namespace AnimationInjector::SheathSpec {

// The scabbards the game's skeleton animates: the bone's name (HKX) and the node's (NIF).
inline constexpr std::array<const char*, 5> kBones{
    "WeaponBack", "WeaponSword", "WeaponDagger", "WeaponAxe", "WeaponMace"};
inline constexpr const char* kWeaponBone = "Weapon";  // the right hand's weapon
inline constexpr float kMaxBlend = 5.0f;              // seconds
inline constexpr float kCutBlend = 0.15f;             // a clip that ends inside its window with no off of its own

struct Window {
    int bone = -1;     // kBones index; -1 = no on
    std::string node;  // where the scabbard must hang; empty = anywhere
    float on = 0.0f, in = 0.0f;
    float off = -1.0f, out = kCutBlend;  // off < 0: until the clip ends
};

struct Command {
    bool on = false;
    int bone = -1;
    std::string_view node;
    float blend = 0.0f;
};

inline bool Same(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) == std::tolower(y);
    });
}
// Whether an "AI" payload is one of the two (their values may still be wrong: Parse).
inline bool IsCommand(std::string_view payload) {
    const auto name = payload.substr(0, payload.find('|'));
    return Same(name, "SheathSyncOn") || Same(name, "SheathSyncOff");
}
inline std::optional<Command> Parse(std::string_view payload) {
    std::array<std::string_view, 4> v{};
    std::size_t count = 0;
    for (;;) {
        if (count == v.size()) return std::nullopt;
        const auto bar = payload.find('|');
        v[count++] = payload.substr(0, bar);
        if (bar == std::string_view::npos) break;
        payload.remove_prefix(bar + 1);
    }
    Command out;
    out.on = Same(v[0], "SheathSyncOn");
    if (!out.on && !Same(v[0], "SheathSyncOff")) return std::nullopt;
    if (count != (out.on ? 4u : 2u)) return std::nullopt;
    if (out.on) {
        for (std::size_t i = 0; i < kBones.size(); ++i)
            if (Same(v[1], kBones[i])) out.bone = static_cast<int>(i);
        if (out.bone < 0) return std::nullopt;
        out.node = v[2];
    }
    const auto text = v[count - 1];
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out.blend);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size() || !(out.blend >= 0.0f) ||
        out.blend > kMaxBlend)
        return std::nullopt;
    return out;
}
// One command at its time into the clip's window: the first on, and the first off after it.
inline void Add(Window& window, const Command& command, float time) {
    if (command.on) {
        if (window.bone >= 0) return;
        window.bone = command.bone;
        window.node = command.node;
        window.on = time;
        window.in = command.blend;
    } else if (window.bone >= 0 && window.off < 0.0f && time >= window.on) {
        window.off = time;
        window.out = command.blend;
    }
}
// Whether a scabbard hangs where the annotation says. XPMSE keeps the scabbard's bone and moves it, with each style of
// wearing it, under another node "MOV <style>" (WeaponBack: WeaponBackDefault, WeaponBackSWP, WeaponBackFSM);
// `holder` is that node above it, empty on a skeleton without them, where every scabbard is at its default.
inline constexpr std::string_view kHolder = "MOV ";
inline bool HangsAt(std::string_view holder, std::string_view bone, std::string_view node) {
    if (node.empty()) return true;
    const auto style = [](std::string_view name) {
        return name.size() > kHolder.size() && Same(name.substr(0, kHolder.size()), kHolder)
                   ? name.substr(kHolder.size())
                   : name;
    };
    node = style(node);
    if (!holder.empty()) return Same(style(holder), node);
    constexpr std::string_view kDefault = "Default";
    return node.size() == bone.size() + kDefault.size() && Same(node.substr(0, bone.size()), bone) &&
           Same(node.substr(bone.size()), kDefault);
}
inline float Smooth(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}
inline bool Open(const Window& w, float time) { return w.bone >= 0 && time >= w.on && (w.off < 0.0f || time < w.off); }
// The way between the actor's own place (0) and the clip's (1), one frame on; Smooth(way) is the weight.
inline float Step(float way, bool follow, const Window& w, float seconds) {
    const float length = follow ? w.in : w.out;
    if (!(length > 0.0f)) return follow ? 1.0f : 0.0f;
    return std::clamp(way + (follow ? seconds : -seconds) / length, 0.0f, 1.0f);
}
// The hand's weapon this far (units) from where the clip alone has it: the graph shows another pose (it blends from the
// pose before, or away to the next one), and the scabbard does not go after the hand.
inline constexpr float kPoseReach = 5.0f;

// ---- transforms (rotation x, y, z, w; scale uniform)
using Quat = std::array<float, 4>;
using Vec = std::array<float, 3>;
struct Rigid {
    Vec t{0, 0, 0};
    Quat q{0, 0, 0, 1};
    float s = 1.0f;
};
inline Quat Mul(const Quat& a, const Quat& b) {
    return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
        a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0], a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
        a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
}
inline Quat Conj(const Quat& q) { return {-q[0], -q[1], -q[2], q[3]}; }
inline Quat Unit(const Quat& q) {
    const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(len > 1e-6f)) return {0, 0, 0, 1};
    return {q[0] / len, q[1] / len, q[2] / len, q[3] / len};
}
inline Vec Turn(const Quat& q, const Vec& v) {
    const Vec c{q[1] * v[2] - q[2] * v[1], q[2] * v[0] - q[0] * v[2], q[0] * v[1] - q[1] * v[0]};
    const Vec d{c[0] + q[3] * v[0], c[1] + q[3] * v[1], c[2] + q[3] * v[2]};
    return {v[0] + 2 * (q[1] * d[2] - q[2] * d[1]), v[1] + 2 * (q[2] * d[0] - q[0] * d[2]),
        v[2] + 2 * (q[0] * d[1] - q[1] * d[0])};
}
inline Rigid Compose(const Rigid& a, const Rigid& b) {
    const auto t = Turn(a.q, b.t);
    return {{a.t[0] + a.s * t[0], a.t[1] + a.s * t[1], a.t[2] + a.s * t[2]}, Unit(Mul(a.q, b.q)), a.s * b.s};
}
inline Rigid Inverse(const Rigid& a) {
    const float s = 1.0f / a.s;
    const auto q = Conj(a.q);
    const auto t = Turn(q, a.t);
    return {{-s * t[0], -s * t[1], -s * t[2]}, q, s};
}
inline float Distance(const Vec& a, const Vec& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
inline float Degrees(const Quat& a, const Quat& b) {
    const float dot = std::fabs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2.0f * std::acos(std::min(dot, 1.0f)) * 57.2957795f;
}
// Place and facing from a to b; a's own scale stays.
inline Rigid Blend(const Rigid& a, const Rigid& b, float w) {
    Rigid out = a;
    for (int i = 0; i < 3; ++i) out.t[i] = a.t[i] + (b.t[i] - a.t[i]) * w;
    const float cosine = a.q[0] * b.q[0] + a.q[1] * b.q[1] + a.q[2] * b.q[2] + a.q[3] * b.q[3];
    const float sign = cosine < 0.0f ? -1.0f : 1.0f;
    const float angle = std::acos(std::min(std::fabs(cosine), 1.0f));
    const float sine = std::sin(angle);
    const float ka = sine > 1e-4f ? std::sin((1.0f - w) * angle) / sine : 1.0f - w;
    const float kb = sine > 1e-4f ? std::sin(w * angle) / sine : w;
    for (int i = 0; i < 4; ++i) out.q[i] = ka * a.q[i] + kb * sign * b.q[i];
    out.q = Unit(out.q);
    return out;
}
}  // namespace AnimationInjector::SheathSpec
