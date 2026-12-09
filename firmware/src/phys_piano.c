/* SPDX-License-Identifier: GPL-3.0-only */
/* (mod) PIANO, a model of PHYS (eng_phys.c): a modal piano, no samples.
 *
 * Each note is 36 two-pole resonators (y = 2 r cos w y1 - r^2 y2), each one damped sine:
 *   the partials 1..8 twice, two strings of the note's unison a little apart in pitch (UNIS): one loud and short
 *     (the "prompt sound"), one softer and long (the "aftersound"); their beating is the piano's shimmer
 *   two low "knock" modes of the case and the soundboard, rung by the hammer for a few tens of ms
 *   the partials 9..26, one string each.
 * The partials are stretched as a stiff string's (f_k = k f0 sqrt(1 + B k^2), B by STIF and higher up the keys),
 * their strengths are the hammer's: the strike position POS leaves a comb in the spectrum (sin(pi k pos)), a
 * hard or fast hammer (HARD, and velocity times VELB) reaches higher partials, and the high ones die sooner
 * (the losses grow with the frequency squared). DCAY sets how long the low notes ring (the treble shorter,
 * as on a grand). THMP: the hammer's knock and noise.
 *
 * The cost: a resonator is two multiplies a sample. A part renders at most PN_BUDGET of them, shared by its
 * notes (a lone note 36, eight notes 16 each: the highest partials of the older notes, mostly rung out by then,
 * go first), and a resonator that has died away (-78 dB) stops. The coefficients are worked out at the strike
 * and when the pitch moves (bend, vibrato). Integer only: Q30 coefficients, 32 x 32 -> 64-bit products, 32-bit
 * divisions per note. */
#define PN_PAIRS 8u
#define PN_KNOCK 16u              /* resonators 16, 17 */
#define PN_NR 36u
#define PN_BUDGET 128u
#define PN_FMAX 1932735283u       /* 0.45 cycles a sample (19.8 kHz): partials above are left out */
typedef struct { int32_t y1, y2; uint32_t e; int32_t q; uint32_t ratio; } pn_res_t;
typedef struct {
    pn_res_t r[PN_NR];
    uint32_t inc;                 /* the pitch the coefficients are for, 0 = none yet */
    uint32_t live[2];             /* a bit per resonator still sounding */
    uint32_t rng;
    int32_t nz, nzlp;             /* the hammer's noise: its level (Q24), the low-pass' state */
    int32_t nzk;                  /* the low-pass' coefficient, Q15 */
    uint32_t sph;                 /* UNISON: the next strike as if r (Q32) of a turn of the note sooner (voice.c spread) */
    uint8_t lim, trig, rsv[2];
} px_piano_t;

/* 1 / k^0.8, Q15: a struck string's partials */
static const uint16_t PN_KW[27] = {0, 32767, 18820, 13606, 10809, 9042, 7815, 6908, 6208, 5650, 5193, 4812, 4488,
                                   4210, 3968, 3755, 3566, 3397, 3245, 3108, 2983, 2869, 2764, 2667, 2578, 2495, 2418};

static uint32_t pn_harm(uint32_t j) { return j < 2u * PN_PAIRS ? j / 2u + 1u : j < PN_KNOCK + 2u ? 0u : j - 18u + 9u; }

/* sin and cos of x (Q30 radians, 0 .. pi / 2), Q30: Taylor to x^11, |error| < 4e-6 at pi / 2 */
static int64_t pn_sin(int64_t x)
{
    int64_t x2 = (x * x) >> 30, s = (1 << 30) - ((x2 * 9761289) >> 30);   /* 1 - x^2/110 */
    s = (1 << 30) - ((((x2 * s) >> 30) * 14913081) >> 30);   /* / 72 */
    s = (1 << 30) - ((((x2 * s) >> 30) * 25565282) >> 30);   /* / 42 */
    s = (1 << 30) - ((((x2 * s) >> 30) * 53687091) >> 30);   /* / 20 */
    s = (1 << 30) - ((((x2 * s) >> 30) * 178956971) >> 30);  /* / 6 */
    return (x * s) >> 30;
}
static int64_t pn_cos(int64_t x)
{
    int64_t x2 = (x * x) >> 30, c = (1 << 30) - ((x2 * 8134407) >> 30);   /* 1 - x^2/132 */
    c = (1 << 30) - ((((x2 * c) >> 30) * 11930465) >> 30);   /* / 90 */
    c = (1 << 30) - ((((x2 * c) >> 30) * 19173962) >> 30);   /* / 56 */
    c = (1 << 30) - ((((x2 * c) >> 30) * 35791394) >> 30);   /* / 30 */
    c = (1 << 30) - ((((x2 * c) >> 30) * 89478485) >> 30);   /* / 12 */
    return (1 << 30) - ((((x2 * c) >> 30) * 536870912) >> 30);   /* / 2 */
}

/* sin of t (Q32 turns), Q30 */
static int64_t pn_sinturn(uint32_t t)
{
    uint32_t q = t >> 30, f = t & 0x3FFFFFFFu;          /* quadrant, the angle in it */
    int64_t x = (int64_t)(((uint64_t)(q & 1u ? 0x40000000u - f : f) * 3373259426u) >> 31);   /* Q30 radians, 0 .. pi/2 */
    int64_t s = pn_sin(x);
    return q >= 2u ? -s : s;
}

/* resonator j's coefficient at the pitch inc; its sin(w) (Q30) into *sw; 0: above PN_FMAX (left out) */
static int pn_coef(pn_res_t *R, uint32_t inc, int64_t *sw)
{
    uint64_t ik = ((uint64_t)inc * R->ratio) >> 16;
    int64_t x, s, c, cw, r;
    if (ik >= PN_FMAX || !ik)
        return 0;
    x = (int64_t)((ik * 3373259426u) >> 32);             /* pi f, Q30 (f = ik / 2^32) */
    s = pn_sin(x);
    c = pn_cos(x);
    cw = (1 << 30) - ((2 * s * s) >> 30);                /* cos w = 1 - 2 sin^2 (w / 2) */
    r = (1 << 30) - (R->q >> 1);                         /* r = sqrt(1 - q) ~ 1 - q / 2 */
    R->e = (uint32_t)(((int64_t)1 << 31) - 2 * ((r * cw) >> 30));   /* 2 - 2 r cos w */
    if (sw)
        *sw = (2 * s * c) >> 30;
    return 1;
}

static void px_piano_reset(px_piano_t *P, uint32_t seed)
{
    memset(P, 0, sizeof *P);
    P->rng = seed | 1u;
}

/* the strike: every resonator's ratio, damping and the amplitude it is rung with (on top of what still rings: a
 * repeated note) */
static void pn_strike(px_piano_t *P, const int16_t *p, uint32_t note, uint32_t vel, int32_t pitch16, uint32_t inc)
{
    uint32_t j, k, w[PN_NR], sum = 0, g;
    int32_t kf = (int32_t)note - 60;
    uint64_t B = ((uint64_t)(uint32_t)p[P_E1] * 6000u * pow2_q16(kf * 16 * 9 / 10)) >> 16;   /* Q30, ~3.6e-4 at C4 */
    uint32_t det = (uint32_t)p[P_E6] * 114u / 127u;      /* UNIS: up to ~3 cents between the two strings, Q16 */
    uint32_t tau = (uint32_t)(((uint64_t)(600u * pow2_q16(p[P_E3] * 6) >> 16) * pow2_q16(-clamp(kf, -40, 60) * 12)) >> 16);
                                                         /* DCAY: ms, C4 0.6 .. 9.4 s, 3/4 octave shorter an octave up */
    int32_t q1 = (int32_t)(48695500u / (tau < 40u ? 40u : tau));   /* 2 / (tau fs), Q30 */
    int32_t hard = (44 + p[P_E2] * 36 / 127 + (int32_t)(p[P_E5] * vel * 42u / (127u * 127u))) * 16;
    uint32_t fc = pitch_inc((uint32_t)clamp(hard, 0, 2047)) >> 8, fb = 194786000u >> 8;   /* the hammer's, 2 kHz */
    uint32_t pos = 2048u + (uint32_t)p[P_E4] * 112u;    /* 1/32 .. 1/4 of the string, Q16 */
    uint32_t r1 = 0xFFFFFFFFu / px_isqrt64(((uint64_t)1 << 32) + (B << 2));   /* 1 / the first partial's stretch, Q16:
                                                         * taken out (the note in tune, the partials stretched over it) */
    if (!fc)
        fc = 1;
    for (j = 0; j < PN_NR; j++) {
        pn_res_t *R = &P->r[j];
        uint32_t ratio, ik, x, lp, u;
        int32_t q;
        k = pn_harm(j);
        if (!k) {                                        /* the knock: F2 and F3, ~60 and ~35 ms */
            ratio = pow2_q16((j == PN_KNOCK ? 41 * 16 : 53 * 16) - pitch16);
            q = (int32_t)(48695500u / (j == PN_KNOCK ? 60u : 35u));
            w[j] = 0;
        } else {
            uint32_t s = px_isqrt64(((uint64_t)1 << 32) + ((B * k * k) << 2));   /* sqrt(1 + B k^2), Q16 */
            ratio = (uint32_t)(((uint64_t)(k * s) * r1) >> 16);
            if (j < 2u * PN_PAIRS)
                ratio = (uint32_t)(((uint64_t)ratio * (65536u + ((j & 1u) ? det / 2u : 0u) - ((j & 1u) ? 0u : det / 2u))) >> 16);
            ik = (uint32_t)(((uint64_t)inc * ratio) >> 16);
            x = ik / fb;                                 /* f / 2 kHz, Q8 */
            x = x > 4000u ? 4000u : x;
            q = q1 + (int32_t)(((uint64_t)(uint32_t)q1 * (x * x)) >> 16) / 4;   /* losses grow with f^2 */
            if (j < 2u * PN_PAIRS)
                q = (j & 1u) ? q * 3 / 4 : q * 5 / 2;    /* aftersound, prompt sound */
            else
                q = q * 3 / 2;
            u = (k * pos) & 0xFFFFu;                     /* sin(pi k pos) */
            if (u > 32768u)
                u = 65536u - u;
            lp = ik / fc;                                /* f / the hammer's corner, Q8 */
            lp = lp > 60000u ? 60000u : lp;
            lp = (1u << 30) / (65536u + lp * lp);        /* 1 / (1 + (f / fc)^2), Q14 */
            w[j] = (uint32_t)((((uint64_t)pn_sin(((int64_t)u * 3373259426u) >> 16) >> 15) * PN_KW[k]) >> 15);
            w[j] = (w[j] * lp) >> 14;
            if (j < 2u * PN_PAIRS)
                w[j] = (j & 1u) ? w[j] * 2u / 5u : w[j] * 3u / 5u;
            if (ik >= PN_FMAX)
                w[j] = 0;
        }
        R->ratio = ratio;
        R->q = q > (1 << 24) ? (1 << 24) : q;
        sum += w[j];
    }
    g = (1u << 30) / (sum ? sum : 1u);                   /* the partials together: 2^23 */
    for (j = 0; j < PN_NR; j++) {
        pn_res_t *R = &P->r[j];
        int64_t sw;
        int32_t a = pn_harm(j) ? (int32_t)((w[j] * (uint64_t)g) >> 7) : (int32_t)(p[P_E7] * vel * 140u);   /* knock: THMP */
        if (!pn_coef(R, inc, &sw) || !a)
            continue;
        if (P->sph) {                                    /* (UNISON) y = a sin(w n + th): from th */
            uint32_t th = (uint32_t)(((uint64_t)P->sph * R->ratio) >> 16), w = (uint32_t)(((uint64_t)inc * R->ratio) >> 16);
            R->y1 += (int32_t)((a * pn_sinturn(th)) >> 30);
            R->y2 += (int32_t)((a * pn_sinturn(th - w)) >> 30);
        } else {
            R->y2 -= (int32_t)((a * sw) >> 30);          /* y = a r^n sin(w n): y[-1] = -a sin w */
        }
        P->live[j >> 5] |= 1u << (j & 31u);
    }
    P->inc = inc;
    P->sph = 0;
    P->nz += (int32_t)(p[P_E7] * vel * 110u);            /* the hammer's noise, Q24-ish */
    P->nzk = clamp(2000 + (hard - 48 * 16) * 30, 2000, 30000);
}

static void px_piano_run(px_piano_t *P, const int16_t *p, uint32_t note, uint32_t vel, int32_t pitch16, uint32_t inc,
                         uint32_t budget, int32_t *out, uint32_t n)
{
    uint32_t i, j, lim;
    int32_t acc[32];
    if (n > 32u)
        n = 32u;
    if (P->trig) {
        P->trig = 0;
        pn_strike(P, p, note, vel, pitch16, inc);
        if (!P->lim)
            P->lim = PN_NR;
    } else if (inc != P->inc) {                          /* the pitch moved: the coefficients again */
        for (j = 0; j < PN_NR; j++)
            if ((P->live[j >> 5] >> (j & 31u)) & 1u && !pn_coef(&P->r[j], inc, 0))
                P->live[j >> 5] &= ~(1u << (j & 31u));
        P->inc = inc;
    }
    if (budget < P->lim)                                 /* (only ever fewer: a note keeps what it gave up) */
        P->lim = (uint8_t)budget;
    lim = P->lim;
    for (i = 0; i < n; i++)
        acc[i] = 0;
    if (P->nz > 64) {                                    /* the hammer's noise, low-passed */
        int32_t z = P->nz, lp = P->nzlp, k = P->nzk;
        uint32_t rs = P->rng;
        for (i = 0; i < n; i++) {
            int32_t x = (int32_t)(px_rand(&rs) >> 16) - 32768;
            lp += (int32_t)(((int64_t)(((int64_t)x * z) >> 15) - lp) * k >> 15);
            acc[i] += lp;
            z -= z >> 7;                                 /* ~3 ms */
        }
        P->nz = z;
        P->nzlp = lp;
        P->rng = rs;
    }
    for (j = 0; j < lim; j++) {
        pn_res_t *R = &P->r[j];
        int32_t y1, y2, y;
        int64_t e, q;
        if (!((P->live[j >> 5] >> (j & 31u)) & 1u))
            continue;
        y1 = R->y1;
        y2 = R->y2;
        e = (int64_t)R->e;
        q = R->q;
        for (i = 0; i < n; i++) {
            y = 2 * y1 - y2 - (int32_t)((e * y1) >> 30) + (int32_t)((q * y2) >> 30);
            y2 = y1;
            y1 = y;
            acc[i] += y;
        }
        R->y1 = y1;
        R->y2 = y2;
        if ((y1 < 0 ? -y1 : y1) < 1024 && (y2 < 0 ? -y2 : y2) < 1024 &&
            ((uint64_t)inc * R->ratio) >> 16 > 19500000u)   /* rung out (-78 dB; above 200 Hz: two samples near 0 */
            P->live[j >> 5] &= ~(1u << (j & 31u));      /* are not a zero crossing of a loud low one) */
    }
    for (i = 0; i < n; i++)
        out[i] = acc[i] >> 9;                            /* 2^23 -> 16384 */
}
