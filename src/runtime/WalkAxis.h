#pragma once
#include <algorithm>

// The ladder axis for a walk made at the <Walk> speed (core/WalkSplit.h), without engine headers (runtime and tests).
//
// The engine's axis (SpeedSampled) is not the speed: it is the place between two slots where the synchronized blend
// moves at the speed. The blend adds strides and durations apart, so with the slower slot's cycle k times the other's
//     speed = (k (1 - f) slow + f fast) / (k (1 - f) + f)
// (12-18, checked with the 11-15 measurements at 80: the run's part forward 0.16, the strafe run's to the side 0.42).
// The engine knows the walk slot by its vanilla speed (39..59, the slot's weight). A walk file made at 120 in that slot
// makes the mix too fast: running backward (165..205, between walk and run) the planted feet slid 56/s instead of 9.
// WalkAxis reads the speed the axis stands for and gives the axis at which the mix with the faster walk moves at it.
namespace AnimationInjector {

// Cycle ratios (walk : next slot): vanilla's walks 1.4..2.0 s, the walks made for <Walk> 0.9..1.2 s, runs about 0.65 s.
inline constexpr float kVanillaWalkCycle = 2.4f;
inline constexpr float kMadeWalkCycle = 1.5f;
// The slot below the walk is the same file at a tenth of its speed.
inline constexpr float kSlowSlot = 0.1f;

// The speed of the blend at `axis` between two slots, and the axis of a speed (its inverse).
inline float MixSpeed(float axis, float slow, float fast, float cycle) {
    const float f = std::clamp((axis - slow) / (fast - slow), 0.0f, 1.0f);
    return (cycle * (1.0f - f) * slow + f * fast) / (cycle * (1.0f - f) + f);
}

inline float MixPart(float speed, float slow, float fast, float cycle) {
    if (speed <= slow) return 0.0f;
    if (speed >= fast) return 1.0f;
    const float a = cycle * (speed - slow);
    return a / (a + fast - speed);
}

// axis: the engine's. walk / next: the weights of the walk slot and the one above it. made: the walk file's own speed.
inline float WalkAxis(float axis, float walk, float next, float made) {
    if (walk <= 0.0f || next <= made + 1.0f || axis >= next || axis <= 0.0f) return axis;
    const float slow = walk * kSlowSlot;
    const float speed = axis >= walk ? MixSpeed(axis, walk, next, kVanillaWalkCycle)
                        : axis > slow ? MixSpeed(axis, slow, walk, 1.0f / kSlowSlot)
                                      : axis;
    if (speed >= made) return walk + (next - walk) * MixPart(speed, made, next, kMadeWalkCycle);
    // Slower than the walk: the walk slot and its tenth, as the engine does it for a walk of `walk`.
    const float own = speed * walk / made;
    return own <= slow ? own : slow + (walk - slow) * MixPart(own, slow, walk, 1.0f / kSlowSlot);
}

}  // namespace AnimationInjector
