#pragma once
#include <algorithm>
#include <cmath>

namespace AnimationInjector::PairStartBlend {
// Both roles consume the same actual clip clock. Pending time never consumes blend.
struct Clock {
    float duration = 0, latest = 0;
    bool began = false;
    void Begin(float seconds) {
        *this = {};
        duration = std::isfinite(seconds) ? std::clamp(seconds, 0.f, 5.f) : 0;
    }
    float Weight(bool playing, float self, float target) {
        if (!playing || !std::isfinite(self) || !std::isfinite(target) || self < 0 || target < 0)
            return began ? Value() : 0;
        began = true;
        latest = std::max(latest, std::min(self, target));
        return Value();
    }
    float Value() const {
        const float t = duration > 0 ? std::clamp(latest / duration, 0.f, 1.f) : 1.f;
        return t * t * (3 - 2 * t);
    }
};
}
