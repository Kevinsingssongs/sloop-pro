/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* GM drum part (track 4): the SAMPLE engine's KIT set (General MIDI percussion map,
 * tools/gen_samples.py GM_KIT), played by its step pattern, the keys when track 4
 * is selected, and its own MIDI channel (GLO -> DRUMS, default 10). Its own voices
 * (outside the parts' voice budget). One-shots: note-offs are ignored; a closed or
 * pedal hi-hat chokes the open one. LEVEL / REV / DLY: GLO > DRUMS (G_DRLVL, G_DRREV, G_DRDLY);
 * PAN and MUTE: the drum track's P_PAN / P_MUTE. Rendered from the audio ISR. */
#define NDRUM 6
#include "drum_synth.c"       /* synthesised kits (DS_KITS) */
/* P_E0 was unused on the drum track: it holds the kit. 0..4: the GM sample kit and its four
 * treatments (as before: old projects keep their kit), 5..: the synthesised kits, then (2.4) USR1..USR4:
 * a user sample slot as a kit (the web editor's DRUM KIT: a sound per lane, zone lo..hi = the lane's note),
 * and USR3+4: one kit over the slots USR3 and USR4 (a lane's sound in either) */
/* (mod) Kevin's library: 32 kits after Tame Impala, FKJ and Tycho, the factory kits gone. Kits 0 .. DRUM_SAMPLED - 1
 * play the GM sample kit (the CC0 acoustic recordings) treated; DRUM_SAMPLED .. DRUM_USR - 1 are synthesised
 * (gen_drumkits.py); then your kits (USR1..USR4, USR3+4, SYN1..SYN4). LIBKIT: each library kit's treatment */
#define DRUM_SAMPLED 11u
#define DRUM_USR (DRUM_SAMPLED + DS_NKITS)
#define DRUM_PAIR (DRUM_USR + SMP_USER_SLOTS)   /* USR3+4: one kit in two slots (the editor splits it), ~15 s */
#define DRUM_SYN (DRUM_PAIR + 1u)                /* SLOOP 2.5: SYN1..SYN4, your synthesised kits (drum_synth.c dsu) */
#define DRUM_KITS (DRUM_SYN + DSU_N)
/* a library kit: the sample kit's tuning (the kicks, the rest: semitones), its low-pass (a one-pole, >> lp), bit depth
 * (the low bits dropped), drive (into a soft clip, x (1 + drv / 4)) and a shorter body (tight: the level falls a
 * 2^-tight each 2048 samples); a lane may play another GM note (map, 0 = its own) and the GHOST lane plays at a third
 * of the velocity (ghost notes; 0xFF none). For the synthesised kits only map and ghost count */
typedef struct {
    int8_t ktune, tune;
    uint8_t lp, bits, drv, tight, ghost;
    uint8_t map[16];
} libkit_t;
static const libkit_t LIBKIT[DRUM_SAMPLED + DS_NKITS] = {
    /* the sample kit: lanes KICK, KICK 2, SNARE, CLAP, HAT, OPEN HAT, PEDAL, RIM, SNARE 2, LOW TOM, HI TOM, CRASH,
     * RIDE, SHAKER, CONGA, COWBELL; tambourine 54, shaker 82, side stick 37, snare 38 */
    {-4, -3, 1, 0, 10, 0, 8, {[3] = 54, [8] = 38, [13] = 54}},     /* IMPALA: low, dead, squashed, tambourines */
    {-2, -2, 0, 0, 6, 1, 8, {[8] = 38, [13] = 82}},                /* CURRENTS: tight, punchy, driven */
    {-1, -1, 1, 0, 3, 0, 8, {[3] = 54, [8] = 38, [13] = 54}},      /* INNERSPK: the 60s, warm, a tambourine */
    {1, 1, 0, 0, 2, 1, 8, {[8] = 37, [13] = 82}},                  /* FKJ LIVE: crisp, SNARE 2 a ghosted side stick */
    {0, 0, 0, 0, 4, 2, 8, {[8] = 38, [13] = 82}},                  /* FKJ PCKT: very tight, in the pocket */
    {-1, -1, 1, 0, 2, 1, 8, {[8] = 38, [13] = 82, [15] = 54}},     /* NEO SOUL: warm and tight, tambourine on COWBELL */
    {-1, -1, 1, 0, 0, 0, 8, {[8] = 38, [13] = 82}},                /* TYCHO LV: warm, open */
    {-2, -2, 2, 0, 0, 0, 8, {[8] = 38, [13] = 82}},                /* DIVE KIT: very warm */
    {-2, -1, 1, 0, 0, 0, 8, {[8] = 38, [13] = 54}},                /* FOLK: warm, a tambourine on SHAKER */
    {-3, -2, 1, 9, 0, 0, 8, {[8] = 38, [13] = 82}},                /* LOFI KIT: low, dark, 7-bit */
    {-1, -1, 1, 8, 4, 0, 8, {[8] = 38, [13] = 82}},                /* TAPE KIT: a cassette, a little driven */
    /* the synthesised kits, in gen_drumkits.py's order (SNARE 2 a ghost of the snare unless it is its own sound) */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* LONERISM */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* SLOWRUSH */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* GATED TM */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* PSYCH808 */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* FKJ BEAT */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* FRENCH */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* SOULBEAT: SNARE 2 its cross-stick */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* NEOHOUSE */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* LOFI HOP */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* BRUSHES: SNARE 2 the swish */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* TYCHO808 */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* LINNDIVE */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* CR78 SUN */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* AWAKE */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* COASTAL */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* EPOCH */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* DUSKMACH */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* BOC HAZE */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* VHS BEAT */
    {0, 0, 0, 0, 0, 0, 8, {[8] = 38}},    /* SUNDAY */
    {0, 0, 0, 0, 0, 0, 0xFF, {0}},        /* ANALOGRM */
};
_Static_assert(DS_NKITS == 21u && DRUM_SAMPLED + DS_NKITS == 32u, "(mod) the library: 32 kits");
static const char *const DRUM_KIT_NAMES[] = {"IMPALA", "CURRENTS", "INNERSPK", "FKJ LIVE", "FKJ PCKT", "NEO SOUL",
                                             "TYCHO LV", "DIVE KIT", "FOLK", "LOFI KIT", "TAPE KIT", DS_KIT_NAME_LIST,
                                             "USR1", "USR2", "USR3", "USR4", "USR3+4",
                                             "SYN1", "SYN2", "SYN3", "SYN4"};
static const char *const DRUM_KIT_STYLES[] = {"PSYCH ROCK", "PSYCH POP", "60S PSYCH", "NEO SOUL", "NEO SOUL", "NEO SOUL",
                                              "TYCHO", "TYCHO", "FOLK", "LOFI HIPHOP", "CASSETTE", DS_KIT_STYLE_LIST,
                                              "YOUR KIT", "YOUR KIT", "YOUR KIT", "YOUR KIT", "BIG KIT",
                                              "YOUR SYNTH", "YOUR SYNTH", "YOUR SYNTH", "YOUR SYNTH"};
static const libkit_t *libkit_of(uint32_t kit) { return kit < DRUM_USR ? &LIBKIT[kit] : 0; }
_Static_assert(sizeof(DRUM_KIT_NAMES) / sizeof(DRUM_KIT_NAMES[0]) == DRUM_KITS, "a name per kit");
static uint32_t drum_kit(void) { return (uint32_t)clamp(TDRUM->p[P_E0], 0, DRUM_KITS - 1); }
/* (mod) each kit's pad layout: every pad's colour and the sound it plays (pads only; the keys and the steps keep the
 * lanes), and the effects' pans (fx.c: each track's reverb, the delay's and the chorus' return). Settings of the
 * keyboard, kept in their own flash object (project.c kitlay_boot / kitlay_save, SMK-37). A pad's sound is kept as
 * lane ^ pad, a colour as an index (0: the kit's own orange), so all zeros is the layout as it always was */
#define KL_NCOL 12u
#define KL_NFAV 128u                           /* (mod) favourites of each kind: eight pages of 16 */
typedef struct {
    uint32_t magic;
    uint8_t col[DRUM_KITS][8];                 /* 16 nibbles: KL_RGB index */
    uint8_t map[DRUM_KITS][8];                 /* 16 nibbles: the pad's lane ^ the pad */
    int8_t rvpan[NTRK];                        /* each track's reverb, -7 (left) .. 0 (as before) .. +7 (right) */
    int8_t dlypan, chopan;                     /* the delay's and the chorus' return, the same range */
    uint8_t rsv[2];
    /* (LAY4) the favourites, all KL_NFAV of each (ui.c fav, kfav: copied in at a save, out at power-on), their colours */
    uint16_t fav[KL_NFAV];
    uint8_t kfav[KL_NFAV];
    uint8_t fcol[KL_NFAV / 2u], kcol[KL_NFAV / 2u];   /* a nibble a favourite: KL_RGB index, 0 its kind's own */
    uint32_t crc;
} kitlay_t;
#define KITLAY_MAGIC 0x3559414Cu                /* "LAY5": (mod) Kevin's library (an older one: everything starts over,
                                                * its kits and favourites were the factory's) */
static kitlay_t kitlay;
static uint8_t kitlay_dirty;                   /* changed since written */
static volatile uint8_t kl_hit;
/* (mod) the mod wheel on a track: 0 vibrato (as before), 1 the filter (voice.c); a bit a track, set by a sound that asks
 * for it (preset_t x: X_MWF; a user preset: up_rec_t p[UP_PMAX - 1]) and on the LFO 2 page, kept in kitlay.rsv[0] */
static uint8_t mw_filt;
static int mw_set(uint32_t ti, int on)            /* 1: changed (to be saved) */
{
    uint8_t m = (uint8_t)(on ? mw_filt | 1u << (ti & 7u) : mw_filt & ~(1u << (ti & 7u)));
    if (m == mw_filt)
        return 0;
    mw_filt = m;
    kitlay.rsv[0] = m;
    kitlay_dirty = 1;
    return 1;
}                /* the last pad hit in DRUM KIT, + 1 (seq.c; 0: none since the UI read it) */
static const uint8_t KL_RGB[KL_NCOL][3] = {    /* the pads' colours: the kit's orange (the drum track's), then 11 */
    {255, 98, 26}, {255, 20, 20}, {255, 150, 0}, {255, 230, 0}, {150, 255, 0}, {0, 220, 60},
    {0, 220, 180}, {0, 190, 255}, {30, 60, 255}, {150, 40, 255}, {255, 40, 160}, {200, 200, 200}};
static const char *const KL_COLN[KL_NCOL] = {"auto", "red", "orange", "yellow", "lime", "green",
                                             "teal", "cyan", "blue", "purple", "pink", "white"};
static uint32_t kl_nib(const uint8_t *a, uint32_t c) { return (uint32_t)(a[(c >> 1) & 7u] >> ((c & 1u) * 4u)) & 15u; }
static void kl_setnib(uint8_t *a, uint32_t c, uint32_t v)
{
    uint32_t sh = (c & 1u) * 4u;
    a[(c >> 1) & 7u] = (uint8_t)((a[(c >> 1) & 7u] & ~(15u << sh)) | (v & 15u) << sh);
}
static uint32_t kl_lane(uint32_t kit, uint32_t pad) { return (kl_nib(kitlay.map[kit % DRUM_KITS], pad) ^ pad) & 15u; }
static uint32_t kl_pad_of(uint32_t kit, uint32_t lane)        /* the pad that plays lane (the inverse) */
{
    uint32_t p;
    for (p = 0; p < 16u; p++)
        if (kl_lane(kit, p) == (lane & 15u))
            return p;
    return lane & 15u;
}
static uint32_t kl_col(uint32_t kit, uint32_t pad)
{
    uint32_t c = kl_nib(kitlay.col[kit % DRUM_KITS], pad);
    return c < KL_NCOL ? c : 0u;
}
static void kl_set_col(uint32_t kit, uint32_t pad, uint32_t c)
{
    kl_setnib(kitlay.col[kit % DRUM_KITS], pad, c < KL_NCOL ? c : 0u);
    kitlay_dirty = 1;
}
static void kl_set_lane(uint32_t kit, uint32_t pad, uint32_t lane)   /* pad plays lane; the pad that had it, pad's old one */
{
    uint32_t q = kl_pad_of(kit, lane), old = kl_lane(kit, pad);
    kl_setnib(kitlay.map[kit % DRUM_KITS], q & 15u, (old ^ q) & 15u);
    kl_setnib(kitlay.map[kit % DRUM_KITS], pad & 15u, (lane ^ pad) & 15u);
    kitlay_dirty = 1;
}
static void kl_reset_layout(uint32_t kit)
{
    memset(kitlay.col[kit % DRUM_KITS], 0, 8);
    memset(kitlay.map[kit % DRUM_KITS], 0, 8);
    kitlay_dirty = 1;
}
static int kl_valid(const kitlay_t *k)          /* every kit's pads a permutation of the 16 sounds, pans in range */
{
    uint32_t kit, p, seen;
    for (kit = 0; kit < DRUM_KITS; kit++) {
        for (p = 0, seen = 0; p < 16u; p++)
            seen |= 1u << ((kl_nib(k->map[kit], p) ^ p) & 15u);
        if (seen != 0xFFFFu)
            return 0;
    }
    for (p = 0; p < NTRK; p++)
        if (k->rvpan[p] < -7 || k->rvpan[p] > 7)
            return 0;
    return k->dlypan >= -7 && k->dlypan <= 7 && k->chopan >= -7 && k->chopan <= 7;
}
#define DRUM_DEFAULT_KIT 0u             /* (mod) power-on: IMPALA */

static struct {
    voice_t v[NDRUM];
    uint32_t age;
    int16_t set;                 /* SMP_SETS index of "PERC" (GM map), -1 = none */
    int32_t tail;                /* declick: the last output of cut voices, decaying */
    int32_t peak;                /* largest |output| since the UI last looked (TRACKS meter) */
    uint8_t kit[NDRUM];
    int32_t filter[NDRUM], env[NDRUM], denv[NDRUM];   /* denv (2.7): the DECAY's fade, Q15 */
    uint16_t dk[NDRUM];          /* (2.7) its factor a sample (DECAY_K), 0: none */
    uint8_t synth[NDRUM];        /* the voice plays a synthesised kit (ds[]) */
    dsv_t ds[NDRUM];
    volatile uint16_t hits;      /* bit per lane hit since the UI last looked (pads, key LEDs) */
    volatile uint8_t kick;       /* a kick was hit (fx.c DUCK) */
    int32_t a0, a1;              /* the drum track's mute / solo attenuation over this block (fx.c), Q15, 0 = heard */
    int32_t glv, ggl, ggr;       /* (2.7) LEVEL and PAN as last mixed: a change glides (~3 ms, fx.c mix_glide) */
    uint8_t gon;
} drums = {.set = -2};

static int32_t ds_buf[CTL];

/* (2.7) LEVEL and PAN glide: a knob's detent (or a new sound's trim) moves a quarter of the way each block of CTL
 * samples (0.73 ms), ~3 ms in all, instead of a step a detent (after JIANT FM 0.6.8, github.com/juanjiant-bit/JIANT:
 * "LEVEL and PAN glide (~3 ms) instead of stepping at each knob move"). The last few units: at once */
static int32_t mix_glide(int32_t from, int32_t to)
{
    int32_t d = to - from;
    return d <= 8 && d >= -8 ? to : from + d / 4;
}

static int32_t drum_set(void)
{
    uint32_t i;
    if (drums.set == -2) {
        drums.set = -1;
        for (i = 0; i < SMP_NSETS; i++)
            if (str_eq(SMP_SETS[i].name, "PERC"))
                drums.set = (int16_t)i;
    }
    return drums.set;
}

/* ------------------------------------------------------------ lanes --- */
/* The drum track's 16 sounds, one per white key, F3 (kick) .. G5 (cowbell): kicks, snare and clap,
 * the hi-hats, rim and a second snare, the toms, the cymbals, the percussion. Each plays a GM note
 * (the sampled kits: their samples; the synthesised kits: drum_synth.c DS_MAP). A black key plays
 * the lane of the white key left of it (two fingers on one sound). */
static const uint8_t LANE_NOTE[DRUM_LANES] = {36, 35, 38, 39, 42, 46, 44, 37, 40, 43, 48, 49, 51, 70, 63, 56};
static const char *const LANE_NAME[DRUM_LANES] = {
    "KICK", "KICK 2", "SNARE", "CLAP", "HAT", "OPEN HAT", "PEDAL", "RIM",
    "SNARE 2", "LOW TOM", "HI TOM", "CRASH", "RIDE", "SHAKER", "CONGA", "COWBELL"};
/* (mod) a pad's colour by its sound's kind, in every kit (a colour picked on the PADS page wins): kicks red, snares and
 * the rim yellow, the clap orange, the hi-hats cyan, the toms green, the cymbals purple, the percussion pink */
static const uint8_t LANE_COL[DRUM_LANES] = {1, 1, 3, 2, 7, 7, 7, 3, 3, 5, 5, 9, 9, 10, 10, 10};
static const uint8_t *kl_rgb(uint32_t kit, uint32_t pad)
{
    uint32_t c = kl_col(kit, pad);
    return KL_RGB[c ? c : LANE_COL[kl_lane(kit, pad) & 15u]];
}
static const char *const LANE_SHORT[DRUM_LANES] = {           /* 5 characters: tiles, dials */
    "kick", "kick2", "snare", "clap", "hat", "open", "pedal", "rim",
    "snr 2", "tom l", "tom h", "crash", "ride", "shake", "conga", "bell"};
/* a GM note (MIDI in, old projects) -> its lane: the nearest sound of the 16 (35..81; below: kick, above: shaker) */
static const uint8_t LANE_OF_GM[81 - 35 + 1] = {
    /* 35 */ 1, 0, 7, 2, 3, 8, 9, 4, 9, 6,
    /* 45 */ 9, 5, 10, 10, 11, 10, 12, 11, 12, 13,
    /* 55 */ 11, 15, 11, 13, 12, 14, 14, 14, 14, 14,
    /* 65 */ 14, 14, 15, 15, 13, 13, 15, 15, 13, 13,
    /* 75 */ 7, 7, 7, 14, 14, 15, 15};
/* SLOOP 2.7, the DRUMS screen's SOUND page: each of the 16 sounds' TUNE (-8 .. +7 semitones) and DECAY (-4 .. +3,
 * 0 as the kit has it), on every kit; kept with the project and each section (project.c: in the drum track's free
 * engine values) */
#define DRUM_TUNE_MIN (-8)
#define DRUM_TUNE_MAX 7
#define DRUM_DEC_MIN (-4)
#define DRUM_DEC_MAX 3
static int8_t drum_tune[DRUM_LANES], drum_dec[DRUM_LANES];
/* (mod) each sound's PAN on the SOUND page (KNOB 4): -7 (left) .. 0 (centre, as before) .. +7 (right), on top of the
 * drum track's PAN; kept with the project and each section (project.c drum_pan_put). With the SLICER on the drums the
 * kit is mixed mono first (slicer.c), and the sounds' pans are not heard */
#define DRUM_PAN_MIN (-7)
#define DRUM_PAN_MAX 7
static int8_t drum_pan[DRUM_LANES];
static const uint8_t DK_SMP[4] = {47, 60, 74, 87};   /* a sample's DECAY -4 .. -1: -60 dB in 60, 120, 250, 500 ms */
#define DRUM_CLICK(n) ((n) == 76u || (n) == 77u)    /* (the click's wood block: no lane, never tuned) */
static uint32_t lane_of_note(uint32_t note);
static void drum_pan_gains(const voice_t *v, int32_t gl, int32_t gr, int32_t *vl, int32_t *vr)
{
    int32_t p = DRUM_CLICK(v->note) ? 0 : drum_pan[lane_of_note(v->note)];
    *vl = p > 0 ? gl * (7 - p) / 7 : gl;
    *vr = p < 0 ? gr * (7 + p) / 7 : gr;
}
static int drum_tweaked(void)
{
    uint32_t l;
    for (l = 0; l < DRUM_LANES; l++)
        if (drum_tune[l] || drum_dec[l] || drum_pan[l])
            return 1;
    return 0;
}
static uint32_t lane_of_note(uint32_t note)
{
    return note < 35u ? 0u : note > 81u ? 13u : LANE_OF_GM[note - 35u];
}
/* the lane of key k (0 = F3 .. 26 = G5): white keys in order, a black key the white key left of it */
static uint32_t lane_of_key(uint32_t k)
{
    static const int8_t W[12] = {0, -1, 1, -1, 2, -1, 3, 4, -1, 5, -1, 6};   /* from F */
    int32_t i = W[k % 12u];
    if (i < 0)
        i = W[(k - 1u) % 12u];
    return (uint32_t)((int32_t)(k / 12u) * 7 + i) & 15u;
}
/* the white key of lane l (key index), for the key LEDs */
static uint32_t key_of_lane(uint32_t l)
{
    static const uint8_t K[7] = {0, 2, 4, 6, 7, 9, 11};      /* F G A B C D E */
    return (l / 7u) * 12u + K[l % 7u];
}

/* drum steps: a lane's bit, level, ratchet */
static int dstep_has(const dstep_t *s, uint32_t l) { return (s->on[(l >> 3) & 1u] >> (l & 7u)) & 1u; }
static uint32_t dstep_lvl(const dstep_t *s, uint32_t l) { return (s->lvl[(l >> 2) & 3u] >> ((l & 3u) * 2u)) & 3u; }
static uint32_t dstep_rat(const dstep_t *s, uint32_t l) { return (s->rat[(l >> 2) & 3u] >> ((l & 3u) * 2u)) & 3u; }
static uint32_t dstep_mask(const dstep_t *s) { return (uint32_t)s->on[0] | (uint32_t)s->on[1] << 8; }
static void dstep_set(dstep_t *s, uint32_t l, uint32_t lvl, uint32_t rat)   /* lane on, with its level and ratchet */
{
    uint32_t sh = (l & 3u) * 2u, b = (l >> 2) & 3u;
    s->on[(l >> 3) & 1u] |= (uint8_t)(1u << (l & 7u));
    s->lvl[b] = (uint8_t)((s->lvl[b] & ~(3u << sh)) | (lvl & 3u) << sh);
    s->rat[b] = (uint8_t)((s->rat[b] & ~(3u << sh)) | (rat & 3u) << sh);
}
static void dstep_clr(dstep_t *s, uint32_t l)                                /* lane off */
{
    uint32_t sh = (l & 3u) * 2u, b = (l >> 2) & 3u;
    s->on[(l >> 3) & 1u] &= (uint8_t)~(1u << (l & 7u));
    s->lvl[b] &= (uint8_t)~(3u << sh);
    s->rat[b] &= (uint8_t)~(3u << sh);
}

/* the zone a sampled drum voice plays (drum_on: v->s[4]): SMP_ZONES[i], or a user kit's, DZ_USR + slot * 16 + zone */
#define DZ_USR (1 << 16)                 /* (above every SMP_ZONES index) */
static const smp_zone_t *drum_zone_of(const voice_t *v)
{
    int32_t z = v->s[4];
    return z >= DZ_USR ? &usr_zone[((uint32_t)(z - DZ_USR) >> 4) % SMP_USER_SLOTS][(uint32_t)z & 15u] : &SMP_ZONES[(uint32_t)z];
}
/* a user kit (KIT USR1..3): the zone of slot k for the lane note ln (the lane's GM note), -1 = none */
static int32_t drum_usr_zone(uint32_t k, uint32_t ln)
{
    uint32_t j;
    for (j = 0; j < usr_nz[k] && j < 16u; j++)
        if (ln >= usr_zone[k][j].lo && ln <= usr_zone[k][j].hi)
            return DZ_USR + (int32_t)(k * 16u + j);
    return -1;
}

/* the velocity of a level: as played (LV_NORM: vel), ghost, soft, hard */
static uint32_t lvl_vel(uint32_t lvl, uint32_t vel)
{
    static const uint8_t V[4] = {0, 42, 72, 127};
    return lvl & 3u ? V[lvl & 3u] : vel;
}
/* a MIDI velocity -> the level it records as (keys play 100: LV_NORM) */
static uint32_t vel_lvl(uint32_t vel)
{
    return vel < 56u ? LV_GHOST : vel < 88u ? LV_SOFT : vel < 116u ? LV_NORM : LV_HARD;
}

/* the metronome (GLO > GLOBAL > CLICK, and the REC count-in), 2.4.1: a voice of its own, mixed after the drum
 * track (fx.c mix_block), so it is heard with every kit (a user kit has no wood block: it was silent), whatever
 * the drum track's mute, a solo, its filter or slicer. A short sine tick: 1568 Hz on a bar's first beat, 1047 Hz
 * on the others, about 12 ms to fade by 1/e; its level follows GLO > DRUMS > LVL (100: as loud as the old
 * wood block). It costs a few hundred cycles a block while it sounds, nothing after */
static struct { uint32_t ph, inc; int32_t env, gain; } click;   /* env: Q30, 0 = silent */
static uint32_t click_n;                         /* clicks so far, and the last one's accent (the host tests count them) */
static uint8_t click_acc;
static void click_on(int accent)
{
    click.ph = 0;
    click.inc = accent ? (uint32_t)(((uint64_t)1568u << 32) / FS) : (uint32_t)(((uint64_t)1047u << 32) / FS);
    click.gain = accent ? 20000 : 12000;
    click.env = 1 << 30;
    click_acc = (uint8_t)(accent != 0);
    click_n++;
}
static void click_render(int32_t *ml, int32_t *mr, uint32_t n)
{
    uint32_t i;
    int32_t g;
    if (!click.env)
        return;
    g = (int32_t)((int64_t)click.gain * song.g[G_DRLVL] / 100);
    for (i = 0; i < n; i++) {
        int32_t v = (int32_t)(((int64_t)sine_i(click.ph) * (click.env >> 15) >> 15) * g >> 15);
        ml[i] += v;
        mr[i] += v;
        click.ph += click.inc;
        click.env -= click.env >> 9;                 /* about 12 ms to 1/e */
    }
    if (click.env < (1 << 18))
        click.env = 0;                                /* (-72 dB: done, about 100 ms) */
}

/* (2.8.3) the voice for a drum hit: a free voice; all busy, the sound's own voice if it still sounds (it starts over,
 * as on a drum machine: a 16th hi-hat no longer takes every voice with its own tails); else the oldest, a kick last.
 * Up to 2.8.2 the oldest went whatever it was: on a busy beat (16th hats, ride, crash, snare and clap) the kick lost its
 * voice after a step or two and was cut, or not heard at all (a tester's report, "Heads Will Roll") */
static voice_t *drum_pick(uint32_t note)
{
    voice_t *v = 0;
    uint32_t i, best = 0xFFFFFFFFu;
    for (i = 0; i < NDRUM; i++)
        if (!drums.v[i].active)
            return &drums.v[i];
    for (i = 0; i < NDRUM; i++)
        if (drums.v[i].note == note)
            return &drums.v[i];
    for (i = 0; i < NDRUM; i++) {                   /* the oldest that is not a kick; all kicks: the oldest */
        uint32_t kick = drums.v[i].note == 35u || drums.v[i].note == 36u;
        uint32_t key = (kick ? 0x80000000u : 0u) | (drums.v[i].age & 0x7FFFFFFFu);
        if (key < best) {
            best = key;
            v = &drums.v[i];
        }
    }
    return v ? v : &drums.v[0];
}
/* a synthesised voice: note on the 16 sounds snd (a factory kit, SYN1..4), the oldest voice stolen */
static void __attribute__((noinline)) drum_synth_on(uint32_t note, uint32_t vel, uint32_t kit, const dsnd_t *snd, uint32_t crush,
                                                    int tweak)
{
    voice_t *v = &drums.v[0];
    uint32_t i;
    if (note == 42u || note == 44u)                 /* hi-hat choke */
        for (i = 0; i < NDRUM; i++)
            if (drums.v[i].active && drums.v[i].note == 46u) {
                drums.v[i].active = 0;
                drums.tail += drums.v[i].s[7];
            }
    v = drum_pick(note);
    if (v->active)
        drums.tail += v->s[7];
    i = (uint32_t)(v - drums.v);
    v->note = (uint8_t)note;
    v->vel = (uint8_t)vel;
    v->active = 1;
    v->s[7] = 0;
    v->age = ++drums.age;
    drums.synth[i] = 1;
    drums.kit[i] = (uint8_t)kit;
    {
        uint32_t ln = lane_of_note(note);
        tweak = tweak && !DRUM_CLICK(note);
        ds_on(&drums.ds[i], snd, crush, note, vel, tweak ? drum_tune[ln] * 16 : 0, tweak ? (uint32_t)(drum_dec[ln] + 4) : 4u);
    }
}
/* the editor's audition (editor_dsyn.c DSYN_PLAY): queued, played by the audio ISR (drum_audition_poll) */
static volatile uint8_t dsu_aud_k, dsu_aud_lane, dsu_aud_vel;
static void drum_audition_poll(void)
{
    uint32_t vel = dsu_aud_vel;
    if (!vel)
        return;
    dsu_aud_vel = 0;
    {
        const dsu_kit_t *u = dsu_kit(dsu_aud_k);
        drum_synth_on(DS_LANE_NOTE[dsu_aud_lane % DS_LANES], vel, DRUM_SYN + dsu_aud_k % DSU_N, u->s, u->crush, 0);   /* (as designed) */
    }
}

static void drum_on(uint32_t note, uint32_t vel)
{
    int32_t si = drum_set();
    const smp_set_t *set;
    voice_t *v = &drums.v[0];
    uint32_t i, zi = 0xFFFFu, kit = drum_kit();
    int32_t zid = -1;
    if (note != 76u && note != 77u)                 /* the pads and key LEDs (not the click's wood block) */
        drums.hits |= (uint16_t)(1u << lane_of_note(note));
    if (note == 35u || note == 36u)
        drums.kick = 1;                             /* (DUCK) */
    if (libkit_of(kit) && !DRUM_CLICK(note)) {      /* (mod) a library kit: its lanes' notes, the ghost lane */
        const libkit_t *x = libkit_of(kit);
        uint32_t ln = lane_of_note(note);
        if (ln == x->ghost)
            vel = vel / 3u + 1u;
        if (x->map[ln])
            note = x->map[ln];
    }
    if (kit >= DRUM_SYN) {                   /* SYN1..SYN4: your synthesised kit */
        const dsu_kit_t *u = dsu_kit(kit - DRUM_SYN);
        drum_synth_on(note, vel, kit, u->s, u->crush, 1);
        return;
    } else if (kit >= DRUM_USR) {                          /* a user kit: the lane's sound, as its note (the hat choke) */
        if (note == 76u || note == 77u)
            return;                                 /* (the click's wood block: not a lane) */
        note = LANE_NOTE[lane_of_note(note)];
        if (kit == DRUM_PAIR) {                     /* USR3+4: the lane's sound in USR3, else in USR4 */
            zid = drum_usr_zone(2, note);
            if (zid < 0)
                zid = drum_usr_zone(3, note);
        } else {
            zid = drum_usr_zone(kit - DRUM_USR, note);
        }
        if (zid < 0)
            return;                                 /* (an empty slot, or no sound on this lane) */
    } else if (kit >= DRUM_SAMPLED) {               /* synthesised kit */
        drum_synth_on(note, vel, kit, DS_KITS[kit - DRUM_SAMPLED].s, DS_KITS[kit - DRUM_SAMPLED].crush, 1);
        return;
    }
    if (zid < 0) {                                  /* the GM sample kit */
        if (si < 0)
            return;
        set = &SMP_SETS[si];
        for (i = 0; i < set->nz; i++)
            if (note >= SMP_ZONES[set->z0 + i].lo && note <= SMP_ZONES[set->z0 + i].hi)
                zi = set->z0 + i;
        if (zi == 0xFFFFu)
            return;
        zid = (int32_t)zi;
    }
    if (note == 42u || note == 44u)                 /* hi-hat choke */
        for (i = 0; i < NDRUM; i++)
            if (drums.v[i].active && drums.v[i].note == 46u) {
                drums.v[i].active = 0;
                drums.tail += drums.v[i].s[7];          /* fade what it was playing, not a step */
            }
    v = drum_pick(note);                            /* (2.8.3: a free one, its own, else the oldest but a kick) */
    if (v->active)
        drums.tail += v->s[7];                      /* stolen voice: fade its last value */
    v->note = (uint8_t)note;
    v->vel = (uint8_t)vel;
    v->active = 1;
    v->s[7] = 0;
    v->age = ++drums.age;
    v->s[4] = zid;
    v->ph[0] = v->ph[1] = 0;
    v->s[0] = v->s[1] = v->s[2] = 0;
    {
        const smp_zone_t *z = drum_zone_of(v);
        v->s[3] = sample_next(z, v, 0);
        /* (after 2.8.3) clamped: a user kit zone's root is not checked (a typed root of 300 shifted by 2^20) */
        v->s[5] = (int32_t)((pow2_q16(clamp((int32_t)note * 16 - z->root16, -1536, 2047)) >> 8) * (z->rate >> 8));
    }
    {
        uint32_t vi = (uint32_t)(v - drums.v);
        uint32_t ln = lane_of_note(v->note), tw = !DRUM_CLICK(v->note);
        int32_t shift = libkit_of(kit) ? (note <= 36u ? libkit_of(kit)->ktune : libkit_of(kit)->tune) : 0;   /* (mod) */
        drums.kit[vi] = (uint8_t)kit;
        drums.synth[vi] = 0;
        drums.filter[vi] = 0;
        drums.env[vi] = 32767;
        drums.denv[vi] = 32767;                     /* (2.7) DECAY below 0: a fade to -60 dB in 60 .. 500 ms (DK_SMP) */
        drums.dk[vi] = tw && drum_dec[ln] < 0 ? DECAY_K[DK_SMP[drum_dec[ln] + 4]] : 0u;
        shift = shift * 16 + (tw ? drum_tune[ln] * 16 : 0);    /* (2.7) TUNE: the sound's semitones */
        if (shift) {
            const smp_zone_t *z = drum_zone_of(v);
            v->s[5] = (int32_t)((pow2_q16(clamp((int32_t)note * 16 + shift - z->root16, -1536, 2047)) >> 8) * (z->rate >> 8));
        }
    }
}

/* adds the drums into the dry mix and the reverb and delay sends; mono != 0: into mono instead, before
 * the pan and the sends (the SLICER, slicer.c slicer_drums, does those after it) */
static inline void drums_mix(int32_t *ml, int32_t *mr, int32_t *rev, int32_t *dly, int32_t *mono, uint32_t n)
{
    uint32_t k, i;
    int32_t lvl = expr_gain(song.g[G_DRLVL] * 200, TRK_DRUM), send = send_thr(song.g[G_DRREV] * 258, thr_rev),
            dsend = send_thr(song.g[G_DRDLY] * 258, thr_dly), pk = drums.peak;   /* (2.6: the THROWs) */
    int32_t pan = trk[TRK_DRUM].p[P_PAN], gl = 4096 - (pan > 0 ? pan * 64 : 0), gr = 4096 + (pan < 0 ? pan * 64 : 0);
    if (!drums.gon)                                 /* (2.7) LEVEL and PAN glide, block by block (mix_glide) */
        drums.glv = lvl, drums.ggl = gl, drums.ggr = gr, drums.gon = 1;
    lvl = drums.glv = mix_glide(drums.glv, lvl);
    gl = drums.ggl = mix_glide(drums.ggl, gl);
    gr = drums.ggr = mix_glide(drums.ggr, gr);
    for (i = 0; i < n && drums.tail; i++) {         /* declick tail, ~0.4 ms */
        if (mono) {
            mono[i] += drums.tail;
        } else {
            ml[i] += drums.tail;
            mr[i] += drums.tail;
        }
        drums.tail -= drums.tail / 16 + (drums.tail > 0 ? 1 : drums.tail < 0 ? -1 : 0);
    }
    for (k = 0; k < NDRUM; k++) {               /* synthesised voices: render, then as below */
        voice_t *v = &drums.v[k];
        uint32_t m = n < CTL ? n : CTL;             /* (the mix runs in blocks of CTL) */
        int32_t vl, vr;
        if (!v->active || !drums.synth[k])
            continue;
        drum_pan_gains(v, gl, gr, &vl, &vr);        /* (mod) the sound's own pan */
        if (!ds_render(&drums.ds[k], ds_buf, m))
            v->active = 0;
        for (i = 0; i < m; i++) {
            int32_t s = mulq15(ds_buf[i], mulq15(lvl, 32767 - drums.a0 - (((drums.a1 - drums.a0) * (int32_t)i) >> CTL_LOG2)));
            v->s[7] = s;
            if (s > pk || -s > pk)
                pk = s < 0 ? -s : s;
            if (mono) {
                mono[i] += s;
                continue;
            }
            ml[i] += (s * vl) >> 12;
            mr[i] += (s * vr) >> 12;
            if (send)
                rev[i] += mulq15(s, send);
            if (dsend)
                dly[i] += mulq15(s, dsend);
        }
        if (!v->active) {
            drums.tail += v->s[7];                  /* ended: no step at the end */
            v->s[7] = 0;
        }
    }
    for (k = 0; k < NDRUM; k++) {
        voice_t *v = &drums.v[k];
        const smp_zone_t *z;
        if (drums.synth[k])
            continue;
        z = drum_zone_of(v);
        uint32_t frac = v->ph[1], stepq = (uint32_t)v->s[5];   /* Q16 source samples per output (drum_on) */
        int32_t g, vl, vr;
        if (!v->active)
            continue;
        drum_pan_gains(v, gl, gr, &vl, &vr);        /* (mod) the sound's own pan */
        const libkit_t *xk = libkit_of(drums.kit[k]);   /* (mod) the library kit's treatment */
        uint32_t xlp = xk ? xk->lp : 0u, xbits = xk ? xk->bits : 0u, xdrv = xk ? xk->drv : 0u, xt = xk ? xk->tight : 0u;
        g = mulq15(lvl, v->vel * 258);
        g += g * 3 >> 2;                           /* x1.75 (+5 dB): as loud as the synthesised kits */
        for (i = 0; i < n; i++) {
            int32_t s;
            frac += stepq;
            while (frac >= 65536u) {
                frac -= 65536u;
                v->s[2] = v->s[3];
                if (v->ph[0] >= z->n) {
                    v->active = 0;
                    break;
                }
                v->s[3] = sample_next(z, v, 0);
            }
            if (!v->active)
                break;
            s = v->s[2] + (((v->s[3] - v->s[2]) * (int32_t)(frac >> 1)) >> 15);
            s = mulq15(s, mulq15(g, 32767 - drums.a0 - (((drums.a1 - drums.a0) * (int32_t)i) >> CTL_LOG2)));
            if (xt) {                               /* (mod) a shorter body: the level falls */
                s = mulq15(s, drums.env[k]);
                drums.env[k] -= (drums.env[k] >> (13u - xt)) + 1;   /* (~93 ms, ~46 ms) */
                if (drums.env[k] <= 0) v->active = 0;
            }
            if (xdrv)                               /* (squashed: the peaks into a soft clip) */
                s = softclip(clamp(s + ((s * (int32_t)xdrv) >> 2), -65536, 65535));
            if (xlp) {                              /* (warmer: a one-pole low-pass) */
                drums.filter[k] += (s - drums.filter[k]) >> xlp;
                s = drums.filter[k];
            }
            if (xbits)                              /* (the low bits dropped) */
                s = (s >> xbits) * (1 << xbits);
            if (drums.dk[k]) {                      /* (2.7) a shorter DECAY: the sample fades out */
                s = mulq15(s, drums.denv[k]);
                drums.denv[k] = (int32_t)(((uint32_t)drums.denv[k] * drums.dk[k]) >> 16);
                if (drums.denv[k] < 8) v->active = 0;
            }
            v->s[7] = s;
            if (s > pk || -s > pk)
                pk = s < 0 ? -s : s;
            if (mono) {
                mono[i] += s;
                continue;
            }
            ml[i] += (s * vl) >> 12;
            mr[i] += (s * vr) >> 12;
            if (send)
                rev[i] += mulq15(s, send);
            if (dsend)
                dly[i] += mulq15(s, dsend);
        }
        v->ph[1] = frac;
    }
    drums.peak = pk;
}
static void drums_render(int32_t *ml, int32_t *mr, int32_t *rev, int32_t *dly, uint32_t n) { drums_mix(ml, mr, rev, dly, 0, n); }
static void drums_render_mono(int32_t *mono, uint32_t n) { drums_mix(0, 0, 0, 0, mono, n); }
