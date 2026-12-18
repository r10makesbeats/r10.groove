/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The editor's protocol (0.5.0, core/edit.h): the fields a POKE may write and how each is held into range, the
 * generation and pattern a frame must match, the lock pool's frame (all or nothing, sorted, SF_LOCKS kept), the
 * verbs, and the link: HELLO, a pull that rebuilds the machine's bytes on the other side, the change scan sending
 * what changed and nothing else, no echo of an edit, an ACK once a frame, the lease, the bank's stream. */
#include <string.h>
#include "t.h"
#include "fixture.h"
#include "plat.h"
#include "core/edit.h"
#include "core/xfer.h"
#include "store/projfile.h"
#include "fx/fx.h"
#include "engines/engine.h"

/* the platform as the editor's link sees it: a ring of ROOM bytes the computer empties between passes, a clock */
#define SENT_MAX 4096u
static uint8_t sent[SENT_MAX][ED_OUT_MAX];
static uint32_t sent_n[SENT_MAX], nsent, room = 384u, now_ms = 1000u, sess = 1u;
static int busy;
static int t_room(uint32_t n) { return n <= room; }
static void t_send(const uint8_t *f, uint32_t n)
{
    if (nsent < SENT_MAX) {
        memcpy(sent[nsent], f, n);
        sent_n[nsent++] = n;
    }
}
static uint32_t t_ms(void) { return now_ms; }
static uint32_t t_sess(void) { return sess; }
static int t_busy(void) { return busy; }
static const ed_io_t IO = {t_room, t_send, t_ms, t_sess, t_busy};

static nav_t nv;
static ed_t ed;
static uint8_t shadow[ED_R_N][sizeof(project_t)];   /* the computer's copy, built from DATA frames */

static void setup(void)
{
    fx_reset();
    nav_init(&nv, &F_core);
    ed_init(&ed, &F_core, &nv, &IO, "0.5.0");
    nsent = 0;
    busy = 0;
}

/* a frame from the computer (body: after 08 sub), handed to ed_sysex as app_sysex has it */
static void in(uint32_t sub, const uint8_t *body, uint32_t n)
{
    uint8_t f[ED_FRAME_MAX];
    uint32_t k = ed_frame(f, sub, body, n);
    ed_sysex(&ed, f + 1, k - 2u);
}

static void pump(uint32_t passes)     /* main-loop passes, a millisecond apart */
{
    while (passes--) {
        ed_loop(&ed);
        now_ms += 1u;
    }
}

/* the frames sent since `from` of sub (-1: any); the last one's index, -1 none */
static int last_of(uint32_t from, uint32_t sub, uint32_t *count)
{
    int at = -1;
    uint32_t i, c = 0;
    for (i = from; i < nsent; i++)
        if (sent[i][4] == RG_EDIT && sent[i][5] == sub)
            at = (int)i, c++;
    if (count)
        *count = c;
    return at;
}

/* every DATA frame since `from` into the shadow */
static void take(uint32_t from)
{
    uint32_t i;
    for (i = from; i < nsent; i++) {
        uint8_t b[ED_PIECE];
        uint32_t off, r;
        int m;
        if (sent[i][5] != ED_DATA)
            continue;
        r = sent[i][8];
        off = sent[i][9] | sent[i][10] << 7 | sent[i][11] << 14;
        m = xf_unpack7(sent[i] + 12, sent_n[i] - 13u, b, sizeof b);
        CHECK(m > 0 && r < ED_R_N && off + (uint32_t)m <= sizeof shadow[0]);
        if (m > 0 && r < ED_R_N && off + (uint32_t)m <= sizeof shadow[0])
            memcpy(shadow[r] + off, b, (size_t)m);
    }
}

static uint32_t poke(uint32_t seq, uint32_t fl, uint32_t r, uint32_t off, const void *bytes, uint32_t n)
{
    uint8_t body[ED_FRAME_MAX];
    uint32_t k = 0;
    int at;
    body[k++] = (uint8_t)seq, body[k++] = (uint8_t)fl, body[k++] = (uint8_t)ed_epoch(&ed), body[k++] = F_core.pat_cur;
    body[k++] = (uint8_t)r, body[k++] = (uint8_t)(off & 127u), body[k++] = (uint8_t)(off >> 7 & 127u);
    body[k++] = (uint8_t)(off >> 14);
    k += xf_pack7((const uint8_t *)bytes, n, body + k);
    in(ED_POKE, body, k);
    pump(1);
    at = last_of(0, ED_ACK, 0);
    return at < 0 ? 0xFFu : sent[at][7];
}

static uint32_t verb(uint32_t seq, const uint8_t *args, uint32_t n)
{
    uint8_t body[64];
    uint32_t k = 0, i;
    int at;
    body[k++] = (uint8_t)seq, body[k++] = 0, body[k++] = (uint8_t)ed_epoch(&ed), body[k++] = F_core.pat_cur;
    for (i = 0; i < n; i++)
        body[k++] = args[i];
    in(ED_VERB, body, k);
    pump(1);
    at = last_of(0, ED_ACK, 0);
    return at < 0 ? 0xFFu : sent[at][7];
}

/* ---------------------------------------------------------------- fields --- */
static void test_units(void)
{
    uint32_t s, t1 = (uint32_t)offsetof(project_t, trk) + (uint32_t)sizeof(track_t);
    CHECK(ed_unit(ED_R_HEAD, 0, &s) == 4u && s == 0u && ed_unit(ED_R_HEAD, 3, &s) == 4u && s == 0u);
    CHECK(ed_unit(ED_R_HEAD, (uint32_t)offsetof(project_t, bpm) + 1u, &s) == 2u && s == offsetof(project_t, bpm));
    CHECK(ed_unit(ED_R_HEAD, (uint32_t)offsetof(project_t, swing), &s) == 1u);
    CHECK(ed_unit(ED_R_HEAD, t1 + (uint32_t)offsetof(track_t, chan), &s) == 1u);
    CHECK(ed_unit(ED_R_HEAD, t1 + (uint32_t)offsetof(track_t, p) + 9u, &s) == 2u && s == t1 + offsetof(track_t, p) + 8u);
    CHECK(ed_unit(ED_R_HEAD, (uint32_t)offsetof(project_t, seed) + 2u, &s) == 4u && s == offsetof(project_t, seed));
    CHECK(ed_unit(ED_R_HEAD, (uint32_t)offsetof(project_t, live), &s) == 1u);
    CHECK(ed_unit(ED_R_HEAD, ED_HEAD_BYTES, &s) == 0u);
    CHECK(ed_unit(ED_R_PAT, (uint32_t)offsetof(pattern_t, mel) + 8u * 7u + 3u, &s) == 8u && s == offsetof(pattern_t, mel) + 56u);
    CHECK(ed_unit(ED_R_PAT, (uint32_t)offsetof(pattern_t, kit) + 13u, &s) == 8u && s == offsetof(pattern_t, kit) + 8u);
    CHECK(ed_unit(ED_R_PAT, (uint32_t)offsetof(pattern_t, sfx) + 8u, &s) == 6u && s == offsetof(pattern_t, sfx) + 6u);
    CHECK(ed_unit(ED_R_PAT, (uint32_t)offsetof(pattern_t, note) + 5u, &s) == 1u);
    CHECK(ed_unit(ED_R_PAT, (uint32_t)offsetof(pattern_t, trk) + 6u, &s) == 4u && s == offsetof(pattern_t, trk) + 4u);
    CHECK(ed_unit(ED_R_PAT, (uint32_t)offsetof(pattern_t, lock) + 6u, &s) == 4u);
    CHECK(ed_unit(ED_R_PAT, ED_PAT_BYTES, &s) == 0u && ed_unit(ED_R_BANK, 0, &s) == 0u);
}

static void test_poke_head(void)
{
    project_t *P = &F_prj;
    uint8_t b[64];
    uint32_t t1 = (uint32_t)offsetof(project_t, trk) + (uint32_t)sizeof(track_t), id, k;
    int16_t v;
    setup();
    b[0] = 60;
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, swing), b, 1) == ED_A_OK && P->swing == 60u);
    b[0] = 99;                        /* past SWING's 75: a project no load takes, refused, nothing written */
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, swing), b, 1) == ED_A_DENIED && P->swing == 60u);
    v = 90;                           /* track 2's LEVEL */
    memcpy(b, &v, 2);
    CHECK(ed_poke(&F_core, ED_R_HEAD, t1 + offsetof(track_t, p) + 2u * PID_VOL, b, 2) == ED_A_OK
          && project_base(P, 1, 0, PID_VOL) == 90);
    v = 3000;                         /* .. held into its range */
    memcpy(b, &v, 2);
    CHECK(ed_poke(&F_core, ED_R_HEAD, t1 + offsetof(track_t, p) + 2u * PID_VOL, b, 2) == ED_A_CLAMPED
          && project_base(P, 1, 0, PID_VOL) == 127);
    v = FX_TAPE;                      /* an insert's TYPE: a verb's, refused here, nothing written */
    memcpy(b, &v, 2);
    CHECK(ed_poke(&F_core, ED_R_HEAD, t1 + offsetof(track_t, p) + 2u * PID_INS1, b, 2) == ED_A_DENIED
          && P->trk[1].p[PID_INS1] == FX_NONE);
    /* the track's first bytes: the engine refused; along with them unchanged, CHAN and NOTE written */
    memcpy(b, &P->trk[1], 8);
    b[offsetof(track_t, chan)] = 5, b[offsetof(track_t, note)] = 48;
    CHECK(ed_poke(&F_core, ED_R_HEAD, t1, b, 8) == ED_A_OK && P->trk[1].chan == 5u && P->trk[1].note == 48u);
    b[offsetof(track_t, engine)] = ENG_VA;
    CHECK(ed_poke(&F_core, ED_R_HEAD, t1, b, 8) == ED_A_DENIED && P->trk[1].engine == ENG_BASS);
    /* a value's high byte alone: held into range as a load holds it; a run past the region */
    b[0] = 0x7F, b[1] = 0;
    k = ed_poke(&F_core, ED_R_HEAD, t1 + offsetof(track_t, p) + 2u * PID_VOL + 1u, b, 1);
    CHECK((k == ED_A_CLAMPED || k == ED_A_OK) && project_base(P, 1, 0, PID_VOL) <= 127);
    CHECK(ed_poke(&F_core, ED_R_HEAD, ED_HEAD_BYTES - 1u, b, 2) == ED_A_BAD);
    /* the bank's lengths, the chain, the tempo: never by POKE */
    b[0] = 9, b[1] = 0;
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, bank_len), b, 2) == ED_A_DENIED);
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, bpm), b, 2) == ED_A_DENIED && P->bpm == 120u);
    /* a kit sound: its MODEL (word 8's low byte) a verb's; parameter 9 (its high byte) written */
    {
        uint32_t off = (uint32_t)offsetof(project_t, ks) + 2u * KS_MODEL_AT;
        int16_t w = P->ks[0][0].p[KS_MODEL_AT];
        memcpy(b, &w, 2);
        b[0] = (uint8_t)(b[0] + 1u);
        CHECK(ed_poke(&F_core, ED_R_HEAD, off, b, 2) == ED_A_DENIED && P->ks[0][0].p[KS_MODEL_AT] == w);
        memcpy(b, &w, 2);
        b[1] = 0x7F;                  /* (a model with no parameter 9 holds 0 there: held, as project_clamp does) */
        k = ed_poke(&F_core, ED_R_HEAD, off, b, 2);
        CHECK((k == ED_A_OK || k == ED_A_CLAMPED) && ks_model(P->ks[0][0].p) == ((uint32_t)w & 0xFFu));
    }
    /* the master's slot: its TYPE a verb's */
    v = FX_SAT;
    memcpy(b, &v, 2);
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, fx.mins), b, 2) == ED_A_DENIED);
    /* a punch-in's value: past its range, its default (project_clamp) */
    (void)id;
    b[0] = 127;
    k = ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, pin), b, 1);
    CHECK((k == ED_A_OK || k == ED_A_CLAMPED) && P->pin[0][0] <= (uint32_t)(FXP_PARAMS[0][0].max - FXP_PARAMS[0][0].min));
    /* the live chord: CHORD, VOICING's two parts */
    b[0] = CHD_DOM9;
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, live) + sizeof(project_live_t) * 2u, b, 1) == ED_A_OK
          && P->live[2].chord == CHD_DOM9);
    b[0] = 0x0F;                      /* (VOICING 15: none such) */
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, live) + sizeof(project_live_t) * 2u + 1u, b, 1) == ED_A_DENIED
          && live_voicing(&P->live[2]) < CV_COUNT);
    /* the mutes, the scope's neighbour MUTES, the pattern playing: not an edit's */
    b[0] = 1;
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, mutes), b, 1) == ED_A_DENIED && P->mutes == MM_PROJECT);
    CHECK(ed_poke(&F_core, ED_R_HEAD, offsetof(project_t, scope), b, 1) == ED_A_OK && P->scope == SCOPE_ALL);
}

static void test_poke_pat(void)
{
    pattern_t *p;
    step_t st;
    uint8_t b[64];
    uint32_t off;
    setup();
    p = fx_pat();
    off = (uint32_t)offsetof(pattern_t, mel) + (2u * GROOVE_MAX_STEPS + 5u) * sizeof(step_t);
    st = p->mel[2][5];
    st.flags = SF_TRIG | SF_LOCKS, st.vel = 90;   /* (SF_LOCKS is the pool's: not taken from the frame) */
    memcpy(b, &st, sizeof st);
    CHECK(ed_poke(&F_core, ED_R_PAT, off, b, sizeof st) == ED_A_CLAMPED && p->mel[2][5].flags == SF_TRIG
          && p->mel[2][5].vel == 90u);
    st.flags = SF_TRIG, st.vel = 0, st.micro = 40, st.cond = 200, st.arp = 0x7F;
    memcpy(b, &st, sizeof st);
    CHECK(ed_poke(&F_core, ED_R_PAT, off, b, sizeof st) == ED_A_CLAMPED && p->mel[2][5].vel == 1u
          && p->mel[2][5].micro == STEP_MICRO_MAX && p->mel[2][5].cond == COND_COUNT - 1u && p->mel[2][5].arp == 0u);
    b[0] = 200;                       /* a note: 0..127 or none */
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, note) + (2u * GROOVE_MAX_STEPS + 5u) * GROOVE_CHORD + 1u, b, 1)
          == ED_A_CLAMPED && p->note[2][5][1] == GROOVE_NOTE_NONE);
    b[0] = 70, b[1] = 60, b[2] = 200, b[3] = SPD_2;   /* LEN past 64, RESET past 128: held */
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, trk) + 4u, b, 4) == ED_A_CLAMPED && p->trk[1].len == 64u
          && p->trk[1].swing == 60u && p->trk[1].reset == PTRACK_RESET_MAX && p->trk[1].speed == SPD_2);
    /* the header and the lock pool: their own frames */
    b[0] = 3, b[1] = 0;
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, nlock), b, 2) == ED_A_DENIED && p->nlock == 0u);
    b[0] = 7;
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, beats), b, 1) == ED_A_DENIED && p->beats == 4u);
    memset(b, 1, 4);
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, lock), b, 4) == ED_A_DENIED && p->lock[0] == 0u);
    /* a step-FX entry: whole, its values in range */
    b[0] = 1, b[1] = 0, b[2] = 127, b[3] = 0, b[4] = 0, b[5] = 0;
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, sfx), b, 6) == ED_A_CLAMPED && p->sfx[0].id == 1u
          && p->sfx[0].len == SFX_LEN_UNIT);
    b[0] = FXP_COUNT + 1u;
    CHECK(ed_poke(&F_core, ED_R_PAT, offsetof(pattern_t, sfx), b, 6) == ED_A_DENIED && p->sfx[0].id == 1u);
}

/* a LOCKS entry: lane (64: clear), step, pid, the value's 14 bits */
static uint32_t lk(uint8_t *e, uint32_t lane, uint32_t step, uint32_t pid, int32_t v, int clr)
{
    e[0] = (uint8_t)(lane | (clr ? 64u : 0u)), e[1] = (uint8_t)step, e[2] = (uint8_t)pid;
    e[3] = (uint8_t)((uint32_t)v & 127u), e[4] = (uint8_t)((uint32_t)v >> 7 & 127u);
    return 5;
}

static void test_locks(void)
{
    pattern_t *p;
    uint8_t b[5 * 4];
    uint32_t k = 0, id, nl = 0;
    setup();
    p = fx_pat();
    k += lk(b, 1, 4, PID_VOL, 50, 0);
    k += lk(b + k, GROOVE_TRACKS + 2u, 9, PID_DRUM, 7, 0);   /* (the KIT's third sound) */
    CHECK(ed_locks(&F_core, b, 2) == ED_A_OK && p->nlock == 2u && (p->mel[1][4].flags & SF_LOCKS)
          && pattern_lock_find(p, GROOVE_TRACKS + 2u, 9, PID_DRUM) >= 0);
    CHECK(p->lock[0] < p->lock[1]);   /* (sorted) */
    lk(b, 1, 4, PID_VOL, 5000 & 8191, 0);   /* past LEVEL's range (a 14-bit value): held */
    CHECK(ed_locks(&F_core, b, 1) == ED_A_CLAMPED && lock_value(p->lock[pattern_lock_find(p, 1, 4, PID_VOL)]) == 127);
    lk(b, 1, 4, PID_VOL, 0, 1);       /* cleared: the step's flag goes with it */
    CHECK(ed_locks(&F_core, b, 1) == ED_A_OK && p->nlock == 1u && !(p->mel[1][4].flags & SF_LOCKS));
    lk(b, GROOVE_TRACKS + GROOVE_KIT_SOUNDS, 0, PID_DRUM, 1, 0);   /* the second kit slot's lane: no track's */
    CHECK(ed_locks(&F_core, b, 1) == ED_A_DENIED);
    for (id = 0; id < PID_TRACK_COUNT; id++) {   /* a parameter no step may lock */
        param_sel_t sel = project_sel(&F_prj, 1, 0);
        const param_def_t *d = params_def(&sel, id);
        if (d && (d->flags & PF_NOLOCK))
            break;
    }
    CHECK(id < PID_TRACK_COUNT);
    k = lk(b, 1, 0, PID_VOL, 20, 0);
    lk(b + k, 1, 0, id, 0, 0);        /* (all or nothing: the good one does not land either) */
    CHECK(ed_locks(&F_core, b, 2) == ED_A_DENIED && pattern_lock_find(p, 1, 0, PID_VOL) < 0 && p->nlock == 1u);
    /* the pool's room: one short of full takes one, not two */
    while (p->nlock < GROOVE_LOCKS - 1u) {
        (void)pattern_lock_set(p, 3u, nl % GROOVE_MAX_STEPS, PID_ENGINE + nl / GROOVE_MAX_STEPS, 0);
        nl++;
    }
    k = lk(b, 4, 0, PID_VOL, 1, 0);
    lk(b + k, 4, 1, PID_VOL, 1, 0);
    CHECK(ed_locks(&F_core, b, 2) == ED_A_LOCKS_FULL && p->nlock == GROOVE_LOCKS - 1u);
    lk(b + k, 3, 0, PID_ENGINE, 0, 1);   /* (.. but a clear in the same frame makes the room) */
    CHECK(ed_locks(&F_core, b, 2) == ED_A_OK && p->nlock == GROOVE_LOCKS - 1u);
}

static void test_verbs(void)
{
    uint8_t a[8];
    setup();
    a[0] = ED_V_ENGINE, a[1] = 3, a[2] = ENG_PIANO;
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && F_prj.trk[3].engine == ENG_PIANO);
    a[1] = 4, a[2] = ENG_KIT;         /* a second KIT: the other slot */
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && project_is_kit(&F_prj, 4));
    a[1] = 5;                         /* a third: refused */
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_KIT_FULL && F_prj.trk[5].engine == ENG_STRINGS);
    a[0] = ED_V_KITSIZE, a[1] = 0, a[2] = GROOVE_KIT_MAX;   /* SIZE 22 with both slots taken: refused */
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_KIT_FULL && project_lanes(&F_prj, 0) == GROOVE_KIT_SOUNDS);
    a[0] = ED_V_INSERT, a[1] = GROOVE_TRACKS, a[2] = 1, a[3] = FX_TAPE;   /* the master's second slot */
    CHECK(ed_verb(&F_core, &nv, a, 4) == ED_A_OK && F_prj.fx.mins[1][0] == FX_TAPE);
    a[1] = 2, a[2] = 0, a[3] = FX_CHORUS;
    CHECK(ed_verb(&F_core, &nv, a, 4) == ED_A_OK && F_prj.trk[2].p[PID_INS1] == FX_CHORUS);
    a[0] = ED_V_MODEL, a[1] = 0, a[2] = 1, a[3] = DRUM_CLAP;
    CHECK(ed_verb(&F_core, &nv, a, 4) == ED_A_OK && project_base(&F_prj, 0, 1, KP_MODEL) == DRUM_CLAP);
    a[0] = ED_V_ROUTE, a[1] = 2, a[2] = ROUTE_MIDI;
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && F_prj.trk[2].route == ROUTE_MIDI);
    a[0] = ED_V_BPM, a[1] = 92 & 127, a[2] = 0;
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && F_prj.bpm == 92u);
    a[0] = ED_V_SIG, a[1] = 7, a[2] = SIG_8;
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && fx_pat()->beats == 7u && fx_pat()->unit == SIG_8);
    a[0] = ED_V_UNDO;                 /* (the signature's own mark: back to 4/4) */
    CHECK(ed_verb(&F_core, &nv, a, 1) == ED_A_OK && fx_pat()->beats == 4u);
    CHECK(ed_verb(&F_core, &nv, a, 1) == ED_A_NOTHING);
    a[0] = ED_V_MUTE, a[1] = SM_MUTE, a[2] = 6;
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && (core_mute_view(&F_core, SM_MUTE) >> 6 & 1u));
    a[0] = ED_V_SELECT, a[1] = 4, a[2] = 3;   /* the second KIT, its fourth sound */
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_OK && nv.track == 4u && nv.sound[4] == 3u && F_core.sel_track == 4u);
    a[0] = ED_V_PICK, a[1] = 5;       /* stopped: at once */
    CHECK(ed_verb(&F_core, &nv, a, 2) == ED_A_OK && F_core.pat_cur == 5u);
    a[0] = ED_V_CHAIN, a[1] = 1, a[2] = 2, a[3] = 5, a[4] = 9;
    CHECK(ed_verb(&F_core, &nv, a, 5) == ED_A_OK && F_prj.chain.on && F_prj.chain.n == 2u && F_prj.chain.pat[1] == 9u);
    a[2] = 3;                         /* (a count the frame does not hold) */
    CHECK(ed_verb(&F_core, &nv, a, 5) == ED_A_BAD);
    a[0] = ED_V_PLAY, a[1] = 1;
    CHECK(ed_verb(&F_core, &nv, a, 2) == ED_A_OK && F_core.seq.tp.req_play);
    a[0] = ED_V_COUNT;
    CHECK(ed_verb(&F_core, &nv, a, 1) == ED_A_UNKNOWN);
    a[0] = ED_V_ENGINE, a[1] = GROOVE_TRACKS, a[2] = ENG_VA;
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_BAD);
}

/* ------------------------------------------------------------------ the link --- */
static void test_link(void)
{
    uint8_t fp[ED_FP_BYTES], body[8];
    uint32_t n, c, from, i, gen;
    int at;
    setup();
    core_demo(&F_core);
    nav_loaded(&nv);
    ed_loaded(&ed);
    CHECK(!ed_on(&ed));
    in(ED_HELLO, 0, 0);
    pump(1);
    CHECK(ed_on(&ed));
    at = last_of(0, ED_HELLO, &c);
    n = ed_fingerprint(fp, "0.5.0", 0);
    CHECK(at >= 0 && c == 1u && sent_n[at] == n + 7u && !memcmp(sent[at] + 6, fp, n));
    CHECK(fp[0] == ED_PROTO && fp[1] == PROJECT_VERSION && fp[2] == PATTERN_VERSION && xf_get35(fp + 3) == sizeof(project_t));
    /* a pull: the scan sends both regions, then SYNC; the computer's copy is the machine's, byte for byte */
    memset(shadow, 0, sizeof shadow);
    body[0] = ED_R_HEAD;
    in(ED_PULL, body, 1);
    body[0] = ED_R_PAT;
    in(ED_PULL, body, 1);
    from = nsent;
    for (i = 0; i < 400u && last_of(from, ED_SYNC, 0) < 0; i++)
        pump(1);
    CHECK(last_of(from, ED_SYNC, 0) >= 0);
    (void)last_of(from, ED_DATA, &c);
    CHECK(c == ED_NCHUNK);            /* (each chunk once) */
    take(from);
    CHECK(!memcmp(shadow[ED_R_HEAD], &F_prj, ED_HEAD_BYTES) && !memcmp(shadow[ED_R_PAT], fx_pat(), ED_PAT_BYTES));
    /* the panel's edit: the one chunk it is in, nothing else, then SYNC */
    core_step_toggle(&F_core, 3, 3, 10, 100);
    from = nsent;
    for (i = 0; i < 200u && last_of(from, ED_SYNC, 0) < 0; i++)
        pump(1);
    (void)last_of(from, ED_DATA, &c);
    CHECK(c == 1u && last_of(from, ED_SYNC, 0) >= 0);
    take(from);
    CHECK(!memcmp(shadow[ED_R_PAT], fx_pat(), ED_PAT_BYTES));
    /* a POKE from the computer: its ACK, and no echo of the chunk it was made in */
    {
        step_t st = fx_pat()->mel[4][2];
        uint32_t off = (uint32_t)offsetof(pattern_t, mel) + (4u * GROOVE_MAX_STEPS + 2u) * sizeof(step_t);
        st.flags |= SF_TRIG;
        memcpy(shadow[ED_R_PAT] + off, &st, sizeof st);   /* (the computer's copy has it: it made it) */
        from = nsent;
        nv.page = PAGE_FX;
        nav_turn(&nv, EN_K1, 3);
        CHECK(nv.br == NB_TYPE && F_core.mix.audition && F_prj.trk[nv.track].p[PID_INS1] == FX_NONE);
        CHECK(poke(1, 1, ED_R_PAT, off, &st, sizeof st) == ED_A_OK && (fx_pat()->mel[4][2].flags & SF_TRIG));
        CHECK(!nv.br && !F_core.mix.audition);
        CHECK(F_core.undo_len > 0u);  /* (the gesture's first frame: UNDO's mark) */
        pump(60);
        (void)last_of(from, ED_DATA, &c);
        CHECK(c == 0u);
        CHECK(!memcmp(shadow[ED_R_PAT], fx_pat(), ED_PAT_BYTES));
        /* the same seq again: the ACK again, nothing done twice */
        from = nsent;
        st.vel = 33;
        CHECK(poke(1, 0, ED_R_PAT, off, &st, sizeof st) == ED_A_OK && fx_pat()->mel[4][2].vel != 33u);
        /* a stale generation or pattern: refused */
        body[0] = 2, body[1] = 0, body[2] = (uint8_t)((ed_epoch(&ed) + 1u) & 127u), body[3] = F_core.pat_cur;
        body[4] = ED_V_UNDO;
        in(ED_VERB, body, 5);
        pump(1);
        at = last_of(from, ED_ACK, 0);
        CHECK(at >= 0 && sent[at][6] == 2u && sent[at][7] == ED_A_STALE && (fx_pat()->mel[4][2].flags & SF_TRIG));
    }
    /* a pick moves the generation; the new pattern's chunks arrive, then SYNC carrying it */
    gen = ed_epoch(&ed);
    from = nsent;
    body[0] = ED_V_PICK, body[1] = 1;
    CHECK(verb(3, body, 2) == ED_A_OK && F_core.pat_cur == 1u && ed_epoch(&ed) != gen);
    for (i = 0; i < 400u && last_of(from, ED_SYNC, 0) < 0; i++)
        pump(1);
    at = last_of(from, ED_SYNC, 0);
    CHECK(at >= 0 && sent[at][6] == ed_epoch(&ed) && sent[at][7] == 1u);
    take(from);
    CHECK(!memcmp(shadow[ED_R_PAT], fx_pat(), ED_PAT_BYTES) && !memcmp(shadow[ED_R_HEAD], &F_prj, ED_HEAD_BYTES));
    /* a busy machine (a bench) refuses edits */
    busy = 1;
    body[0] = ED_V_BPM, body[1] = 100, body[2] = 0;
    CHECK(verb(4, body, 3) == ED_A_BUSY && F_prj.bpm != 100u);
    busy = 0;
    /* the bank streamed, its end with its hash; CHECK's hashes the machine's */
    from = nsent;
    body[0] = ED_R_BANK;
    in(ED_PULL, body, 1);
    pump(200);
    at = last_of(from, ED_BANKEND, 0);
    take(from);
    n = project_bank_used(&F_prj);
    CHECK(at >= 0 && n > 0u && (uint32_t)(sent[at][8] | sent[at][9] << 7 | sent[at][10] << 14) == n
          && xf_get35(sent[at] + 11) == ed_hash(F_prj.bank, n) && !memcmp(shadow[ED_R_BANK], F_prj.bank, n));
    from = nsent;
    in(ED_CHECK, 0, 0);
    pump(1);
    at = last_of(from, ED_CHECK, 0);
    CHECK(at >= 0 && xf_get35(sent[at] + 8) == ed_hash((const uint8_t *)&F_prj, ED_HEAD_BYTES)
          && xf_get35(sent[at] + 13) == ed_hash((const uint8_t *)fx_pat(), ED_PAT_BYTES));
    /* no room: nothing sent, nothing lost (the chunk goes when there is room) */
    room = 0;
    core_step_toggle(&F_core, 3, 3, 11, 100);
    from = nsent;
    pump(50);
    CHECK(nsent == from);
    room = 384u;
    pump(50);
    take(from);
    CHECK(!memcmp(shadow[ED_R_PAT], fx_pat(), ED_PAT_BYTES));
    /* the lease: over 5 s after the last frame, and at a new USB connection */
    now_ms += ED_LEASE_MS;
    pump(1);
    CHECK(!ed_on(&ed));
    in(ED_KEEP, 0, 0);
    CHECK(ed_on(&ed));
    sess++;
    CHECK(!ed_on(&ed));
    from = nsent;
    core_step_toggle(&F_core, 3, 3, 12, 100);
    pump(50);
    CHECK(nsent == from);
    sess--;
}

/* ------------------------------------------------------------ live punch-ins --- */
/* ED_V_PUNCH: the editor's pads as held keys (any generation, no SAVE lit), the pre-roll's wish, REC into the lane with
 * one UNDO a take, the K1-K4 values poked into the head live, and everything the editor held let go with the lease */
static void test_punch(void)
{
    uint8_t a[4], v;
    uint32_t off;
    int32_t want;
    setup();
    core_demo(&F_core);
    nav_loaded(&nv);
    ed_loaded(&ed);
    in(ED_HELLO, 0, 0);
    pump(1);
    nv.dirty = 0;
    a[0] = ED_V_PUNCH, a[1] = FXP_CRUSH, a[2] = 1;
    CHECK(verb(10, a, 3) == ED_A_OK && (F_core.mix.key_on >> FXP_CRUSH & 1u) && (ed.punch >> FXP_CRUSH & 1u));
    CHECK((F_core.mix.pin.req_on >> FXP_CRUSH & 1u) && !nv.dirty);   /* (a press is no edit: SAVE stays dark) */
    CHECK(verb(11, a, 3) == ED_A_OK && (F_core.mix.key_on >> FXP_CRUSH & 1u));   /* (held already: as it was) */
    a[2] = 0;
    CHECK(verb(12, a, 3) == ED_A_OK && !(F_core.mix.key_on >> FXP_CRUSH & 1u) && !ed.punch);
    CHECK(F_core.mix.pin.req_off >> FXP_CRUSH & 1u);
    a[1] = FXP_COUNT, a[2] = 1;
    CHECK(verb(13, a, 3) == ED_A_BAD && !F_core.mix.key_on);
    a[1] = FXP_WASH, a[2] = 2;
    CHECK(verb(14, a, 3) == ED_A_BAD && !F_core.mix.key_on);
    CHECK(ed_verb(&F_core, &nv, a, 3) == ED_A_BAD);   /* (the link's only: it keeps what the editor holds) */
    {   /* any generation: a pattern that moved on does not keep a pad from playing */
        uint8_t body[8];
        body[0] = 15, body[1] = 0, body[2] = (uint8_t)((ed_epoch(&ed) + 5u) & 127u), body[3] = 9;
        body[4] = ED_V_PUNCH, body[5] = FXP_STUTTER, body[6] = 1;
        in(ED_VERB, body, 7);
        pump(1);
        CHECK(F_core.mix.key_on >> FXP_STUTTER & 1u);
        body[0] = 16, body[6] = 0;
        in(ED_VERB, body, 7);
        pump(1);
        CHECK(!F_core.mix.key_on);
    }
    /* the pads on show: the pre-roll's wish, kept by the panel's frame, gone with the pads */
    a[1] = ED_PUNCH_ARM, a[2] = 1;
    CHECK(verb(17, a, 3) == ED_A_OK && (F_core.mix.pin.arm & 2u) && ed.arm);
    nav_frame(&nv);
    CHECK(F_core.mix.pin.arm & 2u);
    a[2] = 0;
    CHECK(verb(18, a, 3) == ED_A_OK && !(F_core.mix.pin.arm & 2u));
    /* REC on and playing: the press goes into the step-FX lane (one UNDO mark a take), the release its length */
    core_sfx_clear(&F_core);
    nv.rec = 1, nv.take = 0;
    F_core.seq.tp.playing = 1;
    F_core.undo_len = 0;
    a[1] = FXP_REVERSE, a[2] = 1;
    CHECK(verb(19, a, 3) == ED_A_OK && pattern_sfx_count(fx_pat()) == 1u && fx_pat()->sfx[0].id == FXP_REVERSE + 1u);
    CHECK(F_core.undo_len > 0u && nv.take && nv.dirty);
    a[2] = 0;
    CHECK(verb(20, a, 3) == ED_A_OK && fx_pat()->sfx[0].len >= 1u);
    F_core.seq.tp.playing = 0;
    nv.rec = 0, nv.take = 0;
    /* K1-K4 from the editor: a POKE into the head, live as the panel's knob turns it */
    off = (uint32_t)offsetof(project_t, pin) + FXP_CRUSH * PRJ_PIN_VALS + 0u;
    v = 3;
    want = FXP_PARAMS[FXP_CRUSH][0].min + 3;
    CHECK(poke(21, 1, ED_R_HEAD, off, &v, 1) == ED_A_OK && F_prj.pin[FXP_CRUSH][0] == 3u);
    CHECK(F_core.mix.pin.v[FXP_CRUSH][0] == want);
    /* the lease over (the page closed, the cable out): what the editor held is let go */
    a[1] = FXP_PUMP, a[2] = 1;
    CHECK(verb(22, a, 3) == ED_A_OK && (F_core.mix.key_on >> FXP_PUMP & 1u));
    a[1] = ED_PUNCH_ARM;
    CHECK(verb(23, a, 3) == ED_A_OK && (F_core.mix.pin.arm & 2u));
    now_ms += ED_LEASE_MS;
    pump(1);
    CHECK(!ed_on(&ed) && !F_core.mix.key_on && !ed.punch && !(F_core.mix.pin.arm & 2u) && !ed.arm);
}

void test_edit(void)
{
    test_units();
    test_poke_head();
    test_poke_pat();
    test_locks();
    test_verbs();
    test_link();
    test_punch();
    {   /* the fingerprint: the same in the browser's copy (the same sources); a changed table would move it */
        uint8_t a[ED_FP_BYTES], b[ED_FP_BYTES];
        CHECK(ed_fingerprint(a, "X", 0) == ED_FP_CMP + 2u && ed_fingerprint(b, 0, 1) == ED_FP_CMP + 1u);
        CHECK(!memcmp(a, b, ED_FP_CMP) && a[ED_FP_CMP] == 0u && b[ED_FP_CMP] == 1u);
    }
    printf("  edit: %u chunks of %u B (HEAD %u B, PAT %u B), the link's state %u B\n", (unsigned)ED_NCHUNK,
           (unsigned)ED_CHUNK, (unsigned)ED_HEAD_BYTES, (unsigned)ED_PAT_BYTES, (unsigned)sizeof(ed_t));
}
