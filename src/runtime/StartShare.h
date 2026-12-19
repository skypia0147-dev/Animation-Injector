#pragma once
#include <algorithm>

// How much of a start file an actor shows (core/LocomotionStart.h), one per actor, without engine headers (runtime and
// tests).
//
//   kReady  the set's locomotion does not play and the actor stands: the tree is set to begin with the start file, the
//           cycle beside it at a thousandth.
//   kRead   it began. The cycle's walk slot, then its run slot, is shown at that thousandth until the file there was
//           read: whether it has a start made for it. A cycle kept on for longer would take another time than 0 as it
//           takes over (12-19: feet 10..60 in a frame).
//   kPlay   the start alone, up to a frame and a half before its end: at the very end its last pose stands still for a
//           frame (12-19: 3 against 1.5). The cycle then begins at 0.
//   kLeave  the gait it changed to has no start: the start gives way over the gait's blend.
//   kOff    the cycle: after the start, without one, or when the locomotion comes back under an actor that moves.
namespace AnimationInjector {

struct StartShare {
    enum class Phase { kOff, kReady, kRead, kPlay, kLeave };
    enum class Read { kNone, kWalk, kRun };    // the cycle slot to show for reading
    static constexpr float kBoth = 0.999f;     // the start, with the cycle just active
    static constexpr float kArmed = 0.1f;      // seconds a start may come after the actor began to move
    static constexpr float kDirect = 0.1f;     // seconds of a start that take a new direction at once
    static constexpr int kReadLimit = 10;      // graph updates a slot is waited for
    static constexpr float kEndFrames = 1.5f;  // frames before the end the cycle takes over
    static constexpr float kNoClip = 1.0e6f;   // Frame::left without a start clip

    Phase phase = Phase::kReady;
    Read reading = Read::kNone;
    float share = kBoth;  // 0 the cycle, 1 the start
    float run = 0.0f;     // 0 the walk's start, 1 the run's
    float age = 0.0f;     // seconds since it began
    float armed = kArmed;
    int frames = 0;  // graph updates a slot has been waited for

    struct Frame {
        bool still = false;                          // Speed 0
        bool active = false;                         // a clip of the set's tree plays
        bool starts = false;                         // a start clip plays
        bool updated = true;                         // and went on: an actor out of sight updates 4 times a second
        bool walkRead = false, runRead = false;      // a cycle file of that gait was read since the tree began
        bool walkPaired = false, runPaired = false;  // and it has a start made for it
        float run = 0.0f;                            // 0 walks, 1 runs: one of them, the nearer
        float left = kNoClip;                        // seconds left of the start
        float gaitBlend = 0.3f;                      // seconds from one gait's start to the other's
        float seconds = 0.0f;
    };

    void Step(const Frame& f) {
        if (!f.active) {
            armed = f.still ? kArmed : std::max(0.0f, armed - f.seconds);
            phase = armed > 0.0f ? Phase::kReady : Phase::kOff;
            share = armed > 0.0f ? kBoth : 0.0f;
            reading = armed > 0.0f ? Read::kWalk : Read::kNone;
            run = f.run;
            age = 0.0f;
            frames = 0;
            return;
        }
        age += f.seconds;
        if (phase != Phase::kOff && !f.starts) End();  // the tree's clips under another parent (sneaking's upper body)
        if (phase == Phase::kReady) {
            phase = Phase::kRead;
            reading = Read::kWalk;
            frames = 0;
        }
        if (phase == Phase::kRead) {
            run = f.run;
            if (f.updated) ++frames;
            if (reading == Read::kWalk) {
                if (!f.walkRead && frames < kReadLimit) return;
                reading = Read::kRun;
                frames = 0;
                return;
            }
            if (!f.runRead && frames < kReadLimit) return;
            reading = Read::kNone;
            if (!Paired(f)) {
                End();
                return;
            }
            phase = Phase::kPlay;
            share = 1.0f;
        } else if (phase == Phase::kPlay || phase == Phase::kLeave) {
            const float step = f.gaitBlend > 0.0f ? f.seconds / f.gaitBlend : 1.0f;
            if (phase == Phase::kPlay && !Paired(f)) phase = Phase::kLeave;
            if (phase == Phase::kLeave)
                share = std::max(0.0f, share - step);
            else
                run = run < f.run ? std::min(f.run, run + step) : std::max(f.run, run - step);
        }
        if (f.left <= f.seconds * kEndFrames || share <= 0.0f) End();
    }

    // The start shows alone: the cycle below it takes the gait's own share for when it takes over.
    bool Playing() const { return phase == Phase::kPlay; }
    // A new direction is taken at once: nothing of the old one shows yet.
    bool Direct() const {
        return phase == Phase::kReady || phase == Phase::kRead || (phase == Phase::kPlay && age < kDirect);
    }

private:
    static bool Paired(const Frame& f) { return f.run >= 0.5f ? f.runPaired : f.walkPaired; }
    void End() {
        phase = Phase::kOff;
        reading = Read::kNone;
        share = 0.0f;
    }
};

}  // namespace AnimationInjector
