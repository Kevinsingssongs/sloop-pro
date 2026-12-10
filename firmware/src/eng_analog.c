/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* ANALOG: two band-limited oscillators (saw / square / tri / sine / PWM),
 * noise, drive and a trapezoidal state-variable filter: low-pass, or (2.6, TYPE) band-pass / high-pass. */
static const char *const N_ANALOG_WAVE[] = {"SAW", "SQR", "TRI", "SIN", "PWM"};

static void analog_note_on(track_t *t, voice_t *v)
{
    (void)t;
    if (!v->env && !v->env_out)
        v->ph[0] = 0;                                 /* a fresh note: from phase 0 (an 808 starts the same every time) */
    v->ph[1] = v->ph[0] + 0x40000000u;
    v->s[0] = v->s[1] = 0;                            /* filter */
    if (!v->s[2])
        v->s[2] = 0x1234567 + (int32_t)v->age;        /* noise state */
}

/* the filter's TYPE (SLOOP 2.6, after Felucca 1.5 by Leo Kuroshita, #104: track parameter P_FTYPE, EDIT > FILTER):
 * the SVF's outputs (dsp.c tsvf_lp, written out here with the taps: Simper's trapezoidal state-variable filter), 0 LP
 * the low-pass as always (tsvf_lp itself: the same steps, bit for bit), 1 BP its band-pass v1, 2 HP in - k v1 - v2. At
 * the cutoff the three peak alike (1/k, k the damping RES sets: 2 at RES 0, ~0.15 at 127), so the soft knee after them
 * and the level stay as LP's */
static inline int32_t analog_tap(const tsvf_t *c, int32_t k, int32_t in, int32_t *ic1, int32_t *ic2, uint32_t ft)
{
    int32_t v3 = in - *ic2;
    int32_t v1 = (c->a1 * *ic1 + c->a2 * v3) >> 13;
    int32_t v2 = *ic2 + ((c->a2 * *ic1 + c->a3 * v3) >> 13);
    *ic1 = clamp(2 * v1 - *ic1, -150000, 150000);
    *ic2 = clamp(2 * v2 - *ic2, -150000, 150000);
    return ft == 1u ? v1 : in - ((k * v1) >> 12) - v2;
}
#define ANALOG_K(res) (8192 - (res) * 7600 / 127)     /* tsvf_coef's damping, Q12 */

/* the voice through the filter TYPE ft: analog_render's loop with ft 0 (a constant: LP, the code as it always was),
 * analog_render_f's with BP / HP (its own copy: the LP loop gains nothing) */
static inline __attribute__((always_inline)) void analog_body(track_t *t, voice_t *v, int32_t *out, uint32_t n,
                                                              const vmod_t *m, uint32_t ft)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], i;
    int32_t det = p[P_E1], mix = p[P_E2], noise = p[P_E3];
    int32_t cut = (p[P_E4] << 8) + m->cutoff + (p[P_E7] * (v->pitch16 - 60 * 16) >> 4);
    tsvf_t flt;
    int32_t drive = 32768 + p[P_E6] * 768;                       /* 1x .. 4x */
    int32_t dw = p[P_E6] * 258;                                  /* DRV: dry -> driven (a clean range low) */
    uint32_t inc1 = m->inc;
    /* DTN in cents: whole 1/16 semitones from the table, the rest as a fine factor */
    int32_t d16 = det * 16 / 100, rem = det * 16 - d16 * 100;            /* rem: 1/1600 semitone */
    uint32_t inc2 = pitch_inc(clamp(m->pitch16 + d16, 0, 2047));
    inc2 += (uint32_t)((int32_t)(inc2 >> 12) * (rem * 2367 / 16000));
    uint32_t pw = 0x80000000u + (uint32_t)((m->shape - (64 << 8)) << 15);
    int32_t m2 = mix * 258, m1 = 32767 - m2;                    /* osc mix Q15 */
    int32_t nz = noise * 200, drv = p[P_E6];
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1];                  /* state in locals: out[] may alias v->s[] */
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    int32_t fk = ft ? ANALOG_K(p[P_E5]) : 0;
    tsvf_coef(&flt, cut, p[P_E5]);
    if (det == 0)
        inc2 = inc1;
    for (i = 0; i < n; i++) {
        int32_t a, b = 0, s;
        switch (wave) {
        case 1:
            a = osc_pulse(ph0, inc1, 0x80000000u);
            if (m2)
                b = osc_pulse(ph1, inc2, 0x80000000u);
            break;
        case 2:
            a = osc_tri(ph0);
            if (m2)
                b = osc_tri(ph1);
            break;
        case 3:
            a = osc_sine(ph0);
            if (m2)
                b = osc_sine(ph1);
            break;
        case 4:
            a = osc_pulse(ph0, inc1, pw);
            if (m2)
                b = osc_pulse(ph1, inc2, pw);
            break;
        default:
            a = osc_saw(ph0, inc1);
            if (m2)
                b = osc_saw(ph1, inc2);
            break;
        }
        ph0 += inc1;
        ph1 += inc2;
        s = m2 ? mulq15(a, m1) + mulq15(b, m2) : a;  /* (MIX 0, the 808s and subs: one oscillator) */
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)                                      /* pre-shifts: drive is up to 4x, no overflow */
            s += mulq15(softclip(((s >> 2) * (drive >> 2)) >> 11) - s, dw);
        {   /* filter: linear up to half scale, then a soft knee (only resonance peaks saturate) */
            int32_t y = ft ? analog_tap(&flt, fk, s >> 1, &ic1, &ic2, ft) : tsvf_lp(&flt, s >> 1, &ic1, &ic2), a = y < 0 ? -y : y;
            if (a > 16000) {
                a = 16000 + (softclip((a - 16000) * 2) >> 1);
                y = y < 0 ? -a : a;
            }
            s = y << 1;
        }
        out[i] += mulq15(mulq15(s, amp_at(m, i)), VOICE_FS) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
}
static __attribute__((noinline)) void analog_render_f(track_t *t, voice_t *v, int32_t *out, uint32_t n,
                                                      const vmod_t *m)
{
    analog_body(t, v, out, n, m, t->p[P_FTYPE] == 1 ? 1u : 2u);
}
static void analog_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    if (t->p[P_FTYPE])                                  /* BP / HP (2.6) */
        analog_render_f(t, v, out, n, m);
    else
        analog_body(t, v, out, n, m, 0);
}

static const preset_t ANALOG_PRESETS[] = {
    /* (mod) Kevin's library (the factory sounds are gone): tools in /tmp/lib/build.py's order */
    {"TYCHO PAD", {0, 18, 64, 2, 52, 10, 0, 40}, {70, 95, 118, 95}, 8, 0, FX(0, 60, 24, 62), XP(P_LRATE + 1, 14, P_LD_FLT + 1, 10, X_MWF, 1)},
    {"TYCHO LEAD", {4, 8, 64, 0, 62, 20, 6, 64}, {10, 70, 110, 46}, 14, 1, FX(0, 30, 46, 40), XP(P_GLIDE + 1, 26, P_LD_PIT + 1, 1, P_LRATE + 1, 70, P_LFADE + 1, 60, X_MWF, 1)},
    {"CURRENTS", {0, 12, 64, 0, 66, 30, 20, 64}, {4, 70, 112, 40}, 20, 1, FX(0, 20, 30, 30), XP(P_GLIDE + 1, 30, P_ITYPE + 1, 6, P_IA + 1, 30, P_IB + 1, 90, X_MWF, 1)},
    {"BOC DRIFT", {0, 30, 64, 6, 46, 6, 0, 32}, {60, 92, 118, 92}, 0, 0, FX(0, 30, 20, 60), XP(P_LD_PIT + 1, 2, P_LRATE + 1, 10, P_ITYPE + 1, 5, P_IA + 1, 104, P_IB + 1, 100, X_MWF, 1)},
    {"AFTERGLOW", {2, 14, 64, 0, 56, 8, 0, 48}, {80, 96, 120, 96}, 6, 0, FX(0, 90, 16, 66), XP(P_LRATE + 1, 16, P_LD_FLT + 1, 8, X_MWF, 1)},
    {"PSYCH LEAD", {1, 0, 0, 0, 80, 30, 20, 64}, {2, 70, 110, 30}, 10, 1, FX(0, 20, 40, 26), XP(P_GLIDE + 1, 40, P_LD_PIT + 1, 1, P_LRATE + 1, 82, P_ITYPE + 1, 7, P_IA + 1, 40, P_IB + 1, 90)},
    {"TAPE PAD", {0, 20, 64, 10, 50, 6, 0, 32}, {60, 90, 118, 90}, 0, 0, FX(0, 40, 10, 50), XP(P_LD_PIT + 1, 1, P_LRATE + 1, 18, P_ITYPE + 1, 5, P_IA + 1, 100, P_IB + 1, 96, P_IMIX + 1, 80)},
    {"SUNBEAM", {0, 26, 64, 0, 64, 12, 0, 40}, {60, 96, 120, 90}, 8, 0, FX(0, 80, 24, 66), XP(P_LRATE + 1, 12, P_LD_FLT + 1, 6, X_MWF, 1)},
    {"GOLDEN HR", {2, 8, 64, 0, 70, 16, 0, 64}, {8, 70, 112, 50}, 0, 1, FX(0, 40, 40, 46), XP(P_GLIDE + 1, 24, P_LD_PIT + 1, 1, P_LRATE + 1, 72, P_LFADE + 1, 60, X_MWF, 1)},
    {"LAVA LAMP", {4, 14, 64, 0, 58, 30, 20, 64}, {20, 80, 110, 50}, 16, 0, FX(0, 20, 30, 40), XP(P_ITYPE + 1, 6, P_IA + 1, 20, P_IB + 1, 100, X_MWF, 1)},
    {"LUCID SKY", {4, 10, 64, 0, 50, 8, 0, 40}, {90, 100, 124, 110}, 6, 0, FX(0, 90, 20, 74), XP(P_LD_SHP + 1, 30, P_LRATE + 1, 8, X_MWF, 1)},
    {"LUCID BASS", {3, 0, 64, 0, 40, 14, 40, 64}, {0, 70, 100, 20}, 20, 1, FX(10, 0, 0, 4), XP(P_TRANS + 1, -24, P_GLIDE + 1, 20, P_ITYPE + 1, 1, P_IA + 1, 60)},
    {"WAVE BASS", {3, 4, 64, 0, 48, 20, 16, 64}, {0, 70, 110, 24}, 16, 1, FX(0, 10, 10, 8), XP(P_TRANS + 1, -12, P_GLIDE + 1, 10)},
    {"PSYCH BASS", {0, 4, 64, 0, 40, 24, 60, 64}, {0, 64, 80, 20}, 30, 1, FX(14, 0, 0, 6), XP(P_TRANS + 1, -24, P_GLIDE + 1, 24, P_ITYPE + 1, 1, P_IA + 1, 72)},
    {"MOOG ROUND", {3, 0, 64, 0, 44, 20, 30, 64}, {0, 70, 110, 20}, 16, 1, FX(0, 0, 0, 4), XP(P_TRANS + 1, -12, P_GLIDE + 1, 14)},
    {"TAME FUZZ", {0, 6, 64, 0, 60, 10, 90, 64}, {0, 70, 110, 20}, 10, 1, FX(20, 0, 0, 4), XP(P_TRANS + 1, -12, P_ITYPE + 1, 4, P_IA + 1, 50, P_IMIX + 1, 60)},
    {"HOFNER", {0, 0, 64, 0, 52, 12, 20, 64}, {0, 60, 80, 20}, 40, 1, FX(0, 0, 0, 4), XP(P_TRANS + 1, -12)},
    {"SUB SINE", {3, 0, 64, 0, 30, 0, 10, 64}, {0, 80, 127, 20}, 0, 1, FX(0, 0, 0, 0), XP(P_TRANS + 1, -12)},
    {"TYCHO BASS", {2, 4, 64, 0, 50, 14, 16, 64}, {0, 70, 110, 24}, 20, 1, FX(0, 20, 0, 6), XP(P_TRANS + 1, -12, P_GLIDE + 1, 10)},
    {"SYNTH PICK", {1, 0, 64, 0, 48, 24, 20, 64}, {0, 50, 40, 18}, 50, 1, FX(0, 0, 0, 4), XP(P_TRANS + 1, -12)},
    {"DUST BASS", {0, 4, 64, 0, 46, 16, 30, 64}, {0, 70, 110, 20}, 20, 1, FX(0, 0, 0, 4), XP(P_TRANS + 1, -12, P_ITYPE + 1, 5, P_IA + 1, 96, P_IB + 1, 104)},
    {"WOBBLY BS", {2, 10, 64, 0, 46, 10, 20, 64}, {0, 70, 110, 24}, 12, 1, FX(0, 10, 0, 6), XP(P_TRANS + 1, -12, P_LD_PIT + 1, 2, P_LRATE + 1, 24)},
    {"PULSING PAD", {0, 14, 64, 0, 50, 30, 0, 40}, {40, 90, 118, 80}, 0, 0, FX(0, 40, 30, 40), XP(P_LSYNC + 1, 8, P_LWAVE + 1, 3, P_LD_AMP + 1, 90, P_LPOL + 1, 1)},
    {"TRANCE GATE", {0, 18, 64, 0, 70, 20, 0, 64}, {10, 90, 120, 60}, 0, 0, FX(0, 30, 20, 40), XP(P_SLCR + 1, 1, P_SLPAT + 1, 3, P_SLRATE + 1, 1)},
    {"FILTER STEP", {1, 0, 64, 0, 40, 70, 10, 64}, {0, 80, 110, 40}, 10, 0, FX(0, 0, 30, 24), XP(P_LSYNC + 1, 8, P_LWAVE + 1, 4, P_LD_FLT + 1, 50)},
    {"WOBBLE 8TH", {0, 10, 64, 0, 40, 60, 30, 64}, {0, 80, 120, 30}, 0, 1, FX(10, 0, 10, 10), XP(P_LSYNC + 1, 6, P_LWAVE + 1, 0, P_LD_FLT + 1, 56, P_TRANS + 1, -12)},
    {"SWELL PUMP", {4, 20, 64, 0, 70, 10, 0, 40}, {30, 90, 124, 80}, 0, 0, FX(0, 50, 20, 50), XP(P_LSYNC + 1, 5, P_LWAVE + 1, 0, P_LD_AMP + 1, 80, P_LPOL + 1, 1)},
    {"ECHO PLUCK", {1, 8, 64, 0, 72, 30, 0, 64}, {0, 70, 40, 40}, 40, 0, FX(0, 10, 90, 30)},
    {"DOTTED KEYS", {2, 4, 64, 0, 70, 10, 0, 64}, {0, 80, 20, 50}, 20, 0, FX(0, 30, 85, 30)},
    {"TREMOLO 16", {0, 12, 64, 0, 80, 10, 0, 64}, {20, 90, 120, 60}, 0, 0, FX(0, 40, 20, 40), XP(P_LSYNC + 1, 8, P_LWAVE + 1, 1, P_LD_AMP + 1, 70, P_LPOL + 1, 1)},
    {"STUTTER PAD", {0, 16, 64, 4, 56, 10, 0, 40}, {40, 90, 120, 80}, 0, 0, FX(0, 50, 20, 60), XP(P_SLCR + 1, 2, P_SLPAT + 1, 5, P_SLRATE + 1, 1)},
    {"RAMP BASS", {0, 4, 64, 0, 36, 50, 40, 64}, {0, 70, 120, 20}, 20, 1, FX(10, 0, 0, 4), XP(P_TRANS + 1, -12, P_LSYNC + 1, 6, P_LWAVE + 1, 2, P_LD_FLT + 1, -50)},
    {"DUB CHORDS", {1, 10, 64, 0, 68, 20, 10, 64}, {0, 72, 44, 36}, 30, 0, FX(0, 20, 90, 40)},
    {"ACID LOOP", {0, 0, 64, 0, 40, 90, 40, 64}, {0, 60, 60, 20}, 50, 1, FX(10, 0, 40, 10), XP(P_LSYNC + 1, 8, P_LWAVE + 1, 4, P_LD_FLT + 1, 40, P_TRANS + 1, -12)},
    {"SIDECHAIN", {0, 24, 64, 0, 62, 10, 0, 40}, {10, 90, 124, 60}, 0, 0, FX(0, 60, 10, 50), XP(P_LSYNC + 1, 5, P_LWAVE + 1, 0, P_LD_AMP + 1, 90, P_LPOL + 1, 1)},
    {"WARM ARP", {0, 8, 64, 0, 56, 34, 10, 64}, {0, 60, 30, 36}, 40, 0, FX(0, 40, 60, 30), ARP(1, 2, 2, 60), XP(X_MWF, 1)},
    {"COAST ARP", {2, 6, 64, 0, 60, 16, 0, 64}, {0, 64, 28, 40}, 30, 0, FX(0, 40, 64, 40), ARP(1, 2, 2, 55), XP(X_MWF, 1)},
    /* (mod) PLUCK page: soft, bubbly Juno brass and plucks */
    {"SUN PLUCK", {0, 10, 64, 0, 66, 30, 16, 64}, {0, 70, 30, 50}, 34, 0, FX(0, 50, 60, 40), XP(P_ITYPE + 1, 8, P_IA + 1, 40, P_IB + 1, 80, X_MWF, 1)},
    {"SAW PLUCK", {0, 10, 64, 0, 64, 40, 0, 64}, {0, 70, 20, 40}, 60, 0, FX(0, 40, 44, 34), XP(X_MWF, 1)},
    {"PICKED BS", {1, 4, 64, 0, 56, 20, 24, 64}, {0, 56, 60, 20}, 36, 1, FX(0, 0, 0, 4), XP(P_TRANS + 1, -12)},
    /* (mod) ORCHID page: in the spirit of Telepathic Instruments' Orchid (its VA voices: warm chorused pads, soft
     * brass and strings, mellow leads, a round bass): original settings */
    {"OPAL PAD", {0, 22, 64, 0, 54, 10, 0, 40}, {60, 90, 118, 90}, 6, 0, FX(0, 85, 20, 70), XP(P_LRATE + 1, 12, P_LD_FLT + 1, 6, X_MWF, 1)},
    {"VELVET STR", {4, 16, 64, 0, 60, 6, 0, 40}, {70, 90, 122, 96}, 4, 0, FX(0, 100, 10, 66), XP(P_LD_SHP + 1, 24, P_LRATE + 1, 10, X_MWF, 1)},
    {"SILK BRASS", {0, 10, 64, 0, 56, 14, 0, 48}, {24, 84, 112, 50}, 30, 0, FX(0, 60, 16, 40), XP(X_MWF, 1)},
    {"MOON LEAD", {1, 8, 64, 0, 64, 18, 10, 64}, {6, 70, 110, 50}, 12, 1, FX(0, 40, 50, 40), XP(P_GLIDE + 1, 30, P_LD_PIT + 1, 1, P_LRATE + 1, 70, P_LFADE + 1, 60, X_MWF, 1)},
    {"DUSK SWELL", {0, 18, 64, 4, 52, 24, 0, 40}, {80, 100, 124, 100}, 40, 0, FX(0, 70, 30, 70), XP(X_MWF, 1)},
    {"HALO PAD", {2, 30, 64, 0, 70, 6, 0, 40}, {90, 100, 124, 110}, 0, 0, FX(0, 100, 30, 90), XP(P_LD_PIT + 1, 1, P_LRATE + 1, 16)},
    {"PETAL HIT", {0, 14, 64, 0, 62, 20, 10, 64}, {0, 70, 60, 40}, 30, 0, FX(0, 60, 60, 40)},
    {"SUNNY KEYS", {2, 6, 64, 0, 72, 8, 0, 64}, {0, 80, 84, 44}, 16, 0, FX(0, 70, 30, 40)},
    {"WARPED PAD", {0, 20, 64, 8, 52, 8, 0, 40}, {30, 90, 116, 80}, 0, 0, FX(0, 60, 20, 60), XP(P_LD_PIT + 1, 2, P_LRATE + 1, 8, X_MWF, 1)},
    {"ORC BASS", {2, 0, 64, 0, 40, 10, 10, 64}, {0, 70, 110, 24}, 10, 1, FX(0, 0, 0, 4), XP(P_TRANS + 1, -12, P_GLIDE + 1, 12)},
    {"ORC SYNBASS", {0, 4, 64, 0, 44, 20, 20, 64}, {0, 70, 100, 20}, 24, 1, FX(0, 10, 0, 4), XP(P_TRANS + 1, -12)},
};

/* (after Clipper 1.2) UNISON (voice.c unison_spread): both oscillators moved by r (Q32) of a turn of the note,
 * each by its share: as if started that much sooner (osc 2 took its phase from ph[0] before the spread: in phase) */
static void analog_spread(track_t *t, voice_t *v, uint32_t r)
{
    v->ph[0] += r;
    v->ph[1] += uni_turns(r, v->pitch16, t->p[P_E1] * 16 / 100);
}

static const engine_t ENG_ANALOG = {
    "ANALOG", {"OSC", "FLT"},
    {
        {"WAVE", F_ENUM, 0, 4, 0, N_ANALOG_WAVE, 0},
        {"DTN", F_INT, 0, 127, 10, 0, "ct"},
        {"MIX", F_PCT, 0, 127, 64, 0, 0},
        {"NOIS", F_PCT, 0, 127, 0, 0, 0},
        {"CUT", F_CUTOFF, 0, 127, 90, 0, 0},
        {"RES", F_PCT, 0, 127, 30, 0, 0},
        {"DRV", F_PCT, 0, 127, 0, 0, 0},
        {"KTR", F_PCT, 0, 127, 64, 0, 0},
    },
    ANALOG_PRESETS, sizeof(ANALOG_PRESETS) / sizeof(ANALOG_PRESETS[0]), 1, analog_note_on, analog_render,
    0xF986, {P_E4, P_E5, P_ATK, P_REL},
};
