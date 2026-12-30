#include "PCH.h"
#include "core/MoveInput.h"
#include "core/HookWatch.h"
#include "core/HookWrite.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ActionRunner.h"
#include "runtime/InputSink.h"
#include "runtime/TdmTurn.h"

namespace AnimationInjector::MoveInput {
namespace {
// How far the camera looks right of the body, or none where TDM turns the input itself or would not.
std::optional<float> CameraFromBody() {
    if (Actions::TdmMode() != TdmMovement::Mode::kDirectional) return std::nullopt;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->Is3DLoaded() || !player->IsAnimationDriven()) return std::nullopt;
    auto* camera = RE::PlayerCamera::GetSingleton();
    if (!camera || !camera->currentState || camera->currentState->id != RE::CameraStates::kThirdPerson)
        return std::nullopt;
    const auto* third = static_cast<RE::ThirdPersonState*>(camera->currentState.get());
    if (!third->freeRotationEnabled || !std::isfinite(third->freeRotation.x)) return std::nullopt;
    if (!Actions::FindRunner(player, [](int, ActionRunner& r) { return r.GetState() != ActionRunner::State::kIdle; }))
        return std::nullopt;
    return third->freeRotation.x;
}
void Turn(RE::PlayerControlsData* a_data) {
    float x = 0.0f, y = 0.0f;
    // The keys of the whole batch: it is read before the game's handlers run (core/InputDispatchHook).
    if (!a_data || (a_data->moveInputVec.x == 0.0f && a_data->moveInputVec.y == 0.0f) ||
        !InputSink::Get()->MoveVector(x, y))
        return;
    const auto angle = CameraFromBody();
    if (!angle) return;
    TdmTurn::Steer(*angle, x, y);
    a_data->moveInputVec = {x, y};
}
struct Thumbstick {
    static void thunk(RE::MovementHandler* a_this, RE::ThumbstickEvent* a_event, RE::PlayerControlsData* a_data) {
        func(a_this, a_event, a_data);
        if (a_event && a_event->IsLeft()) Turn(a_data);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
struct Button {
    static void thunk(RE::MovementHandler* a_this, RE::ButtonEvent* a_event, RE::PlayerControlsData* a_data) {
        func(a_this, a_event, a_data);
        Turn(a_data);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};
}  // namespace

void Install() {
    static bool installed = false;
    if (std::exchange(installed, true)) return;
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_MovementHandler[0]};
    HookWrite::Slot(table, 2, Thumbstick::thunk, Thumbstick::func);
    HookWatch::NoteSlot("MoveInput Thumbstick", table, 2);
    HookWrite::Slot(table, 4, Button::thunk, Button::func);
    HookWatch::NoteSlot("MoveInput Button", table, 4);
}
}  // namespace AnimationInjector::MoveInput
