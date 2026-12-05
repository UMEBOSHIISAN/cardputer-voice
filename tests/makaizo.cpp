#include "../src/effects.hpp"
#include "../src/looper.hpp"
#include "../src/tilt.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

int main() {
    // Black keys give the five semitones, with last-note priority and no vowel change.
    const char* held[] = {"s","d","g","h","j"};
    const int pitch[] = {61,63,66,68,70};
    for (int i = 0; i < 5; ++i) {
        Keys k; k.update(held[i],1);
        assert(k.soundingNote() == pitch[i] && !k.localVowelPressed && k.vowel == 0);
    }
    Keys k; k.update("z",1); k.update("zs",2); assert(k.soundingNote() == 61);
    k.update("z",1); assert(k.soundingNote() == 60);
    k.update("zxcvbnm,sdghj",13); k.update("",0); assert(k.soundingNote() == -1);

    Controls c;
    c.update("u",1); assert(c.modes.robot && c.modes.any());
    c.update("i",1); assert(c.modes.tilt);
    c.update("r",1); assert(c.loopRecord && !c.loopPlay);
    c.update("r",1); assert(!c.loopRecord);
    c.update("t",1); assert(c.loopPlay);

    // Loop: waits for the first note, then repeats with the same timing.
    Looper l;
    l.record(0); l.tick(500,-1,0); assert(l.state() == Looper::Armed);
    l.tick(1000,60,0); l.tick(1200,-1,0); l.tick(1300,64,2); l.tick(1400,-1,2);
    l.record(1500); assert(l.state() == Looper::Playing && l.keys().midiPitch == 60);
    const unsigned first = l.keys().attack;
    for (uint32_t base = 1500; base <= 2500; base += 500) {
        l.tick(base+199,-1,0); assert(l.keys().midiPitch == 60);
        l.tick(base+200,-1,0); assert(l.keys().midiPitch == -1);
        l.tick(base+300,-1,0); assert(l.keys().midiPitch == 64 && l.keys().vowel == 2);
        l.tick(base+400,-1,0); assert(l.keys().midiPitch == -1);
        l.tick(base+500,-1,0); assert(l.keys().midiPitch == 60);
    }
    assert(l.keys().attack > first);
    l.play(3100); assert(l.state() == Looper::Stopped && l.keys().midiPitch == -1);
    l.play(4000); assert(l.state() == Looper::Playing && l.keys().midiPitch == 60);
    l.record(5000); l.record(5001); assert(l.state() == Looper::Empty);
    assert(!l.active());
    Looper r; r.record(0); r.tick(1,60,0); r.tick(100,-1,0); r.record(1001);
    r.tick(1500,-1,0); assert(r.active() && r.keys().midiPitch == -1);
    r.tick(2004,-1,0); assert(r.keys().midiPitch == 60);
    r.tick(2100,-1,0); assert(r.keys().midiPitch == -1); // the period does not drift
    // A full buffer or the time limit closes the recording.
    l.record(0); for (uint32_t t = 1; t < 400; ++t) l.tick(t, t%2 ? 60 : -1, 0);
    assert(l.state() == Looper::Playing);
    Looper longOne; longOne.record(0); longOne.tick(1,60,0); longOne.tick(60001,60,0);
    assert(longOne.state() == Looper::Playing);

    // A second voice shares the tables and sounds the same as the first.
    static Voice a, b; a.begin(); b.begin();
    Keys z; z.update("z",1);
    std::vector<int16_t> x(2048), y(2048);
    a.render(z,x.data(),x.size()); b.render(z,y.data(),y.size()); assert(x == y);
    std::vector<int16_t> loud(64,31000), other(64,31000);
    mixLoop(loud.data(),other.data(),64); assert(loud[0] == 31000);

    // Robot changes the sound, stays bounded and leaves silence silent.
    static Effects fx; Modes m; m.robot = true;
    auto wet = x; fx.process(m,z,wet.data(),wet.size()); assert(wet != x);
    for (size_t i = 0; i < x.size(); ++i) assert(std::abs(int(wet[i])) <= std::abs(int(x[i])) + 1);
    std::vector<int16_t> silent(128,0); Keys rest;
    fx.process(m,rest,silent.data(),silent.size()); for (auto s : silent) assert(s == 0);

    // Tilt: the first sample is zero, small shakes are ignored, large tilts saturate.
    Tilt t; t.sample(.2f,.1f); assert(t.bend == 0);
    t.sample(.25f,.1f); t.glide(30); assert(t.bend == 0 && t.modulation == 0);
    t.sample(1.f,-.9f); t.glide(1); assert(t.bend > 0 && t.bend < .2f);
    for (int i = 0; i < 200; ++i) t.glide(5);
    assert(t.bend > 6.9f && t.bend <= 7.f && t.modulation > .99f);
    t.sample(-.8f,.1f); for (int i = 0; i < 200; ++i) t.glide(5);
    assert(t.bend < -6.9f);
    t.reset(); assert(t.bend == 0 && t.modulation == 0);
    std::puts("PASS: black keys, looper, shared voice tables, robot, tilt");
}
