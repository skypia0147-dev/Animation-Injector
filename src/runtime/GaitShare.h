#pragma once
#include "runtime/MoveHold.h"

#include <algorithm>

// How much of a walk's or a run's own slot a direction ladder shows (core/GaitSplit.h), one per actor, without engine
// headers (runtime and tests).
//
//   walk / run   0 the ladder axis (vanilla's mix), 1 the slot alone. While both gaits have a file made for the split
//                one falls as the other rises, so a change of gait is a straight blend from slot to slot.
//   The walk is its own while the actor walks with such a file, through its stop too. The run is its own while the
//   actor runs and moves; a stop gives it back to the ladder axis as the axis comes down (LadderHold::StopAxis), so
//   the stop is the one the user chose (12-07).
//   Between the two speeds (RunPart) each gait has its part, so the feet step at the speed the actor moves at.
//   Under a lower action (a turn) the run stays as it was, as LadderHold keeps the axis, and through a stand after it.
namespace AnimationInjector {

struct GaitShare {
    float walk = 0.0f, run = 0.0f;
    bool stood = false;  // the stand after a lower action held the run: a key again takes the axis at once

    struct Frame {
        float run = 0.0f;                         // 0 walks, 1 runs or sprints, between: RunPart
        bool moving = false;                      // the actor moves and, the player, has not let go of the movement
        bool walkActive = false;                  // a walk file made for the split is playing
        bool walkMade = false;                    // the actor's walk files are (the last one it played)
        bool runMade = false;                     // the actor's run files are
        bool kept = false;                        // a lower action holds the locomotion
        bool standing = false;                    // the player at Speed 0 with no movement key
        float walkBlend = 0.3f, runBlend = 0.3f;  // seconds into each gait
        float seconds = 0.0f;
        float startRun = -1.0f;  // a start file plays alone (runtime/StartShare.h): its run share
    };

    // How much of a run `speed` is, between the actor's walking and running speeds: an NPC, whose running state does not
    // follow its speed (12-19: 120 with it on), and a stick part of the way. A type with one speed (blocking) walks.
    static float RunPart(float speed, float walkSpeed, float runSpeed) {
        const float low = walkSpeed * 1.05f, high = runSpeed * 0.95f;
        return high > low ? std::clamp((speed - low) / (high - low), 0.0f, 1.0f) : 0.0f;
    }

    // One frame. True when a share changed.
    bool Step(const Frame& f) {
        const float walkBefore = walk, runBefore = run;
        // The cycle is not shown under a start: it takes the gait's own share at once, for when the start ends.
        if (f.startRun >= 0.0f) {
            walk = f.walkMade ? 1.0f - f.startRun : 0.0f;
            run = f.runMade ? f.startRun : 0.0f;
            stood = false;
            return walk != walkBefore || run != runBefore;
        }
        const float blend = f.run >= 0.5f ? f.runBlend : f.walkBlend;
        Move(walk, f.walkActive || (f.moving && f.walkMade) ? 1.0f - f.run : 0.0f, blend, f.seconds);
        if (stood && !f.standing) {
            stood = false;
            if (!f.kept) run = 0.0f;
        }
        if (f.standing && run > 0.0f) stood = true;
        if (!f.kept && !f.standing)
            Move(run, f.moving && f.runMade ? f.run : 0.0f, f.moving ? blend : LadderHold::kStopSeconds, f.seconds);
        run = std::min(run, 1.0f - walk);
        return walk != walkBefore || run != runBefore;
    }

    // A ladder's axis from the ladder axis `mix` and the weights of its walk and run slots (0: it has none).
    float Axis(float mix, float walkSlot, float runSlot) const {
        float out = mix;
        if (walkSlot > 0.0f) out += (walkSlot - mix) * walk;
        if (runSlot > 0.0f) out += (runSlot - mix) * run;
        return out;
    }

private:
    static void Move(float& share, float target, float blend, float seconds) {
        const float step = blend > 0.0f ? seconds / blend : 1.0f;
        share = share < target ? std::min(target, share + step) : std::max(target, share - step);
    }
};

}  // namespace AnimationInjector
