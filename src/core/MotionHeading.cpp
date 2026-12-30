#include "PCH.h"
#include "core/MotionHeading.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "runtime/PairedSession.h"
#include "runtime/TdmTurn.h"

namespace AnimationInjector::MotionHeading {
namespace {
std::atomic<float> g_steer{0.0f};
// What the last frame was given to move: its way (in the stretch's frame, steered) and speed. Written on the game's
// job threads, one at a time.
std::atomic<float> g_way{0.0f}, g_speed{0.0f};
std::atomic<unsigned> g_frames{0};

// The agent's interface part, as far as it is used here: the same in 1.5.97, 1.6.1170 and 1.7.104.
bool IsPlayer(const void* a_agent) {
    auto* player = RE::PlayerCharacter::GetSingleton();
    return player && *reinterpret_cast<const RE::ActorHandle*>(static_cast<const std::byte*>(a_agent) + 0x18) ==
                         player->GetHandle();
}
// A pair places its actors itself.
bool Paired(RE::PlayerCharacter* a_player) {
    static const RE::BSFixedString name("bIsSynced");
    bool synced = false;
    if (a_player->IsInKillMove() || (a_player->GetGraphVariableBool(name, synced) && synced)) return true;
    PairedSession::Ticket ticket;
    return PairedSession::TryGetTicket(a_player->GetHandle(), ticket);
}

// A stretch starts: the transform it starts from.
struct Start {
    static void thunk(void* a_agent, const RE::NiTransform* a_actor, RE::NiTransform* a_out) {
        func(a_agent, a_actor, a_out);
        if (!IsPlayer(a_agent)) return;
        if (const float old = g_steer.exchange(0.0f); old != 0.0f)
            logger::debug("[MotionHeading] new stretch: steer {:.3f} -> 0", old);
        g_speed = 0.0f;
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

// A frame of it: how far to move (x right, y forward of the stretch's heading) and turn.
struct Frame {
    static void thunk(void* a_agent, const void* a_state, RE::NiPoint3* a_move) {
        func(a_agent, a_state, a_move);
        if (!a_move || !IsPlayer(a_agent)) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player->Is3DLoaded()) return;
        const float steer = g_steer.load();
        if (steer != 0.0f && !Paired(player)) TdmTurn::Steer(steer, a_move->x, a_move->y);
        const float seconds = *reinterpret_cast<const float*>(static_cast<const std::byte*>(a_state) + 0x1C);
        g_way = std::atan2(a_move->x, a_move->y);
        g_speed = seconds > 0.0f && seconds < 0.2f ? std::hypot(a_move->x, a_move->y) / seconds : 0.0f;
        g_frames.fetch_add(1);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
}  // namespace

void Install() {
    static bool installed = false;
    if (std::exchange(installed, true)) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_MovementTweenerAgentAnimationDriven[1]};
    HookWrite::Slot(table, 2, Start::thunk, Start::func);
    HookWatch::NoteSlot("MotionHeading Start", table, 2);
    HookWrite::Slot(table, 3, Frame::thunk, Frame::func);
    HookWatch::NoteSlot("MotionHeading Frame", table, 3);
}

void Turned(float a_angle) { g_steer = TdmTurn::Wrap(g_steer.load() + a_angle); }

void Measure(RE::PlayerCharacter* a_player) {
    static unsigned measured = 0;
    const unsigned frames = g_frames.load();
    if (frames == std::exchange(measured, frames)) return;
    auto* cc = a_player ? a_player->GetCharController() : nullptr;
    if (!cc) return;
    RE::hkVector4 v;
    cc->GetLinearVelocityImpl(v);
    const auto& q = v.quad.m128_f32;
    const float speed = std::hypot(q[0], q[1]) * RE::bhkWorld::GetWorldScaleInverse();
    if (!TdmTurn::Comparable(speed, g_speed.load())) return;
    const float steer = TdmTurn::SteerFor(a_player->GetAngleZ(), std::atan2(q[0], q[1]), g_way.load());
    if (std::fabs(TdmTurn::Wrap(steer - g_steer.load())) > 0.05f)
        logger::debug("[MotionHeading] steer {:.3f} -> {:.3f} (heading {:.3f}, moving {:.3f})", g_steer.load(), steer,
            a_player->GetAngleZ(), std::atan2(q[0], q[1]));
    g_steer = steer;
}
}  // namespace AnimationInjector::MotionHeading
