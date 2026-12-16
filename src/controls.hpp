#pragma once
#include "voice.hpp"

struct Modes {
    bool vibrato = false, chorus = false, overtone = false, echo = false, send = false, robot = false, tilt = false;
    int octave = 0;
    bool any() const { return vibrato || chorus || overtone || echo || send || robot || tilt || octave; }
    bool operator!=(const Modes& o) const {
        return vibrato!=o.vibrato || chorus!=o.chorus || overtone!=o.overtone ||
               echo!=o.echo || send!=o.send ||
               robot!=o.robot || tilt!=o.tilt || octave!=o.octave;
    }
};

// The keys outside the lower row and 1-5. Each acts once per press.
class Controls {
public:
    Modes modes;
    bool loopRecord = false, loopPlay = false; // R and T went down in this update.
    // Returns the song (0..4) whose key went down in this update, or -1.
    int update(const char* held, size_t count) {
        constexpr char table[] = "67890-=qweuirtop";
        unsigned now = 0;
        for (size_t i = 0; i < count; ++i) {
            const char* found = held[i] ? std::strchr(table, held[i]) : nullptr;
            if (found) now |= 1u << (found - table);
        }
        const unsigned pressed = now & ~previous;
        previous = now;
        if (pressed & 1) modes.vibrato = !modes.vibrato;
        if (pressed & 2) modes.chorus = !modes.chorus;
        if (pressed & 4) modes.overtone = !modes.overtone;
        if (pressed & 8) modes.echo = !modes.echo;
        if (pressed & 16) modes.send = !modes.send;
        if ((pressed & 32) && modes.octave > -2) --modes.octave;
        if ((pressed & 64) && modes.octave < 2) ++modes.octave;
        if (pressed & (1u << 10)) modes.robot = !modes.robot;
        if (pressed & (1u << 11)) modes.tilt = !modes.tilt;
        loopRecord = pressed & (1u << 12);
        loopPlay = pressed & (1u << 13);
        for (int s = 0; s < 3; ++s)
            if (pressed & (128u << s)) return s;
        for (int s = 0; s < 2; ++s) // O: alphabet, P: kana chart.
            if (pressed & (1u << (14 + s))) return 3 + s;
        return -1;
    }
private:
    unsigned previous = 0;
};

// Mirrors the built-in keyboard to USB-MIDI (channel 1) while sending is on.
class KeySender {
public:
    // Writes up to three 4-byte USB-MIDI packets and returns how many.
    int update(bool enabled, int note, int vowel, uint8_t (&out)[3][4]) {
        int count = 0;
        auto put = [&](uint8_t cin, uint8_t a, uint8_t b) {
            out[count][0] = cin; out[count][1] = uint8_t(cin << 4);
            out[count][2] = a; out[count][3] = b; ++count;
        };
        const int wanted = enabled ? note : -1;
        if (wanted >= 0 && vowel != lastVowel) {
            static constexpr uint8_t value[] = {0,32,64,96,127};
            put(11, 20, value[vowel]);
            lastVowel = vowel;
        }
        if (wanted != sounding) {
            if (sounding >= 0) put(8, uint8_t(sounding), 0);
            if (wanted >= 0) put(9, uint8_t(wanted), 100);
            sounding = wanted;
        }
        return count;
    }
    void reset() { sounding = -1; lastVowel = -1; }
private:
    int sounding = -1, lastVowel = -1;
};
