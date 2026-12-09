#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Synthesised drum kits for firmware/src/drum_synth.c -> felucca_drumkits.h

Each kit has 16 sounds (lanes), one per white key of the drum track:
KICK SNARE CLAP CHH OHH TOMLO TOMHI CRASH RIDE SHAKER CONGA RIM COWBELL CLAVE KICK2 SNARE2.
A sound is written in musical units (Hz, ms, octaves, dB) and converted to the table indices
the firmware uses (MIDI note + 1/16, DECAY_K and CUTOFF_HZ indices). The level of every sound
(LEVELS, tools/drumkit_levels.json) is measured, not guessed: tests/drum_level.c renders each
sound, and every kit comes out as loud as the others, each lane at its place in the mix.

  tools/gen_drumkits.py OUT.h
"""
import copy
import json
import math
import sys
from pathlib import Path

LANES = ["KICK", "SNARE", "CLAP", "CHH", "OHH", "TOMLO", "TOMHI", "CRASH", "RIDE", "SHAKER",
         "CONGA", "RIM", "COWBELL", "CLAVE", "KICK2", "SNARE2"]
WAVE = {None: 0, "sine": 1, "tri": 2, "square": 3, "fm": 4, "bell": 5}
SRC = {None: 0, "white": 1, "metal": 2, "cym": 3, "chip": 4, "clap": 0x11}
FMODE = {None: 0, "lp": 1, "bp": 2, "hp": 3}
LEVELS_FILE = Path(__file__).with_name("drumkit_levels.json")


def note16(hz):                    # MIDI note and 1/16 semitones
    n = 69 + 12 * math.log2(hz / 440.0)
    n16 = max(0, min(127 * 16 + 15, int(round(n * 16))))
    return n16 >> 4, n16 & 15


def note(hz):
    return max(0, min(127, int(round(69 + 12 * math.log2(hz / 440.0)))))


def dec(ms):                       # DECAY_K: 5 ms .. 4 s, index 0..127
    ms = max(5.0, min(4000.0, ms))
    return int(round(127 * math.log(ms / 5.0) / math.log(800)))


def cut(hz):                       # CUTOFF_HZ: 30 Hz .. 16 kHz
    hz = max(30.0, min(16000.0, hz))
    return int(round(127 * math.log(hz / 30.0) / math.log(16000 / 30)))


STEPS_PER_OCT = 127 / math.log2(16000 / 30)


def S(wave=None, hz=100, bend=0, bt=20, hold=0, decay=100, tlev=110, t2=0.0, t2lev=0, click=0,
      src=None, nlev=0, nhold=0, ndec=50, filt=None, fenv=0.0, hpf=None, chip=None, drive=0, level=0.0):
    """wave/hz: the tone; bend semitones falling over bt ms; hold ms at full, then decay;
    t2: the second partial's ratio (0 = none) and level; click: the attack burst 0..127;
    src: the noise, its level, hold and decay; filt: (mode, Hz, resonance 0..1[, "all"]) on the
    noise (or everything); fenv: octaves the cutoff starts above it, falling with the pitch;
    hpf: Hz of the noise high-pass; chip: Hz of the CHIP noise clock; drive 0..127; level dB"""
    return dict(wave=wave, hz=hz, bend=bend, bt=bt, hold=hold, decay=decay, tlev=tlev, t2=t2,
                t2lev=t2lev, click=click, src=src, nlev=nlev, nhold=nhold, ndec=ndec, filt=filt,
                fenv=fenv, hpf=hpf, chip=chip, drive=drive, level=level)


def enc(s, trim=0.0):
    p, f = note16(s["hz"])
    flt, fcut = 0, 127
    if s["filt"]:
        mode, hz, res = s["filt"][:3]
        flt = FMODE[mode] | (4 if "all" in s["filt"][3:] else 0) | (int(round(res * 31)) << 3)
        fcut = cut(hz)
    lev = int(round(128 + 4 * (s["level"] + trim)))
    v = [WAVE[s["wave"]], SRC[s["src"]], p, f, int(s["bend"]), dec(s["bt"]),
         min(255, int(round(s["hold"] / 2))), dec(s["decay"]), int(s["tlev"]) if s["wave"] else 0,
         int(round(s["t2"] * 32)) if s["t2"] else 0, int(s["t2lev"]), int(s["click"]),
         int(s["nlev"]) if s["src"] else 0, min(255, int(round(s["nhold"] / 2))), dec(s["ndec"]),
         flt, fcut, int(round(s["fenv"] * STEPS_PER_OCT)),
         0 if s["hpf"] is None else cut(s["hpf"]), note(s["chip"]) if s["chip"] else 0,
         int(s["drive"]), max(0, min(255, lev))]
    return v


def kit(base, **mods):
    k = copy.deepcopy(base)
    for lane, ch in mods.items():
        if isinstance(ch, dict) and "wave" in ch:
            k[lane] = ch
        else:
            k[lane].update(ch)
    return k


# ---- base kits ---------------------------------------------------------------------------
K808 = dict(
    KICK=S("sine", 50, 12, 32, 8, 820, 124, click=26, drive=8),
    KICK2=S("sine", 42, 7, 60, 70, 1700, 124, click=14, drive=34),                  # the long boom
    SNARE=S("sine", 185, 3, 14, 0, 120, 96, 1.78, 92, 22, "white", 100, 0, 170, ("hp", 1700, .12)),
    SNARE2=S("tri", 250, 4, 10, 0, 70, 84, 1.5, 60, 30, "white", 96, 0, 120, ("bp", 5200, .3)),
    CLAP=S(None, src="clap", nlev=122, ndec=230, filt=("bp", 1150, .38), hpf=600),
    CHH=S(None, 205, src="metal", nlev=118, ndec=42, filt=("bp", 9200, .42), hpf=6500, click=10),
    OHH=S(None, 205, src="metal", nlev=114, nhold=20, ndec=380, filt=("bp", 9000, .4), hpf=6200),
    TOMLO=S("sine", 98, 6, 60, 10, 420, 118, 1.5, 40, 16, "white", 18, 0, 30, ("lp", 2000, .1)),
    TOMHI=S("sine", 147, 6, 60, 10, 360, 116, 1.5, 40, 16, "white", 18, 0, 30, ("lp", 2600, .1)),
    CRASH=S(None, 205, src="cym", nlev=108, nhold=10, ndec=1800, filt=("hp", 4600, .22)),
    RIDE=S(None, 262, src="metal", nlev=104, ndec=1300, filt=("bp", 5200, .6), hpf=3000, click=12),
    SHAKER=S(None, src="white", nlev=96, nhold=12, ndec=55, filt=("bp", 7200, .3)),
    CONGA=S("sine", 310, 3, 25, 4, 230, 116, 1.5, 30, 24),
    RIM=S("tri", 1700, 0, 5, 0, 22, 92, 1.47, 70, 40, "white", 40, 0, 6, ("bp", 2600, .4, "all")),
    COWBELL=S("bell", 540, 0, 5, 6, 290, 108, filt=("bp", 2600, .5, "all")),
    CLAVE=S("sine", 2500, 0, 5, 0, 48, 108, click=12),
)
K909 = kit(K808,
    KICK=S("sine", 52, 30, 24, 14, 340, 124, click=64, drive=36, src="white", nlev=40, ndec=6,
           filt=("lp", 5000, .1)),
    KICK2=S("sine", 57, 36, 18, 8, 220, 124, click=84, drive=72),
    SNARE=S("tri", 190, 7, 15, 0, 110, 92, 1.6, 70, 30, "white", 116, 0, 220, ("hp", 1000, .1),
            drive=22),
    SNARE2=S("tri", 230, 6, 10, 0, 70, 86, 1.6, 60, 40, "white", 110, 0, 140, ("bp", 6200, .3)),
    CLAP=dict(nlev=124, ndec=290, filt=("bp", 1300, .42), hpf=700),
    CHH=S(None, 230, src="cym", nlev=114, ndec=55, filt=("hp", 8200, .25), hpf=7000, click=12),
    OHH=S(None, 230, src="cym", nlev=110, nhold=20, ndec=460, filt=("hp", 7800, .25), hpf=6800),
    TOMLO=S("sine", 110, 10, 40, 10, 320, 118, 1.5, 36, 22, "white", 26, 0, 30, ("lp", 3000, .1)),
    TOMHI=S("sine", 165, 10, 40, 10, 280, 116, 1.5, 36, 22, "white", 26, 0, 30, ("lp", 3600, .1)),
    CRASH=S(None, 250, src="cym", nlev=110, nhold=10, ndec=1900, filt=("hp", 5000, .2)),
    RIDE=S(None, 300, src="cym", nlev=108, ndec=1500, filt=("bp", 6200, .45), hpf=4000, click=14),
    RIM=S("tri", 1900, 2, 4, 0, 18, 96, 1.47, 60, 48, "white", 60, 0, 6, ("bp", 3000, .4, "all")),
)
K606 = kit(K808,
    KICK=S("sine", 60, 18, 26, 6, 200, 124, click=34, drive=10),
    KICK2=S("sine", 52, 14, 30, 10, 320, 124, click=24, drive=20),
    SNARE=S("tri", 220, 3, 10, 0, 70, 80, 1.7, 50, 24, "white", 104, 0, 120, ("hp", 2500, .15)),
    CHH=S(None, 260, src="metal", nlev=116, ndec=30, filt=("bp", 10000, .45), hpf=8500, click=8),
    OHH=S(None, 260, src="metal", nlev=110, nhold=10, ndec=210, filt=("bp", 9800, .45), hpf=8000),
    TOMLO=S("sine", 150, 4, 30, 6, 190, 114, click=12),
    TOMHI=S("sine", 220, 4, 30, 6, 170, 112, click=12),
    CRASH=S(None, 300, src="metal", nlev=104, ndec=900, filt=("hp", 6000, .3)),
)
KCR78 = kit(K808,
    KICK=S("sine", 65, 8, 20, 4, 170, 120, click=10, filt=("lp", 1800, .2, "all")),
    KICK2=S("sine", 58, 6, 20, 4, 240, 120, click=8, filt=("lp", 1400, .2, "all")),
    SNARE=S("sine", 240, 2, 10, 0, 60, 74, 1.6, 50, 10, "white", 76, 0, 95, ("bp", 3200, .3)),
    SNARE2=S("sine", 300, 2, 8, 0, 40, 70, 1.5, 40, 12, "white", 70, 0, 60, ("bp", 4200, .3)),
    CLAP=S(None, src="white", nlev=92, nhold=8, ndec=140, filt=("bp", 6200, .35), hpf=4000),  # tambourine
    CHH=S(None, 280, src="metal", nlev=106, ndec=25, filt=("bp", 10500, .5), hpf=9000),
    OHH=S(None, 280, src="metal", nlev=100, nhold=6, ndec=160, filt=("bp", 10000, .5), hpf=8500),
    TOMLO=S("sine", 180, 2, 20, 4, 170, 112, click=8),
    TOMHI=S("sine", 260, 2, 20, 4, 150, 110, click=8),
    SHAKER=S(None, src="white", nlev=92, nhold=6, ndec=30, filt=("bp", 8000, .35)),
    CONGA=S("sine", 400, 2, 15, 4, 130, 112, click=14),
    RIM=S("sine", 1600, 0, 5, 0, 30, 100, 1.5, 50, 30),
    COWBELL=S("bell", 800, 0, 5, 4, 160, 104, filt=("bp", 3000, .5, "all")),
)
K707 = kit(K808,                                                # the 80s machines
    KICK=S("sine", 58, 20, 22, 10, 260, 124, click=56, drive=22, src="white", nlev=40, ndec=6,
           filt=("lp", 4500, .1)),
    KICK2=S("sine", 50, 16, 26, 14, 380, 124, click=40, drive=30),
    SNARE=S("tri", 200, 6, 15, 6, 130, 88, 1.62, 70, 36, "white", 112, 10, 270, ("hp", 900, .15),
            drive=30),
    SNARE2=S("tri", 220, 6, 12, 0, 90, 84, 1.62, 60, 40, "white", 112, 0, 200, ("bp", 4800, .3)),
    CLAP=dict(nlev=124, ndec=320, filt=("bp", 1400, .45)),
    CHH=S(None, 240, src="cym", nlev=106, ndec=40, filt=("hp", 8000, .3), hpf=7000, click=10),
    OHH=S(None, 240, src="cym", nlev=102, nhold=20, ndec=320, filt=("hp", 7500, .3), hpf=6800),
    TOMLO=S("sine", 90, 12, 80, 14, 520, 120, 1.5, 40, 24, "white", 22, 0, 40, ("lp", 2500, .1)),
    TOMHI=S("sine", 140, 12, 80, 14, 440, 118, 1.5, 40, 24, "white", 22, 0, 40, ("lp", 3000, .1)),
)
KCHIP = dict(
    KICK=S("square", 70, 30, 40, 4, 130, 104),
    KICK2=S("tri", 60, 36, 50, 10, 220, 116),
    SNARE=S("square", 220, 12, 20, 0, 40, 60, src="chip", nlev=106, nhold=6, ndec=130, chip=1700),
    SNARE2=S(None, src="chip", nlev=108, nhold=4, ndec=90, chip=3500),
    CLAP=S(None, src="chip", nlev=108, nhold=10, ndec=110, chip=2800),
    CHH=S(None, src="chip", nlev=96, ndec=30, chip=11000),
    OHH=S(None, src="chip", nlev=92, nhold=10, ndec=220, chip=10000),
    TOMLO=S("square", 110, 14, 80, 4, 160, 100),
    TOMHI=S("square", 165, 14, 80, 4, 140, 100),
    CRASH=S(None, src="chip", nlev=96, nhold=20, ndec=900, chip=4200),
    RIDE=S("square", 1500, 0, 5, 0, 300, 50, src="chip", nlev=60, ndec=200, chip=12500),
    SHAKER=S(None, src="chip", nlev=84, ndec=45, chip=13000),
    CONGA=S("tri", 330, 5, 30, 4, 120, 110),
    RIM=S("square", 1200, 0, 5, 0, 25, 90),
    COWBELL=S("square", 700, 0, 5, 4, 150, 90),
    CLAVE=S("square", 2000, 0, 5, 0, 35, 90),
)
KFM = dict(
    KICK=S("fm", 55, 40, 30, 8, 220, 120, click=30, drive=30),
    KICK2=S("fm", 48, 30, 40, 20, 420, 120, drive=50),
    SNARE=S("fm", 200, 18, 20, 0, 90, 90, src="white", nlev=90, ndec=140, filt=("bp", 4000, .3)),
    SNARE2=S("fm", 330, 12, 10, 0, 60, 90, src="white", nlev=80, ndec=90, filt=("hp", 3000, .3)),
    CLAP=S(None, src="clap", nlev=118, ndec=180, filt=("bp", 1500, .4), hpf=1000),
    CHH=S("fm", 4200, 0, 5, 0, 30, 70, src="white", nlev=70, ndec=30, filt=("hp", 8000, .2)),
    OHH=S("fm", 4200, 0, 5, 0, 220, 64, src="white", nlev=64, ndec=220, filt=("hp", 7000, .2)),
    TOMLO=S("fm", 120, 30, 120, 6, 260, 110),
    TOMHI=S("fm", 200, 30, 120, 6, 220, 108),
    CRASH=S("fm", 900, 0, 5, 0, 1200, 50, src="cym", nlev=90, ndec=1300, filt=("hp", 4000, .2)),
    RIDE=S("fm", 1300, 0, 5, 0, 900, 60, src="metal", nlev=50, ndec=700, filt=("bp", 6000, .5)),
    SHAKER=S(None, src="white", nlev=80, nhold=8, ndec=50, filt=("bp", 7000, .3)),
    CONGA=S("fm", 330, 12, 40, 4, 160, 108),
    RIM=S("fm", 1500, 4, 5, 0, 25, 96, click=30),
    COWBELL=S("fm", 600, 0, 5, 4, 200, 96),
    CLAVE=S("fm", 2300, 0, 5, 0, 40, 100),
)

# (mod) Kevin's library: synthesised kits after Tame Impala, FKJ and Tycho (the factory kits are gone; the sampled
# kits are drums.c LIBKIT). Names up to 8 characters.
KITS = [
    ("LONERISM", "PSYCH ROCK", 0, kit(K808,                      # (mod) after Tame Impala: dry, dead, squashed
        KICK=S("sine", 58, 16, 22, 10, 260, 124, click=46, drive=96, src="white", nlev=40, ndec=10, filt=("lp", 2600, .15)),
        KICK2=S("sine", 52, 12, 26, 14, 360, 124, click=30, drive=110, filt=("lp", 1500, .2, "all")),
        SNARE=S("tri", 168, 5, 16, 8, 140, 104, 1.6, 70, 26, "white", 104, 10, 150, ("bp", 1500, .3), drive=90),
        SNARE2=S("tri", 180, 4, 14, 4, 110, 96, 1.6, 60, 20, "white", 96, 6, 120, ("bp", 1700, .3), drive=70),
        CLAP=S(None, src="white", nlev=100, nhold=10, ndec=150, filt=("bp", 7200, .35), hpf=4500),   # tambourine
        CHH=S(None, 240, src="cym", nlev=96, ndec=34, filt=("bp", 7600, .35), hpf=6000, click=8),
        OHH=S(None, 240, src="cym", nlev=92, nhold=8, ndec=260, filt=("bp", 7200, .35), hpf=5500),
        TOMLO=S("sine", 88, 10, 50, 14, 420, 124, 1.5, 40, 22, "white", 30, 4, 60, ("lp", 1800, .1), drive=80),
        TOMHI=S("sine", 128, 10, 50, 12, 360, 122, 1.5, 40, 22, "white", 30, 4, 60, ("lp", 2400, .1), drive=80),
        CRASH=S(None, 220, src="cym", nlev=104, nhold=10, ndec=1600, filt=("bp", 5200, .3), hpf=3000),
        RIDE=S(None, 300, src="cym", nlev=90, ndec=1400, filt=("bp", 5600, .45), hpf=3200, click=12),
        SHAKER=S(None, src="white", nlev=90, nhold=10, ndec=60, filt=("bp", 6400, .3)))),
    ("SLOWRUSH", "PSYCH DISCO", 0, kit(K909,                    # four on the floor, dry, a fat clap, shaker 16ths
        KICK=S("sine", 54, 22, 22, 12, 300, 124, click=50, drive=70, src="white", nlev=36, ndec=6, filt=("lp", 3000, .1)),
        SNARE=S("tri", 180, 5, 14, 6, 120, 100, 1.6, 64, 24, "white", 104, 8, 160, ("bp", 1900, .3), drive=70),
        CLAP=dict(nlev=124, ndec=260, filt=("bp", 1200, .4), hpf=650),
        CHH=S(None, 240, src="cym", nlev=98, ndec=36, filt=("bp", 7600, .35), hpf=6200, click=8),
        SHAKER=S(None, src="white", nlev=100, nhold=12, ndec=60, filt=("bp", 6400, .3)))),
    ("GATED TM", "PSYCH ROCK", 0, kit(K707,                    # big gated toms and snare, the 80s through a phaser
        SNARE=S("tri", 190, 6, 15, 30, 90, 100, 1.62, 70, 36, "white", 118, 60, 90, ("hp", 800, .15), drive=50),
        TOMLO=S("sine", 82, 14, 80, 60, 120, 124, 1.5, 40, 24, "white", 40, 40, 80, ("lp", 2200, .1), drive=60),
        TOMHI=S("sine", 120, 14, 80, 50, 110, 122, 1.5, 40, 24, "white", 40, 30, 80, ("lp", 2800, .1), drive=60))),
    ("PSYCH808", "PSYCH POP", 0x13, kit(K808,                   # a dead, squashed 808, a tambourine on CLAP
        KICK=S("sine", 50, 10, 30, 10, 380, 124, click=30, drive=90, filt=("lp", 1600, .15, "all")),
        SNARE=S("tri", 175, 4, 14, 6, 110, 100, 1.6, 64, 20, "white", 100, 8, 140, ("bp", 1600, .3), drive=80),
        CLAP=S(None, src="white", nlev=100, nhold=10, ndec=150, filt=("bp", 7000, .35), hpf=4500),
        CHH=dict(ndec=34, filt=("bp", 7000, .35), hpf=5500))),
    ("FKJ BEAT", "NEO SOUL", 0x13, kit(K909,                   # a soft boom, a crisp rim, a snap on CLAP
        KICK=S("sine", 52, 12, 24, 14, 320, 124, click=34, drive=60, src="white", nlev=50, ndec=8, filt=("lp", 2400, .15)),
        SNARE=S("tri", 200, 4, 12, 4, 100, 88, 1.7, 60, 28, "white", 100, 6, 150, ("bp", 3400, .3), drive=40),
        CLAP=S(None, src="white", nlev=110, nhold=2, ndec=60, filt=("bp", 2400, .5), hpf=1400),       # the snap
        RIM=S("tri", 1800, 0, 5, 0, 26, 100, 1.47, 70, 50, "white", 50, 0, 8, ("bp", 2800, .4, "all")),
        CHH=S(None, 250, src="cym", nlev=100, ndec=30, filt=("bp", 9000, .35), hpf=7000, click=10),
        SHAKER=S(None, src="white", nlev=96, nhold=10, ndec=48, filt=("bp", 7600, .3)))),
    ("FRENCH", "FRENCH HOUSE", 0, kit(K909,                      # filtered house: round kick, open hats, claps
        KICK=S("sine", 50, 20, 26, 12, 360, 124, click=40, drive=50, filt=("lp", 2200, .15, "all")),
        CLAP=dict(nlev=124, ndec=300, filt=("bp", 1100, .4), hpf=600),
        CHH=dict(filt=("hp", 7000, .3), hpf=6000, nlev=104),
        OHH=dict(ndec=300, filt=("hp", 6500, .3), hpf=5800, nlev=104))),
    ("SOULBEAT", "NEO SOUL", 0x24, kit(K808,                    # dusty, round, a cross-stick on SNARE 2
        KICK=S("sine", 50, 8, 30, 14, 420, 124, click=20, drive=40, filt=("lp", 1500, .15, "all")),
        SNARE=S("tri", 185, 4, 14, 6, 130, 90, 1.7, 60, 22, "white", 100, 8, 180, ("bp", 2600, .25), drive=30),
        SNARE2=S("tri", 1600, 0, 5, 0, 26, 96, 1.47, 64, 30, "white", 40, 0, 8, ("bp", 2400, .4, "all")),
        CHH=dict(filt=("bp", 6000, .3), hpf=4500, nlev=100), OHH=dict(filt=("bp", 5800, .3), hpf=4200, nlev=96))),
    ("NEOHOUSE", "DEEP HOUSE", 0, kit(K909,                     # warm, deep, shaker and rim
        KICK=S("sine", 48, 18, 28, 14, 420, 124, click=30, drive=30, filt=("lp", 1800, .1, "all")),
        SNARE=dict(filt=("hp", 1400, .1), ndec=180),
        RIM=S("tri", 1700, 0, 5, 0, 24, 100, 1.47, 70, 40, "white", 40, 0, 6, ("bp", 2400, .4, "all")),
        SHAKER=S(None, src="white", nlev=100, nhold=14, ndec=70, filt=("bp", 6000, .3)))),
    ("LOFI HOP", "LOFI HIPHOP", 0x24, kit(K808,                # (mod) dusty, dark, a fat kick and a soft snare
        KICK=S("sine", 52, 12, 26, 12, 360, 124, click=30, drive=60, src="white", nlev=50, ndec=8, filt=("lp", 1600, .15)),
        KICK2=S("sine", 47, 8, 30, 16, 520, 124, click=14, drive=50, filt=("lp", 900, .1, "all")),
        SNARE=S("tri", 180, 4, 14, 6, 120, 84, 1.7, 60, 24, "white", 104, 8, 190, ("bp", 2200, .25), drive=40),
        SNARE2=S("tri", 190, 4, 12, 0, 70, 70, 1.7, 50, 18, "white", 80, 0, 110, ("bp", 2000, .3)),
        CLAP=dict(filt=("bp", 950, .35), ndec=200),
        CHH=S(None, 220, src="metal", nlev=92, ndec=36, filt=("bp", 5200, .35), hpf=3800, click=6),
        OHH=S(None, 220, src="metal", nlev=88, nhold=10, ndec=240, filt=("bp", 5000, .35), hpf=3600),
        RIDE=dict(filt=("bp", 4000, .5), hpf=2600, nlev=78), CRASH=dict(filt=("bp", 3800, .2), nlev=84),
        SHAKER=S(None, src="white", nlev=80, nhold=8, ndec=50, filt=("bp", 4800, .3)),
        RIM=S("tri", 1500, 0, 5, 0, 26, 86, 1.47, 60, 24, "white", 30, 0, 6, ("bp", 2000, .4, "all")))),
    ("BRUSHES", "BRUSH JAZZ", 0, kit(K808,                       # (mod) brushes: slaps, swishes, a felt kick
        KICK=S("sine", 60, 6, 20, 4, 260, 96, click=10, src="white", nlev=24, ndec=8, filt=("lp", 900, .1)),
        KICK2=S("sine", 54, 4, 20, 6, 380, 90, click=6, filt=("lp", 700, .1, "all")),
        SNARE=S("tri", 200, 1, 10, 0, 40, 30, src="white", nlev=100, nhold=4, ndec=180, filt=("bp", 3000, .15)),
        SNARE2=S(None, src="white", nlev=84, nhold=60, ndec=420, filt=("bp", 2400, .1), hpf=900),     # the swish
        CLAP=S(None, src="white", nlev=80, nhold=2, ndec=90, filt=("bp", 3600, .2), hpf=1200),        # a tap
        CHH=S(None, 300, src="cym", nlev=74, ndec=50, filt=("bp", 7600, .3), hpf=5000),
        OHH=S(None, 300, src="cym", nlev=74, nhold=10, ndec=420, filt=("bp", 7000, .3), hpf=4500),
        RIDE=S(None, 320, src="cym", nlev=86, ndec=2600, filt=("bp", 6000, .35), hpf=3200, click=10),
        CRASH=S(None, 260, src="cym", nlev=90, nhold=10, ndec=2200, filt=("hp", 4200, .2)),
        TOMLO=S("sine", 105, 2, 30, 6, 360, 96, 1.5, 30, 6, "white", 30, 4, 120, ("bp", 1800, .1)),
        TOMHI=S("sine", 150, 2, 30, 6, 300, 94, 1.5, 30, 6, "white", 30, 4, 110, ("bp", 2400, .1)),
        RIM=S("tri", 1500, 0, 5, 0, 26, 80, 1.47, 60, 20, "white", 30, 0, 6, ("bp", 2200, .4, "all")))),
    ("TYCHO808", "TYCHO", 0, kit(K808,                          # a soft, round 808, airy hats, a long kick 2
        KICK=S("sine", 48, 10, 34, 14, 520, 124, click=16, drive=20, filt=("lp", 1200, .1, "all")),
        SNARE=S("sine", 190, 3, 14, 0, 140, 90, 1.78, 80, 16, "white", 96, 0, 220, ("bp", 2800, .2)),
        CHH=S(None, 220, src="metal", nlev=100, ndec=46, filt=("bp", 8000, .35), hpf=6000),
        OHH=S(None, 220, src="metal", nlev=96, nhold=20, ndec=420, filt=("bp", 7600, .35), hpf=5600),
        SHAKER=S(None, src="white", nlev=90, nhold=14, ndec=70, filt=("bp", 6000, .3)))),
    ("LINNDIVE", "TYCHO", 0x13, kit(K707,                       # a LinnDrum-ish machine, a little dusty
        KICK=S("sine", 56, 16, 22, 10, 240, 124, click=46, drive=30, filt=("lp", 3000, .1, "all")),
        SNARE=S("tri", 200, 5, 14, 8, 150, 96, 1.62, 70, 30, "white", 110, 10, 230, ("bp", 2400, .2), drive=30),
        CLAP=dict(nlev=118, ndec=260, filt=("bp", 1300, .45)),
        CHH=dict(filt=("hp", 7200, .3), hpf=6200), OHH=dict(ndec=280, filt=("hp", 7000, .3), hpf=6000))),
    ("CR78 SUN", "TYCHO", 0, kit(KCR78,                         # the rhythm box, warmer
        KICK=S("sine", 60, 8, 20, 6, 220, 120, click=10, filt=("lp", 1500, .2, "all")),
        SNARE=dict(ndec=120, filt=("bp", 2800, .3)))),
    ("AWAKE", "TYCHO", 0, kit(K909,                              # punchy, bright, live-ish electronic
        KICK=S("sine", 54, 26, 22, 12, 300, 124, click=60, drive=40, src="white", nlev=40, ndec=6, filt=("lp", 4200, .1)),
        SNARE=S("tri", 195, 6, 15, 6, 140, 96, 1.6, 70, 30, "white", 116, 8, 240, ("hp", 1100, .1), drive=30),
        RIDE=S(None, 300, src="cym", nlev=104, ndec=1600, filt=("bp", 6000, .45), hpf=3800, click=14))),
    ("COASTAL", "TYCHO", 0, kit(K808,                            # soft and airy: felt kick, brushy snare, shaker
        KICK=S("sine", 52, 8, 30, 10, 360, 120, click=14, drive=10, filt=("lp", 1400, .1, "all")),
        SNARE=S("tri", 210, 2, 10, 0, 60, 50, src="white", nlev=100, nhold=6, ndec=200, filt=("bp", 3000, .15)),
        CHH=S(None, 260, src="cym", nlev=90, ndec=40, filt=("bp", 8000, .3), hpf=6000),
        SHAKER=S(None, src="white", nlev=96, nhold=14, ndec=80, filt=("bp", 6400, .3)))),
    ("EPOCH", "TYCHO", 0, kit(K707,                              # big: a long kick, a roomy snare, gated toms
        KICK=S("sine", 50, 18, 28, 16, 480, 124, click=40, drive=40, filt=("lp", 2400, .1, "all")),
        SNARE=S("tri", 190, 6, 15, 20, 220, 100, 1.62, 70, 36, "white", 118, 30, 320, ("hp", 900, .15), drive=40))),
    ("DUSKMACH", "TYCHO", 0x24, kit(K707,                       # a dusty machine at dusk
        KICK=S("sine", 52, 14, 26, 10, 320, 124, click=30, drive=40, filt=("lp", 1600, .15, "all")),
        SNARE=dict(filt=("bp", 2200, .25), ndec=200),
        CHH=dict(filt=("bp", 6000, .3), hpf=4500, nlev=98), OHH=dict(filt=("bp", 5800, .3), hpf=4200, nlev=94))),
    ("BOC HAZE", "BOARDS", 0x34, kit(K808,                      # crunchy, detuned, hazy
        KICK=S("sine", 50, 10, 30, 12, 380, 124, click=24, drive=60, filt=("lp", 1200, .15, "all")),
        SNARE=S("tri", 170, 6, 16, 8, 160, 96, 1.6, 60, 20, "white", 100, 10, 200, ("bp", 1800, .3), drive=60),
        CHH=dict(filt=("bp", 5000, .3), hpf=3600, nlev=96), OHH=dict(filt=("bp", 4800, .3), hpf=3400, nlev=92))),
    ("VHS BEAT", "BOARDS", 0x25, kit(KCR78,                     # a rhythm box off an old tape
        KICK=S("sine", 58, 8, 24, 8, 260, 120, click=12, drive=30, filt=("lp", 1200, .2, "all")),
        SNARE=dict(filt=("bp", 2200, .3), ndec=140))),
    ("SUNDAY", "FKJ", 0, kit(K808,                               # a light, live-feel kit: rim, shaker, soft hats
        KICK=S("sine", 54, 10, 26, 10, 300, 122, click=26, drive=20, filt=("lp", 2000, .1, "all")),
        SNARE=S("tri", 210, 3, 12, 4, 100, 86, 1.7, 56, 20, "white", 96, 6, 160, ("bp", 3200, .3)),
        RIM=S("tri", 1800, 0, 5, 0, 24, 100, 1.47, 70, 40, "white", 40, 0, 6, ("bp", 2600, .4, "all")),
        CHH=S(None, 260, src="cym", nlev=92, ndec=36, filt=("bp", 8600, .3), hpf=6800))),
    ("ANALOGRM", "TYCHO", 0, kit(K606,                           # a little analog machine, warm toms
        KICK=S("sine", 58, 16, 24, 8, 260, 124, click=30, drive=20),
        TOMLO=S("sine", 110, 6, 50, 6, 280, 116, click=12), TOMHI=S("sine", 160, 6, 50, 6, 240, 114, click=12))),
]
NBASE = len(KITS)


# (2.7) the kicks heard on a small speaker: a 50 Hz sine is felt on a big system, but the FM-1's speaker,
# a phone or earbuds play nothing below ~100 Hz, so only the click was left ("a crackle, very quiet"). The
# sine and triangle kicks get the drive for harmonics up there (100 .. 300 Hz), a pitch sweep at least
# 18 semitones over 34 ms for the attack's body, a softer click; level_drumkits.py lets them peak as the
# sampled kits do and 2.5 dB louder. The 808 BOOM under it all is the same note
PUNCH_DRIVE, PUNCH_BEND, PUNCH_BT, PUNCH_CLICK = 36, 18, 34, 0.6


def punch(k):
    """the kick lanes of kit k, as heard on a small speaker (above)"""
    for lane in ("KICK", "KICK2"):
        d = k[lane]
        if d["wave"] not in ("sine", "tri"):
            continue
        d["drive"] = max(d["drive"], PUNCH_DRIVE)
        d["bend"] = max(d["bend"], PUNCH_BEND)
        d["bt"] = max(d["bt"], PUNCH_BT)
        d["click"] = int(d["click"] * PUNCH_CLICK)
    return k


def main(path):
    levels = json.loads(LEVELS_FILE.read_text()) if LEVELS_FILE.exists() else {}
    L = ["/* generated by tools/gen_drumkits.py */", "#pragma once",
         f"#define DS_NKITS {len(KITS)}u", f"#define DS_NBASE {NBASE}u", "static const dkit_t DS_KITS[DS_NKITS] = {"]
    for name, style, crush, k in KITS:
        k = punch(copy.deepcopy(k))
        assert len(name) <= 8 and len(style) <= 12, name
        L.append(f'    {{"{name}", "{style}", 0x{crush:02X}, {{')
        for lane in LANES:
            v = enc(k[lane], levels.get(name, {}).get(lane, 0.0))
            assert len(v) == 22 and all(0 <= x <= 255 for x in v), (name, lane, v)
            assert -128 <= v[17] <= 127, (name, lane)
            L.append("        {" + ", ".join(str(x) for x in v) + f"}},   /* {lane} */")
        L.append("    }},")
    L.append("};")
    L.append("#define DS_KIT_NAME_LIST " + ", ".join(f'"{k[0]}"' for k in KITS[:NBASE]))   # (mod: the first NBASE)
    L.append("#define DS_KIT_STYLE_LIST " + ", ".join(f'"{k[1]}"' for k in KITS[:NBASE]))
    Path(path).write_text("\n".join(L) + "\n")
    print(f"drum kits: {len(KITS)} synthesised -> {path}")


if __name__ == "__main__":
    main(sys.argv[1])
