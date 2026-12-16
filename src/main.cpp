#include <M5Cardputer.h>
#include <Preferences.h>
#include "screen.hpp"
#include "midi_usb.hpp"
#include "effects.hpp"
#include "tilt.hpp"
#include "speller.hpp"

namespace {
Voice voice;
Keys keys, localKeys;
MidiInput midi;
Controls controls;
KeySender sender;
SongPlayer player;
Effects effects;
Voice loopVoice;
Looper looper;
Tilt tilt;
Speller speller;
int16_t loopBuffer[128];
uint32_t lastTilt=0, lastGlide=0;
Looper::State shownLoop=Looper::Empty;
Preferences store;
bool storeReady=false, lyricsPending=false;
uint32_t lastSound=0;
int shownSong=-1;
Modes shownModes;
bool usbStarted=false, wasReady=false;
VoiceScreen screen;
constexpr int frames = 128;
int16_t buffers[3][frames];
unsigned nextBuffer = 0;
bool speakerReady = false;

void restoreLyrics() {
    storeReady=store.begin("voice",false);
    if (!storeReady || !store.isKey("lyrics")) return;
    uint8_t saved[MidiInput::lyricBytes];
    const size_t size=store.getBytesLength("lyrics");
    if (size<=sizeof(saved) && store.getBytes("lyrics",saved,size)==size) midi.loadLyrics(saved,size);
}

// A flash write stalls audio, so wait for two silent seconds (a song may reload lyrics between
// verses). Writes only when the lyrics differ from what is stored.
void keepLyrics(uint32_t now, bool sounding) {
    if (midi.takeLyricsChanged()) { lyricsPending=true; lastSound=now; }
    if (sounding) lastSound=now;
    if (!lyricsPending || !storeReady || now-lastSound<2000) return;
    lyricsPending=false;
    uint8_t next[MidiInput::lyricBytes], old[MidiInput::lyricBytes];
    const size_t size=midi.saveLyrics(next);
    const size_t stored=store.isKey("lyrics") ? store.getBytesLength("lyrics") : 0;
    if (!size) { if (stored) store.remove("lyrics"); return; }
    if (stored==size && store.getBytes("lyrics",old,size)==size && !memcmp(next,old,size)) return;
    store.putBytes("lyrics",next,size);
}
}

void setup() {
    auto cfg = M5.config();
    cfg.internal_mic = false;
    M5Cardputer.begin(cfg,true);
    screen.begin();
    screen.select(keys);
    restoreLyrics();

    usbStarted=startMidiUsb();
    if (!usbStarted) M5Cardputer.Display.drawString("USB MIDI error", 78, 1);
    voice.begin();
    loopVoice.begin();
    auto& speaker = M5Cardputer.Speaker;
    auto audio = speaker.config();
    audio.sample_rate = Voice::rate;
    audio.dma_buf_len = 128;
    audio.dma_buf_count = 4;
    speaker.config(audio);
    speaker.setVolume(100);
    speakerReady = speaker.begin();
    if (!speakerReady) M5Cardputer.Display.drawString("Speaker error", 10, 32);
}

void loop() {
    if (!speakerReady) { delay(100); return; }
    M5Cardputer.update();
    auto& keyboard = M5Cardputer.Keyboard;
    char held[56];
    size_t count = 0;
    for (const auto& point : keyboard.keyList()) {
        if (count < sizeof(held) && point.x < 14 && point.y < 4 &&
            point.x >= 0 && point.y >= 0)
            held[count++] = keyboard.getKeyValue(point).value_first;
    }
    const int lastNote=keys.soundingNote(), lastVowel=keys.vowel;
    const int lastConsonant=keys.consonant;
    bool lastGlide=keys.palatal;
    const uint32_t now=millis();
    // While spelling, every key is a letter: the instrument sees none of them.
    if (speller.update(held,count,now)) {
        player.stop();
        shownSong=-2; // Redraw the bottom lines.
        if (speller.mode()==Speller::Off) screen.select(Keys{});
        else screen.spell(speller.mode()==Speller::Letters ? "ABC" : "かな");
    }
    if (speller.mode()!=Speller::Off) count=0;
    const int song=controls.update(held,count);
    localKeys.octave=controls.modes.octave;
    localKeys.update(held,count);
    // A note key on the built-in keyboard takes over from a playing song.
    if (song>=0) player.toggle(song,now);
    else if (localKeys.note>=0) player.stop();
    player.tick(now);
    if (controls.loopRecord) looper.record(now);
    if (controls.loopPlay) looper.play(now);
    looper.tick(now, localKeys.soundingNote(), localKeys.vowel);
    const Keys loopKeys=looper.keys();
    const bool imu=M5.Imu.isEnabled();
    if (!controls.modes.tilt) tilt.reset();
    else if (imu && now-lastTilt>=30) {
        lastTilt=now;
        float x, y, z;
        if (M5.Imu.getAccel(&x,&y,&z)) tilt.sample(x,y);
    }
    tilt.glide(now-lastGlide);
    lastGlide=now;
    if (localKeys.localVowelPressed) midi.selectVowel(localKeys.vowel);
    const bool ready=usbStarted && tud_ready();
    if (!ready && wasReady) { midi.disconnect(); sender.reset(); }
    wasReady=ready;
    if (ready) {
        uint8_t packet[4];
        for(int i=0; i<16 && tud_midi_packet_read(packet); ++i) midi.packet(packet);
        uint8_t out[3][4];
        const int n=sender.update(controls.modes.send,localKeys.soundingNote(),localKeys.vowel,out);
        for (int i=0; i<n; ++i) tud_midi_packet_write(out[i]);
    }
    keys=localKeys;
    midi.apply(keys);
    player.apply(keys);
    speller.apply(keys,controls.modes.octave);
    if (controls.modes.vibrato) keys.modulation=std::max(keys.modulation,.8f);
    keys.bend+=tilt.bend;
    keys.modulation=std::max(keys.modulation,tilt.modulation);
    keepLyrics(now, voice.needsAudio(keys) || effects.ringing() || looper.state()==Looper::Playing);
    auto& speaker = M5Cardputer.Speaker;
    for (int i=0; i<2 && (voice.needsAudio(keys) || looper.state()==Looper::Playing || loopVoice.needsAudio(loopKeys) || effects.ringing()) && speaker.isPlaying(0)<2; ++i) {
        auto* pcm = buffers[nextBuffer];
        voice.render(keys, pcm, frames);
        if (looper.active() || loopVoice.needsAudio(loopKeys)) {
            loopVoice.render(loopKeys, loopBuffer, frames);
            mixLoop(pcm, loopBuffer, frames);
        }
        effects.process(controls.modes, keys, pcm, frames);
        if (!speaker.playRaw(pcm, frames, Voice::rate, false, 1, 0)) break;
        nextBuffer = (nextBuffer + 1) % 3;
    }
    // While spelling, the top right shows the letter itself.
    if (speller.mode()==Speller::Off && (keys.soundingNote()!=lastNote || keys.vowel!=lastVowel || keys.consonant!=lastConsonant || keys.palatal!=lastGlide)) screen.select(keys);
    if (player.playing()!=shownSong || controls.modes!=shownModes || looper.state()!=shownLoop) {
        shownSong=player.playing(); shownModes=controls.modes;
        shownLoop=looper.state();
        if (speller.mode()==Speller::Off) screen.footer(shownModes,shownSong,shownLoop,!imu);
        else screen.spellFooter(speller.mode()==Speller::Kana);
    }
    static const char* shownText="";
    if (speller.active() && speller.text()!=shownText) { shownText=speller.text(); screen.spell(shownText); }
    if (!speller.active()) shownText="";
    screen.update(keys, buffers[(nextBuffer + 2) % 3], frames, millis(), controls.modes, player.progress(millis()));
    delay(1);
}
