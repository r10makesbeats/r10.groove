/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* Presets: the factory content is complete (8 sounds per engine, 4 kits), named generically within 8 characters,
 * every value inside its parameter's range; every factory sound and kit loads into its engine and plays non-silent,
 * finite and bounded, and dies away after its note-off; a user bank browses after the factory ones, round-trips a
 * sound and a kit, and a bad bank or a bad value can't reach a voice. The panel: SEL + PRESETS browses, SEL + SAVE
 * names a preset, HOME + SAVE opens the project picker. */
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
    for (e = 0; e < ENG_COUNT; e++)
        if (e != ENG_MIDI)
            CHECK(preset_factory_count(e) == (e == ENG_KIT ? KIT_FACTORY : PRESET_FACTORY));
    /* a bank for every engine id but MIDI, the first seven where slice 6A put them (saved banks survive) */
    CHECK(preset_bank_of(ENG_KIT) == 0 && preset_bank_of(ENG_KEYS) == 6 && preset_bank_of(ENG_MIDI) == -1);
    CHECK(preset_bank_of(ENG_SUB) == 7 && preset_bank_of(ENG_ENSEMBLE) == 10 && preset_bank_of(ENG_COUNT) == -1);
    CHECK(preset_user_slots(ENG_ORGAN) == PRESET_USER && preset_user_slots(ENG_MIDI) == 0u);
    CHECK(preset_factory_count(ENG_MIDI) == 0u && preset_count(ENG_MIDI, 0) == 0u);
    for (i = 0; i < FACTORY_SOUNDS_N; i++) {
        const factory_sound_t *f = &FACTORY_SOUNDS[i];
        param_sel_t sel = {0, 0, {0, 0}};
        sel.engine = f->engine;
        CHECK(name_ok(f->name));
        for (j = 0; j < FACTORY_SOUNDS_N; j++)   /* one name once per engine */
            CHECK(j == i || FACTORY_SOUNDS[j].engine != f->engine || strcmp(FACTORY_SOUNDS[j].name, f->name));
        for (k = 0; k < PRESET_PV && f->pv[k].id1; k++) {
            const param_def_t *d = params_def(&sel, f->pv[k].id1 - 1u);
            CHECK(f->pv[k].id1 <= PRESET_PIDS && d && f->pv[k].v >= d->min && f->pv[k].v <= d->max);
            if (!d || f->pv[k].v < d->min || f->pv[k].v > d->max)
                printf("  bad value: %s id %u = %d\n", f->name, f->pv[k].id1 - 1u, f->pv[k].v);
        }
    }
    for (i = 0; i < KIT_FACTORY; i++) {
        CHECK(name_ok(FACTORY_KITS[i].name));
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

static void test_factory_sound(void)
{
    uint32_t e, i, t;
    for (e = 1; e < ENG_COUNT; e++)
        for (i = 0; i < preset_factory_count(e); i++) {
            snd_preset_t sp;
            float on, tail, end;
            uint32_t note;
            fx_reset();
            t = track_of(e);
            if (F_prj.trk[t].engine != e)     /* (an engine the default project has no track of: track 4 takes it) */
                CHECK(core_set_engine(&F_core, t = 3u, e) == 0);
            CHECK(F_prj.trk[t].engine == e);
            CHECK(preset_get_sound(e, 0, i, &sp) == 0 && sp.engine == e);
            CHECK(preset_apply_sound(&F_prj, t, &sp) == 0);
            note = e == ENG_BASS || e == ENG_SUB ? 40u : 57u;
            bad = 0;
            core_live(&F_core, t, 0, note, 100);
            on = render(26470);        /* 0.6 s held */
            core_live(&F_core, t, 0, note, 0);
            render(88235);             /* 2 s after the note-off */
            tail = render(4410);
            render(132353);            /* (and 3 s more) */
            end = render(4410);
            printf("  presets: %-7s %-8s peak %.3f, 2 s after note-off %.4f\n", engine_ops(e)->name, sp.name,
                   (double)on, (double)tail);
            CHECK(!bad && on > 0.02f && on < 3.0f);   /* it sounds, and stays bounded */
            CHECK(end < 0.01f && end <= on * 0.25f);  /* and it dies away (a pad's release included) */
        }
    /* the kits: every sound of every kit */
    for (i = 0; i < KIT_FACTORY; i++) {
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
    snd_preset_t sp, back;
    kit_preset_t kp, kb;
    uint32_t t;
    fx_reset();
    t = track_of(ENG_VA);
    preset_bank_init(&UB, ENG_VA);
    CHECK(preset_bank_valid(&UB, ENG_VA) && !preset_bank_valid(&UB, ENG_FM2) && !preset_bank_valid(0, ENG_VA));
    CHECK(preset_count(ENG_VA, &UB) == PRESET_FACTORY);
    project_set_base(&F_prj, t, 0, PID_ENGINE + 2, 77);
    project_set_base(&F_prj, t, 0, PID_FILTER, 61);
    preset_capture_sound(&F_prj, t, "my lead", &UB.u.snd[5]);
    CHECK(!strncmp(UB.u.snd[5].name, "MY LEAD", 8) && preset_user_name(&UB, ENG_VA, 5) && !preset_user_name(&UB, ENG_VA, 4));
    CHECK(preset_count(ENG_VA, &UB) == PRESET_FACTORY + 1u && preset_index_of_user(ENG_VA, &UB, 5) == PRESET_FACTORY);
    CHECK(preset_get_sound(ENG_VA, &UB, PRESET_FACTORY, &back) == 0 && !memcmp(&back, &UB.u.snd[5], sizeof back));
    CHECK(preset_get_sound(ENG_VA, &UB, PRESET_FACTORY + 1u, &back) == -1);
    /* a factory preset over it, then the user one back: the values return */
    CHECK(preset_get_sound(ENG_VA, &UB, 0, &sp) == 0 && preset_apply_sound(&F_prj, t, &sp) == 0);
    CHECK(project_base(&F_prj, t, 0, PID_ENGINE + 2) != 77);
    CHECK(preset_apply_sound(&F_prj, t, &back) == 0 && project_base(&F_prj, t, 0, PID_ENGINE + 2) == 77
          && project_base(&F_prj, t, 0, PID_FILTER) == 61);
    /* another engine's preset is refused; a wild value is clamped */
    CHECK(preset_apply_sound(&F_prj, track_of(ENG_FM2), &back) == -1);
    back.p[PID_FILTER] = 30000;
    back.p[PID_ENGINE + 2] = -400;
    CHECK(preset_apply_sound(&F_prj, t, &back) == 0 && project_base(&F_prj, t, 0, PID_FILTER) == 127
          && project_base(&F_prj, t, 0, PID_ENGINE + 2) == 0);
    /* a broken bank is no bank */
    UB.magic ^= 1u;
    CHECK(preset_count(ENG_VA, &UB) == PRESET_FACTORY);
    /* a kit round trip */
    preset_bank_init(&UB, ENG_KIT);
    project_set_base(&F_prj, 0, 2, KP_LEVEL, 33);
    preset_capture_kit(&F_prj, 0, "MINE", &UB.u.kit[0]);
    CHECK(preset_count(ENG_KIT, &UB) == KIT_FACTORY + 1u);
    CHECK(preset_get_kit(&UB, 1, &kp) == 0 && !strncmp(kp.name, "DUSTY", 8));
    preset_apply_kit(&F_prj, 0, &kp);
    CHECK(project_base(&F_prj, 0, 2, KP_MODEL) == DRUM_SNAP);
    CHECK(preset_get_kit(&UB, KIT_FACTORY, &kb) == 0);
    kb.p[3][KP_MODEL - PID_DRUM] = 200;   /* a model past the list: the first model */
    preset_apply_kit(&F_prj, 0, &kb);
    CHECK(project_base(&F_prj, 0, 2, KP_LEVEL) == 33 && project_base(&F_prj, 0, 2, KP_MODEL) == DRUM_CLAP
          && project_base(&F_prj, 0, 3, KP_MODEL) == 0);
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
    fx_reset();
    nav_init(&N, &F_core);
    preset_bank_init(&UB, ENG_BASS);
    N.user = ub_fn;
    t = track_of(ENG_BASS);
    nav_turn(&N, EN_ALGO, (int32_t)t);
    CHECK(N.track == t && !N.dirty);
    /* SEL + PRESETS: factory 1, 2 (SLAP), back to 1; the bank SEL stepped comes back */
    N.bank[PAGE_SOUND] = 1;
    press(B_SEL);
    CHECK(N.bank[PAGE_SOUND] == 2u);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.bank[PAGE_SOUND] == 1u && N.preset_idx[t] == 0u && !strcmp(N.preset_name[t], "DEEP RND"));
    CHECK(N.msg_new && !strcmp(N.msg[1], "DEEP RND") && N.dirty);
    nav_turn(&N, EN_PRESET, 1);
    CHECK(N.preset_idx[t] == 1u && project_base(&F_prj, t, 0, PID_ENGINE) == 2);   /* SLAP's style */
    nav_turn(&N, EN_PRESET, -5);
    CHECK(N.preset_idx[t] == 0u && project_base(&F_prj, t, 0, PID_ENGINE) == 0);
    CHECK(F_core.pat_cur == 0u);       /* (PRESETS picked no pattern) */
    /* SEL + SAVE: name it; K2 changes the letter at K1's place; SAVE stores it */
    tapb(B_SAVE);
    CHECK(N.mode == NM_NAME && !N.want_save && N.name_slot == 0u);
    CHECK(nav_mode_text(&N, a, b) && !strcmp(b, "[D]EEP RND"));
    release(B_SEL);
    nav_turn(&N, EN_K1, 4);
    nav_turn(&N, EN_K2, 1);            /* the space at place 5 -> A */
    nav_turn(&N, EN_K3, 2);
    nav_cells(&N, c);
    CHECK(!strcmp(c[0].value, "5") && !strcmp(c[1].value, "A") && !strcmp(c[2].value, "03")
          && !c[3].used);                /* (the slot's state is on the screen's slot grid) */
    nav_turn(&N, EN_K1, 3);
    nav_turn(&N, EN_K2, -4);           /* the D at place 8 -> a space, which the save trims */
    nav_cells(&N, c);
    CHECK(!strcmp(c[1].value, "_"));
    tapb(B_SAVE);
    CHECK(N.mode == NM_NONE && N.want == NW_PRESET_SAVE && N.want_slot == 2u && !strcmp(N.name, "DEEPARN"));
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
    tapb(B_SAVE);
    CHECK(N.mode == NM_NONE && N.want == NW_PRJ_LOAD && N.want_slot == 3u);
    N.want = NW_NONE;
    /* a plain SAVE tap: the project save; edits light dirty */
    tapb(B_SAVE);
    CHECK(N.want_save);
    N.want_save = 0;
    N.dirty = 0;
    nav_turn(&N, EN_ALGO, -(int32_t)t);
    nav_key(&N, W[3], 1, 100, 10);
    nav_key(&N, W[3], 0, 0, 60);
    CHECK(N.dirty);
    N.dirty = 0;
    nav_turn(&N, EN_PRESET, 1);        /* a pattern pick is not an edit */
    CHECK(!N.dirty && F_core.pat_cur == 1u);
    nav_loaded(&N);
    CHECK(N.preset_idx[t] == 0xFFu && !N.preset_name[t][0] && !N.dirty);
}

void test_store_presets(void)
{
    test_factory_tables();
    test_user_bank();
    test_preset_nav();
    test_factory_sound();
}
