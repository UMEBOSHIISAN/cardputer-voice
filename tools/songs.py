"""Generate src/songs.hpp from the demo MIDI files (and the lyrics in their launchers)."""
from pathlib import Path
import re
import struct
import sys
import unicodedata

ROOT = Path(__file__).resolve().parents[1]
SONGS = (("さくらさくら", "SAKURA"), ("君が代", "KIMIGAYO"), ("ふるさと", "FURUSATO"))
ROWS = ("あいうえお", "かきくけこ", "さしすせそ", "たちつてと", "なにぬねの", "はひふへほ",
        "まみむめも", "や　ゆ　よ", "わゐ　ゑを", "らりるれろ", "がぎぐげご", "ざじずぜぞ",
        "だぢづでど", "ばびぶべぼ", "ぱぴぷぺぽ")
SPECIAL = {"し": (15, 1), "ち": (16, 1), "つ": (17, 2), "じ": (18, 1), "ぢ": (18, 1),
           "づ": (11, 2), "ふ": (19, 2), "ん": (20, 2), "っ": (21, 2), "を": (0, 4)}


def morae(text):
    """The subset of mac/VoiceMIDI.swift parseLyrics that the demo lyrics use."""
    table = {k: (c, v) for c, row in enumerate(ROWS) for v, k in enumerate(row) if k != "　"}
    table.update(SPECIAL)
    out, vowel = [], None
    for kana in unicodedata.normalize("NFC", text):
        if kana == "ー":
            out.append((0, vowel))
        elif kana in "ゃゅょ":
            consonant = out[-1][0]
            vowel = {"ゃ": 0, "ゅ": 2, "ょ": 4}[kana]
            out[-1] = (consonant, vowel + (0 if consonant in (15, 16, 18) else 5))
        else:
            out.append(table[kana])
            if out[-1][0] < 20:
                vowel = out[-1][1]
    return out


def sysex(lyrics):
    body = [b for mora in lyrics for b in mora]
    return bytes([0xF0, 0x7D, 0x56, 0x4B, 1, len(lyrics), *body, 0xF7])


def number(data, i):
    value = 0
    while True:
        value = value * 128 + (data[i] & 127)
        i += 1
        if not data[i - 1] & 128:
            return value, i


# Letter names as (mora, milliseconds). A mora is kana, or a (consonant, shape) pair for the
# sounds the kana table cannot spell: di, ti, je, zi.
DI, TI, JE, ZI = (12, 1), (3, 1), (18, 3), (11, 1)
LETTERS = (
    ("え",), ("び",), ("し",), (DI,), ("い",), ("え", "ふ"), ("じ",),
    ("え", "い", "ち"), ("あ", "い"), (JE,), ("け",), ("え", "る"), ("え", "む"), ("え", "ん"),
    ("お",), ("ぴ",), ("きゅ",), ("あ", "る"), ("え", "す"), (TI,), ("ゆ",), ("ぶ", "い"),
    ("だ", "ぶ", "りゅ"), ("え", "っ", "く", "す"), ("わ", "い"), (ZI,))
# The alphabet song (the tune of "Twinkle, Twinkle", public domain): pitch and beats per letter.
TUNE = ((60,1),(60,1),(67,1),(67,1),(69,1),(69,1),(67,2),(65,1),(65,1),(64,1),(64,1),
        (62,.5),(62,.5),(62,.5),(62,.5),(60,2),(67,1),(67,1),(65,2),(64,1),(64,1),(62,2),
        (67,1.5),(67,1.5),(65,2),(64,3))


def spoken(phrase):
    """Note and lyric events for [(pairs, pitch, milliseconds, pause)] phrases."""
    lyrics, timed, at = [], [], 0
    for pairs, pitch, length, pause in phrase:
        share = length / len(pairs)
        for pair in pairs:
            lyrics.append(pair)
            timed.append((round(at), bytes([0x90, pitch, 96])))
            at += share
            timed.append((round(at - 25), bytes([0x80, pitch, 0])))
        at += pause
    return [(0, sysex(lyrics))] + timed


def alphabet():
    assert len(LETTERS) == len(TUNE) == 26
    phrase = []
    for letter, (pitch, beats) in zip(LETTERS, TUNE):
        pairs = letter_pairs(letter)
        phrase.append((pairs, pitch, max(420 * beats, 190 * len(pairs)), 60))
    return spoken(phrase)


def gojuon():
    rows = ("あいうえお", "かきくけこ", "さしすせそ", "たちつてと", "なにぬねの",
            "はひふへほ", "まみむめも", "やゆよ", "らりるれろ", "わをん")
    phrase = []
    for row in rows:
        for i, kana in enumerate(row):
            last = i == len(row) - 1
            phrase.append((morae(kana), (60, 62, 64, 65, 67)[i], 600 if last else 330,
                           260 if last else 40))
    return spoken(phrase)


def letter_pairs(letter):
    return [p for part in letter for p in ([part] if isinstance(part, tuple) else morae(part))]


# One key, one sound: the letters, and the 46 kana in chart order.
KANA = "あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん"


def sounds(name, entries):
    rows = []
    for text, pairs in entries:
        assert 1 <= len(pairs) <= 4
        flat = ",".join(str(b) for pair in pairs for b in pair)
        rows.append(f'    {{"{text}", {len(pairs)}, {{{flat}}}}},')
    return [f"inline constexpr Sound {name}[] = {{", *rows, "};"]


def events(path):
    data = path.read_bytes()
    fmt, tracks, division = struct.unpack(">HHH", data[8:14])
    assert data[:4] == b"MThd" and fmt == 0 and tracks == 1 and not division & 0x8000
    i, end = 22, 22 + struct.unpack(">I", data[18:22])[0]
    millis, tempo, status = 0.0, 500000, 0
    while i < end:
        delta, i = number(data, i)
        millis += delta * tempo / division / 1000
        if data[i] & 128:
            status = data[i]
            i += 1
        if status == 0xFF:
            kind = data[i]
            size, i = number(data, i + 1)
            if kind == 0x51:
                tempo = int.from_bytes(data[i:i + size], "big")
        elif status == 0xF0:
            size, i = number(data, i)
            yield round(millis), bytes([0xF0]) + data[i:i + size]
        else:
            size = 1 if status >> 4 in (0xC, 0xD) else 2
            if status >> 4 in (8, 9, 0xB, 0xE):
                yield round(millis), bytes([status]) + data[i:i + size]
        i += size


def generate():
    lines = ["#pragma once", "// Generated by tools/songs.py from mac/*.mid. Do not edit.",
             "#include <cstdint>", "",
             "struct SongEvent { uint32_t ms; uint16_t offset, size; };",
             "struct Song { const char* label; const SongEvent* events; uint16_t count;",
             "    uint16_t notes; const uint8_t* bytes; };", ""]
    names = []
    sources = []
    for name, label in SONGS:
        found = list(events(ROOT / "mac" / (name + ".mid")))
        launcher = (ROOT / "mac" / (name + "を歌う.command")).read_text(encoding="utf-8")
        lyrics = re.search(r'load\.arguments=\["([^"]+)"\]', launcher)
        if lyrics:
            found.insert(0, (0, sysex(morae(lyrics.group(1)))))
        sources.append((name, label, found))
    sources += [("ABC (generated)", "ABC", alphabet()), ("五十音 (generated)", "AIUEO", gojuon())]
    for index, (name, label, found) in enumerate(sources):
        notes = sum(1 for _, m in found if m[0] >> 4 == 9 and m[2])
        loads = [m for _, m in found if m[0] == 0xF0]
        assert loads and sum(m[5] for m in loads) == notes, (name, notes)
        blob, rows = bytearray(), []
        for ms, message in found:
            rows.append("{%d,%d,%d}" % (ms, len(blob), len(message)))
            blob += message
        lines.append(f"// {name}")
        lines.append(f"inline constexpr uint8_t songBytes{index}[] = {{{','.join(map(str, blob))}}};")
        lines.append(f"inline constexpr SongEvent songEvents{index}[] = {{{','.join(rows)}}};")
        names.append(f'    {{"{label}", songEvents{index}, {len(rows)}, {notes}, songBytes{index}}},')
    lines += ["", "inline constexpr Song songs[] = {", *names, "};",
              f"constexpr int songCount = {len(sources)};", "",
              "struct Sound { const char* text; uint8_t count; uint8_t pairs[8]; };",
              *sounds("letterSounds", [(chr(65 + i), letter_pairs(l)) for i, l in enumerate(LETTERS)]),
              *sounds("kanaSounds", [(k, morae(k)) for k in KANA]), ""]
    return "\n".join(lines)


if __name__ == "__main__":
    target, text = ROOT / "src" / "songs.hpp", generate()
    if "--check" in sys.argv:
        if target.read_text(encoding="utf-8") != text:
            raise SystemExit("src/songs.hpp is stale: run python3 tools/songs.py")
        print("PASS: embedded songs match mac/*.mid")
    else:
        target.write_text(text, encoding="utf-8")
