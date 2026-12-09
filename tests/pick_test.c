/* SPDX-License-Identifier: GPL-3.0-only */
/* SMK-37 Pro pad sound picker (firmware/src/ui_pick.c) on the UI harness: the pages by kind, 16 a page, the
 * current sound's page, a cell loads its sound, < > wrap, the short names, the drum kits; renders
 * DIR/pick-synth.ppm, pick-drums.ppm. */
#define UI_PAGES_HARNESS_ONLY 1
#include "ui_pages_test.c"
#include "../firmware/src/ui_pick.c"

static void pick_shot(const char *name)
{
    ui.frame++;
    pick_draw();
    ppm(name);
}

int main(int argc, char **argv)
{
    uint32_t i, np, sum = 0, of = 0;
    pick_pg_t pg;
    char a[4], b[4];
    outdir = argc > 1 ? argv[1] : "build/host";
    panel = PANEL_DEFAULT;
    layers_init();
    settings.palette = 4;
    palette_set(4);
    host_tracks_init();
    for (i = 0; i < NPART; i++) { set_engine_of(&trk[i], TRK_DEF[i][0]); apply_preset_to(&trk[i], TRK_DEF[i][1]); trk[i].engine = trk[i].eng_req; }
    TDRUM->p[P_E0] = DRUM_DEFAULT_KIT;
    go_home(); ui.force = 1; frame();
    song.sel = 0;

    pick_abbr("PLUGG BASS", a, b);
    check(!strcmp(a, "PLU") && !strcmp(b, "BAS"), "short names: two words, 3 + 3");
    pick_abbr("SUPERSAW", a, b);
    check(!strcmp(a, "SUP") && !strcmp(b, "ERS"), "short names: one word, its first 6 letters");
    pick_abbr("PAD", a, b);
    check(!strcmp(a, "PAD") && !b[0], "short names: a short word, one line");

    np = pick_walk(0, &pg, 0xFFFFu, 0);
    check(pg.first == 0 && pg.len == 16 && pg.kind == 0 && pg.nsub == 2, "page 1: the first 16 basses, BASS 1/2");
    for (i = 0; i < np; i++) {
        pick_walk(i, &pg, 0xFFFFu, 0);
        if (pg.first != sum || pg.len == 0 || pg.len > 16) break;
        sum += pg.len;
    }
    check(i == np && sum == NBANK + up_count(), "the pages cover the list once, in order, 16 at most");
    pick_walk(np - 1u, &pg, 0xFFFFu, 0);
    check(pg.kind == PK_USER, "the last page: the user presets");

    pick_open_tmp();
    pick_walk(0xFFFFu, 0, pick_cur(), &of);
    check(pick_shown() && pick_page == of, "a PRESETS turn: open at the current sound's page");
    pick_turn(-1);
    pick_turn(1);
    check(pick_page == of, "< > step the pages and back");
    pick_page = 0; pick_turn(-1);
    check(pick_page == np - 1u, "< on the first page: the last");
    pick_page = 1;
    pick_select(3);
    pick_info(&pg);
    check(pick_cur() == pg.first + 3u, "a pad loads its sound (as PRESETS)");
    fm1_ms += PICK_MS + 10u;
    check(!pick_shown(), "closes by itself after PICK_MS");
    pick_pin_toggle();
    fm1_ms += PICK_MS + 10u;
    check(pick_shown(), "KNOB BANK: pinned open");
    ui.layer = LY_STEP;
    check(!pick_shown(), "hidden while a layer is held");
    ui.layer = LY_PLAY;
    ui.force = 1; pick_shot("pick-synth");
    pick_pin_toggle();
    check(!pick_shown(), "KNOB BANK again: closed");

    track_select(TRK_DRUM);
    pick_pin_toggle();
    np = pick_info(&pg);
    check(np == (DRUM_USR + 15u) / 16u + (DRUM_KITS - DRUM_USR + 15u) / 16u, "drum track: the kits, 16 a page");
    pick_select(2);
    check(pick_cur() == pg.first + 2u, "drum track: a pad picks its kit");
    ui.force = 1; pick_shot("pick-drums");
    pick_close();

    {   /* (mod) the favourites on the pads: SEQ REC the favourite kits, SEQ PLAY the favourite sounds */
        uint32_t b[FAV_N], nf, kit0;
        uint8_t kb[FAV_N];
        for (i = 0; i < FAV_N; i++) { fav[i] = FAV_NONE; kfav[i] = KFAV_NONE; }
        track_select(0);
        pick_fav_open(PF_KITS);
        check(!pick_shown() && pick_fav == PF_NONE, "fav kits: none yet, nothing opens (a message)");
        track_select(TRK_DRUM);                    /* the PRESETS page, drum track: KNOB 4 right adds the kit */
        TDRUM->p[P_E0] = 7; kfav_toggle(1);
        TDRUM->p[P_E0] = 22; kfav_toggle(1);
        TDRUM->p[P_E0] = 5; kfav_toggle(1);
        kfav_toggle(1);
        check(kfav_list(kb) == 3u && kb[0] == 7u && kb[1] == 22u && kb[2] == 5u, "fav kits: added in order, once each");
        for (i = 0; i < 20u; i++) { TDRUM->p[P_E0] = (int16_t)(i % DRUM_KITS); kfav_toggle(1); }
        check(kfav_list(kb) == 16u, "fav kits: 16 at most");
        for (i = 0; i < 20u; i++) { TDRUM->p[P_E0] = (int16_t)(i % DRUM_KITS); kfav_toggle(0); }
        TDRUM->p[P_E0] = 7; kfav_toggle(1);
        TDRUM->p[P_E0] = 22; kfav_toggle(1);
        TDRUM->p[P_E0] = 5; kfav_toggle(1);
        TDRUM->p[P_E0] = 22; kfav_toggle(0);
        check(kfav_list(kb) == 2u && kb[0] == 7u && kb[1] == 5u, "fav kits: KNOB 4 left removes, the order kept");
        TDRUM->p[P_E0] = 22; kfav_toggle(1);
        kit0 = 0;
        TDRUM->p[P_E0] = (int16_t)kit0;
        track_select(1);                           /* (a synth track selected: the keys keep playing it) */
        pick_fav_open(PF_KITS);
        np = pick_info(&pg);
        check(pick_shown() && np == 1u && pg.len == 3u && pg.kind == PK_FKITS, "SEQ REC: the 3 favourite kits on one page");
        ui.force = 1; pick_shot("pick-fav-kits");
        pick_select(2);
        check(drum_kit() == 22u && !pick_shown() && song.sel == 1u, "a pad loads its kit; the pads play again, track 2 still selected");
        pick_fav_open(PF_KITS);
        check(pick_cur() == 2u, "SEQ REC again: the kit playing marked");
        pick_fav_open(PF_KITS);
        check(!pick_shown(), "SEQ REC tapped again: closed");
        pick_fav_open(PF_KITS);
        pick_select(9);
        check(drum_kit() == 22u && pick_shown(), "a pad without a kit: nothing");
        pick_close();

        pick_fav_open(PF_SOUNDS);
        check(!pick_shown(), "fav sounds: none yet, nothing opens");
        track_select(2);
        preset_go(NBANK - 1u); fav_toggle(1);      /* (the list without favourites: index = base index) */
        preset_go(1u + 3u); fav_toggle(1);         /* (one favourite now first in the list: base index 3 is 4th) */
        nf = fav_list(b);
        check(nf == 2u && b[0] == NBANK - 1u && b[1] == 3u, "fav sounds: two, in order");
        track_select(TRK_DRUM);
        pick_syn = 2;
        pick_fav_open(PF_SOUNDS);
        np = pick_info(&pg);
        check(pick_shown() && song.sel == 2u && np == 1u && pg.len == 2u && pg.kind == PK_FAVS,
              "SEQ PLAY on the drum track: the synth track selected last, its 2 favourite sounds");
        ui.force = 1; pick_shot("pick-fav-sounds");
        pick_select(1);
        {
            uint32_t tot;
            check(!pick_shown() && base_pos(&tot) == 3u && song.sel == 2u, "a pad loads the sound into that track; the pads play again");
        }
        pick_fav_open(PF_SOUNDS);
        check(pick_cur() == 1u, "SEQ PLAY again: the sound playing marked");
        pick_open_tmp();
        check(pick_fav == PF_NONE && pick_shown(), "a PRESETS turn: the whole list again");
        pick_close();
        {   /* the settings' side record keeps the favourite kits; an older 80-byte record (no kits) reads as none */
            side_rec_t r;
            uint8_t keep[FAV_N];
            memcpy(keep, kfav, sizeof keep);
            side_fill(&r);
            for (i = 0; i < FAV_N; i++) kfav[i] = KFAV_NONE;
            side_take(&r);
            check(!memcmp(kfav, keep, sizeof keep), "fav kits: kept in the settings' side record");
            memset((uint8_t *)&r + 80, 0xFF, sizeof r - 80u);
            for (i = 0; i < FAV_N; i++) kfav[i] = KFAV_NONE;
            side_take(&r);
            check(kfav[0] == KFAV_NONE && fav_list(b) == 2u, "an older record: no fav kits, the sound favourites kept");
        }
        for (i = 0; i < FAV_N; i++) { fav[i] = FAV_NONE; kfav[i] = KFAV_NONE; }
    }
    printf("pick: %s\n", fails ? "FAIL" : "ok");
    return fails != 0;
}
