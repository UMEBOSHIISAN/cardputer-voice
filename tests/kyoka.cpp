#include "../src/effects.hpp"
#include "../src/player.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

static double level(const std::vector<int16_t>& x) {
    double e = 0; for (auto s : x) e += double(s)*s;
    return sqrt(e/x.size());
}
static double harmonic(const std::vector<int16_t>& x, double hz) {
    double a = 0, b = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        double p = i*6.283185307*hz/Voice::rate; a += x[i]*cos(p); b += x[i]*sin(p);
    }
    return hypot(a,b)/x.size();
}

int main() {
    // Controls act once per press and stay in range.
    Controls c;
    assert(c.update("6",1) == -1 && c.modes.vibrato);
    c.update("6",1); assert(c.modes.vibrato);
    c.update("",0); c.update("6",1); assert(!c.modes.vibrato && !c.modes.any());
    for (int i = 0; i < 5; ++i) { c.update("=",1); c.update("",0); }
    assert(c.modes.octave == 2);
    for (int i = 0; i < 9; ++i) { c.update("-",1); c.update("",0); }
    assert(c.modes.octave == -2);
    assert(c.update("w",1) == 1 && c.update("w",1) == -1);
    Keys low; low.octave = -2; low.update("z",1); assert(low.soundingNote() == 36);
    Keys high; high.octave = 2; high.update(",",1); assert(high.soundingNote() == 96);

    // Every effect off: bit-identical audio.
    static Voice voice; voice.begin();
    static Effects fx;
    Keys k; k.update("z",1);
    std::vector<int16_t> dry(8192);
    voice.render(k, dry.data(), dry.size()); voice.render(k, dry.data(), dry.size());
    auto same = dry; fx.process(Modes{}, k, same.data(), same.size());
    assert(same == dry && !fx.ringing());

    // Overtone mode raises the harmonic near the second formant of "i".
    Keys i; i.update("z2",2);
    voice.render(i, dry.data(), dry.size()); voice.render(i, dry.data(), dry.size());
    auto wet = dry; Modes m; m.overtone = true;
    fx.process(m, i, wet.data(), wet.size());
    auto again = dry; fx.process(m, i, again.data(), again.size());
    const double whistle = 261.6256*9;
    assert(harmonic(again,whistle) > 1.5*harmonic(dry,whistle));
    assert(harmonic(again,whistle)/harmonic(again,261.6256) > 4*harmonic(dry,whistle)/harmonic(dry,261.6256));
    // No vowel may lose its target harmonic to cancellation.
    for (const char* held : {"z1","z2","z3","z4","z5"}) {
        Keys v; v.update(held,2);
        std::vector<int16_t> a(8192);
        voice.render(v,a.data(),a.size()); voice.render(v,a.data(),a.size());
        static const int target[] = {4,9,5,7,3};
        Effects f; auto b = a; f.process(m,v,b.data(),b.size()); b = a; f.process(m,v,b.data(),b.size());
        const double hz = 261.6256*target[v.vowel];
        assert(harmonic(b,hz) > 1.2*harmonic(a,hz));
        for (auto s : b) assert(std::abs(int(s)) <= 31000);
    }

    // Chorus and echo: bounded, audible tail, and the tail ends.
    for (int mode = 0; mode < 2; ++mode) {
        Effects one; Modes on; (mode ? on.echo : on.chorus) = true;
        auto x = dry; one.process(on, i, x.data(), x.size());
        assert(x != dry && level(x) > level(dry)*.4);
        for (auto s : x) assert(std::abs(int(s)) <= 31000);
        Keys rest; std::vector<int16_t> silent(128, 0);
        one.process(on, rest, silent.data(), silent.size());
        assert(one.ringing() && level(silent) > 1);
        int blocks = 0;
        while (one.ringing()) {
            std::fill(silent.begin(), silent.end(), 0);
            one.process(on, rest, silent.data(), silent.size());
            assert(++blocks < 4000);
        }
        std::vector<int16_t> off(128, 0);
        one.process(Modes{}, rest, off.data(), off.size()); assert(level(off) == 0);
    }

    // Key sender: vowel, note on, legato change, release, and disabling while held.
    KeySender s; uint8_t out[3][4];
    assert(s.update(false,60,0,out) == 0);
    assert(s.update(true,60,2,out) == 2 && out[0][2] == 20 && out[0][3] == 64 && out[1][0] == 9 && out[1][2] == 60);
    assert(s.update(true,60,2,out) == 0);
    assert(s.update(true,62,2,out) == 2 && out[0][0] == 8 && out[0][2] == 60 && out[1][2] == 62);
    assert(s.update(false,62,2,out) == 1 && out[0][0] == 8 && out[0][2] == 62);

    // Lyrics survive a save/load round trip; bad data is rejected.
    MidiInput source, restored;
    const uint8_t phrase[] = {0xf0,0x7d,'V','K',1,2,1,0,9,2,0xf7};
    source.message(phrase,sizeof(phrase));
    assert(source.takeLyricsChanged() && !source.takeLyricsChanged());
    uint8_t saved[MidiInput::lyricBytes];
    const size_t size = source.saveLyrics(saved);
    assert(size == 4 && restored.loadLyrics(saved,size));
    const uint8_t bad[] = {99,0};
    assert(!restored.loadLyrics(bad,2) && !restored.loadLyrics(saved,3));
    const uint8_t on[] = {0x90,60,100}; restored.message(on,3);
    Keys got; restored.apply(got); assert(got.consonant == K && got.vowel == 0);

    // Each embedded song starts every note once and then stops by itself.
    for (int n = 0; n < songCount; ++n) {
        SongPlayer p; p.toggle(n, 1000);
        unsigned last = 0x40000000u; unsigned notes = 0; uint32_t t = 1000;
        while (p.playing() >= 0) {
            Keys now; p.apply(now);
            if (now.midiPitch >= 0 && now.attack != last) { notes += now.attack - last; last = now.attack; }
            p.tick(++t);
            assert(t < 200000);
        }
        // The player keeps its attack counter between songs; a new player starts from the base.
        assert(notes == songs[n].notes);
        p.toggle(n, 5); assert(p.playing() == n); p.toggle(n, 6); assert(p.playing() == -1);
    }
    std::puts("PASS: controls, octave range, dry bypass, overtone/chorus/echo, key sender, stored lyrics, embedded songs");
}
