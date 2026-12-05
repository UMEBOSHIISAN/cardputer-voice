#pragma once
#include "voice.hpp"

// Records the notes of the built-in keyboard and repeats them on a second voice, so the
// keyboard stays free to sing over the loop.
class Looper {
public:
    enum State { Empty, Armed, Recording, Playing, Stopped };
    static constexpr int capacity = 256;
    static constexpr uint32_t longest = 60000;
    State state() const { return mode; }
    // While a loop exists it is mixed in every block, rests included, so the live level stays put.
    bool active() const { return mode != Empty; }

    // R: start a new recording, or close the running one and play it.
    void record(uint32_t now) {
        if (mode == Recording) { close(now); return; }
        if (mode == Armed) { mode = Empty; return; }
        mode = Armed; count = 0; length = 0; sounding = -1;
    }
    // T: stop or restart. While recording it closes the loop like R.
    void play(uint32_t now) {
        if (mode == Recording) close(now);
        else if (mode == Armed) mode = Empty;
        else if (mode == Playing) { mode = Stopped; sounding = -1; }
        else if (mode == Stopped) start(now);
    }
    // note is a MIDI pitch, or -1 for a rest. Call once per loop.
    void tick(uint32_t now, int note, int vowel) {
        if (mode == Armed) {
            if (note < 0) return; // The loop begins with the first note.
            mode = Recording; started = now; add(0, note, vowel);
        } else if (mode == Recording) {
            const Event& last = events[count-1];
            if (note != last.note || (note >= 0 && vowel != last.vowel)) add(now - started, note, vowel);
            if (count == capacity || now - started >= longest) close(now);
        } else if (mode == Playing) {
            if (now - started >= length) {
                started += length; next = 0; sounding = -1;
                if (now - started >= length) started = now; // Far behind: resynchronize.
            }
            while (next < count && now - started >= events[next].ms) {
                const Event& e = events[next++];
                if (e.note >= 0 && e.note != sounding) ++attack;
                sounding = e.note; shape = e.vowel;
            }
        }
    }
    Keys keys() const {
        Keys k;
        k.vowel = shape; k.attack = attack;
        if (mode == Playing) k.midiPitch = sounding;
        return k;
    }
private:
    struct Event { uint16_t ms; int8_t note; uint8_t vowel; };
    void add(uint32_t ms, int note, int vowel) {
        if (count < capacity) events[count++] = {uint16_t(ms), int8_t(note), uint8_t(vowel)};
    }
    void close(uint32_t now) {
        length = std::min(longest, std::max<uint32_t>(1, now - started));
        start(now);
    }
    void start(uint32_t now) {
        mode = Playing; started = now; next = 0; sounding = -1;
        tick(now, -1, 0);
    }
    Event events[capacity] = {};
    State mode = Empty;
    int count = 0, next = 0, sounding = -1, shape = 0;
    uint32_t started = 0, length = 0;
    unsigned attack = 0x20000000u;
};

// Adds the loop to the live voice. Both are scaled down to leave headroom.
inline void mixLoop(int16_t* live, const int16_t* loop, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        const float x = live[i]*.75f + loop[i]*.6f;
        live[i] = int16_t(std::max(-31000.f, std::min(31000.f, x)));
    }
}
