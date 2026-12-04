#pragma once
#include <algorithm>
#include <cmath>

// The run's share of a split direction blender (0 the walk clip .. 1 the run clip), without engine headers (tests).
// What it does and why: core/LocomotionDrive.h.
namespace AnimationInjector::Gait {

inline constexpr float kGaitSeconds = 0.2f;                // a stop's way down, for the whole 1 -> 0
inline constexpr float kStopRunShare = 0.25f;              // the share a stopping run keeps
inline constexpr float kWalkEase = 0.12f;                  // time constant of a run easing into a walk
inline constexpr float kRunEase = 0.06f;                   // time constant of a walk easing into a run
inline constexpr float kWalkFrom = 2.2f, kWalkTo = 1.08f;  // walking: Speed / walk speed over which the share falls
inline constexpr float kStopFrom = 1.8f;                   // running: Speed / walk speed below which a stop begins

// The share after `delta` seconds. `running`: the actor's running (or sprinting) state; `speed`: its Speed;
// `walkSpeed`: Actor::GetWalkSpeed(), the steady walking Speed.
inline float NextShare(float share, bool running, float speed, float walkSpeed, float delta) {
    share = std::clamp(share, 0.0f, 1.0f);
    const float step = delta / kGaitSeconds;
    // Standing: the share it stopped with stays through the move-stop cross-fade; one still above the stop's share
    // finishes its way down to it (a stop is over sooner than the share crosses).
    if (speed <= 0.0f) return share > kStopRunShare ? std::max(kStopRunShare, share - step) : share;
    const float ratio = walkSpeed > 1.0f ? speed / walkSpeed : (running ? kWalkFrom : 0.0f);
    float target = 0.0f;
    if (running) {
        target = std::clamp((ratio - 1.0f) / (kStopFrom - 1.0f), kStopRunShare, 1.0f);
        if (target < share) return std::max(target, share - step);  // a stop: linear
    } else
        target = std::clamp((ratio - kWalkTo) / (kWalkFrom - kWalkTo), 0.0f, 1.0f);
    const float next = share + (target - share) * (1.0f - std::exp(-delta / (target > share ? kRunEase : kWalkEase)));
    return std::fabs(next - target) < 0.002f ? target : next;
}

// A bound clip's playback speed: the actor's Speed over the file's own ground speed. The limits are on the Speed, the
// same for every clip, never on a clip's own rate: the clips of one direction blend are synced, Havok steps each by the
// playback speeds of the frame before, and clips whose rates rise by different factors in a frame drift apart. A clip
// that got ahead of the blend's leader was stepped a whole cycle forward, every frame, and sent its foot events each
// time (12-02, a turn action ending: 1HM WalkBackwardLeft, 44.8/s, rose 0.1 -> 0.303 while WalkLeft, 52.9/s, rose 0.1 ->
// 0.256, about 40 foot sounds in 0.2 s; the rates were held at 0.1 one by one).
inline constexpr float kMinRateSpeed = 5.0f, kMaxRateSpeed = 3500.0f;
inline float PlayRate(float speed, float fileSpeed) {
    return std::clamp(speed, kMinRateSpeed, kMaxRateSpeed) / fileSpeed;
}

// The Speed the rates are worked out from (PlayRate, StepScale): the actor's Speed less what a speed buff past `cap`
// adds to the run (12-04, a Nexus comment: a fast run played the animation fast; the user saw the feet slide only at low
// speeds). `speedMult` the actor's SpeedMult, `cap` the SpeedMult the run follows up to (Locomotion.ini
// fMaxRateSpeedMult), `runShare` the gait (0 walk .. 1 run): the walk and every slowdown still follow the Speed. One
// value per actor for every clip of its graphs, as PlayRate's limits are, so the clips of a blend stay in step.
inline float RateSpeed(float speed, float speedMult, float cap, float runShare) {
    if (cap <= 0.0f || speedMult <= cap) return speed;
    return speed / (1.0f + (speedMult / cap - 1.0f) * std::clamp(runShare, 0.0f, 1.0f));
}

// What a bound clip's timestep is multiplied by in an update whose Speed was written `now`, `last` the Speed of the
// update before. The sync of a direction blend works out a clip's timestep as the way it has to go over the playback
// speed of the update before, and the clip goes that timestep at the new one: with the rates rising every frame each
// clip went past its place, and to reach it again it was sent nearly a whole cycle on, in every frame until the rates
// were steady (12-02, unarmed left and right: 208 of 208 such steps were one cycle or less at the rate before, 57 of
// them more at the new one, about 30..49 foot events in 0.25 s). Multiplied, the clip goes the way it was asked to.
// The uniform limits above are what make one factor right for every clip.
inline float StepScale(float last, float now) {
    return std::clamp(last, kMinRateSpeed, kMaxRateSpeed) / std::clamp(now, kMinRateSpeed, kMaxRateSpeed);
}

}  // namespace AnimationInjector::Gait
