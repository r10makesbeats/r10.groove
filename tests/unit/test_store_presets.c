/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Kit presets (the sound presets went on 2026-12-01): the factory kits are complete, named generically within 8
 * characters, every value inside its parameter's range; every sound of every kit plays non-silent, finite and
 * bounded, and dies away; a user bank browses after the factory kits and round-trips a kit, a bad bank or a bad value
 * can't reach a voice; no other engine has presets or a bank. The panel: on a KIT track SEL + PRESETS browses the
 * kits and SEL + SAVE names one; on a melodic track SEL + SAVE says NO PRESETS (KITS ONLY), SEL + PRESETS opens the
 * ENGINE list (test_nav); HOME + SAVE opens the project picker. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "store/preset.h"
#include "engines/engine.h"
#include "plat.h"

static float L[GROOVE_BLOCK], R[GROOVE_BLOCK];
static int bad;

static float render(uint32_t frames)   /* the peak over frames; bad: a NaN or an infinity came out */
{
    float peak = 0.0f;
    while (frames) {
        uint32_t n = frames < GROOVE_BLOCK ? frames : GROOVE_BLOCK, i;
        core_render(&F_core, L, R, n);
        for (i = 0; i < n; i++) {
            float a = L[i] < 0.0f ? -L[i] : L[i], b = R[i] < 0.0f ? -R[i] : R[i];
            if (!(a < 1e6f) || !(b < 1e6f))
                bad = 1;
            peak = a > peak ? a : peak;
            peak = b > peak ? b : peak;
        }
        frames -= n;
    }
    return peak;
}

static uint32_t track_of(uint32_t engine)   /* the default project's track with this engine */
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (F_prj.trk[t].engine == engine)
            return t;
    return 0;
}

static int name_ok(const char *n)
{
    uint32_t i;
    for (i = 0; n[i]; i++)
        if (i >= PRESET_NAME || !((n[i] >= 'A' && n[i] <= 'Z') || (n[i] >= '0' && n[i] <= '9') || n[i] == ' '
                                  || n[i] == '-'))
            return 0;
    return i > 0u;
}

static void test_factory_tables(void)
{
    uint32_t e, i, j, k;
    fx_reset();
    for (e = 0; e < ENG_COUNT; e++) {   /* the KIT alone has presets and a bank (its slot 0 of the kit store) */
        CHECK(preset_factory_count(e) == (e == ENG_KIT ? KIT_FACTORY : 0u));
        CHECK(preset_user_slots(e) == (e == ENG_KIT ? KIT_USER : 0u));
        CHECK(preset_bank_of(e) == (e == ENG_KIT ? 0 : -1));
        CHECK(e == ENG_KIT || preset_count(e, 0) == 0u);
    }
    CHECK(preset_bank_of(ENG_COUNT) == -1 && sizeof(preset_bank_t) == PBANK_BYTES);
    for (i = 0; i < KIT_FACTORY; i++) {
        CHECK(name_ok(FACTORY_KITS[i].name));
        for (j = 0; j < KIT_FACTORY; j++)
            CHECK(j == i || strcmp(FACTORY_KITS[j].name, FACTORY_KITS[i].name));
        for (j = 0; j < GROOVE_KIT_SOUNDS; j++) {
            const factory_drum_t *d = &FACTORY_KITS[i].s[j];
            param_sel_t sel = {0, 0, {0, 0}};
            CHECK(d->model < DRUM_COUNT);
            sel.drum = d->model;
            for (k = 0; k < 8u && d->pv[k].id1; k++) {
                const param_def_t *pd = params_def(&sel, d->pv[k].id1 - 1u);
                CHECK(d->pv[k].id1 > PID_DRUM && pd && d->pv[k].v >= pd->min && d->pv[k].v <= pd->max);
            }
        }
    }
}

static void test_factory_kits(void)
{
    uint32_t i;
    for (i = 0; i < KIT_FACTORY; i++) {   /* every sound of every kit */
        kit_preset_t k;
        uint32_t s;
        fx_reset();
        CHECK(preset_get_kit(0, i, &k) == 0);
        preset_apply_kit(&F_prj, F_prj.trk[0].kit, &k);
        for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
            float pk;
            bad = 0;
            core_live(&F_core, 0, s, s, 100);
            pk = render(13235);        /* 0.3 s */
            core_live(&F_core, 0, s, s, 0);
            render(220588);            /* 5 s: the longest tails ring out */
            CHECK(!bad && pk > 0.02f && pk < 3.0f && render(4410) < 0.01f);
            if (bad || pk <= 0.02f || pk >= 3.0f)
                printf("  kit %s sound %u: peak %.3f\n", k.name, s, (double)pk);
        }
    }
}

static preset_bank_t UB;
static const preset_bank_t *ub_fn(uint32_t engine) { return preset_bank_valid(&UB, engine) ? &UB : 0; }

static void test_user_bank(void)
{
    kit_preset_t kp, kb;
    fx_reset();
    /* no bank for a sound engine: a VA bank (0.2.2 had them) is not valid any more */
    preset_bank_init(&UB, ENG_VA);
    CHECK(!preset_bank_valid(&UB, ENG_VA) && preset_count(ENG_VA, &UB) == 0u && !preset_user_name(&UB, ENG_VA, 0));
    /* a kit round trip */
    preset_bank_init(&UB, ENG_KIT);
    CHECK(preset_bank_valid(&UB, ENG_KIT) && !preset_bank_valid(0, ENG_KIT));
    CHECK(preset_count(ENG_KIT, &UB) == KIT_FACTORY);
    project_set_base(&F_prj, 0, 2, KP_LEVEL, 33);
    preset_capture_kit(&F_prj, 0, "Mine", &UB.u.kit[4]);
    CHECK(!strncmp(UB.u.kit[4].name, "MINE", 8) && preset_user_name(&UB, ENG_KIT, 4) && !preset_user_name(&UB, ENG_KIT, 3));
    CHECK(preset_count(ENG_KIT, &UB) == KIT_FACTORY + 1u && preset_index_of_user(ENG_KIT, &UB, 4) == KIT_FACTORY);
    CHECK(preset_get_kit(&UB, KIT_FACTORY + 1u, &kb) == -1);
    CHECK(preset_get_kit(&UB, 1, &kp) == 0 && !strncmp(kp.name, "DUSTY", 8));
    preset_apply_kit(&F_prj, 0, &kp);
    CHECK(project_base(&F_prj, 0, 2, KP_MODEL) == DRUM_SNAP);
    CHECK(preset_get_kit(&UB, KIT_FACTORY, &kb) == 0);
    kb.p[3][KP_MODEL - PID_DRUM] = 200;   /* a model past the list: the first model */
    kb.p[2][KP_LEVEL - PID_DRUM] = 30000; /* a wild value: clamped */
    preset_apply_kit(&F_prj, 0, &kb);
    CHECK(project_base(&F_prj, 0, 2, KP_LEVEL) == 127 && project_base(&F_prj, 0, 2, KP_MODEL) == DRUM_CLAP
          && project_base(&F_prj, 0, 3, KP_MODEL) == 0);
    /* a broken bank is no bank */
    UB.magic ^= 1u;
    CHECK(preset_count(ENG_KIT, &UB) == KIT_FACTORY);
}

static nav_t N;
static void press(uint32_t b) { nav_buttons(&N, N.btn | 1u << b); }
static void release(uint32_t b) { nav_buttons(&N, N.btn & ~(1u << b)); }
static void tapb(uint32_t b)
{
    press(b);
    release(b);
}

static void test_preset_nav(void)
{
    static const uint8_t W[16] = PLAT_WHITE_KEYS;
    nav_cell_t c[4];
    char a[24], b[24];
    uint32_t t;
    int16_t was;
    fx_reset();
    nav_init(&N, &F_core);
    preset_bank_init(&UB, ENG_KIT);
    N.user = ub_fn;
    /* a melodic track: SEL + PRESETS opens the ENGINE list (nothing changes before a confirm: SAVE cancels it), SEL +
     * SAVE says NO PRESETS */
    t = track_of(ENG_BASS);
    nav_turn(&N, EN_ALGO, (int32_t)t);
    CHECK(N.track == t && t != 0u && !N.dirty);
    was = project_base(&F_prj, t, 0, PID_ENGINE);
    press(B_SEL);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.br == NB_ENGINE && !N.msg_new && F_prj.trk[t].engine == ENG_BASS);
    CHECK(N.preset_idx[t] == 0xFFu && !N.preset_name[t][0] && !N.dirty && project_base(&F_prj, t, 0, PID_ENGINE) == was);
    tapb(B_SAVE);
    CHECK(!N.br && F_prj.trk[t].engine == ENG_BASS);
    release(B_SEL);
    CHECK(N.mode == NM_NONE && N.want == NW_NONE && !N.want_save && N.msg_new && !strcmp(N.msg[1], "KITS ONLY"));
    CHECK(F_core.pat_cur == 0u);       /* (PRESETS picked no pattern) */
    /* the KIT track: SEL + PRESETS: BOOM, DUSTY, back to BOOM; the bank SEL stepped comes back */
    nav_turn(&N, EN_ALGO, -(int32_t)t);
    CHECK(N.track == 0u && F_prj.trk[0].engine == ENG_KIT);
    N.bank[PAGE_SOUND] = 1;
    press(B_SEL);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.bank[PAGE_SOUND] == 1u && N.preset_idx[0] == 0u && !strcmp(N.preset_name[0], "BOOM"));
    CHECK(N.msg_new && !strcmp(N.msg[1], "BOOM") && N.dirty);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.preset_idx[0] == 1u && project_base(&F_prj, 0, 2, KP_MODEL) == DRUM_SNAP);   /* DUSTY's snap */
    nav_turn(&N, EN_PRESET, -1);
    CHECK(N.preset_idx[0] == 0u);
    /* back before the first kit: EDITED (0.3.11), the kit the browse began with, on the track again (the new
     * project's own here: no preset); back past that: ENGINE..., the ENGINE list (the kit stays) */
    nav_turn(&N, EN_PRESET, -5);
    CHECK(N.preset_idx[0] == 0xFFu && !N.br && N.kit_edit && !strcmp(N.msg[0], "KIT") && !strcmp(N.msg[1], "EDITED"));
    CHECK(project_base(&F_prj, 0, 2, KP_MODEL) == KIT_DEFAULT_MODELS[2] && !N.preset_name[0][0]);
    nav_turn(&N, EN_PRESET, -1);
    CHECK(N.br == NB_ENGINE && F_prj.trk[0].engine == ENG_KIT && project_base(&F_prj, 0, 2, KP_MODEL) == KIT_DEFAULT_MODELS[2]);
    CHECK(F_core.pat_cur == 0u);
    release(B_SEL);                    /* (SEL again confirms the list where it stands: KIT, nothing changed) */
    press(B_SEL);
    nav_turn(&N, EN_PRESET, 1);        /* .. and on from EDITED: the first kit */
    CHECK(!N.br && N.preset_idx[0] == 0u && !N.kit_edit && !strcmp(N.preset_name[0], "BOOM"));
    project_set_base(&F_prj, 0, 0, PID_DRUM, project_base(&F_prj, 0, 0, PID_DRUM) + 5);   /* BOOM's kick moved .. */
    release(B_SEL);
    press(B_SEL);
    nav_turn(&N, EN_PRESET, 1);        /* .. is EDITED for the next browse: a kit on, then back: the moved kick again */
    CHECK(N.preset_idx[0] == 0u && N.kit_keep == 1u && !N.kit_edit);
    nav_turn(&N, EN_PRESET, 1);
    nav_turn(&N, EN_PRESET, -9);
    {
        kit_preset_t k;
        CHECK(!preset_get_kit(&UB, 0, &k) && N.kit_edit
              && project_base(&F_prj, 0, 0, PID_DRUM) == k.p[0][0] + 5 && !strcmp(N.preset_name[0], "BOOM"));
        nav_turn(&N, EN_PRESET, 1);    /* (a preset as loaded is no EDITED: the next browse has none) */
        release(B_SEL);
        press(B_SEL);
        nav_turn(&N, EN_PRESET, 1);
        CHECK(N.preset_idx[0] == 1u && !N.kit_keep);
        nav_turn(&N, EN_PRESET, -1);
        CHECK(N.preset_idx[0] == 0u && project_base(&F_prj, 0, 0, PID_DRUM) == k.p[0][0]);
    }
    /* SEL + SAVE: name it; K2 changes the letter at K1's place; SAVE stores it */
    tapb(B_SAVE);
    CHECK(N.mode == NM_NAME && !N.want_save && N.name_slot == 0u);
    CHECK(nav_mode_text(&N, a, b) && !strcmp(b, "[B]OOM    "));
    release(B_SEL);
    nav_turn(&N, EN_K1, 4);
    nav_turn(&N, EN_K2, 1);            /* the space at place 5 -> A */
    nav_turn(&N, EN_K3, 2);
    nav_cells(&N, c);
    CHECK(!strcmp(c[0].value, "5") && !strcmp(c[1].value, "A") && !strcmp(c[2].value, "03")
          && !c[3].used);                /* (the slot's state is on the screen's slot grid) */
    tapb(B_SAVE);
    CHECK(N.mode == NM_NONE && N.want == NW_PRESET_SAVE && N.want_slot == 2u && !strcmp(N.name, "BOOMA"));
    N.want = NW_NONE;
    /* a page button leaves the naming without a save */
    press(B_SEL);
    tapb(B_SAVE);
    release(B_SEL);
    CHECK(N.mode == NM_NAME);
    tapb(B_ENV);
    CHECK(N.mode == NM_NONE && N.want == NW_NONE);
    /* HOME + SAVE: the project picker; PRESETS the slot, K2 the action, SAVE does it */
    N.prj_cur = 1;
    press(B_HOME);
    tapb(B_SAVE);
    release(B_HOME);
    CHECK(N.mode == NM_PROJECT && N.prj_slot == 1u && N.prj_action == PA_SAVE && !N.want_save);
    nav_turn(&N, EN_PRESET, 5);       /* (held at the last of the 4 slots) */
    nav_turn(&N, EN_K2, -1);
    nav_cells(&N, c);
    CHECK(!strcmp(c[0].value, "04") && !strcmp(c[1].value, "LOAD") && !c[2].used && !c[3].used);
    CHECK(nav_mode_text(&N, a, b) && !strcmp(a, "LOAD 04"));
    /* 0.3.11: unsaved work (SAVE lit): LOAD asks once, in CLEAR's form; a knob takes the question back; the second
     * SAVE in a row does it. NEW likewise; with nothing unsaved neither asks */
    CHECK(N.dirty);
    N.msg_new = 0;
    tapb(B_SAVE);
    CHECK(N.mode == NM_PROJECT && N.prj_ask && N.want == NW_NONE && N.msg_new && !strcmp(N.msg[0], "UNSAVED")
          && !strcmp(N.msg[1], "SAVE = LOAD 04"));
    CHECK(nav_mode_text(&N, a, b) && !strcmp(a, "LOAD 04?") && !strcmp(b, "UNSAVED SAVE = YES"));
    nav_turn(&N, EN_K2, 2);           /* NEW */
    CHECK(!N.prj_ask && nav_mode_text(&N, a, b) && !strcmp(a, "NEW 04") && !strcmp(b, "TAP SAVE"));
    tapb(B_SAVE);
    CHECK(N.prj_ask && N.want == NW_NONE && nav_mode_text(&N, a, b) && !strcmp(a, "NEW 04?"));
    nav_turn(&N, EN_K2, -2);
    tapb(B_SAVE);
    tapb(B_SAVE);
    CHECK(N.mode == NM_NONE && N.want == NW_PRJ_LOAD && N.want_slot == 3u && !N.prj_ask);
    N.want = NW_NONE;
    N.dirty = 0;                      /* (saved: LOAD at once) */
    press(B_HOME);
    tapb(B_SAVE);
    release(B_HOME);
    nav_turn(&N, EN_K2, -1);
    tapb(B_SAVE);
    CHECK(N.mode == NM_NONE && N.want == NW_PRJ_LOAD && !N.prj_ask);
    N.want = NW_NONE;
    N.dirty = 1;
    {   /* playing: the list stays open with its choice and says STOP FIRST (0.3.11: it closed) */
        press(B_HOME);
        tapb(B_SAVE);
        release(B_HOME);
        nav_turn(&N, EN_K2, 1);       /* SAVE .. NEW */
        F_core.seq.tp.playing = 1;
        tapb(B_SAVE);
        CHECK(N.mode == NM_PROJECT && N.prj_action == PA_NEW && N.want == NW_NONE && !N.prj_ask
              && !strcmp(N.msg[0], "STOP FIRST") && !strcmp(N.msg[1], "FOR NEW"));
        F_core.seq.tp.playing = 0;
        tapb(B_ENV);
        CHECK(N.mode == NM_NONE);
    }
    {   /* 0.2.14: CLEAR asks once ("CLEAR 03?" / "SAVE = YES", said too); a knob, a key or another button takes
         * the question back; the second SAVE in a row does it */
        press(B_HOME);
        tapb(B_SAVE);
        release(B_HOME);
        nav_turn(&N, EN_PRESET, 1);       /* slot 03 */
        nav_turn(&N, EN_K2, 5);           /* CLEAR (the last action) */
        N.msg_new = 0;
        tapb(B_SAVE);
        CHECK(N.mode == NM_PROJECT && N.prj_ask && N.want == NW_NONE && N.msg_new);
        CHECK(!strcmp(N.msg[0], "CLEAR 03?") && !strcmp(N.msg[1], "SAVE = YES"));
        CHECK(nav_mode_text(&N, a, b) && !strcmp(a, "CLEAR 03?") && !strcmp(b, "SAVE = YES"));
        nav_turn(&N, EN_PRESET, 1);       /* another slot: asked again */
        CHECK(!N.prj_ask && N.mode == NM_PROJECT && nav_mode_text(&N, a, b) && !strcmp(a, "CLEAR 04") && !strcmp(b, "TAP SAVE"));
        tapb(B_SAVE);
        CHECK(N.prj_ask && N.want == NW_NONE);
        nav_key(&N, W[3], 1, 100, 10);    /* a key: back */
        nav_key(&N, W[3], 0, 0, 60);
        CHECK(!N.prj_ask && N.mode == NM_PROJECT);
        tapb(B_SAVE);
        CHECK(N.prj_ask);
        tapb(B_SAVE);                     /* asked again, then yes */
        CHECK(N.mode == NM_NONE && !N.prj_ask && N.want == NW_PRJ_CLEAR && N.want_slot == 3u);
        N.want = NW_NONE;
        press(B_HOME);                    /* asked, then a page button: the picker closes, nothing done */
        tapb(B_SAVE);
        release(B_HOME);
        nav_turn(&N, EN_K2, 5);
        tapb(B_SAVE);
        CHECK(N.prj_ask);
        tapb(B_ENV);
        CHECK(N.mode == NM_NONE && !N.prj_ask && N.want == NW_NONE);
        N.dirty = 0;
    }
    /* a plain SAVE tap: the project save; edits light dirty */
    tapb(B_SAVE);
    CHECK(N.want_save);
    N.want_save = 0;
    N.dirty = 0;
    nav_key(&N, W[3], 1, 100, 10);
    nav_key(&N, W[3], 0, 0, 60);
    CHECK(N.dirty);
    N.dirty = 0;
    nav_turn(&N, EN_PRESET, 1);        /* a pattern pick is not an edit */
    CHECK(!N.dirty && F_core.pat_cur == 1u);
    nav_loaded(&N);
    CHECK(N.preset_idx[0] == 0xFFu && !N.preset_name[0][0] && !N.dirty);
}

void test_store_presets(void)
{
    test_factory_tables();
    test_user_bank();
    test_preset_nav();
    test_factory_kits();
}
