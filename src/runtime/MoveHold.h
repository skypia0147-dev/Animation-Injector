#pragma once

// The locomotion kept under a lower action (runtime/LowerMotion.h), one per actor.
//
// A lower action takes the movement, so the actor's Speed reaches 0 while its legs play. The engine then sends
// moveStop, and the graph below (whose pose the upper body shows) goes to its standing state (12-02, user report: the
// upper body blended with the idle in every weapon's turn; 1HM at about 200 ms, as the lower clip took the movement).
// So while the lower action comes in and plays, the locomotion keeps the Speed it began with and moveStop is kept from
// the graph. Afterwards the actor moves by its own again: the kept moveStop and the moveStart that follows it cancel
// out (the graph never left its locomotion), and an actor that stands still gets the moveStop. A player who lets go of
// the movement keys while it plays stops then: the hold ends and the kept moveStop goes (runtime/PartRunner DriveLower).
namespace AnimationInjector {

struct MoveHold {
    bool holding = false;  // the lower action comes in or plays
    bool kept = false;     // a moveStop the graph did not get
    float speed = 0.0f;

    // The lower action begins to move the actor at `now`. The graph below still moves at the earlier one when a
    // moveStop was kept from it.
    void Begin(float now) {
        if (!kept) speed = now;
        holding = true;
    }
    // Whether a moveStop / moveStart of the actor is kept from its graph.
    bool Stop() {
        if (!holding && !kept) return false;
        kept = true;
        return true;
    }
    bool Start() {
        const bool answered = kept;
        kept = false;
        return answered;
    }
    // Nothing left to keep.
    bool Done() const { return !holding && !kept; }
};

}  // namespace AnimationInjector
