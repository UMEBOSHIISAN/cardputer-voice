#pragma once
#include "midi.hpp"
#include "songs.hpp"

// Plays an embedded song through its own MidiInput, so lyrics sent from a computer survive.
class SongPlayer {
public:
    int playing() const { return song; }

    // Pressing the key of the song that is already playing stops it.
    void toggle(int index, uint32_t now) {
        const bool same = index == song;
        stop();
        if (same || index < 0 || index >= songCount) return;
        song = index; next = 0; started = now;
        tick(now);
    }
    void stop() { input.disconnect(); song = -1; }

    void tick(uint32_t now) {
        if (song < 0) return;
        const Song& s = songs[song];
        while (next < s.count && now - started >= s.events[next].ms) {
            const SongEvent& e = s.events[next++];
            input.message(s.bytes + e.offset, e.size);
        }
        if (next == s.count) stop();
    }
    float progress(uint32_t now) const {
        if (song < 0) return 0;
        const float total = songs[song].events[songs[song].count-1].ms;
        return std::min(1.f, (now - started) / total);
    }
    // While a song plays it replaces the notes of the keyboard and USB.
    void apply(Keys& keys) const {
        if (song < 0) return;
        keys.note = -1; keys.midiPitch = -1; keys.consonant = Open; keys.palatal = false;
        input.apply(keys);
    }
private:
    MidiInput input{0x40000000u};
    int song = -1;
    uint16_t next = 0;
    uint32_t started = 0;
};
