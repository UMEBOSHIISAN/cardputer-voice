#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Turns accelerometer readings (in g) into pitch bend and vibrato, relative to the way the
// device was held when tilt was switched on.
class Tilt {
public:
    static constexpr float range = 7.f; // semitones
    float bend = 0, modulation = 0;
    void reset() { ready = false; bend = modulation = targetBend = targetModulation = 0; }
    void sample(float x, float y) {
        if (!ready) { zeroX = x; zeroY = y; ready = true; return; }
        targetBend = shape(x - zeroX)*range;
        targetModulation = std::fabs(shape(y - zeroY));
    }
    // Call every loop: glides toward the last sample with a 70 ms time constant.
    void glide(uint32_t elapsedMs) {
        const float k = std::min(1.f, elapsedMs/70.f);
        bend += (targetBend - bend)*k;
        modulation += (targetModulation - modulation)*k;
    }
private:
    // Dead zone of 0.08 g, full scale at 0.6 g.
    static float shape(float d) {
        const float m = std::min(1.f, std::max(0.f, std::fabs(d) - .08f)/.52f);
        return d < 0 ? -m : m;
    }
    bool ready = false;
    float zeroX = 0, zeroY = 0, targetBend = 0, targetModulation = 0;
};
