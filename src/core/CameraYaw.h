#pragma once
#include "runtime/PairAlignmentMath.h"
namespace AnimationInjector::CameraYaw {
// Keeps the third-person view still in the world while the player's heading turns by `turn` (radians, Skyrim's
// heading: clockwise): the free orbit takes the opposite turn. A camera that follows the body (no free orbit, an
// animated camera, first person) is left alone. Callers turn the player only: a pair start's placement
// (NativePairAlignment) and a pair end's handoff (PairRootHandoff through its callers).
inline void Keep(float turn) {
    if (!std::isfinite(turn) || turn == 0) return;
    if (auto* camera = RE::PlayerCamera::GetSingleton();
        camera && camera->currentState && camera->currentState->id == RE::CameraStates::kThirdPerson) {
        auto* third = static_cast<RE::ThirdPersonState*>(camera->currentState.get());
        if (third->freeRotationEnabled && std::isfinite(third->freeRotation.x))
            third->freeRotation.x = PairAlignmentMath::Wrap(third->freeRotation.x - turn);
    }
}
}
