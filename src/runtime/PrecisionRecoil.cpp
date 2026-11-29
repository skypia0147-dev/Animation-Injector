#include "PCH.h"
#include "runtime/PrecisionRecoil.h"
#include "runtime/EventHistory.h"

namespace AnimationInjector::PrecisionRecoil {
namespace {
int g_recoil = -1, g_release = -1;
}

const std::vector<std::string>& EventNames() {
    static const std::vector<std::string> names{"Collision_Recoil", "Collision_RecoilCancelable"};
    return names;
}

void SetIds(int recoil, int release) {
    g_recoil = recoil;
    g_release = release;
}

void Release(RE::Actor* actor, const char* why) {
    if (!actor || !actor->Is3DLoaded() || g_recoil < 0 || g_release < 0) return;
    float recoilAgo = 0.0f, releaseAgo = 0.0f;
    if (!EventHistory::Ago(actor->GetHandle(), g_recoil, recoilAgo)) return;
    // A release at the recoil's own moment or later counts (both can arrive in one frame).
    if (EventHistory::Ago(actor->GetHandle(), g_release, releaseAgo) && releaseAgo <= recoilAgo) return;
    static const RE::BSFixedString release("Collision_RecoilCancelable");
    // The notify hook records it, so the same recoil is not released twice.
    const bool accepted = actor->NotifyAnimationGraph(release);
    logger::debug("[PrecisionRecoil] actor={:08X}: a recoil {:.2f}s ago was not released; released ({}), accepted={}",
        actor->GetFormID(), recoilAgo, why, accepted);
}

}  // namespace AnimationInjector::PrecisionRecoil
