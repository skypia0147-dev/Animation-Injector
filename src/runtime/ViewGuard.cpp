#include "runtime/ViewGuard.h"
#include "core/GraphInjector.h"
#include "runtime/ActionLinks.h"
#include "runtime/ActionRegistry.h"
#include "runtime/ActionRunner.h"
#include "runtime/Carry.h"
#include "runtime/EventRegistry.h"
#include "runtime/PairFeatures.h"
#include "runtime/PairedSession.h"
#include "Settings.h"

namespace AnimationInjector::ViewGuard {
namespace {
struct Run {
    bool active = false;
    View view = View::kThird;
    CameraView returnTo = CameraView::kOther;  // the view the plugin moved the camera from for it; kOther: none
    bool cancelled = false;                    // a view change ended it; nothing is restored
    float idle = 0.0f;                         // seconds with nothing playing: a link's gap is not an end
};
Run run;
CameraView last = CameraView::kOther;  // the last first- or third-person view seen
CameraView expected = CameraView::kOther;
float expectedAge = 0.0f;
CameraView restoreTo = CameraView::kOther;  // back to this view once the pair camera is released; kOther: none
constexpr float kEndGrace = 0.3f;           // between two linked actions nothing may run for a few frames
constexpr float kExpectLimit = 3.0f;        // a switch the plugin makes settles well within this

// The player's own third-person zoom (0.12.288): the last one seen in third person outside a run the plugin switched,
// given back when a first-person start switches to third person (the engine's own is its closest). None seen yet:
// the INI's [Camera] fSwitchZoom.
float rememberedZoom = 0.0f;
bool zoomRemembered = false;
bool zoomCheck = false;  // log the zoom the frame after a switch: whether the engine kept it
RE::ThirdPersonState* ThirdPerson() {
    auto* camera = RE::PlayerCamera::GetSingleton();
    auto* state = camera ? camera->currentState.get() : nullptr;
    return state && state->id == RE::CameraStates::kThirdPerson ? static_cast<RE::ThirdPersonState*>(state) : nullptr;
}
void RememberZoom() {
    if (run.returnTo != CameraView::kOther || restoreTo != CameraView::kOther) return;
    if (auto* state = ThirdPerson(); state && std::isfinite(state->targetZoomOffset)) {
        rememberedZoom = state->targetZoomOffset;
        zoomRemembered = true;
    }
}
void ApplyZoom() {
    auto* state = ThirdPerson();
    if (!state) {
        logger::info("[ViewGuard] third-person zoom not set: the camera is not in third person after the switch");
        return;
    }
    const float zoom = zoomRemembered ? rememberedZoom : FrameworkSettings::Get().switchZoom;
    const float target = state->targetZoomOffset, current = state->currentZoomOffset, saved = state->savedZoomOffset;
    state->targetZoomOffset = state->currentZoomOffset = state->savedZoomOffset = zoom;
    zoomCheck = true;
    logger::info("[ViewGuard] third-person zoom {:.3f} ({}): engine target={:.3f} current={:.3f} saved={:.3f}", zoom,
        zoomRemembered ? "last used" : "INI fSwitchZoom", target, current, saved);
}
const char* Name(CameraView camera) {
    return camera == CameraView::kFirst ? "first" : camera == CameraView::kThird ? "third" : "scene";
}
const char* Name(View view) { return view == View::kFirst ? "first" : view == View::kBoth ? "both" : "third"; }
void Switch(CameraView to) {
    auto* camera = RE::PlayerCamera::GetSingleton();
    if (!camera) return;
    ExpectCamera(to);
    logger::info("[ViewGuard] switching the camera to {} person (it is in {})", Name(to), Name(Current()));
    if (to == CameraView::kThird) {
        camera->ForceThirdPerson();
        ApplyZoom();
    } else
        camera->ForceFirstPerson();
}
bool PlaysInFirst(int action) {
    return action >= 0 && action < Actions::Count() && Actions::Spec(action).paired.enabled &&
           InFirst(Actions::Spec(action).view.view) && GraphInjector::HasFirstPersonPair(action);
}
// What the player plays now and the view it plays in (third for a carry or a pair, unless the pair plays in first
// person too).
bool Playing(RE::PlayerCharacter* player, View& view) {
    const auto handle = player->GetHandle();
    PairedSession::Ticket ticket;
    if (Carry::BlocksAction(player)) {
        view = View::kThird;
        return true;
    }
    if (PairedSession::TryGetTicket(handle, ticket)) {
        // A both-view pair whose first-person states are there plays in the camera's view (1.0.8).
        const auto status = PairedSession::ReadStatus();
        view = status.ticket == ticket && PlaysInFirst(status.action) ? View::kBoth : View::kThird;
        return true;
    }
    int action = -1;
    Actions::FindRunner(player, [&](int index, ActionRunner& runner) {
        if (runner.GetState() == ActionRunner::State::kIdle) return false;
        action = index;
        return true;
    });
    if (action >= 0) {
        view = Actions::Spec(action).view.view;
        return true;
    }
    return ActionLinks::HasPendingTransition(handle);  // keeps the running view
}
void Cancel(RE::PlayerCharacter* player, CameraView camera) {
    logger::info("[ViewGuard] camera {} during a {} run: cancelling it", Name(camera), Name(run.view));
    run.cancelled = true;
    run.returnTo = CameraView::kOther;
    restoreTo = CameraView::kOther;
    const auto handle = player->GetHandle();
    PairedSession::Ticket ticket;
    if (PairedSession::TryGetTicket(handle, ticket)) PairedSession::Cancel(ticket);
    Carry::Cancel("view-changed");
    Actions::CancelPlayerRun("view-changed");
    EventRegistry::DropDelayed(handle);
}
// Our actions set bAnimationDriven through the setter that writes every graph of the actor. A state that
// takes the control over (a pair, a cancel-out attack) turns it off only in the graph it plays in, so the
// other view's graph keeps it; in first person the view then only looks up and down (0.12.226 probe:
// driven=true, look input, no heading change). After a run, with nothing of ours left, it is turned off in
// every graph once: in first person at once (our third-person actions never play there), in third person
// once the playing graph has let it go (a cancel-out attack may still use it).
bool drivenSync = false;
void SyncDriven(RE::PlayerCharacter* player, CameraView camera) {
    static const RE::BSFixedString driven("bAnimationDriven");
    if (camera == CameraView::kOther) return;
    bool on = false;
    if (camera == CameraView::kThird && (!player->GetGraphVariableBool(driven, on) || on)) return;
    drivenSync = false;
    player->SetGraphVariableBool(driven, false);
    logger::debug("[ViewGuard] run over: bAnimationDriven off in every graph (camera {})", Name(camera));
}
}

CameraView Current() {
    auto* camera = RE::PlayerCamera::GetSingleton();
    if (!camera || !camera->currentState) return CameraView::kOther;
    switch (camera->currentState->id) {
    case RE::CameraStates::kFirstPerson: return CameraView::kFirst;
    case RE::CameraStates::kThirdPerson: return CameraView::kThird;
    default: return CameraView::kOther;
    }
}
CameraView PlayerView() {
    const auto camera = Current();
    return camera == CameraView::kOther ? last : camera;
}
bool AllowStart(int action) {
    if (action < 0 || action >= Actions::Count()) return true;
    // A selecting action plays nothing: the action its Flow picks is checked when it starts (0.12.287). Its own
    // view (third, first person blocked by default) refused every first-person start of a mod that picks its
    // dodge by direction (Dynamic Dodge Shot), though each dodge it picks switches to third person.
    if (Actions::Spec(action).SelectsOnly()) return true;
    const auto& spec = Actions::Spec(action);
    // A first-person pair has nothing to play in first person without its first-person states (no copy installed).
    if (spec.paired.enabled && spec.view.view == View::kFirst && !GraphInjector::HasFirstPersonPair(action)) {
        static std::unordered_set<int> told;
        if (told.insert(action).second)
            logger::warn(
                "[ViewGuard] '{}' is a first-person pair without its first-person copy: it does not start", spec.id);
        return false;
    }
    return MayStart(spec.view, Current());
}
bool FirstPersonPair(int action) { return Current() == CameraView::kFirst && PlaysInFirst(action); }
void ExpectCamera(CameraView to) {
    expected = to;
    expectedAge = 0.0f;
}
void Update(float delta) {
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->Is3DLoaded()) return;
    const auto camera = Current();
    if (zoomCheck) {
        zoomCheck = false;
        if (auto* state = ThirdPerson())
            logger::info("[ViewGuard] third-person zoom a frame later: target={:.3f} current={:.3f}",
                state->targetZoomOffset, state->currentZoomOffset);
    }
    RememberZoom();
    const bool ours = expected != CameraView::kOther && camera == expected;
    if (expected != CameraView::kOther && (ours || (expectedAge += delta) > kExpectLimit))
        expected = CameraView::kOther;

    View view = View::kThird;
    if (Playing(player, view)) {
        run.idle = 0.0f;
        if (!run.active) {
            // The camera it starts from is the baseline; a later change is measured against it.
            const auto before = last;  // the frame before the run
            if (camera != CameraView::kOther) last = camera;
            run = {};
            run.active = true;
            run.view = RunView(view, last);
            // A run right after one we switched plays on in that view: restore after this one.
            run.returnTo = restoreTo;
            restoreTo = CameraView::kOther;
            if (const auto to = SwitchFor(run.view, camera); to != CameraView::kOther) {
                Switch(to);
                // The view the first run of the chain started from is the one to return to.
                if (run.returnTo == CameraView::kOther) run.returnTo = camera;
            } else if (run.view == View::kThird && before == CameraView::kFirst && run.returnTo == CameraView::kOther) {
                // The engine moved the first-person player to third person itself as the pair started, before this
                // update saw the run (11-10, a pair with no first-person states): it returns to first person at its
                // end as one this plugin switched.
                run.returnTo = CameraView::kFirst;
            }
            logger::debug("[ViewGuard] run begins view={} camera={} returnTo={}", Name(run.view), Name(camera),
                run.returnTo == CameraView::kOther ? "none" : Name(run.returnTo));
        }
    } else if (run.active && (run.idle += delta) >= kEndGrace) {
        if (!run.cancelled) restoreTo = run.returnTo;
        drivenSync = true;
        logger::debug("[ViewGuard] run ends view={} cancelled={} restore={}", Name(run.view), run.cancelled,
            restoreTo == CameraView::kOther ? "none" : Name(restoreTo));
        run = {};
    }

    if (camera != CameraView::kOther) {
        if (run.active && !run.cancelled && !ours && CancelsRun(run.view, last, camera)) Cancel(player, camera);
        last = camera;
    }

    if (restoreTo != CameraView::kOther && !run.active) {
        if (camera == restoreTo)
            restoreTo = CameraView::kOther;  // already there (the player went back themselves)
        else if (camera != CameraView::kOther && !PairFeatures::CameraBusy()) {
            const auto to = restoreTo;
            restoreTo = CameraView::kOther;
            logger::info("[ViewGuard] run ended: back to {} person", Name(to));
            Switch(to);
        }
    }
    if (drivenSync && !run.active) SyncDriven(player, camera);
}
void OnGameLoad() {
    run = {};
    last = CameraView::kOther;
    expected = CameraView::kOther;
    expectedAge = 0.0f;
    restoreTo = CameraView::kOther;
    drivenSync = false;  // the graphs are new
}
}
