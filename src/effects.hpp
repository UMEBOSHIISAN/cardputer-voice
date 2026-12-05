#pragma once
#include "controls.hpp"

// Post-processing after Voice::render. With every mode off the samples are not touched.
class Effects {
public:
    bool ringing() const { return tail > 0; }

    void process(const Modes& modes, const Keys& keys, int16_t* pcm, size_t count) {
        if (modes.chorus && !chorusOn) std::memset(chorusLine, 0, sizeof(chorusLine));
        if (modes.echo && !echoOn) { std::memset(echoLine, 0, sizeof(echoLine)); echoAt = 0; }
        chorusOn = modes.chorus; echoOn = modes.echo;
        const bool overtone = modes.overtone || amount > 0;
        if (!chorusOn && !echoOn && !overtone && !modes.robot) { tail = 0; return; }

        const int note = keys.soundingNote();
        if (note >= 0) {
            // Whistle on the harmonic of the sung note nearest the vowel's second formant.
            static constexpr float second[] = {1175,2240,1360,1770,860};
            const float f0 = midiHz(note) * exp2f(keys.bend/12.f);
            const int top = std::max(3, std::min(16, int(6800.f/f0)));
            const int h = std::max(3, std::min(top, int(second[keys.vowel]/f0 + .5f)));
            targetHz = h*f0;
            if (amount == 0) whistleHz = targetHz;
        }
        // A narrow band-pass lifts that harmonic out of the voice itself, in phase with it.
        float gain = 0, a1 = 0, a2 = 0;
        if (overtone) {
            whistleHz += (targetHz - whistleHz) * std::min(1.f, count*.0012f);
            const float w = 6.2831853f*whistleHz/Voice::rate, alpha = sinf(w)/(2.f*24.f);
            gain = alpha/(1.f+alpha);
            a1 = -2.f*cosf(w)/(1.f+alpha);
            a2 = (1.f-alpha)/(1.f+alpha);
        }
        bool loud = false;
        for (size_t i = 0; i < count; ++i) {
            float x = pcm[i];
            if (modes.robot) {
                // Ring modulation by a 70 Hz triangle.
                carrier += 13633943u;
                const float ramp = carrier*(1.f/4294967296.f);
                x *= 4.f*std::fabs(ramp - .5f) - 1.f;
            }
            if (overtone) {
                amount += ((modes.overtone ? 1.f : 0.f) - amount) * .003f;
                const float band = gain*(x - x2) - a1*y1 - a2*y2;
                x2 = x1; x1 = x; y2 = y1; y1 = band;
                x = x*(1.f - .55f*amount) + band*3.2f*amount;
            }
            if (chorusOn) {
                chorusLine[chorusAt] = clip(x);
                drift += .6f/Voice::rate; if (drift >= 1.f) drift -= 1.f;
                const float a = sinf(6.2831853f*drift), b = sinf(6.2831853f*(drift*2.f+.33f));
                x = .55f*x + .38f*tap(360.f + 90.f*a) + .38f*tap(610.f + 70.f*b);
                chorusAt = (chorusAt+1) % chorusSize;
            }
            if (echoOn) {
                const float old = echoLine[echoAt];
                echoLine[echoAt] = clip(x*.8f + old*.45f);
                x = x*.8f + old*.55f;
                echoAt = (echoAt+1) % echoSize;
            }
            pcm[i] = clip(x);
            if (std::abs(int(pcm[i])) > 8) loud = true;
        }
        if (!modes.overtone && amount < .001f) amount = x1 = x2 = y1 = y2 = 0;
        // Keep rendering silence until the longest delay line has run out.
        if (loud || note >= 0) tail = echoOn || chorusOn ? echoSize + chorusSize : 0;
        else tail = tail > int(count) ? tail - int(count) : 0;
    }
private:
    static int16_t clip(float x) { return int16_t(std::max(-31000.f, std::min(31000.f, x))); }
    float tap(float delay) const {
        float at = chorusAt - delay;
        if (at < 0) at += chorusSize;
        const int i = int(at);
        const float frac = at - i;
        return chorusLine[i%chorusSize]*(1.f-frac) + chorusLine[(i+1)%chorusSize]*frac;
    }
    static constexpr int chorusSize = 1024, echoSize = 6615; // 46 ms and 300 ms
    int16_t chorusLine[chorusSize] = {}, echoLine[echoSize] = {};
    int chorusAt = 0, echoAt = 0, tail = 0;
    bool chorusOn = false, echoOn = false;
    uint32_t carrier = 0;
    float amount = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    float whistleHz = 1000, targetHz = 1000, drift = 0;
};
