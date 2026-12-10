/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Felucca user interface. Four columns map to KNOB 1..4. Rendering is lazy:
 * every element remembers what it last drew and is redrawn only on change. */
#ifndef FELUCCA_VERSION
#define FELUCCA_VERSION "SLOOP 2.8.4"  /* the beat machine firmware for the FM-1 (based on Felucca) */
#endif
static void project_save(uint32_t slot);
static void arrangement_save(void);
static void panel_setup(void);
static void project_load(uint32_t slot);
static void project_erase(uint32_t slot);        /* SAVE > PROJECT > ERASE (2.6) */
static int project_used(uint32_t slot);
static int up_used(uint32_t k);              /* user presets: upreset.c */
static int up_arp_of(uint32_t k, int16_t *a);   /* (2.7.1) user preset k's arp, MODE … ORDER: upreset.c */
static int up_load(uint32_t k);
static int up_load_to(track_t *t, uint32_t k);
static uint32_t up_count(void);
static uint32_t up_nth(uint32_t n);
static uint32_t up_rank(uint32_t slot);
static void up_name(uint32_t k, char *b);
static void up_slot_label(char *b, uint32_t k);
static void up_ui(uint32_t op, uint32_t k);
static int up_store(uint32_t k, const char *name);   /* (mod) save-to-favourite: upreset.c */
UI_SMALL static uint32_t user_of(const track_t *t)    /* user preset slot its sound came from, UP_SLOTS = none */
{
    return t->user && up_used(t->user - 1u) ? t->user - 1u : UP_SLOTS;
}
static uint32_t up_gen;                      /* bumped on every user bank change (redraws) */
static uint8_t sync_reload;                  /* engine / preset / project / user preset loaded: editor RELOAD push */

#define ACC C_HI                   /* amber everywhere; white is the only accent */
#define VAL(c) ((c) == ui.hot_col && ui.hot_t ? C_WHITE : TE_COL[(c) & 3u])   /* LIVE: one colour per knob */
#define RATIO(d, v) ((d)->max > (d)->min ? ((int32_t)(v) - (d)->min) * 1000 / ((d)->max - (d)->min) : -1)
/* layout: four 60 px columns, 4 px inset */
/* Terminus 8x16 (S) and 16x32 (L) */
#define Y_HEAD 0
#define H_HEAD 20
#define Y_LABEL 26
#define Y_VALUE 44
#define Y_GAUGE 64
#define Y_SEP_END 70
#define Y_GRAPH 74
#define H_GRAPH 124
#define G_OY 24                       /* graphs draw in the lower 100 px; the focus readout sits on top */
#define Y_FOOT 202
#define H_FOOT 38

static struct {
    uint8_t home;
    uint8_t page;                /* index into PAGES */
    uint8_t fam_last[FAM_COUNT]; /* last page used per family */
    uint8_t bank;                /* SEQ: 16-step bank (follows the cursor) */
    uint8_t cursor;              /* SEQ: step being edited (STEP page KNOB 1 moves it) */
    uint8_t entry_open;          /* SEQ: keys held since the first press of this entry */
    uint8_t note_k;              /* (2.7.2) NOTES: the note of the cursor's chord (0..n-1) */
    uint8_t zoom;                /* (2.7.2) NOTES: the steps shown, NV_ZOOM[zoom] (PRESETS) */
    uint8_t sheet;               /* (2.7.2) NOTES / DRUMS grid: the sheet (OCT+ held) open: 1 + its row; 0 closed */
    uint8_t sheet_last;          /* (2.8.1) the sheet row last used (0..5): OCT+ reopens on it (quick MOVE) */
    uint8_t hot_col, hot_t;      /* column whose knob was just turned (drawn white) */
    uint8_t menu;                /* 0 off, 1 list, 2 about (HOME held) */
    uint8_t menu_sel;
    uint32_t menu_sig, home_t0;  /* HOME press time (btn_hold) */
    uint8_t force;               /* full redraw pending */
    uint8_t msg_t;               /* transient message frames */
    uint8_t bpm_t;               /* frames the BPM stays highlighted after a SELECT turn */
    uint8_t arm, arm_t;          /* destructive action armed: param id, frames left to confirm */
    uint32_t rec_t0;             /* REC press time (btn_hold) */
    uint8_t confirm;             /* 1 = "clear the sequence?" (REC held on SEQ / ARP), 2 = "clear track n?" (TRACKS) */
    uint8_t confirm_trk;         /* the track the dialog clears */
    uint8_t uslot;               /* SAVE > USER: the selected user preset slot */
    /* layers (ui_layers.c): a function button held, the keys and knobs do something else */
    uint8_t layer;               /* the layer drawn (LY_*), LY_PLAY = none */
    uint8_t layer_btn;           /* its button (B_*), NB = none */
    uint8_t layer_used;          /* a key / knob / OCT was used while it was held: no tap on release */
    uint32_t layer_t0;           /* its press time (ms) */
    uint8_t step_page;           /* SEQ layer: the 16 steps shown (page x 16) */
    uint16_t step_held;          /* SEQ layer: the step keys held (white key index) */
    uint32_t step_sess;          /* SEQ layer: the undo session of this hold */
    uint8_t lock_par;            /* SEQ layer, a step held + KNOB 4: the parameter it locks (the last sound
                                  * parameter a knob changed on a page of the selected track; P_ED_FLT at boot) */
    uint8_t hold_kind;           /* a hold to confirm: 1 = clear the track (REC), 2 = save (SAVE) */
    uint32_t hold_t0;            /* (ms) */
    uint8_t hold_trk;
    uint32_t tap_ms[4];          /* tap tempo: the last taps */
    uint8_t tap_n;
    char msg[24];
    uint32_t enc_t[NE];
    /* drawn-state cache */
    char col[4][32];
    char focus_l[8], focus_v[8], focus_u[8];   /* the touched column, shown large */
    char big_l[4][8], big_v[4][10], big_u[4][8];   /* the four columns, for the big values (2.4: pages without a graph) */
    uint16_t big_c[4];
    uint32_t graph_sig, head_sig, foot_sig, frame;
    uint8_t graph_top;           /* the graph strip's top G_OY rows hold something */
} ui;

UI_SMALL static const page_t *cur_page(void) { return &PAGES[ui.page]; }
static int32_t accel(uint32_t role, int32_t s, int32_t range);   /* ui_input.c */
static void layer_screen_draw(void);                            /* ui_layers.c */
static void hold_screen_draw(void);
static uint8_t layer_shown;

UI_SMALL static uint32_t page_first(uint32_t fam)
{
    uint32_t i;
    for (i = 0; i < NPAGES; i++)
        if (PAGES[i].fam == fam)
            return i;
    return 0;
}

/* transient message in the top bar: a + b */
UI_SMALL static void ui_say(const char *a, const char *b)
{
    uint32_t n;
    str_cpy(ui.msg, a, sizeof ui.msg);
    n = str_len(ui.msg);
    str_cpy(ui.msg + n, b, sizeof ui.msg - n);
    ui.msg_t = 40;
}

UI_SMALL static void ui_message(const char *s) { ui_say(s, ""); }

UI_SMALL static void page_entered(void)
{
    const page_t *pg = cur_page();
    song.seq_mode = !ui.home && pg->fam == FAM_SEQ;
    if (!ui.home && pg->fam == FAM_GLO && pg->id[0] == G_CH1 && song.g[G_ROUTE]) {   /* (2.6) GLO > MIDI while MIDI 2 >
                                                                                   * IN sets the channels aside */
        if (song.g[G_ROUTE] == 1)
            ui_message("IN = CLOCK: NO NOTES");
        else {
            char b[10];
            str_cpy(b, "IN CH ", sizeof b);
            fmt_int(b + 6, song.g[G_ROUTE] - 1);
            ui_say(b, ": SEL TRK ONLY");
        }
    }
    ui.entry_open = 0;
    ui.hot_t = 0;                                /* the white value / focus box was the old page's */
    ui.force = 1;
}

/* (2.6) GLO > MIDI: two tracks never share a channel (it would play the first only, the other silent): a channel
 * turned (a knob, the editor, a backup) onto one another track has goes on to the next free one, the way it was
 * turned, and says whose it was. Every frame (ui_input) */
UI_SMALL static void midi_chan_fix(void)
{
    static const uint8_t ID[4] = {G_CH1, G_CH2, G_CH3, G_DRCH};
    static int16_t was[4] = {-1, -1, -1, -1};
    uint32_t k, j;
    for (k = 0; k < 4u; k++) {
        int32_t v = song.g[ID[k]], dir, owner = -1;
        if (was[k] < 0 || v == was[k] || !v) {
            was[k] = (int16_t)v;
            continue;
        }
        dir = v > was[k] ? 1 : -1;
        for (;;) {
            int32_t o = -1;
            for (j = 0; j < 4u; j++)
                if (j != k && song.g[ID[j]] == v)
                    o = (int32_t)j;
            if (o < 0)
                break;
            if (owner < 0)
                owner = o;
            v += dir;
            if (v < 1) {                                /* (down past 1: OFF, never taken) */
                v = 0;
                break;
            }
            if (v > 16) {                               /* (none free up there: as it was) */
                v = was[k];
                break;
            }
        }
        if (owner >= 0) {
            char b[8];
            str_cpy(b, "CH ", sizeof b);
            fmt_int(b + 3, song.g[ID[k]]);
            ui_say(b, owner == 3 ? " = DRUMS" : owner == 0 ? " = TRACK 1" : owner == 1 ? " = TRACK 2" : " = TRACK 3");
            song.g[ID[k]] = (int16_t)v;
        }
        was[k] = (int16_t)v;
    }
}

UI_SMALL static int step_on(const step_t *st) { return st->time == ST_NOTE && st->n; }
/* LEN (SLOOP 2.6, after Felucca 1.5 by Leo Kuroshita, Discussions #178, #173): a NOTE step's length is the step and
 * the TIE steps after it (inside LEN, no wrap); SEQ > STEP's KNOB 3 on a note sets it (ui_input.c step_edit). Longer:
 * the steps after it become clean TIEs (a REST or an empty step; it stops at the next step holding notes, which stays,
 * and at LEN); shorter: its last TIEs become RESTs (one holding notes keeps them). The steps' locks and nudges stay;
 * the turns on one step are one undo (ui_input.c). Returns the length it got */
UI_SMALL static uint32_t note_len(const track_t *t, uint32_t i)
{
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP), n = 1;
    while (i + n < len && t->step[i + n].time == ST_TIE)
        n++;
    return n;
}
UI_SMALL static uint32_t note_set_len(track_t *t, uint32_t i, uint32_t want)
{
    uint32_t len = (uint32_t)clamp(t->p[P_SLEN], 1, NSTEP), n = note_len(t, i);
    for (; n > want && n > 1u; n--) {
        if (!t->step[i + n - 1u].n)                    /* (a TIE holding notes, from TIME or an older SLOOP, */
            memset(&t->step[i + n - 1u], 0, sizeof(step_t));   /* keeps them, as TIME would) */
        t->step[i + n - 1u].time = ST_REST;
    }
    for (; n < want && i + n < len && !t->step[i + n].n; n++) {
        memset(&t->step[i + n], 0, sizeof(step_t));
        t->step[i + n].time = ST_TIE;
    }
    return n;
}
/* ---- (2.8.3) LEN under later notes ----
 * POLY: a note's LEN runs on under the notes after it: it joins their steps as a note going on (SF_CONT, as a
 * recording over held notes writes it, seq.c rec_hold), 4 notes a step at most; after them, a NOTE of its notes only,
 * all going on, carries it (the others end there). A long bass under a melody, programmed. MONO / LEGATO parts play one
 * note at a time: it stops there and says so. The step format is 2.7's: a project of 2.8.3 opens in 2.7 and later.
 * The work: seq.c span_len / span_set (a free take uses them too); span_why: why it stopped short */
UI_SMALL static uint32_t note_span(const track_t *t, uint32_t i)   /* LEN: the steps step i's notes sound */
{
    uint8_t s[4];
    uint32_t ns;
    if (!step_on(&t->step[i]) || !(ns = span_notes(&t->step[i], s)))
        return note_len(t, i);
    return span_len(t, i, s, ns);
}
UI_SMALL static uint32_t note_span_set(track_t *t, uint32_t i, uint32_t want)
{
    uint8_t s[4];
    uint32_t ns;
    span_why = 3;
    if (!step_on(&t->step[i]) || !(ns = span_notes(&t->step[i], s)))
        return note_set_len(t, i, want);
    return span_set(t, i, s, ns, want);
}

/* a synth step's velocity as it plays (seq.c step_vel: ACC 127, else its VEL, 96 when 0, through its first note's level) */
UI_SMALL static uint32_t step_vel_shown(const step_t *st)
{
    uint32_t base = (st->flags & SF_ACCENT) ? 127u : (st->vel ? st->vel : 96u);
    return lvl_vel(st->lvl & 3u, base);
}
/* step i of track t has something to play (synth: notes, drums: a lane) */
UI_SMALL static int trk_step_on(const track_t *t, uint32_t i)
{
    return is_drum(t) ? dstep_mask(&t->dstep[i % NSTEP]) != 0u : step_on(&t->step[i % NSTEP]);
}

UI_SMALL static void step_clear(step_t *st)
{
    memset(st, 0, sizeof *st);
    st->time = ST_REST;
}

/* undo / redo (EDIT + OCT- / OCT+): the marked pattern and the one now swap places */
UI_SMALL static int undo_swap(int redo)
{
    track_t *t;
    int16_t len;
    if (!undo.valid || (uint32_t)!!redo != undo.undone)
        return 0;
    t = &trk[undo.trk % NTRK];
    fm1_irq_off();
    {
        uint32_t i;
        for (i = 0; i < NSTEP; i++) {
            step_t x = t->step[i];
            int8_t m = t->micro[i];
            t->step[i] = undo.st[i];
            undo.st[i] = x;
            t->micro[i] = undo.micro[i];                 /* (2.7) and its nudge */
            undo.micro[i] = m;
        }
    }
    len = t->p[P_SLEN];
    t->p[P_SLEN] = undo.len;
    undo.len = len;
    undo.undone = (uint8_t)!redo;
    fm1_irq_on();
    sync_reload = 1;
    ui.force = 1;
    return 1;
}

/* SEQ cursor: wraps inside the pattern length, the bank follows, a step entry ends */
UI_SMALL static void cursor_set(int32_t c)
{
    int32_t len = TSEL->p[P_SLEN] > 0 ? TSEL->p[P_SLEN] : 1;
    ui.cursor = (uint8_t)((c % len + len) % len);
    ui.bank = (uint8_t)(ui.cursor / 16u);
    ui.entry_open = 0;
    ui.note_k = 0;
}

UI_SMALL static void cursor_fix(void)                           /* LEN got shorter: onto the last step */
{
    if (ui.cursor >= (uint32_t)TSEL->p[P_SLEN])
        cursor_set(TSEL->p[P_SLEN] - 1);
    if (ui.note_k && ui.note_k >= TSEL->step[ui.cursor].n)
        ui.note_k = (uint8_t)(TSEL->step[ui.cursor].n ? TSEL->step[ui.cursor].n - 1u : 0u);
}

/* ---- SLOOP 2.7.2: SEQ > NOTES, the synth tracks' note editor (after Melodee's NOTES page, keremimo, GPL-3.0: the
 * idea, not its code; SLOOP keeps its steps). The note under edit: step ui.cursor, note ui.note_k of its chord. KNOB 1
 * walks the notes (a chord's one by one) and the empty steps; a note's TIEs are its length, not stops. KNOB 2 its
 * pitch, KNOB 3 its length (note_set_len), KNOB 4 its FORCE, PRESETS the zoom; OCT+ held its sheet (SLIDE, NUDGE,
 * FILL, MOVE, COPY, DELETE). The drum grid (ui_studio.c) has the same sheet for a hit */
static const uint8_t NV_ZOOM[4] = {8, 16, 32, 64};
static const char *const FORCE_N[5] = {"GHOST", "SOFT", "NORM", "HARD", "ACC"};
static const uint8_t F_LVL[4] = {LV_GHOST, LV_SOFT, LV_NORM, LV_HARD};
static const char *const SHEET_N[6] = {"SLIDE", "NUDGE", "FILL", "MOVE", "COPY", "DELETE"};
static const char *const FILL_N[3] = {"NORMAL", "FILL", "NO FILL"};
static const char *const DSHEET_N[6] = {"RATCHET", "NUDGE", "FILL", "MOVE", "COPY", "DELETE"};
UI_SMALL static void note_walk(int32_t dir)
{
    track_t *t = TSEL;
    uint32_t len = trk_len(t), i = ui.cursor % len, guard = len;
    const step_t *st = &t->step[i];
    if (dir > 0 && step_on(st) && ui.note_k + 1u < st->n) {
        ui.note_k++;
        return;
    }
    if (dir < 0 && step_on(st) && ui.note_k) {
        ui.note_k--;
        return;
    }
    do                                                  /* (the TIEs belong to the note before them) */
        i = dir > 0 ? (i + 1u) % len : (i + len - 1u) % len;
    while (--guard && t->step[i].time == ST_TIE);
    cursor_set((int32_t)i);
    if (dir < 0 && step_on(&t->step[i]))
        ui.note_k = (uint8_t)(t->step[i].n - 1u);       /* (back: the chord's last note) */
}
UI_SMALL static uint32_t note_force(const step_t *st, uint32_t k)   /* 0 GHOST .. 3 HARD, 4 ACC (the step's accent) */
{
    uint32_t l = (st->lvl >> (2u * k)) & 3u;
    if (st->flags & SF_ACCENT)
        return 4u;
    return l == LV_GHOST ? 0u : l == LV_SOFT ? 1u : l == LV_HARD ? 3u : 2u;
}
UI_SMALL static void note_force_set(step_t *st, uint32_t k, uint32_t f)
{
    uint32_t sh = 2u * k;
    st->lvl = (uint8_t)((st->lvl & ~(3u << sh)) | (uint32_t)F_LVL[f > 3u ? 3u : f] << sh);
    st->flags = (uint8_t)((st->flags & ~SF_ACCENT) | (f == 4u ? SF_ACCENT : 0u));
}
static uint8_t drop2(uint32_t v, uint32_t k)            /* a 2-bit field per note: note k's taken out */
{
    return (uint8_t)((v & ((1u << (2u * k)) - 1u)) | ((v >> (2u * k + 2u)) << (2u * k)));
}
UI_SMALL static void note_del_one(step_t *st, uint32_t k)   /* note k out of a chord's step */
{
    uint32_t j, c;
    for (j = k; j + 1u < st->n; j++)
        st->note[j] = st->note[j + 1u];
    st->lvl = drop2(st->lvl, k);
    st->rat = drop2(st->rat, k);
    c = (st->flags & SF_CONT_ALL) / SF_CONT0;
    c = (c & ((1u << k) - 1u)) | ((c >> (k + 1u)) << k);
    st->flags = (uint8_t)((st->flags & ~SF_CONT_ALL) | c * SF_CONT0);
    st->n--;
}
UI_SMALL static void note_del(track_t *t, uint32_t i, uint32_t k)   /* one note of a chord; the last one: the step */
{
    step_t *st = &t->step[i];
    uint32_t j, c;
    if (!step_on(st))
        return;
    if (st->n <= 1u) {
        note_span_set(t, i, 1);                         /* (its TIEs: RESTs; 2.8.3: where it went on under others, out) */
        step_clear(st);
        return;
    }
    {   /* (2.8.3) one note of a chord: the chord back to one step, then the others as long again (its going on: gone) */
        uint32_t w = note_span(t, i);
        if (w > 1u && w != note_len(t, i)) {
            note_span_set(t, i, 1);
            note_del_one(st, k);
            note_span_set(t, i, w);
            return;
        }
    }
    for (j = k; j + 1u < st->n; j++)
        st->note[j] = st->note[j + 1u];
    st->lvl = drop2(st->lvl, k);
    st->rat = drop2(st->rat, k);
    c = (st->flags & SF_CONT_ALL) / SF_CONT0;
    c = (c & ((1u << k) - 1u)) | ((c >> (k + 1u)) << k);
    st->flags = (uint8_t)((st->flags & ~SF_CONT_ALL) | c * SF_CONT0);
    st->n--;
}
UI_SMALL static int step_free(const track_t *t, uint32_t i)   /* nothing there: no note, no TIE */
{
    return !step_on(&t->step[i]) && t->step[i].time != ST_TIE;
}
/* a note (its step, TIEs, nudge, fill, locks) one step on or back (copy: to just after it, the original stays);
 * the steps it goes to must be free, inside the pattern. Returns where it is now, or -1 */
UI_SMALL static int32_t note_shift(track_t *t, uint32_t i, int32_t dir, int copy)
{
    uint32_t len = trk_len(t), n = note_len(t, i), j, to;
    if (!step_on(&t->step[i]) || note_span(t, i) != n)
        return -1;                                      /* (2.8.3: one going on under later notes: LEN 1 first) */
    to = copy ? i + n : dir > 0 ? i + 1u : i - 1u;
    if ((!copy && dir < 0 && i == 0u) || to + n > len)
        return -1;
    for (j = 0; j < n; j++)
        if ((to + j < i || to + j >= i + n) && !step_free(t, to + j))
            return -1;
    fm1_irq_off();
    if (copy) {
        for (j = 0; j < n; j++)
            t->step[to + j] = t->step[i + j];
    } else if (dir > 0) {
        for (j = n; j > 0; j--)
            t->step[i + j] = t->step[i + j - 1u];
        step_clear(&t->step[i]);
    } else {
        for (j = 0; j < n; j++)
            t->step[i - 1u + j] = t->step[i + j];
        step_clear(&t->step[i + n - 1u]);
    }
    t->micro[to] = t->micro[i];
    step_fill_set(t, to, step_fill(t, i));
    for (j = 0; j < NLOCK; j++)
        if (t->lock[j].step == i) {
            if (!copy)
                t->lock[j].step = (uint8_t)to;
            else {
                int k = lock_find(t, to, t->lock[j].param, 1);
                if (k >= 0) {
                    t->lock[k].step = (uint8_t)to;
                    t->lock[k].param = t->lock[j].param;
                    t->lock[k].val = t->lock[j].val;
                }
            }
        }
    if (!copy) {
        t->micro[i] = 0;
        step_fill_set(t, i, FC_NORM);
    }
    fm1_irq_on();
    return (int32_t)to;
}
/* (2.7.2) OCT+ on the NOTES page and the drum grid: a tap acts on release (its job until now), a hold (0.4 s) opens the
 * sheet. Returns pressed without OCT+ while it is down; *ev: 1 tapped, 2 held. OCT- pressed meanwhile: OCT+ as before */
static uint8_t octp;
static uint32_t octp_t;
UI_SMALL static uint32_t octp_filter(uint32_t pressed, uint32_t *ev)
{
    uint32_t ub = 1u << panel.btn[B_OCTUP];
    *ev = 0;
    if (pressed & ub) {
        octp = 1;
        octp_t = fm1_ms;
        pressed &= ~ub;
    }
    if (octp == 1u && (fm1_in.buttons & (1u << panel.btn[B_OCTDN]))) {
        octp = 0;
        return pressed | ub;                            /* (both: the octave back to 0, as before) */
    }
    if (octp && !(fm1_in.buttons & ub)) {
        *ev = octp == 1u;
        octp = 0;
    } else if (octp == 1u && fm1_ms - octp_t >= 400u) {
        octp = 2;
        *ev = 2;
    }
    return pressed;
}
/* (2.8.1) the sheet (NOTES, the drum grid) as a strip along the bottom, over the knob area, so the
 * sequencer itself stays fully visible: the row KNOB 1 picks is lit in the middle with its value, the
 * rows before and after it faint on each side, and six dots for the place in the list. OCT+ acts, OCT- closes. */
UI_SMALL static void sheet_bar(int32_t y, const char *const *lab, const char *const *val, uint32_t sel, uint16_t acc)
{
    uint32_t prev = (sel + 5u) % 6u, next = (sel + 1u) % 6u, i;
    int32_t x = 6, lw = text_w(&FONT_S, lab[sel]);
    int32_t vw = val[sel] && val[sel][0] ? text_w(&FONT_S, val[sel]) + 6 : 0;
    cv_rect(0, y, 240, 16, C_BLACK);                   /* the strip */
    cv_rect(0, y, 240, 1, C_LINE);
    cv_text(x, y + 2, &FONT_S, lab[prev], C_DIM);      /* the row before (faint) */
    x += text_w(&FONT_S, lab[prev]) + 10;
    cv_rect(x - 3, y + 1, lw + vw + 6, 14, acc);       /* the row under edit, lit */
    cv_text(x, y + 2, &FONT_S, lab[sel], C_WHITE);
    if (vw)
        cv_text(x + lw + 6, y + 2, &FONT_S, val[sel], C_WHITE);
    x += lw + vw + 10;
    cv_text(x, y + 2, &FONT_S, lab[next], C_DIM);      /* the row after (faint) */
    for (i = 0; i < 6u; i++)                            /* the place in the six */
        cv_rect(200 + (int32_t)i * 6, y + 6, 4, 4, i == sel ? acc : C_DIM);
}

UI_SMALL static void note_name(char *b, uint32_t n)
{
    str_cpy(b, N_NOTE[n % 12u], 4);
    fmt_int(b + str_len(b), (int32_t)(n / 12u) - 1);
}

UI_SMALL static void open_family(uint32_t fam)
{
    if (!ui.home && cur_page()->fam == fam) {          /* same button again: next page */
        uint32_t i = ui.page + 1u;
        while (i < NPAGES && PAGES[i].fam == fam && !page_shown(&PAGES[i]))
            i++;                                        /* (not a page of another engine: EDIT > FILTER) */
        if (i >= NPAGES || PAGES[i].fam != fam)
            i = page_first(fam);
        ui.page = (uint8_t)i;
    } else {
        ui.page = ui.fam_last[fam] && PAGES[ui.fam_last[fam]].fam == fam && page_shown(&PAGES[ui.fam_last[fam]])
                      ? ui.fam_last[fam] : (uint8_t)page_first(fam);
    }
    ui.fam_last[fam] = ui.page;
    ui.home = 0;
    page_entered();
}

/* SELECT on a page: the previous / next page of its family, as tapping the button again but both ways,
 * stopping at the ends. Not the screens of their own (SONG, DRUMS) nor a family of one page (TRACKS):
 * 0 then, and SELECT is the tempo there */
UI_SMALL static int page_walk(int32_t s)
{
    const page_t *pg = cur_page();
    uint32_t i, fam = pg->fam, n = 0;
    int32_t cur = -1, to;
    uint8_t idx[16];                               /* (2.7: GLO has 9 pages with MIDI 3) */
    if (ui.home || pg->scope == SC_SONG || pg->scope == SC_DRUM)
        return 0;
    for (i = 0; i < NPAGES && n < 16u; i++) {
        if (PAGES[i].fam != fam || PAGES[i].scope == SC_SONG || PAGES[i].scope == SC_DRUM || !page_shown(&PAGES[i]))
            continue;
        if (i == ui.page)
            cur = (int32_t)n;
        idx[n++] = (uint8_t)i;
    }
    if (n < 2u || cur < 0)
        return 0;
    to = clamp(cur + s, 0, (int32_t)n - 1);
    if (to != cur) {
        ui.page = idx[to];
        ui.fam_last[fam] = ui.page;
        page_entered();
    }
    return 1;
}

/* the page shown is one the selected track has (2.6: EDIT > FILTER, ANALOG only): after a track or engine change,
 * from the previous page of the family that it has (a hidden page is never the first one), once a frame */
UI_SMALL static void page_fix(void)
{
    uint32_t i = ui.page, fam = PAGES[i].fam;
    if (ui.home || page_shown(&PAGES[i]))
        return;
    while (i > 0u && PAGES[i - 1u].fam == fam && !page_shown(&PAGES[i - 1u]))
        i--;
    ui.page = (uint8_t)(i > 0u && PAGES[i - 1u].fam == fam ? i - 1u : page_first(fam));
    ui.fam_last[fam] = ui.page;
    page_entered();
}

#if BOARD_SMK37
static uint8_t vis_on_req;                         /* (mod) go_home: the visualiser on (ui_draw.c takes it) */
#endif
UI_SMALL static void go_home(void)
{
#if FELUCCA_ARRANGER
    ui.home = 0;
    ui.page = (uint8_t)page_first(FAM_TRK);
#if BOARD_SMK37
    vis_on_req = 1;                                 /* (mod) home is the visualiser (the default view) */
#endif
#else
    ui.home = 1;
#endif
    ui.entry_open = 0;
    ui.hot_t = 0;
    song.seq_mode = 0;
    ui.force = 1;
}

/* ------------------------------------------------------- track setup --- */
/* LIVE: no factory sequence patterns. Loading a sound (factory or user preset) never
 * writes the sequencer: every pattern is the one the player records or enters. */

/* the parts' sounds at power-on (engine, preset): bass, pad, lead */
static const uint8_t TRK_DEF[NPART][2] = {{0, 14}, {ENGI_FM6, 0}, {6, 4}};   /* (mod) MOOG ROUND, RHODES, JUNO PAD */
UI_SMALL static uint32_t trk_def_engine(uint32_t i) { return i < NPART ? TRK_DEF[i][0] : 0u; }

UI_SMALL static int seq_is_empty(const track_t *t) { return track_empty(t); }

UI_SMALL static void track_defaults_steps(track_t *t) { steps_clear(t); }

/* what loading a sound (factory or user preset) leaves alone: the mix (LEVEL, PAN, MUTE:
 * the TRACKS faders, and the track FILTER), the pattern parameters (LEN, DIV, SWING, GATE) and the key the part plays
 * in (ROOT, SCALE, QNT, CHORD: the song's; SEL + key sets the root of every part). The SLICER is
 * part of the sound: a factory preset turns it OFF (its defaults), a user preset brings its own */
UI_SMALL static int param_kept(uint32_t i)
{
    return i == P_LEVEL || i == P_PAN || i == P_MUTE || (i >= P_SLEN && i <= P_SGATE) ||
           (i >= P_ROOT && i <= P_QUANT) || i == P_CHORD || i == P_TFLT || i == P_STRUM || i == P_VLEAD;
}

/* preset pi of the engine the track asked for: the whole sound (not the pattern parameters) */
/* SLOOP 2.7: a sound loaded while the track's arpeggiator runs keeps it: its settings (MODE … ORDER, never written: the
 * audio ISR never sees them change) and the notes it holds (seq.c arp_keep_req: the panic of this track leaves them).
 * With the arp OFF, or the arp the old sound brought (2.7.1), a preset brings its own arp, as before */
UI_SMALL static int arp_param(uint32_t i) { return i >= P_AMODE && i <= P_AORDER; }
/* 2.7.1: is the arp that runs the sound's own, as the sound brought it (8BIT ARP, a user preset with an arp)? Then the
 * next sound replaces it with its own (most often OFF), as up to 2.6: only an arp you turned on or changed goes on.
 * (2.7 kept any running arp: after 8BIT ARP, every sound arpeggiated.) The sound loaded: t->engine (not eng_req,
 * already the new one when the ENGINE changes), t->preset, or user_of(t) */
UI_SMALL static int arp_is_sounds(const track_t *t)
{
    int16_t a[8];
    uint32_t i, k = user_of(t);
    if (k < UP_SLOTS) {
        if (up_arp_of(k, a))
            return 0;
    } else {
        const engine_t *e = ENGINES[t->engine % NENGINES];
        const preset_t *pr;
        if (t->user || !e->npresets)
            return 0;
        pr = &e->presets[t->preset % e->npresets];
        for (i = 0; i < 8u; i++)
            a[i] = (int16_t)(i < 4u && pr->arp[i] ? pr->arp[i] - 1 : TP[P_AMODE + i].def);
    }
    for (i = 0; i < 8u; i++)
        if (t->p[P_AMODE + i] != a[i])
            return 0;
    return 1;
}
UI_SMALL static void apply_preset_to(track_t *t, uint32_t pi)
{
    const engine_t *e = ENGINES[t->eng_req % NENGINES];
    uint32_t i;
    int keep_arp = t->p[P_AMODE] != 0 && !arp_is_sounds(t), kbd_hold = !t->p[P_AMODE] && t->p[P_AHOLD];   /* (2.7: KBD HOLD stays on) */
    if (is_drum(t))
        return;
    if (keep_arp)
        arp_keep_req |= (uint8_t)(1u << trk_index(t));   /* (before the panic below) */
    sound_change(t);                                  /* (2.6: what sounds fades out with the old sound, no click) */
    panic_req |= (uint8_t)(1u << trk_index(t));       /* MONO/POLY may change: release what sounds */
    t->user = 0;
    if (t == TSEL)
        sync_reload = 1;
    if (!e->npresets)
        return;
    pi %= e->npresets;
    t->preset = (uint8_t)pi;
    for (i = 0; i < P_E0; i++)                        /* the rest of the sound to its defaults: a preset */
        if (!param_kept(i) && !(keep_arp && arp_param(i)) && !(kbd_hold && i == P_AHOLD))
            t->p[i] = TP[i].def;                     /* sounds the same after any edit (not the pattern, not the mix) */
    for (i = 0; i < 8u; i++)
        t->p[P_E0 + i] = (int16_t)e->presets[pi].e[i];
    t->p[P_ATK] = e->presets[pi].env[0];
    t->p[P_DEC] = e->presets[pi].env[1];
    t->p[P_SUS] = e->presets[pi].env[2];
    t->p[P_REL] = e->presets[pi].env[3];
    t->p[P_ED_FLT] = e->presets[pi].fenv;
    t->p[P_ED_FX] = preset_trim(t->eng_req % NENGINES, pi);  /* level-matched (tools/level_presets.py) */
    t->p[P_VOICE] = e->presets[pi].mono ? V_LEGATO : V_POLY;   /* mono presets keep the legato feel */
    {   /* the rest of the patch: sends, arpeggiator (never a pattern: LIVE) */
        static const uint8_t FX_DEF[4] = {0, 24, 28, 36};
        const preset_t *pr = &e->presets[pi];
        for (i = 0; i < 4u; i++) {
            t->p[P_DIST + i] = (int16_t)(pr->fx[i] ? pr->fx[i] - 1 : FX_DEF[i]);
            if (!keep_arp)
                t->p[P_AMODE + i] = (int16_t)(pr->arp[i] ? pr->arp[i] - 1 : TP[P_AMODE + i].def);
        }
        preset_extras(t->p, pr);                     /* glide, pitch / LFO modulation, voice mode */
        if (mw_set(trk_index(t), preset_mwf(pr)))   /* (mod) the mod wheel: vibrato or the filter */
            settings_later = 1;
    }
    fm6_track_loaded(t);                             /* FM6: the preset's patch (its PTCH) */
}

/* the engine's defaults and its first preset. With the audio IRQ off: the ISR sees the old engine with
 * its values or the new one with its own (voice.c engine_block), never one with the other's */
UI_SMALL static void set_engine_of(track_t *t, uint32_t ei)
{
    const engine_t *e = ENGINES[ei % NENGINES];
    uint32_t i;
    if (is_drum(t))
        return;
    fm1_irq_off();
    locks_restore(t);                                 /* (a lock in force: its base first, then the new sound) */
    sound_change(t);                                  /* (2.6: the sound as it is, before anything new is written) */
    t->eng_req = (uint8_t)(ei % NENGINES);
    for (i = 0; i < 8u; i++)
        t->p[P_E0 + i] = e->edit[i].def;
    apply_preset_to(t, 0);
    fm1_irq_on();
}

UI_SMALL static void apply_preset(uint32_t pi) { apply_preset_to(TSEL, pi); }
UI_SMALL static void set_engine(uint32_t ei) { set_engine_of(TSEL, ei); }

UI_SMALL static void track_defaults(track_t *t)
{
    uint32_t i;
    for (i = 0; i < P_E0; i++)
        t->p[i] = TP[i].def;
    track_defaults_steps(t);
}

/* switch engine (its defaults + first preset) and say so */
UI_SMALL static void select_engine(uint32_t e)
{
    if (is_drum(TSEL))
        return;
    set_engine(e);
    ui_say("ENGINE ", ENGINES[TSEL->eng_req]->name);
    ui.force = 1;
}

/* the factory presets as one list by kind (basses, keys, organs, pads, leads, plucks and bells, stabs,
 * the rest), then the used user presets: the PRESETS knob and the PRESETS page browse it. By name: an
 * engine's preset table may change order; tests/ui_pages_test.c checks every preset is here once */
/* (mod) Kevin's library: KEYS, SYNTH, BASS and RHYTHM, 32 of each (two pages of 16), after Tame Impala, FKJ and Tycho */
enum { BK_KEYS, BK_SYNTH, BK_BASS, BK_RHYTHM, BK_PLUCK, BK_ORCHID };   /* (mod: PLUCK, plucks and Juno brass; ORCHID) */
static const char *const BANK_KIND[] = {"KEYS", "SYNTH", "BASS", "RHYTM", "PLUCK", "ORCHD"};
_Static_assert(sizeof BANK_KIND / sizeof BANK_KIND[0] == BK_ORCHID + 1u, "a name a kind");
static const struct { uint8_t kind, e; const char *name; } BANK[] = {
    {BK_KEYS, 4, "GRAND PNO"}, {BK_KEYS, 4, "WARM PNO"}, {BK_KEYS, 4, "FELT PIANO"},
    {BK_KEYS, 4, "DUSTY PNO"}, {BK_KEYS, 4, "LOFI KEYS"}, {BK_KEYS, 1, "PHASE WURLI"},
    {BK_KEYS, 1, "WURLI 70S"}, {BK_KEYS, 1, "FKJ WURLI"}, {BK_KEYS, 1, "CLAV FUNK"},
    {BK_KEYS, ENGI_FM6, "RHODES"}, {BK_KEYS, ENGI_FM6, "SUITCASE"}, {BK_KEYS, ENGI_FM6, "DYNO EP"},
    {BK_KEYS, ENGI_FM6, "NEO RHODES"}, {BK_KEYS, ENGI_FM6, "WOOD MALLET"}, {BK_KEYS, ENGI_FM6, "GLASS KEYS"},
    {BK_KEYS, 7, "VOX ORGAN"}, {BK_KEYS, 7, "WARM ORGAN"}, {BK_KEYS, 7, "LESLIE ORG"},
    {BK_KEYS, 7, "CHURCH ORG"}, {BK_KEYS, 7, "JAZZ ORGAN"}, {BK_KEYS, 6, "JUNO KEYS"}, {BK_KEYS, 6, "JUNO EP"},
    {BK_KEYS, 6, "HAZY KEYS"}, {BK_KEYS, 6, "DREAMY EP"}, {BK_KEYS, 2, "FUZZ KEYS"},
    {BK_KEYS, 2, "WOW KEYS"}, {BK_KEYS, 2, "LONELY KEY"}, {BK_KEYS, 2, "ORANGE SKY"},
    {BK_KEYS, 2, "TAPE BELL"}, {BK_KEYS, 1, "FM VIBES"}, {BK_KEYS, ENGI_FM6, "TYCHO BELLS"},
    {BK_KEYS, 1, "DREAM BOX"},
    {BK_SYNTH, 6, "JUNO PAD"}, {BK_SYNTH, 6, "SOFT BRASS"}, {BK_SYNTH, 6, "VELVET PAD"},
    {BK_SYNTH, 6, "CLOUD PAD"}, {BK_SYNTH, 6, "SUNSET STR"}, {BK_SYNTH, 0, "TYCHO PAD"},
    {BK_SYNTH, 0, "TYCHO LEAD"}, {BK_SYNTH, 0, "CURRENTS"}, {BK_SYNTH, 0, "BOC DRIFT"},
    {BK_SYNTH, 0, "AFTERGLOW"}, {BK_SYNTH, 0, "PSYCH LEAD"}, {BK_SYNTH, 0, "TAPE PAD"},
    {BK_SYNTH, 2, "HAZE LEAD"}, {BK_SYNTH, 2, "VHS CHOIR"}, {BK_SYNTH, ENGI_GRAIN, "GHOST PAD"},
    {BK_SYNTH, 4, "MELLO FLUTE"}, {BK_SYNTH, 0, "SUNBEAM"}, {BK_SYNTH, 6, "SEA BREEZE"},
    {BK_SYNTH, 2, "MIRAGE"}, {BK_SYNTH, 0, "GOLDEN HR"}, {BK_SYNTH, 6, "WAVY STRNG"},
    {BK_SYNTH, 0, "LAVA LAMP"}, {BK_SYNTH, 6, "PSYCH BRASS"}, {BK_SYNTH, ENGI_GRAIN, "STARDUST"},
    {BK_SYNTH, ENGI_GRAIN, "ANGEL FLUT"}, {BK_SYNTH, 5, "CHOIR HAZE"}, {BK_SYNTH, 0, "LUCID SKY"},
    {BK_SYNTH, ENGI_FM6, "DAYBREAK"}, {BK_SYNTH, 2, "NOSTALGIA"}, {BK_SYNTH, 6, "TIDE LEAD"},
    {BK_SYNTH, ENGI_NOISE, "SOLAR WIND"}, {BK_SYNTH, 7, "DRIFTWOOD"},
    {BK_BASS, 6, "JUNO BASS"}, {BK_BASS, 6, "JUNO SUB"}, {BK_BASS, 6, "WARM BASS"},
    {BK_BASS, 0, "LUCID BASS"}, {BK_BASS, 0, "WAVE BASS"}, {BK_BASS, 0, "PSYCH BASS"},
    {BK_BASS, 0, "MOOG ROUND"}, {BK_BASS, 0, "TAME FUZZ"}, {BK_BASS, 0, "HOFNER"},
    {BK_BASS, 0, "SUB SINE"}, {BK_BASS, 0, "TYCHO BASS"}, {BK_BASS, 0, "SYNTH PICK"},
    {BK_BASS, 0, "DUST BASS"}, {BK_BASS, 0, "WOBBLY BS"}, {BK_BASS, 6, "SOFT BASS"},
    {BK_BASS, ENGI_FM6, "FM ROUND"}, {BK_BASS, ENGI_FM6, "FM DEEP"}, {BK_BASS, ENGI_FM6, "FM SLAP"},
    {BK_BASS, ENGI_FM6, "WOOD BASS"}, {BK_BASS, 1, "DX BASS"}, {BK_BASS, 1, "PICK BASS"},
    {BK_BASS, 2, "SUN BASS"}, {BK_BASS, 2, "CZ BASS"}, {BK_BASS, 2, "CZ PLUCK B"},
    {BK_BASS, ENGI_PHYS, "PLUCK UPRT"}, {BK_BASS, 0, "PICKED BS"}, {BK_BASS, 6, "ROUND SUB"},
    {BK_BASS, ENGI_PHYS, "STRING BASS"}, {BK_BASS, ENGI_PHYS, "NYLON BASS"}, {BK_BASS, 3, "CHIP BASS"},
    {BK_BASS, 7, "ORGAN BASS"}, {BK_BASS, 5, "WOW BASS"},
    {BK_RHYTHM, 0, "PULSING PAD"}, {BK_RHYTHM, 0, "TRANCE GATE"}, {BK_RHYTHM, 0, "FILTER STEP"},
    {BK_RHYTHM, 0, "WOBBLE 8TH"}, {BK_RHYTHM, 0, "SWELL PUMP"}, {BK_RHYTHM, 0, "ECHO PLUCK"},
    {BK_RHYTHM, 0, "DOTTED KEYS"}, {BK_RHYTHM, 0, "TREMOLO 16"}, {BK_RHYTHM, 0, "STUTTER PAD"},
    {BK_RHYTHM, 0, "RAMP BASS"}, {BK_RHYTHM, 0, "DUB CHORDS"}, {BK_RHYTHM, 0, "ACID LOOP"},
    {BK_RHYTHM, 0, "SIDECHAIN"}, {BK_RHYTHM, 0, "WARM ARP"}, {BK_RHYTHM, 0, "COAST ARP"},
    {BK_RHYTHM, 6, "JUNO GATE"}, {BK_RHYTHM, 6, "PWM PULSE"}, {BK_RHYTHM, 6, "RESO 16THS"},
    {BK_RHYTHM, 6, "TRIPLET SWP"}, {BK_RHYTHM, 2, "CZ PULSE"}, {BK_RHYTHM, 2, "PHASE CHOP"},
    {BK_RHYTHM, 2, "GLITCH KEYS"}, {BK_RHYTHM, 1, "FM RIPPLE"}, {BK_RHYTHM, 1, "BELL ECHOES"},
    {BK_RHYTHM, 1, "ARP BELLS"}, {BK_RHYTHM, ENGI_GRAIN, "GRAIN PULSE"}, {BK_RHYTHM, ENGI_GRAIN, "GRAIN GATE"},
    {BK_RHYTHM, ENGI_NOISE, "RAIN PULSE"}, {BK_RHYTHM, ENGI_FM6, "TINE TREM"}, {BK_RHYTHM, ENGI_FM6, "GLASS ECHO"},
    {BK_RHYTHM, 1, "TREM BELLS"}, {BK_RHYTHM, 4, "PIZZ PULSE"},
    {BK_PLUCK, 6, "BUBBLE BRS"}, {BK_PLUCK, 6, "SOFT HORNS"}, {BK_PLUCK, 6, "BRASS SWELL"},
    {BK_PLUCK, 6, "PUFFY BRASS"}, {BK_PLUCK, 6, "JUNO FANFR"}, {BK_PLUCK, 6, "MELLOW BRS"},
    {BK_PLUCK, 6, "BRASS STAB"}, {BK_PLUCK, 6, "CLOUD BRASS"}, {BK_PLUCK, 6, "BUBBLE PLK"},
    {BK_PLUCK, 0, "SUN PLUCK"}, {BK_PLUCK, 0, "SAW PLUCK"}, {BK_PLUCK, 1, "GLASS PLUCK"},
    {BK_PLUCK, 1, "KALIMBA PLK"}, {BK_PLUCK, 1, "MARIMBA PLK"}, {BK_PLUCK, 2, "CZ PLUCK"},
    {BK_PLUCK, ENGI_PHYS, "NYLON PLK"},
    /* (mod) ORCHID: sounds in the spirit of Telepathic Instruments' Orchid (VA, reed piano, FM; a bass) */
    {BK_ORCHID, 0, "OPAL PAD"}, {BK_ORCHID, ENGI_FM6, "REED PIANO"}, {BK_ORCHID, 0, "VELVET STR"},
    {BK_ORCHID, 0, "SILK BRASS"}, {BK_ORCHID, ENGI_FM6, "WARM REED"}, {BK_ORCHID, 0, "HALO PAD"},
    {BK_ORCHID, 0, "MOON LEAD"}, {BK_ORCHID, ENGI_FM6, "FM GLOW"}, {BK_ORCHID, 0, "DUSK SWELL"},
    {BK_ORCHID, ENGI_FM6, "CRYSTAL KEY"}, {BK_ORCHID, 0, "PETAL HIT"}, {BK_ORCHID, 0, "SUNNY KEYS"},
    {BK_ORCHID, ENGI_FM6, "FM HORNS"}, {BK_ORCHID, 0, "WARPED PAD"}, {BK_ORCHID, 0, "ORC BASS"},
    {BK_ORCHID, 0, "ORC SYNBASS"},
};
#define NBANK (sizeof BANK / sizeof BANK[0])
static uint8_t bank_pi[NBANK];                       /* the preset index of each entry in its engine */
static uint8_t bank_ready;
UI_SMALL static void bank_resolve(void)
{
    uint32_t i, k;
    for (i = 0; i < NBANK; i++) {
        const engine_t *e = ENGINES[BANK[i].e % NENGINES];
        bank_pi[i] = 0xFF;
        for (k = 0; k < e->npresets; k++)
            if (str_eq(e->presets[k].name, BANK[i].name))
                bank_pi[i] = (uint8_t)k;
    }
    bank_ready = 1;
}
UI_SMALL static uint32_t base_pos(uint32_t *total)            /* list index of the selected track's preset (no favourites) */
{
    uint32_t i, cur = 0;
    if (!bank_ready)
        bank_resolve();
    for (i = 0; i < NBANK; i++)
        if (BANK[i].e == TSEL->eng_req && bank_pi[i] == TSEL->preset)
            cur = i;
    if (user_of(TSEL) < UP_SLOTS)
        cur = NBANK + up_rank(user_of(TSEL));
    *total = NBANK + up_count();
    return cur;
}

/* list index n (< total) -> engine, *k its preset; NENGINES = user preset, *k its slot (no favourites) */
UI_SMALL static uint32_t base_at(uint32_t n, uint32_t *k)
{
    if (!bank_ready)
        bank_resolve();
    if (n >= NBANK) {
        *k = up_nth(n - NBANK);
        return NENGINES;
    }
    *k = bank_pi[n] == 0xFF ? 0u : bank_pi[n];
    return BANK[n].e;
}
UI_SMALL static const char *base_kind(uint32_t n) { return n < NBANK ? BANK_KIND[BANK[n].kind] : "USER"; }

/* SLOOP 2.7: favourites (PRESETS page, KNOB 4): up to 16 sounds at the top of the PRESETS list, kept in the FM-1's
 * settings (project.c, the settings' side record). An entry: a factory sound, its BANK index; a user preset, FAV_USER |
 * its slot (an erased one is left out of the list). Program Change keeps the list without them (pc_poll) */
#define FAV_N KL_NFAV                                /* (mod: 128, eight pages of pads; 16 in the settings' side record) */
#define SIDE_FAV_N 16u
#define FAV_NONE 0xFFFFu
#define FAV_USER 0x8000u
#define FAV_NONE8 FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE, FAV_NONE
#define FAV_NONE32 FAV_NONE8, FAV_NONE8, FAV_NONE8, FAV_NONE8
static uint16_t fav[FAV_N] = {FAV_NONE32, FAV_NONE32, FAV_NONE32, FAV_NONE32};
_Static_assert(FAV_N == 128u, "the initialiser: FAV_N entries");
static void fav_del(uint32_t kits, uint32_t i);
static uint8_t fav_dirty;                            /* changed since the settings were written */
static int8_t fav_at = -1;                           /* the favourite the selected track's sound was loaded from */
UI_SMALL static uint32_t fav_list(uint32_t *b)                /* the favourites as base list indices, in order */
{
    uint32_t i, n = 0;
    for (i = 0; i < FAV_N; i++) {
        uint32_t f = fav[i];
        if (f == FAV_NONE)
            continue;
        if (f & FAV_USER) {
            if (!up_used(f & 0xFFu))
                continue;
            b[n++] = NBANK + up_rank(f & 0xFFu);
        } else if (f < NBANK) {
            b[n++] = f;
        }
    }
    return n;
}
UI_SMALL static uint32_t fav_key(void)                        /* the selected track's sound as a favourite entry */
{
    uint32_t i;
    if (!bank_ready)
        bank_resolve();
    if (user_of(TSEL) < UP_SLOTS)
        return FAV_USER | user_of(TSEL);
    for (i = 0; i < NBANK; i++)
        if (BANK[i].e == TSEL->eng_req && bank_pi[i] == TSEL->preset)
            return i;
    return FAV_NONE;
}
UI_SMALL static int fav_has(uint32_t key)
{
    uint32_t i;
    for (i = 0; i < FAV_N; i++)
        if (key != FAV_NONE && fav[i] == key)
            return 1;
    return 0;
}
UI_SMALL static void fav_toggle(int add)                      /* KNOB 4 on the PRESETS page: right adds, left removes */
{
    uint32_t key = fav_key(), i;
    if (key == FAV_NONE || is_drum(TSEL))
        return;
    if (add) {
        if (fav_has(key)) {
            ui_message("FAV: ALREADY");
            return;
        }
        for (i = 0; i < FAV_N && fav[i] != FAV_NONE; i++)
            ;
        if (i == FAV_N) {
            ui_message("FAVS FULL (128)");
            return;
        }
        fav[i] = (uint16_t)key;
        ui_message("FAV ADDED");
    } else {
        for (i = 0; i < FAV_N && fav[i] != key; i++)
            ;
        if (i == FAV_N)
            return;
        fav_del(0, i);                               /* (the order kept, the colours with them) */
        fav_at = -1;
        ui_message("FAV REMOVED");
    }
    fav_dirty = 1;
    ui.force = 1;
}
/* (mod) favourite drum kits: up to 16 kits (drums.c DRUM_KIT_NAMES indices), in the order added, kept in the settings'
 * side record after the sound favourites. Added and removed on the PRESETS page with the drum track selected (KNOB 4,
 * as the sounds); SEQ REC shows them on the pads (ui_pick.c PF_KITS) */
#define KFAV_NONE 0xFFu
#define KFAV_NONE8 KFAV_NONE, KFAV_NONE, KFAV_NONE, KFAV_NONE, KFAV_NONE, KFAV_NONE, KFAV_NONE, KFAV_NONE
#define KFAV_NONE32 KFAV_NONE8, KFAV_NONE8, KFAV_NONE8, KFAV_NONE8
static uint8_t kfav[FAV_N] = {KFAV_NONE32, KFAV_NONE32, KFAV_NONE32, KFAV_NONE32};
/* (mod) each favourite's pad colour (drums.c KL_RGB, 0: its kind's own), kitlay.fcol (sounds) / kcol (kits), a nibble a
 * favourite; they move with the favourite (FAVS page) */
static uint32_t fav_col(uint32_t kits, uint32_t i)
{
    const uint8_t *a = kits ? kitlay.kcol : kitlay.fcol;
    uint32_t c = (uint32_t)(a[(i >> 1) % (FAV_N / 2u)] >> ((i & 1u) * 4u)) & 15u;
    return c < KL_NCOL ? c : 0u;
}
static void fav_set_col(uint32_t kits, uint32_t i, uint32_t c)
{
    uint8_t *a = kits ? kitlay.kcol : kitlay.fcol;
    uint32_t sh = (i & 1u) * 4u;
    a[(i >> 1) % (FAV_N / 2u)] = (uint8_t)((a[(i >> 1) % (FAV_N / 2u)] & ~(15u << sh)) | ((c < KL_NCOL ? c : 0u) << sh));
}
static uint32_t fav_n(uint32_t kits)                  /* the favourites set (kits: the drum kits), the first FAV_N */
{
    uint32_t i;
    for (i = 0; i < FAV_N && (kits ? kfav[i] != KFAV_NONE : fav[i] != FAV_NONE); i++)
        ;
    return i;
}
static void fav_swap(uint32_t kits, uint32_t a, uint32_t b)   /* entries a and b change places, with their colours */
{
    uint32_t ca = fav_col(kits, a), cb = fav_col(kits, b);
    if (kits) {
        uint8_t t = kfav[a];
        kfav[a] = kfav[b], kfav[b] = t;
    } else {
        uint16_t t = fav[a];
        fav[a] = fav[b], fav[b] = t;
    }
    fav_set_col(kits, a, cb);
    fav_set_col(kits, b, ca);
}
static void fav_del(uint32_t kits, uint32_t i)        /* entry i out, the ones after it move up */
{
    for (; i + 1u < FAV_N; i++)
        fav_swap(kits, i, i + 1u);
    if (kits)
        kfav[FAV_N - 1u] = KFAV_NONE;
    else
        fav[FAV_N - 1u] = FAV_NONE;
    fav_set_col(kits, FAV_N - 1u, 0);
}
UI_SMALL static uint32_t kfav_list(uint8_t *b)                /* the favourite kits, in order (kits that exist) */
{
    uint32_t i, n = 0;
    for (i = 0; i < FAV_N; i++)
        if (kfav[i] < DRUM_KITS)
            b[n++] = kfav[i];
    return n;
}
UI_SMALL static int kfav_has(uint32_t kit)
{
    uint32_t i;
    for (i = 0; i < FAV_N; i++)
        if (kfav[i] == kit)
            return 1;
    return 0;
}
UI_SMALL static void kfav_toggle(int add)                     /* KNOB 4 on the PRESETS page, drum track */
{
    uint32_t kit = drum_kit(), i;
    if (add) {
        if (kfav_has(kit)) {
            ui_message("FAV: ALREADY");
            return;
        }
        for (i = 0; i < FAV_N && kfav[i] < DRUM_KITS; i++)
            ;
        if (i == FAV_N) {
            ui_message("FAV KITS FULL");
            return;
        }
        kfav[i] = (uint8_t)kit;
        ui_message("FAV KIT ADDED");
    } else {
        for (i = 0; i < FAV_N && kfav[i] != kit; i++)
            ;
        if (i == FAV_N)
            return;
        fav_del(1, i);
        ui_message("FAV KIT REMOVED");
    }
    fav_dirty = 1;
    ui.force = 1;
}
/* (mod) the FAVS page (SAVE, after PRESETS): the favourite sounds (a synth track selected) or kits (the drum track).
 * KNOB 1 picks one, KNOB 2 moves it (a detent a place, it swaps with its neighbour), KNOB 3 its pad colour, KNOB 4 twice
 * (within 1.5 s) removes it */
static uint8_t favs_sel;
static uint32_t favs_rm_t;                            /* REMOVE armed at (ms) */
static uint8_t favs_rm;                               /* REMOVE armed */
UI_SMALL static void favs_knob(uint32_t slot, int32_t steps)
{
    uint32_t kits = is_drum(TSEL), n = fav_n(kits), i;
    if (!n) {
        ui_message(kits ? "NO FAV KITS YET" : "NO FAVS YET");
        return;
    }
    if (favs_sel >= n)
        favs_sel = (uint8_t)(n - 1u);
    if (slot == 0u) {
        favs_sel = (uint8_t)clamp((int32_t)favs_sel + steps, 0, (int32_t)n - 1);
    } else if (slot == 1u) {                          /* MOVE: one place a detent, the way the knob turns */
        int32_t k, d = steps > 0 ? 1 : -1;
        for (k = steps < 0 ? -steps : steps; k > 0; k--) {
            int32_t to = (int32_t)favs_sel + d;
            if (to < 0 || to >= (int32_t)n)
                break;
            fav_swap(kits, favs_sel, (uint32_t)to);
            favs_sel = (uint8_t)to;
        }
        fav_at = -1;
        fav_dirty = 1;
    } else if (slot == 2u) {
        fav_set_col(kits, favs_sel, (uint32_t)clamp((int32_t)fav_col(kits, favs_sel) + steps, 0, (int32_t)KL_NCOL - 1));
        kitlay_dirty = 1;
        fav_dirty = 1;
    } else if (steps > 0) {                           /* REMOVE: armed, then done */
        if (favs_rm && fm1_ms - favs_rm_t < 1500u) {
            fav_del(kits, favs_sel);
            if (favs_sel && favs_sel >= fav_n(kits))
                favs_sel--;
            favs_rm = 0;
            fav_at = -1;
            fav_dirty = 1;
            ui_message(kits ? "FAV KIT REMOVED" : "FAV REMOVED");
        } else {
            favs_rm = 1;
            favs_rm_t = fm1_ms;
            ui_message("REMOVE: AGAIN");
        }
    }
    (void)i;
    ui.force = 1;
}
UI_SMALL static void favs_name(uint32_t kits, uint32_t i, char *b)   /* 13 bytes: favourite i's name */
{
    if (kits) {
        str_cpy(b, kfav[i] < DRUM_KITS ? DRUM_KIT_NAMES[kfav[i]] : "--", 13);
    } else if (fav[i] & FAV_USER) {
        if (up_used(fav[i] & 0xFFu))
            up_name(fav[i] & 0xFFu, b);
        else
            str_cpy(b, "(ERASED)", 13);
    } else if (fav[i] < NBANK) {
        uint32_t k, e = base_at(fav[i], &k);
        str_cpy(b, ENGINES[e]->presets[k].name, 13);
    } else {
        str_cpy(b, "--", 13);
    }
}
/* (mod) FADER BANK held: the selected track's sound, as edited, kept in the favourite it was loaded from. The favourite
 * becomes a user preset of its own (the slot it already had, or a free one), under the sound's name; picked again, it
 * plays the edited sound. Not while playing (a flash erase stops the audio ~50 ms) */
UI_SMALL static void fav_save_edit(void)
{
    uint32_t b[FAV_N], nf = fav_list(b), i, cnt = 0, idx = FAV_N, slot = UP_SLOTS, k;
    char nm[13];
    if (is_drum(TSEL)) {
        ui_message("DRUM TRACK: NO SOUND");
        return;
    }
    if (fav_at < 0 || (uint32_t)fav_at >= nf) {
        ui_message("PICK A FAV FIRST");
        return;
    }
    if (song.playing || transport_req) {
        ui_message("STOP BEFORE SAVE");
        return;
    }
    for (i = 0; i < FAV_N && idx == FAV_N; i++) {     /* the fav[] entry the fav_at-th listed one is */
        uint32_t f = fav[i];
        if (f == FAV_NONE || ((f & FAV_USER) ? !up_used(f & 0xFFu) : f >= NBANK))
            continue;
        if (cnt++ == (uint32_t)fav_at)
            idx = i;
    }
    if (idx == FAV_N)
        return;
    if (fav[idx] & FAV_USER) {
        slot = fav[idx] & 0xFFu;                      /* its own slot: over it */
    } else {
        for (k = 0; k < UP_SLOTS && slot == UP_SLOTS; k++) {   /* a free slot no favourite points to */
            uint32_t j, taken = up_used(k);
            for (j = 0; j < FAV_N && !taken; j++)
                taken = fav[j] == (FAV_USER | k);
            if (!taken)
                slot = k;
        }
        if (slot == UP_SLOTS) {
            ui_message("NO FREE USER SLOT");
            return;
        }
    }
    {
        uint32_t e = base_at(b[fav_at], &k);
        if (e == NENGINES)
            up_name(k, nm);
        else
            str_cpy(nm, ENGINES[e]->presets[k].name, 13);
    }
    if (up_store(slot, nm)) {
        ui_message("SAVE ERROR");
        return;
    }
    fav[idx] = (uint16_t)(FAV_USER | slot);
    TSEL->user = (uint8_t)(slot + 1u);                /* (the sound is that user preset now) */
    up_gen++;
    fav_dirty = 1;
    ui_say("FAV SAVED ", nm);
    ui.force = 1;
}
/* (2.7) the settings' side record: the theme (40 bytes, zero: none), then the favourites (ui.c fav) with a magic and a
 * CRC. A 2.7 beta wrote the theme alone (the rest erased: no favourites); an older SLOOP never reads it.
 * (mod) then the favourite kits, with their own magic and CRC: a record without them (80 bytes) reads as none */
#define FAVS_MAGIC 0x31564146u                      /* "FAV1" */
#define KFAVS_MAGIC 0x314B4146u                     /* "FAK1" */
typedef struct {
    theme_t th;
    uint32_t fmagic;
    uint16_t fav[SIDE_FAV_N];                       /* (mod: the first 16; all 32 in project.c kitlay) */
    uint32_t fcrc;
    uint32_t kmagic;
    uint8_t kfav[SIDE_FAV_N];
    uint32_t kcrc;
} side_rec_t;
UI_SMALL static void side_fill(side_rec_t *r)                /* what the settings' side record holds now */
{
    memset(r, 0, sizeof *r);
    if (theme_valid)
        r->th = theme;
    r->fmagic = FAVS_MAGIC;
    memcpy(r->fav, fav, sizeof r->fav);
    r->fcrc = st_crc32(&r->fmagic, 4u + sizeof r->fav);
    r->kmagic = KFAVS_MAGIC;
    memcpy(r->kfav, kfav, sizeof r->kfav);
    r->kcrc = st_crc32(&r->kmagic, 4u + sizeof r->kfav);
}
UI_SMALL static void side_take(side_rec_t *r)                /* a side record read back: what checks out (theme, favourites) */
{
    if (theme_check(&r->th)) {
        theme = r->th;
        theme_valid = 1;
    }
    if (r->fmagic == FAVS_MAGIC && r->fcrc == st_crc32(&r->fmagic, 4u + sizeof r->fav))
        memcpy(fav, r->fav, sizeof r->fav);
    if (r->kmagic == KFAVS_MAGIC && r->kcrc == st_crc32(&r->kmagic, 4u + sizeof r->kfav))
        memcpy(kfav, r->kfav, sizeof r->kfav);
}
/* the PRESETS list: the favourites, then every factory sound by kind, then the user presets */
UI_SMALL static uint32_t preset_pos(uint32_t *total)
{
    uint32_t b[FAV_N], nf = fav_list(b), cur = base_pos(total);
    *total += nf;
    if (fav_at >= 0 && (uint32_t)fav_at < nf && b[fav_at] == cur)
        return (uint32_t)fav_at;
    return nf + cur;
}
UI_SMALL static uint32_t preset_at(uint32_t n, uint32_t *k)
{
    uint32_t b[FAV_N], nf = fav_list(b);
    return base_at(n < nf ? b[n] : n - nf, k);
}
UI_SMALL static const char *preset_kind(uint32_t n)
{
    uint32_t b[FAV_N], nf = fav_list(b);
    return n < nf ? "FAV" : base_kind(n - nf);
}

/* list index n into track t (2.6: MIDI Program Change, any track); 0 done, 1 no such sound */
UI_SMALL static int preset_go_to(track_t *t, uint32_t n)
{
    uint32_t k, total, e;
    if (is_drum(t))
        return 1;
    if (!bank_ready)
        bank_resolve();
    total = NBANK + up_count();
    if (n >= total)
        return 1;
    e = base_at(n, &k);                              /* (2.7: the list without the favourites: PC n as before) */
    if (e == NENGINES)
        return up_load_to(t, k);
    if (e != t->eng_req)
        set_engine_of(t, e);
    apply_preset_to(t, k);
    ui.force = 1;
    return 0;
}
/* MIDI Program Change (2.6, after Felucca 1.5.1, PR #179 by @renebohne): seq.c queues it per track (the track its
 * channel plays, GLO > MIDI); here, in the main loop (a flash read, a sound loaded): a synth track takes the n-th sound
 * of the PRESETS list (0 the first factory sound, the user presets after the factory ones), the drum track kit n. A
 * number past the end does nothing (no wrap).
 * (2.7.2) a Program Change is only 7 bits (0..127), too few for the whole list (the factory sounds plus the user
 * presets). Bank Select (CC 0) before it extends the reach: bank 0 the sounds 0..127, bank 1 the sounds 128..255 (the
 * rest of the factory list, then the user presets), and PC_USER_BANK the user presets straight (PC n = user preset n).
 * Bank 0 and no CC 0 are the old behaviour. The drum track ignores the bank (one GM kit). */
#define PC_USER_BANK 8u
UI_SMALL static void pc_poll(void)
{
    uint32_t i;
    for (i = 0; i < NTRK; i++) {
        uint32_t r = pc_req[i], n, bank = pc_bank[i];
        char b[12];
        if (!r)
            continue;
        pc_req[i] = 0;
        n = r - 1u;
        if (is_drum(&trk[i])) {
            if (n >= DRUM_KITS)
                continue;
            trk[i].p[P_E0] = (int16_t)n;
            if (&trk[i] == TSEL)
                sync_reload = 1;
        } else if (bank == PC_USER_BANK) {           /* (2.7.2) user presets straight: PC n = user slot n (0..31) */
            if (up_load_to(&trk[i], n))              /* (an empty slot or past the end: nothing; after 2.8.3: it
                                                      * read the result the wrong way round: "PROG n" for an empty
                                                      * slot, no message for a preset loaded) */
                continue;
        } else {                                     /* (2.7.2) linear: bank 0 the sounds 0..127, bank 1 128..255 */
            n = bank * 128u + (r - 1u);
            if (preset_go_to(&trk[i], n))
                continue;
        }
        str_cpy(b, "T1 PROG ", sizeof b);
        b[1] = (char)('1' + i);
        fmt_int(b + 8, (int32_t)n);
        ui_message(b);
        ui.force = 1;
    }
}
#if BOARD_SMK37
/* (mod) each sound's own octave: OCT- / OCT+ on a synth track sets it for the sound loaded (the factory sound, or
 * the user preset: a favourite is one of these), and loading the sound (or selecting its track) brings it back.
 * Kept in their own flash object (project.c poct_boot / poct_save); never set: 0 */
#define POCT_NB 224u
#define POCT_MAGIC 0x3154434Fu                      /* "OCT1" */
typedef struct {
    uint32_t magic;
    int8_t b[POCT_NB];                              /* by factory sound (ui.c BANK order) */
    int8_t u[UP_SLOTS];                             /* by user preset slot */
    uint32_t crc;
} poct_t;
_Static_assert(NBANK <= POCT_NB, "an octave a factory sound");
static poct_t poct;
static uint8_t poct_dirty;
UI_SMALL static int8_t *poct_slot(void)              /* the selected track's sound's octave (0: none: the drums, ...) */
{
    uint32_t tot, cur, s;
    if (is_drum(TSEL))
        return 0;
    cur = base_pos(&tot);
    if (cur < NBANK)
        return &poct.b[cur];
    s = user_of(TSEL);
    return s < UP_SLOTS ? &poct.u[s] : 0;
}
UI_SMALL static void poct_recall(void)               /* the sound's octave onto the keys */
{
    int8_t *o = poct_slot();
    if (o)
        song.octave = (int8_t)clamp(*o, -3, 3);
}
UI_SMALL static void poct_store(void)                /* OCT- / OCT+: the octave kept with the sound */
{
    int8_t *o = poct_slot();
    if (o && *o != song.octave) {
        *o = song.octave;
        poct_dirty = 1;
        settings_later = 1;                          /* (saved when quiet) */
    }
}
#else
#define poct_recall() ((void)0)
#endif
UI_SMALL static void preset_go(uint32_t n)                    /* load list index n into the selected track */
{
    uint32_t k, e = preset_at(n, &k), b[FAV_N];
    if (is_drum(TSEL))
        return;                                      /* one GM kit: nothing to browse */
    fav_at = (int8_t)(n < fav_list(b) ? (int32_t)n : -1);
    if (e == NENGINES) {
        up_load(k);
        poct_recall();                               /* (mod) its own octave */
        return;
    }
    if (e != TSEL->eng_req)
        select_engine(e);
    apply_preset(k);
    poct_recall();                                   /* (mod) its own octave */
    ui.force = 1;
}

/* (mod) HOME on a synth track: KNOB 1 the sound's filter cutoff, KNOB 2 its resonance, KNOB 3 the reverb send, KNOB 4
 * the delay send. Each engine's own cutoff and resonance; where it has none: its brightness for the cutoff (DCW, TONE,
 * BRIT...) and the track's FILTER (FX > FILTER, low-pass / high-pass) for KNOB 2 */
static const uint8_t HOME_CR[13][2] = {
    {P_E4, P_E5},    /* ANALOG: CUT, RES */
    {P_E4, P_E6},    /* DIGITAL: IDX, FB */
    {P_E2, P_TFLT},  /* PHASE: DCW */
    {P_E7, P_TFLT},  /* LOFI: TONE */
    {P_E4, P_TFLT},  /* SAMPLE: CUT */
    {P_E0, P_E6},    /* FORMANT: VOWL, Q */
    {P_E5, P_E6},    /* TRIO: CUT, RES */
    {P_E3, P_TFLT},  /* DRAWBAR: TOP */
    {P_E7, P_TFLT},  /* GRAIN: TONE */
    {P_E2, P_E1},    /* FM6: MLVL, FB */
    {P_E2, P_TFLT},  /* PHYS: BRIT (PIANO: HARD) */
    {P_E2, P_E3},    /* NOISE: FREQ, RES */
    {P_E7, P_TFLT},  /* SLICE: TONE */
};
UI_SMALL static uint32_t home_id(uint32_t k)             /* (mod) the synth track's parameter on KNOB k at HOME */
{
    k &= 3u;
    return k == 2u ? P_REV : k == 3u ? P_DLY : HOME_CR[TSEL->eng_req % NENGINES % 13u][k];
}

/* HOME: what KNOB k edits: (mod) above; on the drum track
 * LEVEL and REV (GLO > DRUMS), PAN and LEN */
UI_SMALL static const param_desc_t *home_param(uint32_t k, int16_t **vp)
{
    static const uint8_t DRUM_HOME[4][2] = {{1, G_DRLVL}, {1, G_DRREV}, {0, P_PAN}, {0, P_SLEN}};
    uint32_t id;
    if (is_drum(TSEL)) {
        id = DRUM_HOME[k & 3u][1];
        if (DRUM_HOME[k & 3u][0]) {
            *vp = &song.g[id];
            return &GP[id];
        }
        *vp = &TSEL->p[id];
        return &TP[id];
    }
    id = home_id(k);
    *vp = &TSEL->p[id];
    return track_desc(TSEL, id);
}

/* select track i (KNOB 1 on TRACKS, the editor): its sound, pages and pattern from now on */
UI_SMALL static void track_select(uint32_t i)
{
    if (i >= NTRK || i == song.sel)
        return;
    song.sel = (uint8_t)i;
    poct_recall();                                   /* (mod) the octave of the sound on it */
    rec_follow(i);                                   /* LIVE: recording follows the selected track */
    ui.entry_open = 0;
    ui.cursor = 0;
    ui.bank = 0;
    sync_reload = 1;
    ui.force = 1;
}

/* ------------------------------------------------------- MIDI LEARN --- */
/* MIDI LEARN (SLOOP 2.6, after Felucca 1.5 by Leo Kuroshita, Discussion #170; the map: seq.c ml_tab). GLO held +
 * the black key F#3 turns it on and off. On: a knob turned on a track's page (the sound's pages, HOME, TRACKS' LEVEL
 * and PAN) picks its parameter on the selected track as it edits it; the next CC that comes (any channel IN hears) is
 * set to it, and stays until something else is learned on it or HOME > SYSTEM > LEARN CLEAR. Then turn the next knob.
 * One CC sets one parameter, a parameter has one CC: learning one again replaces both. The settings keep the map */
static struct { uint8_t on, pick, trk, id; } mlu;
UI_SMALL static uint32_t ml_code(uint32_t id) { return id >= P_E0 ? ML_E0 + id - P_E0 : id + 1u; }
UI_SMALL static void ml_put(uint32_t i, uint32_t e)       /* (the ISR reads the entry: never half of one) */
{
    fm1_irq_off();
    ml_tab[i % ML_N] = (uint16_t)e;
    fm1_irq_on();
}
UI_SMALL static uint32_t ml_count(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < ML_N; i++)
        n += (ml_tab[i] >> 9) != 0u;
    return n;
}
/* cc -> parameter id of track k, in place of what either had; 0 = no room, 2 = a CC that is never learned */
UI_SMALL static uint32_t ml_learn(uint32_t cc, uint32_t k, uint32_t id)
{
    uint32_t i, e;
    if (!ml_free_cc(cc) || k >= NTRK || id >= P_COUNT)
        return 2;
    for (i = 0; i < ML_N; i++)
        if ((e = ml_tab[i]) >> 9 && ((e & 127u) == cc || ((e >> 9) == ml_code(id) && ((e >> 7) & 3u) == k)))
            ml_put(i, 0);
    for (i = 0; i < ML_N; i++)
        if (!(ml_tab[i] >> 9)) {
            ml_put(i, cc | k << 7 | ml_code(id) << 9);
            return 1;
        }
    return 0;
}
UI_SMALL static int ml_clear_all(void)                    /* HOME > SYSTEM > LEARN CLEAR; 1 = there were */
{
    uint32_t i, n = ml_count();
    for (i = 0; i < ML_N; i++)
        ml_put(i, 0);
    if (n)
        settings_later = 1;                      /* (saved when quiet) */
    return n != 0u;
}
UI_SMALL static void ml_toggle(void)                      /* GLO + F#3 */
{
    mlu.on = (uint8_t)!mlu.on;
    mlu.pick = 0;
    ml_arm = 0;
    ml_heard = 0;
    ui_message(mlu.on ? "LEARN: TURN A KNOB" : "LEARN DONE");
    ui.force = 1;
}
/* a knob turned parameter id of track t: picked while learning (ui_input.c) */
UI_SMALL static void ml_knob(const track_t *t, uint32_t id)
{
    char b[16];
    if (!mlu.on || id >= P_COUNT)
        return;
    if (!mlu.pick || mlu.id != id || mlu.trk != (uint8_t)trk_index(t)) {
        mlu.trk = (uint8_t)trk_index(t);
        mlu.id = (uint8_t)id;
        b[0] = 'T';
        b[1] = (char)('1' + mlu.trk);
        b[2] = ' ';
        str_cpy(b + 3, track_desc(t, id)->label, 9);
        ui_say(b, ": SEND A CC");
    }
    mlu.pick = 1;
    ml_heard = 0;
    ml_arm = 1;
}
/* each frame: a CC heard for the picked parameter is learned */
UI_SMALL static void ml_poll(void)
{
    uint32_t cc = ml_heard, r;
    char a[16], b[16];
    if (!cc)
        return;
    ml_heard = 0;
    if (!mlu.on || !mlu.pick)
        return;
    cc--;
    r = ml_learn(cc, mlu.trk, mlu.id);
    if (r != 1u) {
        ui_message(r ? "CC NOT LEARNABLE" : "LEARN FULL");
        return;
    }
    str_cpy(a, "CC", 4);
    fmt_int(a + 2, (int32_t)cc);
    str_cpy(a + str_len(a), " = T", 5);
    b[0] = (char)('1' + mlu.trk);
    b[1] = ' ';
    str_cpy(b + 2, track_desc(&trk[mlu.trk % NTRK], mlu.id)->label, 9);
    ui_say(a, b);
    mlu.pick = 0;
    ml_arm = 0;
    settings_later = 1;                          /* (saved when quiet) */
}
