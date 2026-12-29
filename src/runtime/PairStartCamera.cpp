#include "PCH.h"
#include "runtime/PairStartCamera.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "runtime/PairAlignmentMath.h"
#include "runtime/PairStartControl.h"
#include <mutex>
#include <atomic>

namespace AnimationInjector::PairStartCamera {
namespace {
// A released lease whose free orbit the camera would not keep (11-29: a drawn weapon without TDM's directional
// movement): the engine turns the body by the whole orbit in one frame as free rotation goes off, which draws the
// player anew facing the camera. The body turns to the camera over kSettle instead, the view still, then the
// camera is the engine's again. Below kOrbit no turn is seen and the lease goes at once.
constexpr float kOrbit = 0.02f;   // radians, about 1 degree
constexpr float kAsk = 0.05f;     // seconds the engine's own mode is asked before the turn begins (TDM's state
                                  // follows the yaw lease's return a frame late)
constexpr float kSettle = 0.25f;  // seconds of the turn
struct Owner {
    std::uint64_t token = 0;
    RE::ActorHandle actor;
    RE::NiPointer<RE::NiAVObject> scene;
    // Kept past its start for the pair that plays (Hold): the next start takes it over.
    bool held = false;
    // Released with an orbit left (Release): asking the engine's mode, then turning the body (settle >= 0).
    bool ending = false;
    float asked = 0, settle = -1;
};
std::mutex mutex;
Owner owner;
std::uint64_t serial = 0;
bool installed = false;
std::atomic_uint traces{0};
std::atomic_bool ordinaryTraced{false};
bool Alive(RE::Actor* actor) { return actor && actor->Is3DLoaded() && !actor->IsDead() && !actor->IsInRagdollState(); }
RE::ThirdPersonState* ThirdPerson() {
    auto* camera = RE::PlayerCamera::GetSingleton();
    return camera && camera->currentState && camera->currentState->id == RE::CameraStates::kThirdPerson
               ? static_cast<RE::ThirdPersonState*>(camera->currentState.get())
               : nullptr;
}
// The ending lease, one frame of the camera's mode call. Returns whether the orbit stays protected.
// free: the camera's own mode keeps a free orbit now. Read from its rule (a sheathed weapon, or TDM's directional
// movement), never by calling the engine's mode call: with free rotation off that call turns the body by the
// whole orbit (11-29: called each frame to ask, it turned the body 173 degrees a frame, the view with it).
bool End(Owner& copy, RE::Actor* actor, RE::ThirdPersonState* state, bool free) {
    const float orbit = state->freeRotation.x;
    if (free) {
        logger::debug("[PairStartCamera] lease={} released: the camera keeps its free orbit ({:.1f})", copy.token,
            orbit * 57.29578f);
        return false;
    }
    const float delta = RE::GetSecondsSinceLastFrame();
    if (!std::isfinite(delta) || delta <= 0) return true;
    if (copy.settle < 0) {
        copy.asked += delta;
        if (copy.asked < kAsk) return true;
        copy.settle = kSettle;
        logger::debug("[PairStartCamera] lease={} turning the body {:.1f} to the camera over {:.2f}s", copy.token,
            orbit * 57.29578f, kSettle);
    }
    // The body takes a share of the orbit each frame, the view staying where it looks (heading + orbit).
    const float step = PairAlignmentMath::Wrap(orbit) * std::min(1.0f, delta / copy.settle);
    actor->SetHeading(actor->GetAngleZ() + step);
    state->freeRotation.x = PairAlignmentMath::Wrap(orbit - step);
    copy.settle -= delta;
    if (copy.settle > 0 && std::fabs(state->freeRotation.x) > 0.001f) return true;
    logger::debug("[PairStartCamera] lease={} released after turning the body to the camera", copy.token);
    return false;
}
struct Hook {
    static void Thunk(RE::ThirdPersonState* state, bool sheathed) {
        Owner copy;
        {
            std::lock_guard lock(mutex);
            copy = owner;
        }
        // No pair owns this camera: leave locomotion entirely to the existing
        // engine/TDM chain. Graph flags alone are not a startup reservation.
        if (!copy.token) {
            original(state, sheathed);
            if (state && sheathed && !ordinaryTraced.exchange(true))
                logger::debug(
                    "[PairStartCamera] ordinary sheathed pass-through freeRotation={} animatedCamera={} (no actor/graph query or camera write)",
                    state->freeRotationEnabled, state->toggleAnimCam);
            return;
        }
        auto actor = copy.actor.get();
        auto* camera = RE::PlayerCamera::GetSingleton();
        const bool alive = Alive(actor.get());
        bool protect = alive && actor->Get3D(false) == copy.scene.get() && actor->IsPlayerRef() && camera &&
                       camera->currentState.get() == state && state && state->id == RE::CameraStates::kThirdPerson &&
                       camera->cameraTarget == actor->GetHandle() && std::isfinite(state->freeRotation.x) &&
                       std::isfinite(state->freeRotation.y);
        if (copy.ending) {
            const bool keep = protect && !state->toggleAnimCam &&
                              End(copy, actor.get(), state, sheathed || PairStartControl::TdmDirectional());
            {
                std::lock_guard lock(mutex);
                if (owner.token == copy.token) {
                    if (keep)
                        owner.asked = copy.asked, owner.settle = copy.settle;
                    else
                        owner = {};
                }
            }
            // Released: the engine's own mode from this frame, with the orbit the turn has given to the body.
            if (keep)
                state->freeRotationEnabled = true;
            else
                original(state, sheathed);
            return;
        }
        if (protect && !state->toggleAnimCam && traces.load() < 4 && traces.fetch_add(1) < 4) {
            logger::debug("[PairStartCamera] orbit protected lease={} bodyYaw={:.5f} orbit={:.5f} sheathed={}",
                copy.token, actor->GetAngleZ(), state->freeRotation.x, sheathed);
        }
        if (state)
            SetMode(*state, protect, [&] { original(state, sheathed); });
        else
            original(state, sheathed);
    }
    static inline REL::Relocation<decltype(Thunk)> original;
};
}
void Install() {
    if (installed) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_ThirdPersonState[0]};
    HookWrite::Slot(table, REL::Module::IsVR() ? 0xE : 0xD, Hook::Thunk, Hook::original);
    HookWatch::NoteSlot("PairStartCamera Hook", table, REL::Module::IsVR() ? 0xE : 0xD);
    installed = true;
    logger::info("[PairStartCamera] owned-start-only guard installed next={:X}", Hook::original.address());
}
std::uint64_t Acquire(RE::Actor* self, RE::Actor* target) {
    auto* player = self && self->IsPlayerRef() ? self : target && target->IsPlayerRef() ? target : nullptr;
    if (!installed || !Alive(player)) return 0;
    std::lock_guard lock(mutex);
    if (owner.token && !owner.held) return 0;
    if (owner.token) logger::debug("[PairStartCamera] held lease={} taken over by a new start", owner.token);
    owner = {++serial, player->GetHandle(), RE::NiPointer<RE::NiAVObject>{player->Get3D(false)}};
    traces = 0;
    return owner.token;
}
void Hold(std::uint64_t token) {
    if (!token) return;
    std::lock_guard lock(mutex);
    if (owner.token == token && !owner.held) {
        owner.held = true;
        logger::debug("[PairStartCamera] lease={} held until the pair ends", token);
    }
}
void Release(std::uint64_t token) {
    if (!token) return;
    std::lock_guard lock(mutex);
    if (owner.token != token || owner.ending) return;
    const auto* state = ThirdPerson();
    if (state && std::isfinite(state->freeRotation.x) &&
        std::fabs(PairAlignmentMath::Wrap(state->freeRotation.x)) > kOrbit) {
        // Ended: a new start takes it over as a held lease (Acquire).
        owner.ending = owner.held = true;
        owner.asked = 0;
        owner.settle = -1;
        logger::debug("[PairStartCamera] lease={} released with an orbit of {:.1f}: asking the camera's own mode",
            token, state->freeRotation.x * 57.29578f);
        return;
    }
    logger::debug("[PairStartCamera] lease={} released without changing live orbit", token);
    owner = {};
}
void Reset() {
    std::lock_guard lock(mutex);
    owner = {};
}
}
