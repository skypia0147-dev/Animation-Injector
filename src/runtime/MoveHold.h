#pragma once

#include <algorithm>
#include <cmath>

// The locomotion kept under a lower action (runtime/LowerMotion.h), one per actor.
//
// A lower action takes the movement, so the actor's Speed reaches 0 while its legs play. The engine then sends
// moveStop, and the graph below (whose pose the upper body shows) goes to its standing state (12-02, user report: the
// upper body blended with the idle in every weapon's turn; 1HM at about 200 ms, as the lower clip took the movement).
// So while the lower action comes in and plays, the locomotion keeps the Speed it began with and moveStop is kept from
// the graph. Afterwards the actor moves by its own again: the kept moveStop and the moveStart that follows it cancel
// out (the graph never left its locomotion), and an actor that stands still gets the moveStop. A player who lets go of
// the movement keys while it plays stops then: the hold ends, and the graph gets its moveStop kLetGo seconds later or
// as the action leaves, whichever is first (runtime/PartRunner DriveLower). 12-03 user report: a turn played as a stop
// at a stand while the upper body ran on until it ended. 12-05 user report: letting go in a side turn, the upper body
// went to the idle at once while the forward-to-back turn's stayed a moment. Measured: the engine's own moveStop came as
// the keys were let go in the side turn (its clip stands still at the pivot, Speed 36 -> 0) and 0.37 s after it in
// the forward-to-back turn (its clip still moves the actor, Speed 23).
namespace AnimationInjector {

struct MoveHold {
    static constexpr float kLetGo = 0.4f;  // seconds; the forward-to-back turn's own 0.37 s
    bool holding = false;                  // the lower action comes in or plays
    bool lettingGo = false;  // the player let go of the movement keys: a moveStop is still kept, for kLetGo
    bool kept = false;       // a moveStop the graph did not get
    float speed = 0.0f;

    // The lower action begins to move the actor at `now`. The graph below still moves at the earlier one when a
    // moveStop was kept from it.
    void Begin(float now) {
        if (!kept) speed = now;
        holding = true;
        lettingGo = false;
    }
    // The player let go of the movement keys: the locomotion is no longer held (its Speed and Direction are the
    // engine's), the moveStop still is.
    void LetGo() {
        if (!holding) return;
        holding = false;
        lettingGo = true;
    }
    void Release() { holding = lettingGo = false; }
    // Whether a moveStop / moveStart of the actor is kept from its graph.
    bool Stop() {
        if (!holding && !lettingGo && !kept) return false;
        kept = true;
        return true;
    }
    bool Start() {
        const bool answered = kept;
        kept = false;
        return answered;
    }
    // Nothing left to keep.
    bool Done() const { return !holding && !lettingGo && !kept; }
};

// The walk/run speed ladders' axis around a lower action (12-04, user: "in the turn the upper body should keep the run
// it was playing instead of the turn's; nothing else should change"). The ladders read it instead of SpeedSampled
// (core/LocomotionDrive kLadderSpeedVariable). Measured (12-04, a running side turn): the engine's Speed falls to 0
// while the turn plays (0.3 s) and climbs back from 13.6 to 339 in the 0.24 s after it, SpeedSampled with it, so the
// ladders showed the walk clips' arms through both. Per graph, every frame:
//   no lower action, none lately   the axis is SpeedSampled (vanilla)
//   a lower action comes in / plays    the axis stays where it was (the run it began with)
//   after it, while the actor runs and moves and SpeedSampled is still under the axis: it stays, up to kAfter seconds
//   then it comes down to SpeedSampled with time constant kEase (never up: a higher SpeedSampled is taken at once),
//   and once within 1 it is SpeedSampled again.
//   Stopping after it (`standing`: the player at Speed 0 with no movement key; a turn held on its keys also stands
//   for a moment as it ends, and its climb back is the rule above): the axis stays where it is through the stop's
//   cross-fade to the idle, and goes to SpeedSampled at once when a key is pressed again (12-04 user report: letting go of the back key in the
//   forward-to-back turn, the upper body was the idle's long before the turn's legs ended. 1.1.5 kept the run's share
//   while standing; the first LadderHold brought the axis down as the keys were let go, to the slow walk clips, whose
//   arms are nearly the idle's, while moveStop's 0.3 s cross-fade had not begun).
//   Any stop (`letGo`: the player's movement input let go, not autorun; 12-07 user: "I only meant to drop the
//   walk/run split, not the blends of the stop and the direction change"): once SpeedSampled falls under the axis the
//   axis comes down to a quarter of the run (StopAxis) through the slow-down (kStopping, up to kStopLimit) and stays there
//   through the stand, as after an action. A key again
//   before the stand eases it down to SpeedSampled; a higher SpeedSampled is taken at once.
// `timer` lives in the graph (kLadderHoldVariable): > 0 seconds left after the action, kComing coming down, kStanding
// standing after it or a stop, kStopping and below stopping, 0 nothing.
struct LadderHold {
    static constexpr float kAfter = 0.6f;  // seconds; the climb back measured 0.24 s
    static constexpr float kEase = 0.1f;   // seconds
    static constexpr float kComing = -1.0f, kStanding = -2.0f;
    // Stopping: kStopping less the seconds since the stop began (kStopping - timer is its age).
    static constexpr float kStopping = -3.0f;
    static constexpr float kStopLimit = 1.0f;  // seconds; the engine's stop reaches Speed 0 in about 0.25 s
    // A stop's way down, 1.1.5's chosen stop (11-16 "C"; 12-07 user: "leave 25% of the run, 0.2 s, as C did"): the
    // run's share falls linearly, the whole run -> walk in kStopSeconds, and stops at kStopRunShare. Holding the whole
    // run made the stand's cross-fade to the idle longer (12-07 forward stop, hand 4.7 against vanilla's 3.1 a frame);
    // down to the walk (time constant 0.06 s) the user still saw it jump.
    static constexpr float kStopSeconds = 0.2f;
    static constexpr float kStopRunShare = 0.25f;
    // The axis stopping, with `walk` and `run` the actor's steady walking and running Speeds: SpeedSampled while it
    // comes down slower, else down at the run -> walk way per kStopSeconds to walk + kStopRunShare of the way to run,
    // and no lower; never up (a stop from a walk stays where it is).
    static float StopAxis(float axis, float sampled, float walk, float run, float delta) {
        walk = std::max(walk, 1.0f);
        const float span = run > walk ? run - walk : 0.0f;
        const float floor = std::min(axis, walk + kStopRunShare * span);
        const float down = std::max(floor, axis - (span > 0.0f ? span : axis - floor) * delta / kStopSeconds);
        return std::min(axis, std::max(sampled, down));
    }
    static float Step(float axis, float sampled, bool kept, bool runningMoving, bool standing, bool letGo, float walk,
        float run, float delta, float& timer) {
        if (kept) {
            timer = kAfter;
            return axis;
        }
        if (timer == kStanding) {
            if (standing) return axis;
            timer = 0.0f;
            return sampled;
        }
        if (timer != 0.0f && standing) {
            timer = kStanding;
            return axis;
        }
        if (timer <= kStopping) {
            const float age = kStopping - timer + delta;
            if (letGo && age < kStopLimit && sampled <= axis) {
                timer = kStopping - age;
                return StopAxis(axis, sampled, walk, run, delta);
            }
            timer = kComing;  // a key again, or no stop came: down to SpeedSampled (up to it at once)
        }
        if (timer > 0.0f) {
            if (letGo && sampled < axis) {  // the keys let go after the action: a stop, as any stop is
                timer = kStopping;
                return StopAxis(axis, sampled, walk, run, delta);
            }
            timer = std::max(0.0f, timer - delta);
            if (timer > 0.0f && runningMoving && sampled < axis) return axis;
            timer = kComing;
        }
        if (timer < 0.0f) {
            if (sampled >= axis || axis - sampled <= 1.0f) {
                timer = 0.0f;
                return sampled;
            }
            return sampled + (axis - sampled) * std::exp(-delta / kEase);
        }
        // Any stop: the keys let go and SpeedSampled already falling. Measured 12-07 (1HM, front-left): SpeedSampled
        // went 112 -> 0 within 0.12 s of the keys' release while Speed was still 8, and the hand moved 3..5x a running
        // frame's way as the ladder dropped to its lowest slot.
        if (letGo && axis > 1.0f && sampled < axis) {
            timer = kStopping;
            return StopAxis(axis, sampled, walk, run, delta);
        }
        return sampled;
    }
};

}  // namespace AnimationInjector
