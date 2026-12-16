#pragma once
#include "voice.hpp"
#include "songs.hpp"

static_assert(sizeof(kanaSounds)/sizeof(kanaSounds[0]) == 46, "kana chart");

// One key, one sound. Tab walks through: instrument, alphabet, kana.
class Speller {
public:
    enum Mode { Off, Letters, Kana };
    static constexpr uint32_t step = 190, shortest = 330;
    Mode mode() const { return current; }
    const char* text() const { return sound ? sound->text : ""; }
    bool active() const { return sound != nullptr; }

    // Returns true when Tab changed the mode.
    bool update(const char* held, size_t count, uint32_t now) {
        uint64_t down = 0;
        bool tab = false;
        for (size_t i = 0; i < count; ++i) {
            if (held[i] == 0x2b) tab = true;
            const int k = index(held[i]);
            if (k >= 0) down |= 1ull << k;
        }
        const uint64_t pressed = down & ~previous;
        const bool turn = tab && !tabHeld;
        previous = down; tabHeld = tab;
        if (turn) { current = Mode((current+1) % 3); sound = nullptr; return true; }
        if (current == Off) return false;
        if (pressed) {
            for (int k = 0; k < 64; ++k)
                if (pressed & (1ull << k)) { key = k; break; }
            sound = current == Letters ? &letterSounds[key] : &kanaSounds[key];
            started = now; mora = 0; ++attack;
        }
        if (sound) {
            const uint32_t at = now - started;
            const int next = std::min(int(sound->count) - 1, int(at/step));
            if (next != mora) { mora = next; ++attack; }
            // The last mora lasts as long as the key is held.
            const uint32_t minimum = (sound->count - 1)*step + shortest;
            if (at >= minimum && !(down & (1ull << key))) sound = nullptr;
        }
        return false;
    }
    void apply(Keys& keys, int octave) const {
        if (!sound) return;
        const int shape = sound->pairs[mora*2+1];
        keys.midiPitch = 60 + 12*octave;
        keys.consonant = sound->pairs[mora*2];
        keys.vowel = shape % 5;
        keys.palatal = shape >= 5;
        keys.attack = attack;
    }
private:
    // Letters: a..z. Kana: the printable keys from top left to bottom right.
    int index(char c) const {
        if (current == Letters) return c >= 'a' && c <= 'z' ? c - 'a' : -1;
        static constexpr char order[] = "`1234567890-=qwertyuiop[]\\asdfghjkl;'zxcvbnm,.";
        const char* found = c ? std::strchr(order, c) : nullptr;
        return found ? int(found - order) : -1;
    }
    Mode current = Off;
    const Sound* sound = nullptr;
    uint64_t previous = 0;
    bool tabHeld = false;
    int key = 0, mora = 0;
    uint32_t started = 0;
    unsigned attack = 0x10000000u;
};
