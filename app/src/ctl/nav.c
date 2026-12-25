/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "nav.h"
#include "plat.h"                     /* (the panel's enums and key layout only) */
#include "../voice/chain.h"
#include "../engines/sub.h"
#include "../engines/organ.h"
#include "../engines/mallets.h"
#include "../engines/flute.h"
#include "../seq/live.h"
#include "../engines/kit.h"                /* (kit_params, kit_roll: ROLL) */

static const uint8_t WHITE[16] = PLAT_WHITE_KEYS, BLACK[11] = PLAT_BLACK_KEYS;
static const char *const ENG_NAMES[ENG_COUNT] = ENGINE_NAMES;
static const char *const ENG_SHORT[ENG_COUNT] = ENGINE_SHORT;
static const char *const PAGE_NAMES[PAGE_COUNT] = {"SOUND", "ENV", "LFO", "FX", "GLOBAL", "EDIT", "ARP", "MIXER"};
/* the live chord and arp (docs/DESIGN.md § Live chords and arp) */
static const char *const CHORD_NAMES[CHD_COUNT] = {
    "OFF", "TRIAD", "7TH", "9TH", "MAJ", "MIN", "MAJ7", "MIN7", "DOM7", "MIN9", "SUS2", "SUS4", "POWER", "OCT",
    "11TH", "13TH", "ADD9", "MIN ADD9", "6", "MIN6", "MAJ9", "DOM9", "DOM11", "MIN11", "MAJ13", "DOM13", "MIN13"};
/* the CHORD list's order and its headings, a place each (the ids are stored: this order is the UI's only, and the
 * knob's) */
static const uint8_t CHORD_ORDER[CHD_COUNT] = {
    CHD_OFF, CHD_TRIAD, CHD_7TH, CHD_9TH, CHD_11TH, CHD_13TH,
    CHD_MAJ, CHD_MIN, CHD_SUS2, CHD_SUS4, CHD_POWER, CHD_OCT,
    CHD_6, CHD_MIN6, CHD_MAJ7, CHD_MIN7, CHD_DOM7,
    CHD_ADD9, CHD_MADD9, CHD_MAJ9, CHD_MIN9, CHD_DOM9,
    CHD_DOM11, CHD_MIN11, CHD_MAJ13, CHD_DOM13, CHD_MIN13};
static const char CHG_KEY[] = "IN KEY", CHG_TRI[] = "TRIADS", CHG_7[] = "6 + 7", CHG_9[] = "9THS", CHG_11[] = "11 + 13";
static const char *const CHORD_GROUPS[CHD_COUNT] = {
    "", CHG_KEY, CHG_KEY, CHG_KEY, CHG_KEY, CHG_KEY, CHG_TRI, CHG_TRI, CHG_TRI, CHG_TRI, CHG_TRI, CHG_TRI,
    CHG_7, CHG_7, CHG_7, CHG_7, CHG_7, CHG_9, CHG_9, CHG_9, CHG_9, CHG_9, CHG_11, CHG_11, CHG_11, CHG_11, CHG_11};
static const char *const VOICING_NAMES[CV_COUNT] = {"CLOSE", "SPREAD", "DROP"};
static const char *const LARP_NAMES[LA_COUNT] = {"OFF", "ON", "LATCH"};
static const char *const LMODE_NAMES[ARP_MODES - 1u] = {"UP", "DOWN", "UPDN", "RAND", "ORDER", "CONV", "DIVG",
                                                        "PINKY", "THUMB", "WALK"};   /* (0.5.3: the last five) */
static const char *const LRATE_NAMES[AR_COUNT] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
#define SLOT(k, i) {k, i}
#define NONE_ SLOT(NV_NONE, 0)

static int white_of(uint32_t key)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        if (WHITE[i] == key)
            return (int)i;
    return -1;
}

static int black_of(uint32_t key)
{
    uint32_t i;
    for (i = 0; i < 11u; i++)
        if (BLACK[i] == key)
            return (int)i;
    return -1;
}

static void live_off(nav_t *n, uint32_t key);
static void fit_sound(nav_t *n);
static void copy_txt(char *d, const char *s, uint32_t max);

static void say(nav_t *n, const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 15u && a[i]; i++)
        n->msg[0][i] = a[i];
    n->msg[0][i] = 0;
    for (i = 0; i < 15u && b && b[i]; i++)
        n->msg[1][i] = b[i];
    n->msg[1][i] = 0;
    n->msg_new = 1;
}

static void two_digits(char *o, uint32_t v)
{
    o[0] = (char)('0' + v / 10u % 10u);
    o[1] = (char)('0' + v % 10u);
    o[2] = 0;
}

static int is_kit(const nav_t *n) { return project_is_kit(n->c->prj, n->track); }
static void sfx_close(nav_t *n);
uint32_t nav_lane(const nav_t *n) { return core_lane(n->c, n->track, n->sound[n->track]); }
uint32_t nav_section(const nav_t *n) { return is_kit(n) ? n->sound[n->track] / GROOVE_KIT_SOUNDS : 0u; }
static int kit22(const nav_t *n) { return project_lanes(n->c->prj, n->track) > GROOVE_KIT_SOUNDS; }

uint32_t nav_kit_slot(const nav_t *n)
{
    uint32_t l = nav_lane(n);
    return l >= GROOVE_TRACKS ? (l - GROOVE_TRACKS) / GROOVE_KIT_SOUNDS : 0u;
}

/* the kit sound on the keys' place k (0..10) in the selected section */
static uint32_t sec_sound(const nav_t *n, uint32_t k) { return nav_section(n) * GROOVE_KIT_SOUNDS + k; }

/* HOME's layer is open: HOME is down, or it was held past NAV_LATCH_MS and stays open with HOME up (0.4.1) */
int nav_home(const nav_t *n) { return (n->btn >> B_HOME & 1u) != 0u || (n->home_latched & 1u); }

/* the latched HOME layer closes: the next HOME starts on the tracks, RESET ALL's question goes with the layer (what
 * HOME's release does when it was only held) */
static void home_unlatch(nav_t *n)
{
    n->home_latched = 0;
    n->home_page = NH_HOME;
    n->home_sec = 0;
    n->reset_ask = 0;
}

/* HOME's layer on the screen and in the knob strip: once HOME is used or held a moment, so a tap (the MIXER) does not
 * flash it. The keys, the knobs and the lights are the layer's from the press on (nav_home) */
int nav_home_shown(const nav_t *n)
{
    return nav_home(n) && (!n->home_tap || n->ms - n->home_ms >= NAV_HOME_SHOW_MS);
}

/* REC lit while playing: the turn under way on this track's parameter (the knob strip shows its value in glow) */
static int rec_turn(const nav_t *n, uint32_t track, uint32_t id)
{
    return n->rec && n->c->seq.tp.playing && n->rl_pid == id && n->rl_track == track
           && n->ms - n->rl_ms < NAV_RECLOCK_MS;
}

/* the MIXER's knobs: the four tracks the selected one is among (1-4, 5-8, 9-12) */
uint32_t nav_mix_track(const nav_t *n, uint32_t k) { return (n->track & ~3u) + (k & 3u); }

int nav_track_midi(const nav_t *n, uint32_t t)
{
    const track_t *tr = &n->c->prj->trk[GROOVE_TRK(t)];
    return tr->engine == ENG_MIDI || tr->route == ROUTE_MIDI;
}

int nav_sounds_track(const nav_t *n)
{
    uint32_t t;
    if (is_kit(n))
        return n->track;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (project_is_kit(n->c->prj, t))
            return (int)t;
    return -1;
}
static uint32_t track_len(const nav_t *n) { return core_pat(n->c)->trk[n->track].len; }
/* (0.5.3, no dead knobs) track t swings: its swing (its own, else the project's) is over 50 %. A SWING TYPE shapes
 * nothing at 50 % */
static int track_swings(const nav_t *n, uint32_t t)
{
    uint32_t sw = core_pat(n->c)->trk[t].swing;
    return (sw ? sw : n->c->prj->swing) > 50u;
}
static int glb_type_heard(const nav_t *n)   /* the project's SWING TYPE: a track on GLB that swings */
{
    uint32_t t;
    for (t = 0; t < GROOVE_TRACKS; t++)
        if (!n->c->prj->trk[t].swtype && track_swings(n, t))
            return 1;
    return 0;
}
static uint32_t track_reset(const nav_t *n) { return core_pat(n->c)->trk[n->track].reset; }
static void reset_text(const nav_t *n, char *v)   /* RESET: OFF, or its steps */
{
    uint32_t r = track_reset(n), i;
    if (r) {
        params_int_text((int32_t)r, v);
        return;
    }
    for (i = 0; i < 4u; i++)
        v[i] = "OFF"[i];
}
static uint32_t pages_of(const nav_t *n) { return (track_len(n) + GROOVE_PAGE_STEPS - 1u) / GROOVE_PAGE_STEPS; }

/* ---- EDIT's GEN banks (seq/gen.h, docs/DESIGN.md § Sequencer, GEN). The values are this boot's only, nothing
 * stored; GEN 1's (TYPE, each type's amount and ROTATE, SEED) and MOVE's readouts start from their defaults with each
 * visit (the GEN banks on show, one lane of one pattern). A turn plays a preview: the first takes an UNDO mark, whose
 * snapshot is the preview's base (core_t.gen_pend); SAVE commits it (the next turn marks again), leaving the visit
 * takes it back (core_gen_back), any other edit's mark keeps it. A plain static of nav.c's own unit (KIT_KEEP's way),
 * not nav_t: PLAT_SPARE is short ---- */
static struct {
    gen_t g;                          /* the values (gen_t.k), the tool to run */
    uint16_t visit;                   /* the visit's lane + 1 | its pattern << 8 (0: none) */
} GN;
/* EVERY's, GEN 1 TYPE's and STYLE's picklists (EVERY's steps are uneven; ACCENT's OFF 2 .. 16 is a plain number, as
 * LEN is; GEN 3 TYPE's three a plain knob) */
static const char *const GEN_EVERY_NAMES[GEN_EVERY_PLACES] = {"2", "3", "4", "6", "8", "16"};
static const char *const GEN_TYPE_NAMES[GT_COUNT] = {"EUCLID", "EVERY", "RANDOM", "MAP", "BREAK"};
static const char *const GEN_STYLE_NAMES[GS_COUNT] = {"BOOM", "LAZY", "HALF", "BREAK", "SHUFFLE"};
static const char *const GEN_NTYPE_NAMES[GN_COUNT] = {"RANDOM", "LOOP", "LEARN"};
static const param_def_t GEN_DEFS[3] = {
    {"EVERY", 0, GEN_EVERY_PLACES - 1, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK, GEN_EVERY_NAMES, 0.0f, 0.0f},
    {"TYPE", 0, GT_COUNT - 1, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK, GEN_TYPE_NAMES, 0.0f, 0.0f},
    {"STYLE", 0, GS_COUNT - 1, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK, GEN_STYLE_NAMES, 0.0f, 0.0f}};

static void gen_end(void)             /* a visit over: GEN 1 and MOVE's readouts from their defaults */
{
    /* TYPE EUCLID, HITS 5, ROTATE 0, EVERY 4 (its place 2), ROTATE 0, DENSITY 50 %, ROTATE 0, SEED 1, SHIFT REVERSE
     * INVERT MUTATE 0, X Y 50, the parts' DENSITY 50 %, STYLE BOOM, BUSY GHOST 30 %, GEN 3's TYPE RANDOM */
    static const uint8_t DEF[GK_ROLL] = {GT_EUCLID, 5, 0, 2, 0, 50, 0, 1, 0, 0, 0, 0, 50, 50, 50, 50, 50, GS_BOOM, 30, 30,
                                         GN_RANDOM};
    uint32_t k;
    GN.visit = 0;
    GN.g.base = 0xFF;
    GN.g.src_ok = 0;
    for (k = 0; k < GK_ROLL; k++)
        GN.g.k[k] = DEF[k];
}

static void gen_init(void)
{
    uint8_t *z = (uint8_t *)&GN;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof GN; i++)
        z[i] = 0;
    GN.g.k[GK_ROLL] = GN.g.k[GK_RANGE] = GN.g.k[GK_NSEED] = 1;
    GN.g.k[GK_LENGTH] = 8;            /* (LOOP: 8 steps, CHANGE 0 %) */
    GN.g.k[GK_STRONG] = 100;
    GN.g.k[GK_SOFT] = 70;
    gen_end();
}

/* K2-K4 by GEN 1 TYPE, then by GEN 3 NOTES TYPE. MOVE and HATS have fixed knobs. */
static const uint8_t GEN_VIEW[GT_COUNT + GN_COUNT][3] = {
    {GK_HITS, GK_EROT, GK_SEED}, {GK_EVERY, GK_VROT, GK_SEED}, {GK_DENSITY, GK_RROT, GK_SEED}, {GK_X, GK_Y, GK_MDENS},
    {GK_STYLE, GK_BUSY, GK_GHOST},
    {GK_ROLL, GK_RANGE, GK_ACCENT}, {GK_LENGTH, GK_CHANGE, GK_NSEED}, {GK_NSEED, GEN_NONE, GEN_NONE}};

/* a GEN knob's value (NV_GEN's id: its place, bank x 4 + knob; GEN_NONE: blank): K1 GEN 1's or GEN 3's TYPE, K2-K4
 * what GEN_VIEW shows for it (GEN 3 on a KIT: HATS); MAP's DENSITY the selected sound's part's */
static uint32_t gen_val(const nav_t *n, uint32_t slot)
{
    uint32_t b = slot >> 2, k = slot & 3u, v;
    uint8_t to[GP_COUNT];
    if (b == 1u)
        return GK_SHIFT + k;
    if (b == 2u && is_kit(n))
        return k == 3u ? GK_ACCENT : GK_STRONG + k;
    if (!k)
        return b ? GK_NTYPE : GK_TYPE;
    v = GEN_VIEW[b ? GT_COUNT + GN.g.k[GK_NTYPE] : GN.g.k[GK_TYPE]][k - 1u];
    return v == GK_MDENS ? v + core_gen_parts(n->c, n->track, nav_lane(n), to) : v;
}

int nav_gen_multi(const nav_t *n)
{
    return is_kit(n) && n->bank[PAGE_EDIT] == NAV_EDIT_GEN
           && (GN.g.k[GK_TYPE] == GT_MAP || GN.g.k[GK_TYPE] == GT_BREAK);
}

static int gen_pend(const nav_t *n) { return n->c->gen_pend && n->c->undo_len; }   /* a preview pending */

static uint32_t gen_key(const nav_t *n) { return (nav_lane(n) + 1u) | (uint32_t)n->c->prj->pattern << 8; }

/* SEED only on RANDOM */
static int gen_live(uint32_t id) { return id != GK_SEED || GN.g.k[GK_TYPE] == GT_RANDOM; }

void nav_init(nav_t *n, core_t *c)
{
    uint8_t *p = (uint8_t *)n;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *n; i++)
        p[i] = 0;
    n->c = c;
    n->set_gen = c->set_gen;
    n->stepmode = 1;
    n->rl_pid = 0xFF;
    n->aud_note = 0xFF;
    for (i = 0; i < 27u; i++) {
        n->key_rec[i] = 0xFF;
        n->key_chord[i][0] = GROOVE_NOTE_NONE;
    }
    for (i = 0; i < LIVE_CHORD_MAX; i++)
        n->live_chord[i] = GROOVE_NOTE_NONE;
    for (i = 0; i < GROOVE_TRACKS; i++)
        n->preset_idx[i] = 0xFF;
    c->sel_track = 0;
    gen_init();
}

void nav_loaded(nav_t *n)
{
    uint32_t i;
    n->live_keys = n->aud_keys = 0;   /* (the core started over: nothing of the keys' sounds; a MIDI track's notes
                                       * were let go by core_reload) */
    n->aud_note = 0xFF;               /* (a NOTE audition's too) */
    n->held = 0;
    n->held_used = 0;
    fit_sound(n);                     /* (the track on show may be another kind now: its SEL and ENV banks) */
    n->mode = NM_NONE;
    n->c->mix.audition = 0;
    n->br = NB_NONE;                  /* (a browse open: cancelled) */
    n->pick_on = 0;
    n->prj_guard = n->prj_ask = 0;
    n->reset_ask = n->save_wait = n->kit_keep = 0;
    home_unlatch(n);                  /* (a project loaded or begun: both latches open, the panel as at a start;
                                       * a button still down keeps its layer while it is held) */
    n->fx_latched = n->fx_was_latched = 0;
    sfx_close(n);
    n->dirty = 0;
    gen_end();                        /* (a GEN visit's UNDO was the old project's) */
    for (i = 0; i < GROOVE_TRACKS; i++) {
        n->preset_idx[i] = 0xFF;
        n->preset_name[i][0] = 0;
        if (n->sound[i] >= project_lanes(n->c->prj, i))
            n->sound[i] = 0;
    }
    if (n->steppage >= pages_of(n))
        n->steppage = 0;
    fit_sound(n);
    n->rl_pid = 0xFF;
    n->c->sel_track = n->track;
    n->c->sel_sound = n->sound[n->track];
}

/* ------------------------------------------------------------------ pages --- */
/* PITCH ENV (ENV's last bank): a melodic track's voices here; not a KIT's, not a track out over MIDI */
static int env_pitch(const nav_t *n) { return !is_kit(n) && !nav_track_midi(n, n->track); }

/* ENV on a track out over MIDI (0.5.0): only the banks a lock of which sends a CC (core.c dispatch), FILTER's first
 * (CUTOFF, RESO) and AMP ENV's first (ATK, DEC, REL): nothing else on the page reaches the receiver. The stored bank
 * stays the real one (0 or 4: the screen and the knobs read it); nav_bank is its place among the two */
static int env_midi(const nav_t *n) { return nav_track_midi(n, n->track); }
#define NAV_ENV_AMP 4u                /* AMP ENV's first bank */

uint32_t nav_env_bank(const nav_t *n)
{
    uint32_t b = n->bank[PAGE_ENV];
    return env_midi(n) && b != 0u && b != NAV_ENV_AMP ? (b > NAV_ENV_AMP ? NAV_ENV_AMP : 0u) : b;
}

static const param_def_t *pdef(const nav_t *n, uint32_t id);
static int32_t roll_model(const nav_t *n);

/* A KIT's SEL banks (0.4.0): DRUM 1-4, DRUM 5-8, then DRUM 9-12 where the selected sound's model has a ninth
 * parameter (the FX family: kit_wide), MIX, KIT. nav_t.bank[PAGE_SOUND] keeps 0..3 for the four every drum has, as
 * before, and NAV_KIT_WIDE for DRUM 9-12, wherever it is shown: so MIX is MIX whichever drum is picked next, and a
 * sound without the bank shows DRUM 5-8 in its place. kit_pos: the stored bank's place among the banks on show;
 * kit_at: the bank stored for a place */
static int kit_wide(const nav_t *n) { return pdef(n, pid_drum(8)) != 0; }
static uint32_t kit_pos(const nav_t *n)
{
    uint32_t b = n->bank[PAGE_SOUND];
    if (!kit_wide(n))
        return b >= NAV_KIT_BANKS ? 1u : b;
    return b >= NAV_KIT_BANKS ? 2u : b >= 2u ? b + 1u : b;
}
static uint32_t kit_at(const nav_t *n, uint32_t pos)
{
    return !kit_wide(n) ? pos : pos == 2u ? NAV_KIT_WIDE : pos > 2u ? pos - 1u : pos;
}

uint32_t nav_bank(const nav_t *n)
{
    if (n->page == PAGE_ENV && env_midi(n))
        return nav_env_bank(n) == NAV_ENV_AMP;
    if (n->page == PAGE_EDIT && is_kit(n) && n->bank[PAGE_EDIT] >= NAV_EDIT_GEN)
        return n->bank[PAGE_EDIT] - 1u;   /* the kit has no ACCENT + SLIDE bank */
    return n->page == PAGE_SOUND && is_kit(n) ? kit_pos(n) : n->bank[n->page];
}

uint32_t nav_banks(const nav_t *n)
{
#ifdef GRV_EDIT_VIEW
#define EDIT_SHOWN NAV_EDIT_GEN               /* (the browser's copy: GEN is the FM-1's own, with its UNDO) */
#else
#define EDIT_SHOWN NAV_EDIT_BANKS
#endif
    static const uint8_t BANKS[PAGE_COUNT] = {NAV_SND_TUNE + 1u, NAV_ENV_PITCH + 1u, 6, 8, NAV_GLO_BANKS, EDIT_SHOWN,
                                              NAV_ARP_BANKS, NAV_MIX_ROWS};
    if (n->page == PAGE_ENV && env_midi(n))
        return 2u;                    /* (a MIDI track: FILTER and AMP ENV, their CC banks: env_midi) */
    if (n->page == PAGE_ENV && !env_pitch(n))
        return NAV_ENV_PITCH;         /* (no PITCH ENV: a KIT's drums have none) */
    if (n->page == PAGE_EDIT && is_kit(n))
        return EDIT_SHOWN - 1u;
    return n->page == PAGE_SOUND && is_kit(n) ? NAV_KIT_BANKS + (uint32_t)kit_wide(n) : BANKS[n->page];
}

const char *nav_page_name(const nav_t *n) { return PAGE_NAMES[n->page]; }

uint32_t nav_page_sections(uint32_t page, int kit)
{
    /* SEL: the engine's banks, TUNE (a KIT: the drum's 8, MIX, KIT); ENV: FILTER, F ENV, AMP ENV, PITCH ENV (where
     * the track has it: a bit past the page's banks is never reached); LFO: 1, 2, 3; FX:
     * INSERT 1, INSERT 2, DELAY, REVERB; GLO: TRACK, SONG, MASTER, CHAIN, DEVICE; EDIT: NOTE, PROB, ACCENT+SLIDE
     * (0.5.6), GEN (its three);
     * ARP, the MIXER: each bank its own */
    static const uint32_t SEC[PAGE_COUNT] = {1u | 1u << NAV_SND_TUNE, 0x15u | 1u << NAV_ENV_PITCH, 0x15u, 0x55u,
                                             1u | 1u << NAV_GLO_TEMPO | 1u << NAV_GLO_MASTER0 | 1u << NAV_GLO_CHAIN
                                                 | 1u << NAV_GLO_DEVICE,
                                             0xFu, 0x1Fu, 0xFu};
    if (page == PAGE_SOUND && kit)    /* (2: with DRUM 9-12 in the DRUM section) */
        return kit > 1 ? 1u | 1u << 3 | 1u << 4 : 1u | 1u << 2 | 1u << 3;
    if (page == PAGE_EDIT && kit)
        return 7u;
    return SEC[page < PAGE_COUNT ? page : 0u];
}

/* the SOUND page's bank inside the banks the track has (a KIT has 4, the others 5): after anything that changes the
 * track on show or its engine */
static void fit_sound(nav_t *n)
{
    uint32_t max = is_kit(n) ? NAV_KIT_BANKS + (uint32_t)kit_wide(n) : NAV_SND_TUNE + 1u;
    if (n->bank[PAGE_EDIT] == NAV_EDIT_GEN - 1u && is_kit(n))
        n->bank[PAGE_EDIT] = 1;
    if (n->bank[PAGE_SOUND] >= max)
        n->bank[PAGE_SOUND] = (uint8_t)(is_kit(n) ? NAV_KIT_BANKS - 1u : max - 1u);
    if (n->bank[PAGE_ENV] >= NAV_ENV_PITCH && !env_pitch(n))   /* (and ENV's: no PITCH ENV on this track) */
        n->bank[PAGE_ENV] = (uint8_t)(NAV_ENV_PITCH - 1u);
    n->bank[PAGE_ENV] = (uint8_t)nav_env_bank(n);   /* (a MIDI track: one of its two) */
}

/* Keep stable IDs for the editor and slot_at, but skip banks with no controls on this track. */
static uint8_t bank_at(const nav_t *n, uint32_t b)
{
    if (n->page == PAGE_EDIT && is_kit(n) && b >= NAV_EDIT_GEN - 1u)
        return (uint8_t)(b + 1u);
    if (n->page == PAGE_SOUND && is_kit(n))
        return (uint8_t)kit_at(n, b);
    return (uint8_t)(n->page == PAGE_ENV && env_midi(n) ? b * NAV_ENV_AMP : b);
}

/* a page's button pressed again: the next section's first bank, the first one after the last */
static void next_section(nav_t *n)
{
    int em = n->page == PAGE_ENV && env_midi(n);
    uint32_t sec = em ? 3u : nav_page_sections(n->page, is_kit(n) ? 1 + kit_wide(n) : 0), b;
    for (b = nav_bank(n) + 1u; b < nav_banks(n) && !(sec >> b & 1u); b++)
        ;
    b = b < nav_banks(n) ? b : 0u;
    n->bank[n->page] = bank_at(n, b);
}

/* the value on knob k; home: HOME's four instead (nav_slot: while it is held; the knob strip: while it shows) */
static nav_slot_t slot_at(const nav_t *n, uint32_t k, int home)
{
    /* a KIT's SEL banks: the selected sound's model's 8; MIX, its own strip; KIT: its MODEL (browse, then confirm),
     * the track's PITCH and FINE (every sound's on top), the kit's SIZE; last (NAV_KIT_WIDE), shown after DRUM 5-8:
     * the model's 9-12 */
    static const nav_slot_t KIT_SOUND[NAV_KIT_WIDE + 1u][4] = {
        {SLOT(NV_PARAM, PID_DRUM), SLOT(NV_PARAM, PID_DRUM + 1), SLOT(NV_PARAM, PID_DRUM + 2), SLOT(NV_PARAM, PID_DRUM + 3)},
        {SLOT(NV_PARAM, PID_DRUM + 4), SLOT(NV_PARAM, PID_DRUM + 5), SLOT(NV_PARAM, PID_DRUM + 6), SLOT(NV_PARAM, PID_DRUM + 7)},
        {SLOT(NV_PARAM, KP_LEVEL), SLOT(NV_PARAM, KP_PAN), SLOT(NV_PARAM, KP_SEND_A), SLOT(NV_PARAM, KP_SEND_B)},
        {SLOT(NV_PARAM, KP_MODEL), SLOT(NV_PARAM, PID_PITCH), SLOT(NV_PARAM, PID_FINE), SLOT(NV_TRACK, TV_KSIZE)},
        {SLOT(NV_PARAM, PID_KIT), SLOT(NV_PARAM, PID_KIT + 5), SLOT(NV_PARAM, PID_KIT + 6), SLOT(NV_PARAM, PID_KIT + 7)}};
#define G_(g, i) SLOT(NV_FXG, FXG(g, i))
    static const nav_slot_t GLO[NAV_GLO_BANKS][4] = {
        /* ---- TRACK: the selected track's. Its timing: LEN and RESET side by side, SPEED, and SCOPE: what the three
         * and DOUBLE act on (the track, or ALL) */
        {SLOT(NV_TRACK, TV_LEN), SLOT(NV_TRACK, TV_RESET), SLOT(NV_TRACK, TV_SPEED), SLOT(NV_GLOBAL, GV_SCOPE)},
        /* ENGINE: its engine (browse, then confirm), where it plays, and a MIDI track's channel and bend range */
        {SLOT(NV_TRACK, TV_ENGINE), SLOT(NV_TRACK, TV_ROUTE), SLOT(NV_TRACK, TV_CHAN), SLOT(NV_GLOBAL, GV_BEND)},
        /* LO-FI: the track's RATE and GRIT (parameters: a held step locks that note's), the project's */
        {SLOT(NV_PARAM, PID_RATE), SLOT(NV_PARAM, PID_GRIT), SLOT(NV_GLOBAL, GV_RATE), SLOT(NV_GLOBAL, GV_GRIT)},
        /* ---- SONG. TEMPO: the tempo, the click and its level, the count-in */
        {SLOT(NV_GLOBAL, GV_BPM), SLOT(NV_GLOBAL, GV_CLICK), SLOT(NV_GLOBAL, GV_CLICKLVL), SLOT(NV_GLOBAL, GV_COUNTIN)},
        /* GROOVE: the project's swing and the selected track's own, live record's grid and its strength */
        {SLOT(NV_GLOBAL, GV_SWING), SLOT(NV_TRACK, TV_SWING), SLOT(NV_GLOBAL, GV_QUANT), SLOT(NV_GLOBAL, GV_QSTR)},
        /* FEEL (0.5.3): the swing's shape, the project's and the selected track's own, and the track's LOCK (its
         * dice repeat every loop); the fourth place blank */
        {SLOT(NV_GLOBAL, GV_SWTYPE), SLOT(NV_TRACK, TV_SWTYPE), SLOT(NV_TRACK, TV_LOCK), NONE_},
        /* KEY+TIME: the scale and its root, the pattern's time signature */
        {SLOT(NV_GLOBAL, GV_SCALE), SLOT(NV_GLOBAL, GV_ROOT), SLOT(NV_GLOBAL, GV_BEATS), SLOT(NV_GLOBAL, GV_UNIT)},
        /* COND (0.5.5): the pattern's conductor, its chord on CHORD: ROOT, TYPE, LEN */
        {SLOT(NV_GLOBAL, GV_CND), SLOT(NV_GLOBAL, GV_CROOT), SLOT(NV_GLOBAL, GV_CTYPE), SLOT(NV_GLOBAL, GV_CLEN)},
        /* PERFORM: when a mute lands and whose the mutes are, the keys' velocity (one knob), what the white keys play */
        {SLOT(NV_GLOBAL, GV_MUTETM), SLOT(NV_GLOBAL, GV_MUTES), SLOT(NV_GLOBAL, GV_KEYVEL), SLOT(NV_GLOBAL, GV_KEYS)},
        /* MIDI: who leads the clock, clock out, CLK OFS and PRG CHG (those two the device's, not the project's) */
        {SLOT(NV_GLOBAL, GV_CLOCK), SLOT(NV_GLOBAL, GV_CLKOUT), SLOT(NV_GLOBAL, GV_CLKOFS), SLOT(NV_GLOBAL, GV_PRG)},
        /* ---- MASTER: its two slots, then EQ, glue COMP, COMP + LIMIT */
        {G_(FXG_MINS1, 0), G_(FXG_MINS1, 1), G_(FXG_MINS1, 2), G_(FXG_MINS1, 3)},
        {G_(FXG_MINS1, 4), G_(FXG_MINS1, 5), G_(FXG_MINS1, 6), G_(FXG_MINS1, 7)},
        {G_(FXG_MINS2, 0), G_(FXG_MINS2, 1), G_(FXG_MINS2, 2), G_(FXG_MINS2, 3)},
        {G_(FXG_MINS2, 4), G_(FXG_MINS2, 5), G_(FXG_MINS2, 6), G_(FXG_MINS2, 7)},
        {G_(FXG_MST, MST_LOW), G_(FXG_MST, MST_MID), G_(FXG_MST, MST_MFREQ), G_(FXG_MST, MST_HIGH)},
        {G_(FXG_MST, MST_THRESH), G_(FXG_MST, MST_RATIO), G_(FXG_MST, MST_ATTACK), G_(FXG_MST, MST_RELEASE)},
        {G_(FXG_MST, MST_MAKEUP), G_(FXG_MST, MST_CMIX), G_(FXG_MST, MST_CEIL), G_(FXG_MST, MST_LREL)},
        /* ---- CHAIN: the pattern chain */
        {SLOT(NV_GLOBAL, GV_CHAIN), SLOT(NV_GLOBAL, GV_CHLEN), SLOT(NV_GLOBAL, GV_CHSTEP), SLOT(NV_GLOBAL, GV_CHPAT)},
        /* ---- DEVICE: CPU MODE, the device's own (POWER plays 5.8 ms late with the tail on the second core); the
         * other three places are blank, not knobs */
        {SLOT(NV_GLOBAL, GV_CPU), NONE_, NONE_, NONE_}};
    /* the FX page after the inserts' 4 banks: the send buses' settings (the track's sends into them: the MIXER) */
    static const nav_slot_t FXB[4][4] = {
        {G_(FXG_DLY, DLY_TIME), G_(FXG_DLY, DLY_MS), G_(FXG_DLY, DLY_FDBK), G_(FXG_DLY, DLY_HP)},
        {G_(FXG_DLY, DLY_LP), G_(FXG_DLY, DLY_MODE), G_(FXG_DLY, DLY_MOD), G_(FXG_DLY, DLY_LOFI)},
        {G_(FXG_REV, REV_SIZE), G_(FXG_REV, REV_DECAY), G_(FXG_REV, REV_PRE), G_(FXG_REV, REV_DAMP)},
        {G_(FXG_REV, REV_WIDTH), G_(FXG_REV, REV_TYPE), G_(FXG_REV, REV_LOCUT), NONE_}};
#undef G_
    /* EDIT (0.3.11): K1 is the step's NOTE on a melodic or MIDI track (a NOTE lock: PID_NOTE), ACCENT on a KIT (its
     * sounds have no note; a melodic track's stored accents still play, without a knob) */
    static const nav_slot_t EDIT[NAV_EDIT_GEN][4] = {
        {SLOT(NV_STEP, SV_ACCENT), SLOT(NV_STEP, SV_VEL), SLOT(NV_STEP, SV_LEN), SLOT(NV_STEP, SV_MICRO)},
        {SLOT(NV_STEP, SV_PROB), SLOT(NV_STEP, SV_COND), SLOT(NV_STEP, SV_RATCH), SLOT(NV_STEP, SV_RAMP)},
        /* ACCENT + SLIDE (0.5.6, shared spec § 4): a melodic or MIDI step's (a KIT's ACCENT: the first bank's K1) */
        {SLOT(NV_STEP, SV_ACCENT), SLOT(NV_STEP, SV_SLIDE), NONE_, NONE_}};
    /* ARP (0.4.2): CHORD, what a key makes; STRUM, the track's (parameters: a held step locks that chord's); ARP;
     * and the fourth knob each of the last two has, GATE the arp's and TAPER the strum's */
    static const nav_slot_t ARP[NAV_ARP_BANKS][4] = {
        {SLOT(NV_LIVE, LV_CHORD), SLOT(NV_LIVE, LV_NOTES), SLOT(NV_LIVE, LV_VOICING), SLOT(NV_LIVE, LV_INVERT)},
        {SLOT(NV_PARAM, PID_STRUM + ST_TIME), SLOT(NV_PARAM, PID_STRUM + ST_MODE), SLOT(NV_PARAM, PID_STRUM + ST_SHAPE),
         SLOT(NV_PARAM, PID_STRUM + ST_HUMAN)},
        {SLOT(NV_LIVE, LV_ARP), SLOT(NV_LIVE, LV_MODE), SLOT(NV_LIVE, LV_RATE), SLOT(NV_LIVE, LV_OCT)},
        {SLOT(NV_LIVE, LV_GATE), SLOT(NV_PARAM, PID_STRUM + ST_TAPER), NONE_, NONE_},
        /* FOLLOW (0.5.5): whose chords the track plays in, and how (the track's parameters, never locked) */
        {SLOT(NV_PARAM, PID_FOLLOW), SLOT(NV_PARAM, PID_FIT), NONE_, NONE_}};
    static const uint8_t FIRST[PAGE_COUNT] = {PID_ENGINE, PID_FILTER, PID_LFO1, PID_INS1, 0, 0, 0, 0};
    nav_slot_t s = NONE_;
    uint32_t b = n->page == PAGE_ENV ? nav_env_bank(n) : n->bank[n->page];
    k &= 3u;
    if (home) {
        s.kind = NV_HOME;
        s.id = (uint8_t)k;
        return s;
    }
    if (n->page == PAGE_ENV && b >= NAV_ENV_PITCH) {   /* PITCH ENV: AMOUNT ATTACK DECAY CURVE (where the track has it) */
        if (env_pitch(n)) {
            s.kind = NV_PARAM;
            s.id = (uint8_t)(PID_PENV + k);
        }
        return s;
    }
    switch (n->page) {
    case PAGE_SOUND:
        if (is_kit(n))
            return KIT_SOUND[b < NAV_KIT_BANKS ? b : kit_wide(n) ? NAV_KIT_WIDE : 1u][k];
        if (b == NAV_SND_TUNE) {      /* TUNE: the track's PITCH and FINE; the other two places blank */
            s.kind = k < 2u ? NV_PARAM : NV_NONE;
            s.id = (uint8_t)(k == 0u ? PID_PITCH : k == 1u ? PID_FINE : 0u);
            return s;
        }
        /* fall through - an engine's ids 0..15 */
    case PAGE_FX:
        if (b >= 4u)
            return FXB[(b - 4u) & 3u][k];
        /* fall through - INSERT 1, 2 */
    case PAGE_ENV:
    case PAGE_LFO:
        s.kind = NV_PARAM;
        s.id = (uint8_t)(FIRST[n->page] + b * 4u + k);
        return s;
    case PAGE_GLO:
        return GLO[b % NAV_GLO_BANKS][k];
    case PAGE_EDIT:
        if (b >= NAV_EDIT_GEN) {      /* GEN 1-3: a tool a knob (blank where the TYPE has none: LEARN's K3 K4) */
            if (gen_val(n, (b - NAV_EDIT_GEN) * 4u + k) == GEN_NONE)
                return s;
            s.kind = NV_GEN;
            s.id = (uint8_t)((b - NAV_EDIT_GEN) * 4u + k);
            return s;
        }
        if (!b && !k && !is_kit(n)) {
            s.kind = NV_PARAM;
            s.id = PID_NOTE;
            return s;
        }
        if (b == NAV_EDIT_ACC && is_kit(n))
            return s;                 /* (a KIT: its ACCENT is the first bank's; no SLIDE on a drum) */
        return EDIT[b < NAV_EDIT_GEN ? b : 0u][k];
    case PAGE_ARP:
        return is_kit(n) ? s : ARP[b % NAV_ARP_BANKS][k];
    case PAGE_MIX:
        s.kind = NV_MIX;
        s.id = (uint8_t)k;
        return s;
    default:
        return s;
    }
}

nav_slot_t nav_slot(const nav_t *n, uint32_t k) { return slot_at(n, k, nav_home(n)); }

/* the steps a step value or a lock goes to: the held ones, else the selected one */
static uint32_t target_steps(const nav_t *n, uint8_t *out)
{
    uint32_t i, k = 0;
    for (i = 0; i < 16u; i++)
        if (n->held >> i & 1u)
            out[k++] = (uint8_t)(n->steppage * GROOVE_PAGE_STEPS + i);
    return k;
}

/* the amp envelope's SUS on an engine whose notes decay by themselves (0.5.0: BASS, KEYS, PIANO, MALLETS, plucked
 * STRINGS; engines/engine.h engine_damp): a struck or plucked note has no sustain to hold. Shown dimmed */
static int sus_idle(const nav_t *n, uint32_t id)
{
    const track_t *t = &n->c->prj->trk[n->track];
    engine_damp_t d;
    return id == PID_AENV + CH_SUS && !is_kit(n) && !nav_track_midi(n, n->track) && engine_damp(t->engine, t->p, &d);
}

/* a STRUM knob the track's other values leave nothing to do: SHAPE with TIME 0 (no gaps to shape), MODE with TIME
 * and TAPER 0 (no order to hear). Shown dimmed */
static int strum_idle(const nav_t *n, uint32_t id)
{
    const int16_t *p = n->c->prj->trk[n->track].p;
    return (id == PID_STRUM + ST_SHAPE && !p[PID_STRUM + ST_TIME])
           || (id == PID_STRUM + ST_MODE && !p[PID_STRUM + ST_TIME] && !p[PID_STRUM + ST_TAPER]);
}

/* FIT with FOLLOW OFF: nothing to fit to. Shown dimmed */
static int fit_idle(const nav_t *n, uint32_t id)
{
    return id == PID_FIT && !n->c->prj->trk[n->track].p[PID_FOLLOW];
}

static const param_def_t *pdef(const nav_t *n, uint32_t id)
{
    param_sel_t sel = project_sel(n->c->prj, n->track, n->sound[n->track]);
    return params_def(&sel, id);
}

static int32_t base_of(const nav_t *n, uint32_t id)
{
    return project_base(n->c->prj, n->track, n->sound[n->track], id);
}

/* ------------------------------------------------------------- FX values --- */
/* the grouped list of the insert types (the ids are stored: this order is the UI's only) */
static const uint8_t FX_ORDER[FX_INSERT_COUNT] = {FX_NONE,   FX_SAT,  FX_CLIP,      FX_CRUSH, FX_FUZZ,
                                                  FX_COMP,   FX_DUCK, FX_TRANSIENT, FX_EQ3,   FX_DJFILTER,
                                                  FX_CHORUS, FX_PHASER, FX_GATE,    FX_RING,  FX_TAPE,
                                                  FX_VINYL,  FX_SAMPLER, FX_CODEC};
static const char *const FX_GROUPS[FX_INSERT_COUNT] = {"",       "DRIVE",  "DRIVE",    "DRIVE",  "DRIVE",
                                                       "DYNAMICS", "DYNAMICS", "DYNAMICS", "TONE", "TONE",
                                                       "MOTION", "MOTION", "MOTION",   "MOTION", "LO-FI",
                                                       "LO-FI",  "LO-FI", "LO-FI"};

uint32_t nav_fx_at(uint32_t pos) { return FX_ORDER[pos < FX_INSERT_COUNT ? pos : 0u]; }
uint32_t nav_fx_order(uint32_t type)
{
    uint32_t i;
    for (i = 0; i < FX_INSERT_COUNT; i++)
        if (FX_ORDER[i] == type)
            return i;
    return 0;
}

/* the grouped list of the engines (ids are stored: this order is the UI's only; the retired id 14 is in no list) */
static const uint8_t ENG_ORDER[ENG_LISTED] = {ENG_KIT, ENG_BASS, ENG_SUB, ENG_ACID, ENG_PIANO, ENG_KEYS, ENG_ORGAN,
                                              ENG_MALLETS, ENG_VA, ENG_FM2, ENG_HORN, ENG_STRINGS, ENG_ENSEMBLE,
                                              ENG_BRASS, ENG_FLUTE, ENG_CHOIR, ENG_TEXTURE, ENG_MIDI};
static const char *const ENG_GROUPS[ENG_LISTED] = {"DRUMS", "BASS", "BASS", "BASS", "KEYS", "KEYS", "KEYS", "KEYS",
                                                   "SYNTH", "SYNTH", "SYNTH", "ORCH", "ORCH", "ORCH", "ORCH", "ORCH",
                                                   "OTHER", "OTHER"};

uint32_t nav_chord_at(uint32_t pos) { return CHORD_ORDER[pos < CHD_COUNT ? pos : 0u]; }
uint32_t nav_chord_order(uint32_t chord)
{
    uint32_t i;
    for (i = 0; i < CHD_COUNT; i++)
        if (CHORD_ORDER[i] == chord)
            return i;
    return 0;
}

uint32_t nav_eng_at(uint32_t pos) { return ENG_ORDER[pos < ENG_LISTED ? pos : 0u]; }
uint32_t nav_eng_order(uint32_t engine)
{
    uint32_t i;
    for (i = 0; i < ENG_LISTED; i++)
        if (ENG_ORDER[i] == engine)
            return i;
    return 0;
}

/* a project-level FX value (NV_FXG): its definition and where it lives */
static int16_t *fxg_ptr(const nav_t *n, uint32_t id)
{
    project_fx_t *x = &n->c->prj->fx;
    uint32_t g = id >> 4, i = id & 15u;
    switch (g) {
    case FXG_DLY: return i < DLY_N ? &x->dly[i] : 0;
    case FXG_REV: return i < REV_N ? &x->rev[i] : 0;
    case FXG_MST: return i < MST_N ? &x->mst[i] : 0;
    case FXG_MINS1: case FXG_MINS2: return i < PRJ_MINS_N ? &x->mins[g - FXG_MINS1][i] : 0;
    default: return 0;
    }
}

static const param_def_t *fxg_def(const nav_t *n, uint32_t id)
{
    uint32_t g = id >> 4, i = id & 15u, t;
    switch (g) {
    case FXG_DLY: return i < DLY_N ? &FXD_PARAMS[i] : 0;
    case FXG_REV: return i < REV_N ? &FXR_PARAMS[i] : 0;
    case FXG_MST: return i < MST_N ? &FXM_PARAMS[i] : 0;
    case FXG_MINS1: case FXG_MINS2:
        t = (uint32_t)n->c->prj->fx.mins[g - FXG_MINS1][0];
        t = t < FX_INSERT_COUNT ? t : FX_NONE;
        return i < FXI_COUNT[t] ? &FXI_PARAMS[t][i] : 0;
    default: return 0;
    }
}

static const char *const QUANT_NAMES[QG_COUNT] = {"OFF", "1/16", "1/8", "1/4"};
static const char *const COUNTIN_NAMES[CI_COUNT] = {"OFF", "1 BAR", "2 BARS"};
static const char *const CLICK_NAMES[CK_COUNT] = {"OFF", "REC ONLY", "ALWAYS"};
static const char *const MUTETM_NAMES[MT_COUNT] = {"NOW", "NEXT BAR", "PATTERN"};
/* QUANT is a project value, not a parameter: this only lends it the picklist */
static const param_def_t QUANT_DEF = {"QUANT", 0, QG_COUNT - 1, QG_16, PF_ENUM, PC_LIN, 0, PF_NOLOCK, QUANT_NAMES,
                                      0.0f, 0.0f};

/* the live chord's and arp's choices of more than 3 (project values, not parameters): their picklists */
static const param_def_t CHORD_DEF = {"CHORD", 0, CHD_COUNT - 1, CHD_OFF, PF_ENUM, PC_LIN, 0, PF_NOLOCK, CHORD_NAMES,
                                      0.0f, 0.0f};
static const param_def_t LMODE_DEF = {"MODE", ARP_UP, ARP_MODES - 1, ARP_UP, PF_ENUM, PC_LIN, 0, PF_NOLOCK,
                                      LMODE_NAMES, 0.0f, 0.0f};
/* SWING TYPE (0.5.3) is the project's and the track's value, not a parameter: these only lend it the picklist (the
 * track's: GLB first) */
static const param_def_t SWTYPE_DEF = {"TYPE", 0, SWT_COUNT - 1, SWT_STRAIGHT, PF_ENUM, PC_LIN, 0, PF_NOLOCK,
                                       SWT_NAMES, 0.0f, 0.0f};
static const char *const TSWT_NAMES[SWT_COUNT + 1u] = {"GLB", "STRAIGHT", "16 SHUF", "8 SHUF", "TRIPLET", "LAZY",
                                                       "DRUNK"};
static const param_def_t TSWTYPE_DEF = {"TRK TYPE", 0, SWT_COUNT, 0, PF_ENUM, PC_LIN, 0, PF_NOLOCK, TSWT_NAMES,
                                        0.0f, 0.0f};
static const param_def_t LRATE_DEF = {"RATE", 0, AR_COUNT - 1, AR_16, PF_ENUM, PC_LIN, 0, PF_NOLOCK, LRATE_NAMES,
                                      0.0f, 0.0f};

/* SPEED is a track's value in the pattern, not a parameter: this only lends it the picklist (the knob's order) */
static const param_def_t SPEED_DEF = {"SPEED", 0, SPD_COUNT - 1, 4, PF_ENUM, PC_LIN, 0, PF_NOLOCK, SPD_NAMES,
                                      0.0f, 0.0f};

/* ENGINE is a track value, not a parameter: this only lends it the grouped picklist */
static const param_def_t ENGINE_DEF = {"ENGINE", 0, ENG_COUNT - 1, ENG_KIT, PF_ENUM, PC_LIN, 0, PF_NOLOCK, ENG_NAMES,
                                       0.0f, 0.0f};

/* grouped: NAV_PICK_FX (an insert's TYPE) or NAV_PICK_ENGINE, in their lists' order with headings; 0 the plain list */
static void pick_show(nav_t *n, const param_def_t *d, int32_t v, int grouped)
{
    if (d->fmt == PF_DEST)
        grouped = NAV_PICK_DEST;      /* (its names are the destinations': nav_pick lists them) */
    else if (d->fmt != PF_ENUM || d->max - d->min < 3 || !d->labels)
        return;
    n->pick_def = d;
    n->pick_val = (int16_t)v;
    n->pick_grouped = (uint8_t)grouped;
    n->pick_on = 1;                   /* (up NAV_PICK_MS by nav_time's clock: nav_frame) */
    n->pick_ms = n->ms;
}

/* ---- browse, then confirm (docs/DESIGN.md § Controls): the track's ENGINE and an insert's TYPE, the big changes. A
 * turn opens the grouped list and moves its cursor, nothing changes; SEL, the page's button or a white key confirms
 * (nav_buttons, nav_key); another knob, another button or NAV_BROWSE_MS untouched cancels ---- */
static int32_t br_now(const nav_t *n)   /* the value in place */
{
    const project_t *P = n->c->prj;
    if (n->br == NB_ENGINE)
        return P->trk[n->br_track].engine;
    if (n->br == NB_MODEL)            /* (the model the list found: what plays meanwhile is the one under the cursor) */
        return n->br_keep[PID_DRUM_N];
    if (n->br_track >= GROOVE_TRACKS)
        return P->fx.mins[n->br_slot][0];
    return base_of(n, n->br_slot ? PID_INS2 : PID_INS1);   /* (br_track is the selected track: ALGO cancels) */
}

static int32_t br_at(const nav_t *n)    /* the value under the cursor */
{
    return n->br == NB_ENGINE ? (int32_t)nav_eng_at((uint32_t)n->br_pos)
           : n->br == NB_MODEL ? n->br_pos : (int32_t)nav_fx_at((uint32_t)n->br_pos);   /* (the models: in id order) */
}

static const param_def_t *br_def(const nav_t *n)
{
    if (n->br == NB_ENGINE)
        return &ENGINE_DEF;
    if (n->br == NB_MODEL)
        return pdef(n, KP_MODEL);
    if (n->br_track >= GROOVE_TRACKS)
        return fxg_def(n, FXG(FXG_MINS1 + n->br_slot, 0));
    return pdef(n, n->br_slot ? PID_INS2 : PID_INS1);
}

/* a kit sound takes a model: its own values (vals: these PID_DRUM_N instead, a browse put back), the sound's mix
 * kept */
static void model_put(nav_t *n, uint32_t t, uint32_t sound, int32_t model, const int16_t *vals)
{
    core_t *c = n->c;
    uint32_t kl = core_lane(c, t, sound) - GROOVE_TRACKS, k, f;   /* (the sound's place in ks: its lane's) */
    ksound_t *ks = &c->prj->ks[0][0] + kl;
    int16_t keep[4];
    if (!project_is_kit(c->prj, t) || kl >= GROOVE_KIT_MAX)
        return;
    f = core_lock(c);
    for (k = 0; k < 4u; k++)
        keep[k] = ks->p[KP_LEVEL - PID_DRUM + k];
    project_reset_sound(c->prj, kl / GROOVE_KIT_SOUNDS, kl % GROOVE_KIT_SOUNDS, (uint32_t)model);
    for (k = 0; k < 4u; k++)
        ks->p[KP_LEVEL - PID_DRUM + k] = keep[k];
    for (k = 0; vals && k < PID_DRUM_N; k++)
        ks_set(ks->p, pid_drum(k), vals[k]);
    core_unlock(c, f);
}

/* a browse closed without a confirm (another knob or button, the time-out): nothing changed. A MODEL list was heard
 * as it was browsed: the sound gets back the model and the 8 values the list found */
static void br_close(nav_t *n)
{
    if (n->br == NB_MODEL && n->set_gen == n->c->set_gen)
        model_put(n, n->br_track, n->br_slot, n->br_keep[PID_DRUM_N], n->br_keep);
    n->c->mix.audition = 0;
    n->br = NB_NONE;
    n->br_hot = 0;
    n->pick_on = 0;
}

void nav_cancel_audition(nav_t *n)
{
    if (n->br == NB_TYPE)
        br_close(n);
}

static void br_turn(nav_t *n, int32_t det)
{
    int32_t cnt = n->br == NB_ENGINE ? (int32_t)ENG_LISTED : n->br == NB_MODEL ? (int32_t)DRUM_COUNT
                                                                               : (int32_t)FX_INSERT_COUNT;
    int32_t p = n->br_pos + det;
    const param_def_t *d = br_def(n);
    n->br_pos = (int16_t)(p < 0 ? 0 : p >= cnt ? cnt - 1 : p);
    n->br_ms = n->ms;
    if (!d) {
        br_close(n);
        return;
    }
    /* the edit-time CPU warning: the choice would put a core's fixed cost (inserts, post hooks, sends, master) over
     * ~70 % (still allowed: the hint says CPU HIGH, the confirm too) */
    n->br_hot = (uint8_t)(n->br != NB_MODEL && br_at(n) != br_now(n)
                          && core_cpu_high(n->c, n->br_track, n->br == NB_ENGINE ? -1 : (int32_t)n->br_slot, br_at(n)));
    if (n->br == NB_TYPE) {
        uint32_t a = (uint32_t)br_at(n) | (1u + n->br_track * 2u + n->br_slot) << 8
                   | (uint32_t)n->set_gen << 16 | (uint32_t)n->c->seq.tp.playing << 24;
        n->c->mix.audition = !n->br_hot && br_at(n) != br_now(n) ? a : 0;
    }
    pick_show(n, d, br_at(n), n->br == NB_ENGINE ? NAV_PICK_ENGINE : n->br == NB_MODEL ? NAV_PICK_DRUM : NAV_PICK_FX);
    if (n->br == NB_MODEL && br_at(n) != project_base(n->c->prj, n->br_track, n->br_slot, KP_MODEL))
        model_put(n, n->br_track, n->br_slot, br_at(n), br_at(n) == n->br_keep[PID_DRUM_N] ? n->br_keep : 0);   /* heard now */
}

/* a browse of kind (NB_*) on the track's (GROOVE_TRACKS: the master's) slot, its cursor at the value in place, moved
 * det; enc the knob that moves it on */
static void br_open(nav_t *n, uint32_t kind, uint32_t enc, uint32_t track, uint32_t slot, int32_t det)
{
    n->br = (uint8_t)kind;
    n->br_enc = (uint8_t)enc;
    n->br_track = (uint8_t)track;
    n->br_slot = (uint8_t)slot;
    if (kind == NB_MODEL) {           /* (what a cancel puts back: the sound's values and its model) */
        uint32_t k;
        for (k = 0; k < PID_DRUM_N; k++)
            n->br_keep[k] = (int16_t)project_base(n->c->prj, track, slot, pid_drum(k));
        n->br_keep[PID_DRUM_N] = (int16_t)project_base(n->c->prj, track, slot, KP_MODEL);
        n->roll = 0;                  /* (the keep is the list's now: no ROLL to take back) */
    }
    n->br_pos = (int16_t)(kind == NB_ENGINE ? nav_eng_order((uint32_t)br_now(n))
                          : kind == NB_MODEL ? (uint32_t)br_now(n) : nav_fx_order((uint32_t)br_now(n)));
    br_turn(n, det);
}

static void br_confirm(nav_t *n)
{
    core_t *c = n->c;
    uint32_t kind = n->br, t = n->br_track, slot = n->br_slot;
    int32_t v = br_at(n), was = br_now(n);
    const param_def_t *d = br_def(n);
    int hot = n->br_hot;
    n->br = NB_NONE;                  /* (closed as confirmed: a MODEL list's model stays as heard) */
    br_close(n);
    if (v == was)
        return;
    n->dirty = 1;
    if (kind == NB_ENGINE) {
        int r = core_set_engine(c, t, (uint32_t)v);
        if (r) {                      /* (a third kit slot, or no room in the bank for the patterns' locks under the
                                       * new engine's ids: refused, nothing changed) */
            say(n, r == -2 ? "MEMORY FULL" : "KIT SLOTS FULL", "");
            return;
        }
        n->preset_idx[t] = 0xFF;      /* another engine: no kit preset */
        n->preset_name[t][0] = 0;
        n->sound[t] = 0;
        if (t == n->track)
            c->sel_sound = 0;
        fit_sound(n);                 /* (a KIT has a bank fewer on SEL) */
        say(n, hot ? "CPU HIGH" : "ENGINE", ENG_NAMES[v]);
        return;
    }
    if (kind == NB_MODEL) {           /* (in place since the cursor reached it: only said) */
        say(n, "MODEL", d && d->labels ? d->labels[v - d->min] : "");
        return;
    }
    if (core_set_insert(c, t, slot, (uint32_t)v)) {   /* (the type's own defaults: project_set_insert; no room
                                                       * in the bank for the locks under its ids: nothing changed) */
        say(n, "MEMORY FULL", "");
        return;
    }
    say(n, hot ? "CPU HIGH" : t >= GROOVE_TRACKS ? (slot ? "MASTER INS 2" : "MASTER INS 1") : slot ? "INSERT 2" : "INSERT 1",
        d && d->labels ? d->labels[v - d->min] : "");
}

static void turn_fxg(nav_t *n, uint32_t id, int32_t det)
{
    const param_def_t *d = fxg_def(n, id);
    int16_t *v = fxg_ptr(n, id);
    uint32_t g = id >> 4;
    if (!d || !v)
        return;
    if ((g == FXG_MINS1 || g == FXG_MINS2) && !(id & 15u)) {   /* a master slot's TYPE: browse, then confirm */
        br_open(n, NB_TYPE, n->turn_enc, GROOVE_TRACKS, g - FXG_MINS1, det);
        return;
    }
    *v = (int16_t)params_step(d, *v, det);
    pick_show(n, d, *v, 0);
}

static int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* an LFO's DEST list (core_dests: OFF first, then what the track's engine, inserts and sound have, grouped) and
 * where v sits in it (0: OFF, or a stale id) */
static uint32_t dest_list(const nav_t *n, uint8_t *ids)
{
    return core_dests(n->c->prj, n->track, n->sound[n->track], ids);
}

static int32_t dest_pos(const uint8_t *ids, uint32_t cnt, int32_t v)
{
    uint32_t i;
    for (i = 0; v >= 0 && i < cnt; i++)
        if (ids[i] == (uint8_t)v)
            return (int32_t)i + 1;
    return 0;
}

/* a knob turn; an LFO's DEST steps along its list (OFF, then the ids valid for the track now) */
static int32_t pstep(const nav_t *n, const param_def_t *d, int32_t v, int32_t det)
{
    uint8_t ids[PID_COUNT];
    uint32_t cnt;
    if (d->flags & PF_INKEY)          /* a note: along the project's scale (ROOT's), chromatic with SCALE OFF */
        return scale_move(n->c->prj->scale, n->c->prj->root, params_clamp(d, v), det);
    if (d->fmt != PF_DEST)
        return params_step(d, v, det);
    cnt = dest_list(n, ids);
    v = clampi(dest_pos(ids, cnt, v) + det, 0, (int32_t)cnt);
    return v ? ids[v - 1] : -1;
}

/* a value as the knob strip shows it: an LFO's DEST by its destination's name */
static void pformat(const nav_t *n, const param_def_t *d, int32_t v, char *out)
{
    const param_def_t *t = d->fmt == PF_DEST && v >= 0 ? pdef(n, (uint32_t)v) : 0;
    static const char PRE[PG_COUNT] = {0, 0, 'F', 'A', '1', '2', '3', 0, 0, 0, 0, 0, 0};   /* the envelopes, LFOs */
    uint32_t i = 0, k, g;
    if (!t) {
        params_format(d, v, out);
        return;
    }
    g = params_group((uint32_t)v);
    if (PRE[g]) {                     /* ATK of which envelope, RATE of which LFO */
        out[i++] = PRE[g];
        out[i++] = ' ';
    }
    for (k = 0; i < 8u && t->name[k]; k++)   /* (8: DLY SEND, REV SEND whole) */
        out[i++] = t->name[k];
    out[i] = 0;
}

/* ---------------------------------------------------------------- storage --- */
static int32_t nclamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static const char *const PA_NAMES[PA_COUNT] = {"LOAD", "SAVE", "NEW", "CLEAR"};
static const char NAME_CHARS[] = NAV_NAME_CHARS;
#define NAME_NCHARS (sizeof NAME_CHARS - 1u)

static uint32_t track_engine(const nav_t *n) { return n->c->prj->trk[n->track].engine; }
static const preset_bank_t *user_bank(const nav_t *n, uint32_t engine) { return n->user ? n->user(engine) : 0; }

static void put_name(char *d, const char *s)   /* up to 8 characters, 0-terminated */
{
    uint32_t i;
    for (i = 0; i < PRESET_NAME && s && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

/* SEL + PRESETS overwrites a KIT with each kit it turns to. The kit as it stood when the browse began (0.3.11: an
 * edited kit was gone at the first detent) is kept here as the list's top entry EDITED for that browse, unless it is
 * a preset exactly as loaded: turning back to it puts it on the track again. One kit, the main loop's (360 B) */
static kit_preset_t KIT_KEEP;
static uint8_t KIT_KEEP_SLOT;

static void kit_keep_start(nav_t *n, const preset_bank_t *ub, kit_preset_t *tmp)
{
    uint32_t idx = n->preset_idx[n->track], s, k;
    int same = 0;
    KIT_KEEP_SLOT = (uint8_t)nav_kit_slot(n);
    preset_capture_kit(n->c->prj, KIT_KEEP_SLOT, n->preset_name[n->track], &KIT_KEEP);
    if (idx != 0xFFu && !preset_get_kit(ub, idx, tmp)) {
        same = 1;
        for (s = 0; s < GROOVE_KIT_SOUNDS; s++)
            for (k = 0; k < PID_KIT_N; k++)
                same &= tmp->p[s][k] == KIT_KEEP.p[s][k];
    }
    n->kit_keep = (uint8_t)(same ? 0u : n->track + 1u);
    n->kit_edit = (uint8_t)!same;     /* (it is what plays now: the browse stands on it) */
}

/* SEL + PRESETS: the next (or previous) kit goes onto a KIT track; before the first one EDITED (above), and back past
 * that the top entry ENGINE...: the ENGINE list (browse, then confirm); other tracks (no presets since 2026-12-01):
 * the ENGINE list at once */
static void browse(nav_t *n, int32_t det)
{
    core_t *c = n->c;
    project_t *P = c->prj;
    uint32_t eng = track_engine(n), cnt, f;
    const preset_bank_t *ub = user_bank(n, eng);
    int32_t i;
    int first = !n->sel_browsed, kept;
    char name[PRESET_NAME + 1];
    kit_preset_t k;
    if (first && n->page == PAGE_SOUND)
        n->bank[PAGE_SOUND] = n->sel_bank0;   /* the press of SEL stepped the bank: a browse puts it back */
    n->sel_browsed = 1;
    cnt = preset_count(eng, ub);
    if (!cnt) {                       /* (a melodic or MIDI track: the engine picker) */
        br_open(n, NB_ENGINE, EN_PRESET, n->track, 0, det);
        return;
    }
    /* the kit as it stands, kept before the first kit goes over it: whenever this SEL hold holds none for this track
     * and section (0.3.13: only the hold's first use took it, so SEL + a white key, ALGORITHM or the other section
     * first and the edited kit was gone; a keep left by an earlier browse came back as EDITED) */
    if (!(n->kit_keep == n->track + 1u && KIT_KEEP_SLOT == nav_kit_slot(n)))
        kit_keep_start(n, ub, &k);
    kept = n->kit_keep == n->track + 1u && KIT_KEEP_SLOT == nav_kit_slot(n);
    i = kept && n->kit_edit ? -1 : n->preset_idx[n->track] == 0xFF ? (det > 0 ? -1 : (int32_t)cnt)
                                                                   : n->preset_idx[n->track];
    if (kept && !n->kit_edit && i + det < 0) {   /* back before the first kit: EDITED, the kit the browse began with */
        f = core_lock(c);
        preset_apply_kit(P, KIT_KEEP_SLOT, &KIT_KEEP);
        core_unlock(c, f);
        n->kit_edit = 1;
        n->preset_idx[n->track] = 0xFF;
        put_name(n->preset_name[n->track], KIT_KEEP.name);
        say(n, "KIT", "EDITED");
        return;
    }
    if (i + det < 0) {                /* ENGINE...: the engine list, its cursor on the KIT (the kit stays) */
        br_open(n, NB_ENGINE, EN_PRESET, n->track, 0, 0);
        return;
    }
    i = nclamp(i + det, 0, (int32_t)cnt - 1);
    if (preset_get_kit(ub, (uint32_t)i, &k))
        return;
    f = core_lock(c);
    preset_apply_kit(P, nav_kit_slot(n), &k);   /* (a SIZE 22 kit: into the selected sound's section) */
    core_unlock(c, f);
    put_name(name, k.name);
    n->kit_edit = 0;
    n->preset_idx[n->track] = (uint8_t)i;
    put_name(n->preset_name[n->track], name);
    n->dirty = 1;
    say(n, (uint32_t)i < preset_factory_count(eng) ? "PRESET" : "USER", name);
}

static void name_start(nav_t *n)      /* SEL + SAVE: name a user kit (a KIT track; others: a message) */
{
    uint32_t eng = track_engine(n), i, slots = preset_user_slots(eng);
    const preset_bank_t *ub = user_bank(n, eng);
    const char *from = n->preset_name[n->track][0] ? n->preset_name[n->track] : ENG_NAMES[eng < ENG_COUNT ? eng : 0];
    if (!slots) {
        say(n, "NO PRESETS", "KITS ONLY");
        return;
    }
    for (i = 0; i < PRESET_NAME; i++)
        n->name[i] = ' ';
    n->name[PRESET_NAME] = 0;
    for (i = 0; i < PRESET_NAME && from[i]; i++)
        n->name[i] = from[i];
    n->name_slot = 0;
    for (i = 0; i < slots; i++)        /* the first empty user slot, else the first */
        if (!preset_user_name(ub, eng, i)) {
            n->name_slot = (uint8_t)i;
            break;
        }
    n->name_pos = 0;
    n->mode = NM_NAME;
}

static int name_char(char ch)
{
    uint32_t i;
    for (i = 0; i < NAME_NCHARS; i++)
        if (NAME_CHARS[i] == ch)
            return (int)i;
    return 0;
}

static void mode_turn(nav_t *n, uint32_t enc, int32_t det)
{
    if (n->mode == NM_PROJECT) {
        n->prj_ask = 0;               /* (a turn takes the picker's question back) */
        if (enc == EN_PRESET || enc == EN_K1)
            n->prj_slot = (uint8_t)nclamp(n->prj_slot + det, 0, NAV_PRJ_SLOTS - 1);
        else if (enc == EN_K2)
            n->prj_action = (uint8_t)nclamp(n->prj_action + det, 0, PA_COUNT - 1);
        if (n->prj_action != PA_SAVE || (enc != EN_K3 && enc != EN_K4))
            return;
        enc = enc == EN_K3 ? EN_K1 : EN_K2;
    }
    if (enc == EN_K1) {
        n->name_pos = (uint8_t)nclamp(n->name_pos + det, 0, PRESET_NAME - 1);
    } else if (enc == EN_K2) {
        int32_t k = (name_char(n->name[n->name_pos]) + det) % (int32_t)NAME_NCHARS;
        n->name[n->name_pos] = NAME_CHARS[k < 0 ? k + (int32_t)NAME_NCHARS : k];
    } else if (enc == EN_K3 || enc == EN_PRESET) {
        int32_t slots = (int32_t)preset_user_slots(track_engine(n));
        n->name_slot = (uint8_t)nclamp(n->name_slot + det, 0, slots - 1);
    }
}

static void slot_text(char *o, uint32_t slot) { two_digits(o, slot + 1u); }

static void mode_cells(const nav_t *n, nav_cell_t out[4])
{
    char v[8];
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        out[k].label[0] = out[k].value[0] = 0;
        out[k].used = 1;
        out[k].locked = 0;
        out[k].unit = -1;
    }
    /* K1, K2 (and K3 naming) only: the screen's slot grid shows each slot's state and the current one, so the strip
     * does not say them twice */
    out[3].used = 0;
    if (n->mode == NM_PROJECT) {
        slot_text(v, n->prj_slot);
        put_name(out[0].label, "SLOT"), put_name(out[0].value, v);
        put_name(out[1].label, "DO"), put_name(out[1].value, PA_NAMES[n->prj_action % PA_COUNT]);
        out[2].used = out[3].used = n->prj_action == PA_SAVE;
        if (!out[2].used)
            return;
        out += 2;
    }
    params_int_text(n->name_pos + 1, v);
    put_name(out[0].label, "PLACE"), put_name(out[0].value, v);
    v[0] = n->name[n->name_pos] == ' ' ? '_' : n->name[n->name_pos], v[1] = 0;
    put_name(out[1].label, "LETTER"), put_name(out[1].value, v);
    if (n->mode == NM_PROJECT)
        return;
    slot_text(v, n->name_slot);
    put_name(out[2].label, "SLOT"), put_name(out[2].value, v);
}

int nav_mode_text(const nav_t *n, char *a, char *b)
{
    uint32_t i, k = 0;
    char t[4];
    a[0] = b[0] = 0;
    if (n->mode == NM_PROJECT) {
        slot_text(t, n->prj_slot);
        for (i = 0; PA_NAMES[n->prj_action % PA_COUNT][i]; i++)
            a[k++] = PA_NAMES[n->prj_action % PA_COUNT][i];
        a[k++] = ' ', a[k++] = t[0], a[k++] = t[1];
        if (n->prj_ask)               /* "CLEAR 03?", "LOAD 02?": the second SAVE does it */
            a[k++] = '?';
        a[k] = 0;
        {
            const char *w = !n->prj_ask ? "TAP SAVE" : n->prj_action == PA_CLEAR ? "SAVE = YES" : n->prj_action == PA_SAVE ? "REPLACE SAVE = YES" : "UNSAVED SAVE = YES";
            for (i = 0; w[i]; i++)
                b[i] = w[i];
            b[i] = 0;
        }
        return 1;
    }
    if (n->mode == NM_NAME) {
        put_name(a, "NAME");
        for (i = 0; i < PRESET_NAME; i++) {   /* the letter being changed in brackets */
            if (i == n->name_pos)
                b[k++] = '[';
            b[k++] = n->name[i] == ' ' && i == n->name_pos ? '_' : n->name[i];
            if (i == n->name_pos)
                b[k++] = ']';
        }
        b[k] = 0;
        return 1;
    }
    return 0;
}

/* SAVE released after a tap: the mode's action, a mode, or a plain save */
/* SEL or SAVE held alone, not yet used, for NAV_HINT_MS (0.3.13): what the other controls do meanwhile, only what
 * works on this track and page (the times count from the button's press, or the last key or knob since: home_ms,
 * which is HOME's own only while HOME is down) */
uint32_t nav_hint(const nav_t *n, uint8_t ids[NAV_HINTS])
{
    uint32_t k = 0, i, eng = track_engine(n);
    int sel = n->btn == 1u << B_SEL, save = n->btn == 1u << B_SAVE;
    for (i = 0; i < NAV_HINTS; i++)
        ids[i] = NI_END;
    if (n->mode || n->br || nav_pin_layer(n) || nav_home(n) || n->ms - n->home_ms < NAV_HINT_MS)
        return NAV_HINT_NONE;
    if (n->btn == 1u << B_EDIT) {
        ids[0] = NI_SELECT, ids[1] = NI_EDIT, ids[2] = NI_LOCK, ids[3] = NI_GEN;
        return NAV_HINT_EDIT;
    }
    if (n->btn == 1u << B_GLO) {
        ids[0] = NI_SELECT, ids[1] = NI_GLO, ids[2] = NI_SONG, ids[3] = NI_DEVICE;
        return NAV_HINT_GLO;
    }
    if (n->btn == 1u << B_ARP) {
        if (is_kit(n))
            ids[0] = NI_ARP_KIT;
        else
            ids[0] = NI_SELECT, ids[1] = NI_ARP, ids[2] = NI_ARP_PLAY, ids[3] = NI_ARP_KEYS;
        return NAV_HINT_ARP;
    }
    if (!sel && !save)
        return NAV_HINT_NONE;
    if (sel) {
        if (n->sel_browsed)
            return NAV_HINT_NONE;
        ids[k++] = preset_count(eng, user_bank(n, eng)) ? NI_KITS : NI_ENGINE;   /* PRESETS: kits, else the engine */
        ids[k++] = NI_TRACK;
        if (preset_user_slots(eng))   /* (SEL + SAVE names a kit: a KIT track only) */
            ids[k++] = NI_KITSAVE;
        if (roll_model(n) >= 0)       /* (SEL + OCT+ rolls an FX sound, OCT- takes it back) */
            ids[k++] = NI_ROLL;
        return NAV_HINT_SEL;
    }
    if (n->save_used)
        return NAV_HINT_NONE;
    for (i = 0; i < 4u; i++) {        /* SAVE + a knob clears a lock: where a knob on show is a lockable value */
        nav_slot_t s = slot_at(n, i, 0);
        const param_def_t *d = s.kind == NV_PARAM ? pdef(n, s.id) : 0;
        if (s.kind == NV_MIX || (d && !(d->flags & PF_NOLOCK))) {
            ids[k++] = NI_UNLOCK;
            break;
        }
    }
    ids[k++] = gen_pend(n) ? NI_COMMIT : n->save_wait ? NI_SAVENOT : n->c->seq.tp.playing ? NI_SAVEWAIT : NI_SAVE;   /* (what its release does) */
    return NAV_HINT_SAVE;
}

static void project_open(nav_t *n)
{
    uint32_t i;
    n->mode = NM_PROJECT;
    n->prj_slot = n->prj_cur;
    n->prj_action = PA_SAVE;
    n->prj_ask = n->held = n->name_pos = 0;
    for (i = 0; i < PROJECT_NAME; i++) {
        char c = n->c->prj->name[i];
        n->name[i] = c ? c : ' ';
    }
    n->name[i] = 0;
}

static int replace_slot(const nav_t *n, uint32_t slot)
{
    return (n->prj_guard || slot != n->prj_cur) && (n->prj_used >> slot & 1u);
}

static void quick_save(nav_t *n)
{
    if (replace_slot(n, n->prj_cur)) {
        if (n->mode) {
            say(n, "NOT SAVED", "CHECK SLOT");
            return;
        }
        project_open(n);
        n->prj_ask = 1;
        say(n, "REPLACE SLOT?", "SAVE = YES");
    } else
        n->want_save = 1;
}

static void save_tap(nav_t *n)
{
    static const uint8_t WANT[PA_COUNT] = {NW_PRJ_LOAD, NW_PRJ_SAVE, NW_PRJ_NEW, NW_PRJ_CLEAR};
    if (gen_pend(n) && !n->mode && !nav_home(n) && !(n->btn >> B_SEL & 1u) && n->page == PAGE_EDIT
        && n->bank[PAGE_EDIT] >= NAV_EDIT_GEN) {   /* a GEN preview: COMMIT it (no save) */
        n->c->gen_pend = 0;
        say(n, "COMMITTED", "");
        return;
    }
    if (n->mode == NM_PROJECT) {
        if (n->c->seq.tp.playing) {   /* (a flash erase silences the audio: stopped only. The list stays open, the
                                       * choice as made: until 0.3.11 it closed and had to be made again) */
            say(n, "STOP FIRST", n->prj_action == PA_SAVE ? "TO SAVE" : n->prj_action == PA_LOAD ? "TO LOAD"
                                 : n->prj_action == PA_NEW ? "FOR NEW" : "TO CLEAR");
            return;
        }
        /* CLEAR destroys saved work (0.2.14: the slot in use's clears what plays too), LOAD and NEW what was not
         * saved (0.3.11): asked once, on the screen and to the screen reader; the next SAVE does it */
        if (!n->prj_ask && (n->prj_action == PA_CLEAR
                            || (n->prj_action == PA_SAVE && replace_slot(n, n->prj_slot))
                            || (n->dirty && (n->prj_action == PA_LOAD || n->prj_action == PA_NEW)))) {
            char a[24], b[24];
            uint32_t i, k = 7;
            n->prj_ask = 1;
            (void)nav_mode_text(n, a, b);   /* "CLEAR 03?" / "SAVE = YES" */
            if (n->prj_action != PA_CLEAR) {   /* "UNSAVED" / "SAVE = LOAD 02" (a message's second line: 15) */
                copy_txt(b, "SAVE = ", sizeof b);
                for (i = 0; a[i] && a[i] != '?'; i++)
                    b[k++] = a[i];
                b[k] = 0;
                copy_txt(a, n->prj_action == PA_SAVE ? "REPLACE SLOT?" : "UNSAVED", sizeof a);
            }
            say(n, a, b);
            return;
        }
        n->want = WANT[n->prj_action % PA_COUNT];
        n->want_slot = n->prj_slot;
        n->mode = NM_NONE;
        n->prj_ask = 0;
    } else if (n->mode == NM_NAME) {
        uint32_t i = PRESET_NAME;
        if (n->c->seq.tp.playing) {   /* (stopped only, as a project: the name stays to be saved after the stop;
                                       * until 0.3.13 the mode closed first and the typed name was gone) */
            say(n, "STOP FIRST", "TO SAVE");
            return;
        }
        while (i > 0 && n->name[i - 1u] == ' ')   /* trailing spaces go */
            n->name[--i] = 0;
        if (!n->name[0])
            put_name(n->name, "SOUND");
        n->want = NW_PRESET_SAVE;
        n->want_slot = n->name_slot;
        n->mode = NM_NONE;
    } else if (nav_home(n)) {
        home_unlatch(n);              /* (the picker is a mode of its own: a latched HOME ends with it) */
        project_open(n);
    } else if (n->btn >> B_SEL & 1u) {
        if (!n->sel_browsed && n->page == PAGE_SOUND)
            n->bank[PAGE_SOUND] = n->sel_bank0;   /* (SEL's press stepped the bank: put back, as a browse does) */
        n->sel_browsed = 1;
        name_start(n);
    } else if (n->c->seq.tp.playing) {
        /* a plain tap while playing (a save silences the audio a moment): it waits for the stop (0.3.11: STOP
         * FIRST and nothing saved until then); SAVE again: not after all */
        n->save_wait ^= 1u;
        say(n, n->save_wait ? "SAVES AT STOP" : "SAVE", n->save_wait ? "" : "CANCELLED");
    } else {
        quick_save(n);
    }
}

/* A punch-in's knobs, closed up: knob k is its k-th value that exists (fx.h fxp_has), FXP_NPAR past them. LP and HP
 * FILTER keep an empty slot where DRIVE was (CUTOFF RESO -- MIX), LOFI RADIO too (BAND -- NOISE MIX): the knobs show
 * and turn CUTOFF RESO MIX and BAND NOISE MIX. The UI's map only: the project's and a step-FX entry's bytes stay in
 * their slots (an older file's byte in the empty one is never touched) */
static uint32_t pin_slot(uint32_t id, uint32_t k)
{
    uint32_t sl;
    for (sl = 0; sl < FXP_NPAR; sl++)
        if (fxp_has(id, sl) && !k--)
            return sl;
    return FXP_NPAR;
}

/* ------------------------------------------------------------------ cells --- */
static const uint8_t MIX_PID[NAV_MIX_ROWS] = {PID_VOL, PID_PAN, PID_SEND_A, PID_SEND_B};   /* the MIXER's rows */

static void copy_txt(char *d, const char *s, uint32_t max)
{
    uint32_t i;
    for (i = 0; i + 1u < max && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static int32_t step_value(const nav_t *n, uint32_t id, uint32_t step)
{
    pattern_t *p = core_pat(n->c);
    uint32_t lane = nav_lane(n);
    const step_t *st = pattern_step(p, lane, step);
    switch (id) {
    case SV_VEL: return st->vel;
    case SV_LEN: return st->len;
    case SV_MICRO: return st->micro;
    case SV_PROB: return st->prob;
    case SV_COND: return st->cond;
    case SV_RATCH: return (int32_t)step_ratchet(st);
    case SV_RAMP: return st->ramp;
    case SV_ACCENT: return (st->flags & SF_ACCENT) != 0u;
    case SV_SLIDE: return (st->flags & SF_SLIDE) != 0u;
    default: return 0;
    }
}

static void cell(nav_cell_t *c, const char *label, const char *value, int used)
{
    copy_txt(c->label, label, sizeof c->label);
    copy_txt(c->value, value, sizeof c->value);
    c->used = (uint8_t)used;
    c->locked = 0;
    c->unit = -1;
}

static int16_t unit_of(const param_def_t *d, int32_t v)   /* the knob's LED bar (none for a choice of names) */
{
    if (d->fmt == PF_ENUM || d->fmt == PF_DEST || d->fmt == PF_ONOFF)
        return -1;
    return (int16_t)(params_unit(d, v) * 256.0f + 0.5f);
}

static void pct_text(char *v, int32_t x)   /* 0..100 % */
{
    params_int_text(x, v);
    copy_txt(v + (x >= 100 ? 3 : x >= 10 ? 2 : 1), "%", 2);
}

static void fmt_len(char *o, int32_t len)   /* 1/8 steps as steps, two decimals: 6 -> 0.75 */
{
    int32_t h = len * 100 / 8;
    params_int_text(h / 100, o);
    while (*o)
        o++;
    *o++ = '.';
    two_digits(o, (uint32_t)(h % 100));
}

void nav_cells(const nav_t *n, nav_cell_t out[4])
{
    static const char *const STEP_LABEL[] = {"VEL", "NOTE LEN", "MICRO", "PROB", "COND", "RATCH", "RAMP", "ACCENT",
                                             "SLIDE"};
    static const char *const TRACK_LABEL[] = {"LEN", "TRK SWING", "ENGINE", "OUT", "CHAN", "SIZE", "RESET", "SPEED",
                                              "TRK TYPE", "LOCK"};
    static const char *const GLOBAL_LABEL[] = {"BPM", "SWING", "SCALE", "ROOT", "CLOCK", "CLK OUT", "QUANT",
                                               "STRENGTH", "COUNT-IN", "CLICK", "LEVEL", "GLB RATE", "GLB GRIT",
                                               "MUTE AT", "KEY VEL", "LEVEL", "BEND RNG", "KEYS", "CPU MODE",
                                               "CLK OFS", "PRG CHG", "SCOPE", "BEATS", "UNIT", "MUTES", "CHAIN", "LENGTH",
                                               "ENTRY", "PATTERN", "TYPE", "CHORD", "ROOT", "TYPE", "LEN"};
    static const char *const PRG_NAMES[4] = {"OFF", "IN", "OUT", "BOTH"};
    static const char *const LR_NAMES[LR_COUNT] = {"44K", "22K", "11K"};
    static const char *const HOME_LABEL[] = {"BPM", "SWING", "LEN", "RESET"};
    const project_t *P = n->c->prj;
    uint32_t k;
    char v[10];
    uint8_t steps[16];
    uint32_t nst = target_steps(n, steps);
    if (n->mode) {
        mode_cells(n, out);
        return;
    }
    if (nav_pin_layer(n)) {           /* the punch-in held or touched last: its values, closed up (pin_slot) */
        uint32_t id = n->pin_sel < FXP_COUNT ? n->pin_sel : 0u;
        int at = -1;
        if (n->sfx_edit && n->sfx_held) {   /* the lane editor: a held step's entry (glowing, like a p-lock) */
            for (k = 0; k < 16u && !(n->sfx_held >> k & 1u); k++)
                ;
            at = core_sfx_find(n->c, id, n->sfx_page * GROOVE_PAGE_STEPS + k);
        }
        for (k = 0; k < 4u; k++) {
            uint32_t sl = pin_slot(id, k);
            const param_def_t *d = &FXP_PARAMS[id][sl & 3u];
            int32_t x;
            if (sl >= FXP_NPAR) {     /* (past its values: a blank place, as a page's) */
                cell(&out[k], "", "", 0);
                continue;
            }
            x = at >= 0 ? d->min + (int32_t)core_pat(n->c)->sfx[at].v[sl] : core_pin_raw(n->c, id, sl);
            params_format(d, x, v);
            cell(&out[k], d->name, v, 1);
            out[k].locked = at >= 0;
            out[k].unit = unit_of(d, x);
        }
        return;
    }
    for (k = 0; k < 4u; k++) {
        nav_slot_t s = slot_at(n, k, nav_home_shown(n));
        nav_cell_t *c = &out[k];
        int32_t x;
        v[0] = 0;
        switch (s.kind) {
        case NV_PARAM: {
            const param_def_t *d = pdef(n, s.id);
            if (!d) {
                cell(c, "", "", 0);
                break;
            }
            x = base_of(n, s.id);
            c->locked = 0;
            if (nst || (s.id == PID_NOTE && n->page == PAGE_EDIT)) {
                /* the held step's lock, else what one would start from (NOTE: its note; EDIT's NOTE with no step
                 * held: the selected step's) */
                uint32_t st = nst ? steps[0] : n->sel_step;
                int i = pattern_lock_find(core_pat(n->c), nav_lane(n), st, s.id);
                x = i >= 0 ? lock_value(core_pat(n->c)->lock[i])
                           : core_lock_base(n->c, n->track, nav_lane(n), st, s.id);
                pformat(n, d, x, v);
                cell(c, d->name, v, 1);
                c->locked = i >= 0;
                c->unit = unit_of(d, x);
                break;
            }
            if (rec_turn(n, n->track, s.id)) {   /* REC lit, playing, this knob turning: the turn's value, as a lock */
                x = n->rl_val;
                c->locked = 2;
            }
            pformat(n, d, x, v);
            /* (a track out over MIDI has no voices to lower: its RATE and GRIT are dimmed, and on ENV what sends no
             * CC; STRUM's MODE and SHAPE with nothing for them to act on: strum_idle; the amp SUS on a struck or
             * plucked engine: sus_idle) */
            {
                int glow = c->locked;     /* (cell() clears it) */
                int midi = nav_track_midi(n, n->track);
                cell(c, d->name, v, !((s.id == PID_RATE || s.id == PID_GRIT) && midi)
                                        && !(midi && n->page == PAGE_ENV && !d->cc) && !strum_idle(n, s.id)
                                        && !sus_idle(n, s.id) && !fit_idle(n, s.id));
                c->locked = (uint8_t)(glow != 0);
            }
            c->unit = unit_of(d, x);
            break;
        }
        case NV_FXG: {
            const param_def_t *d = fxg_def(n, s.id);
            const int16_t *pv = fxg_ptr(n, s.id);
            if (!d || !pv) {
                cell(c, "", "", 0);
                break;
            }
            params_format(d, *pv, v);
            cell(c, d->name, v, 1);
            c->unit = unit_of(d, *pv);
            break;
        }
        case NV_STEP: {
            uint32_t st = nst ? steps[0] : n->sel_step;
            x = step_value(n, s.id, st);
            switch (s.id) {
            case SV_LEN: fmt_len(v, x); break;
            case SV_MICRO:
                if (x > 0)
                    v[0] = '+', params_int_text(x, v + 1);
                else
                    params_int_text(x, v);
                break;
            case SV_PROB: pct_text(v, x); break;
            case SV_COND: cond_text((uint32_t)x, v); break;
            case SV_RATCH: v[0] = 'x', params_int_text(x, v + 1); break;
            case SV_RAMP:
                if (x > 0)
                    v[0] = '+', params_int_text(x, v + 1);
                else
                    params_int_text(x, v);
                break;
            case SV_ACCENT:
            case SV_SLIDE: copy_txt(v, x ? "ON" : "OFF", 8); break;
            default: params_int_text(x, v); break;
            }
            cell(c, STEP_LABEL[s.id], v, !(s.id == SV_RAMP && step_value(n, SV_RATCH, st) < 2));
            break;
        }
        case NV_GEN: {                /* the knob's place (MOVE: what this visit did) */
            static const char *const GEN_LABEL[GK_COUNT] = {
                "TYPE", "HITS", "ROTATE", "EVERY", "ROTATE", "DENSITY", "ROTATE", "SEED", "SHIFT", "REVERSE", "INVERT",
                "MUTATE", "X", "Y", "DENSITY", "DENSITY", "DENSITY", "STYLE", "BUSY", "GHOST", "TYPE", "RANDOM",
                "RANGE", "ACCENT", "LENGTH", "CHANGE", "SEED", "STRONG", "SOFT", "GHOST"};
            uint32_t id = gen_val(n, s.id);
            const char *const *nm = id == GK_TYPE    ? GEN_TYPE_NAMES
                                    : id == GK_EVERY ? GEN_EVERY_NAMES
                                    : id == GK_STYLE ? GEN_STYLE_NAMES
                                    : id == GK_NTYPE ? GEN_NTYPE_NAMES : 0;
            x = id == GK_SHIFT ? (int8_t)GN.g.k[id] : GN.g.k[id];
            if (nm)
                copy_txt(v, nm[x], 8);
            else if (!x && (id == GK_HGHOST || id == GK_ACCENT || id == GK_REVERSE || id == GK_INVERT))
                copy_txt(v, "OFF", 8);
            else if (id == GK_REVERSE || id == GK_INVERT)
                copy_txt(v, "ON", 8);
            else if (id == GK_DENSITY || (id >= GK_MDENS && id <= GK_GHOST && id != GK_STYLE) || id == GK_CHANGE)
                pct_text(v, x);
            else {
                v[0] = '+';
                params_int_text(x + (id == GK_ACCENT), v + (x > 0 && id == GK_SHIFT));
            }
            cell(c, GEN_LABEL[id], v, gen_live(id));
            break;
        }
        case NV_TRACK: {
            const track_t *t = &P->trk[n->track];
            switch (s.id) {
            case TV_LEN: params_int_text((int32_t)track_len(n), v); break;
            case TV_SWING:
                x = core_pat(n->c)->trk[n->track].swing;
                if (x)
                    params_int_text(x, v);
                else
                    copy_txt(v, "GLB", 8);
                break;
            case TV_ENGINE: copy_txt(v, ENG_NAMES[t->engine < ENG_COUNT ? t->engine : 0], 10); break;
            case TV_ROUTE: copy_txt(v, t->route == ROUTE_MIDI || t->engine == ENG_MIDI ? "MIDI" : "INT", 8); break;
            case TV_KSIZE: params_int_text((int32_t)project_lanes(P, n->track), v); break;
            case TV_RESET: reset_text(n, v); break;
            case TV_SPEED: copy_txt(v, SPD_NAMES[spd_place(core_pat(n->c)->trk[n->track].speed)], 8); break;
            case TV_SWTYPE: copy_txt(v, TSWT_NAMES[t->swtype <= SWT_COUNT ? t->swtype : 0], 10); break;
            case TV_LOCK: copy_txt(v, t->lock ? "ON" : "OFF", 8); break;
            default: params_int_text(t->chan + 1, v); break;
            }
            /* (dimmed: what the track as it is ignores. OUT on the MIDI engine, MIDI by definition; CHAN on a track
             * that plays inside) */
            cell(c, P->scope == SCOPE_ALL && s.id == TV_LEN ? "ALL LEN"
                    : P->scope == SCOPE_ALL && s.id == TV_RESET ? "ALL RST"
                    : P->scope == SCOPE_ALL && s.id == TV_SPEED ? "ALL SPD" : TRACK_LABEL[s.id], v,
                 !(s.id == TV_ROUTE && t->engine == ENG_MIDI) && !(s.id == TV_CHAN && !nav_track_midi(n, n->track))
                     && !(s.id == TV_SWTYPE && !track_swings(n, n->track)));   /* (TRK TYPE: its swing at 50 %) */
            break;
        }
        case NV_GLOBAL:
            switch (s.id) {
            case GV_BPM: params_int_text(P->bpm, v); break;
            case GV_SWING: params_int_text(P->swing, v); break;
            case GV_SCALE: copy_txt(v, SCALE_NAMES[P->scale < SCALE_COUNT ? P->scale : 0], 8); break;
            case GV_ROOT: copy_txt(v, ROOT_NAMES[P->root % 12u], 8); break;
            case GV_CLOCK: copy_txt(v, P->clock == CLOCK_EXT ? "EXT" : "INT", 8); break;
            case GV_CLKOUT: copy_txt(v, P->clock_out ? "ON" : "OFF", 8); break;
            case GV_QUANT: copy_txt(v, QUANT_NAMES[P->quant < QG_COUNT ? P->quant : 0], 8); break;
            case GV_QSTR:
                params_int_text(P->rec.qstr, v);
                copy_txt(v + (P->rec.qstr >= 100 ? 3 : P->rec.qstr >= 10 ? 2 : 1), "%", 2);
                break;
            case GV_COUNTIN: copy_txt(v, COUNTIN_NAMES[P->rec.count_in < CI_COUNT ? P->rec.count_in : 0], 10); break;
            case GV_CLICK: copy_txt(v, CLICK_NAMES[P->rec.click < CK_COUNT ? P->rec.click : 0], 10); break;
            case GV_RATE: copy_txt(v, LR_NAMES[P->lofi.rate < LR_COUNT ? P->lofi.rate : 0], 8); break;
            case GV_GRIT: copy_txt(v, P->lofi.grit == LG_GRIT ? "GRIT" : "CLEAN", 8); break;
            case GV_MUTETM: copy_txt(v, MUTETM_NAMES[P->perf.mute_tm < MT_COUNT ? P->perf.mute_tm : 0], 10); break;
            case GV_KEYVEL:           /* one knob: PLAYED (the keys' own touch), then every key at 1 .. 127 */
                if (P->perf.key_vel == KV_FIXED)
                    params_int_text(P->perf.key_lvl, v);
                else
                    copy_txt(v, "PLAYED", 8);
                break;
            case GV_KEYS: copy_txt(v, P->perf.keys == KK_SCALE ? "SCALE" : "PIANO", 8); break;
            case GV_CPU: copy_txt(v, n->c->cpu_mode == CORE_CPU_LOWLAT ? "LOW LAT" : "POWER", 8); break;
            case GV_PRG: copy_txt(v, PRG_NAMES[n->c->prg & 3u], 8); break;
            case GV_SCOPE: copy_txt(v, P->scope == SCOPE_ALL ? "ALL" : "TRACK", 8); break;
            case GV_BEATS: params_int_text((int32_t)pattern_beats(core_pat(n->c)), v); break;
            case GV_UNIT: params_int_text((int32_t)(16u / pattern_beat(core_pat(n->c))), v); break;
            case GV_MUTES: copy_txt(v, P->mutes == MM_PATTERN ? "PATTERN" : "PROJECT", 8); break;
            case GV_CHAIN: copy_txt(v, P->chain.on ? "ON" : "OFF", 8); break;
            case GV_SWTYPE: copy_txt(v, SWT_NAMES[P->lofi.swtype < SWT_COUNT ? P->lofi.swtype : 0], 10); break;
            case GV_CND:              /* "2/4"; the free place after the last: "NEW" (an empty conductor: "OFF") */
            case GV_CROOT:
            case GV_CTYPE:
            case GV_CLEN: {
                const pcond_t *cd = &core_pat(n->c)->cnd;
                uint32_t i = nav_cnd_cur(n), k = 0;
                if (s.id == GV_CND && i >= cd->n) {
                    copy_txt(v, cd->n ? "NEW" : "OFF", 8);
                } else if (s.id == GV_CND) {
                    params_int_text((int32_t)i + 1, v);
                    while (v[k])
                        k++;
                    v[k++] = '/';
                    params_int_text(cd->n, v + k);
                } else if (i >= cd->n) {
                    copy_txt(v, s.id == GV_CROOT ? "OFF" : "--", 8);
                } else if (s.id == GV_CROOT) {
                    copy_txt(v, ROOT_NAMES[cnd_root(cd, i) % 12u], 8);
                } else if (s.id == GV_CTYPE) {
                    copy_txt(v, CHORD_NAMES[cnd_type(cd, i) < CHD_COUNT ? cnd_type(cd, i) : CHD_TRIAD], 10);
                } else {
                    params_int_text((int32_t)cnd_len(cd, i), v);
                }
                break;
            }
            case GV_CHLEN: params_int_text(P->chain.n, v); break;
            case GV_CHSTEP:           /* (an empty chain has no entry: "--") */
            case GV_CHPAT:
                if (!P->chain.n)
                    copy_txt(v, "--", 8);
                else if (s.id == GV_CHSTEP)
                    params_int_text(nav_chain_cur(n) + 1, v);
                else
                    project_pattern_name(P->chain.pat[nav_chain_cur(n)], v);
                break;
            case GV_CLKOFS: {         /* "+12ms", "-5ms", "0ms" */
                int32_t o = n->c->clk_ofs;
                uint32_t k = 0;
                if (o > 0)
                    v[k++] = '+';
                params_int_text(o, v + k);
                while (v[k])
                    k++;
                copy_txt(v + k, "ms", 3);
                break;
            }
            case GV_BEND:             /* a MIDI track's pitch bend range, semitones (its receiver's) */
                params_int_text(P->bend, v);
                copy_txt(v + (P->bend >= 10u ? 2 : 1), " ST", 4);
                break;
            default: params_int_text(P->rec.click_lvl, v); break;
            }
            /* (dimmed: what the settings beside it switch off. The click's LEVEL with CLICK OFF, STRENGTH with QUANT
             * OFF, an empty chain's ENTRY and PATTERN, BEND RNG on a track that plays inside) */
            cell(c, GLOBAL_LABEL[s.id], v,
                 !(s.id == GV_CLICKLVL && P->rec.click == CK_OFF) && !(s.id == GV_QSTR && !QG_STEPS(P->quant))
                     && !((s.id == GV_CHSTEP || s.id == GV_CHPAT) && !P->chain.n)
                     && !(s.id == GV_BEND && !nav_track_midi(n, n->track))
                     && !(s.id == GV_SWTYPE && !glb_type_heard(n))
                     && !((s.id == GV_CTYPE || s.id == GV_CLEN) && nav_cnd_cur(n) >= core_pat(n->c)->cnd.n));
            if (s.id == GV_QSTR || s.id == GV_CLICKLVL)   /* (the knob's LED bar) */
                c->unit = (int16_t)((s.id == GV_QSTR ? P->rec.qstr : P->rec.click_lvl) * 256 / 100);
            if (s.id == GV_KEYVEL && P->perf.key_vel == KV_FIXED)
                c->unit = (int16_t)(P->perf.key_lvl * 256 / 127);
            break;
        case NV_LIVE: {
            static const char *const LIVE_LABEL[] = {"CHORD", "VOICING", "INVERT", "ARP", "MODE", "RATE", "OCTAVES",
                                                     "GATE", "NOTES"};
            const project_live_t *L = &P->live[n->track];
            switch (s.id) {
            case LV_CHORD: copy_txt(v, CHORD_NAMES[L->chord < CHD_COUNT ? L->chord : 0], 10); break;
            case LV_NOTES: params_int_text((int32_t)live_notes(L), v); break;
            case LV_VOICING: copy_txt(v, VOICING_NAMES[live_voicing(L) < CV_COUNT ? live_voicing(L) : 0], 10); break;
            case LV_INVERT:
                if (L->invert > 0)
                    v[0] = '+', params_int_text(L->invert, v + 1);
                else
                    params_int_text(L->invert, v);
                break;
            case LV_ARP: copy_txt(v, LARP_NAMES[L->arp < LA_COUNT ? L->arp : 0], 10); break;
            case LV_MODE: copy_txt(v, LMODE_NAMES[L->mode >= ARP_UP && L->mode < ARP_MODES ? L->mode - 1u : 0], 10); break;
            case LV_RATE: copy_txt(v, LRATE_NAMES[L->rate < AR_COUNT ? L->rate : AR_16], 10); break;
            case LV_OCT: params_int_text(L->oct, v); break;
            default:
                params_int_text(L->gate, v);
                copy_txt(v + (L->gate >= 100u ? 3 : L->gate >= 10u ? 2 : 1), "%", 2);
                break;
            }
            /* (dimmed: what the knob beside it switches off. NOTES, VOICING and INVERT with CHORD OFF; MODE, RATE,
             * OCTAVES and GATE with ARP OFF) */
            cell(c, LIVE_LABEL[s.id], v,
                 s.id == LV_CHORD || s.id == LV_ARP
                     || (s.id == LV_NOTES || s.id == LV_VOICING || s.id == LV_INVERT ? L->chord != CHD_OFF
                                                                                    : L->arp != LA_OFF));
            if (s.id == LV_NOTES)
                c->unit = (int16_t)((live_notes(L) - 1u) * 256u / (LIVE_NOTES_MAX - 1u));
            if (s.id == LV_OCT)
                c->unit = (int16_t)((L->oct - 1) * 256 / (LIVE_OCT_MAX - 1u));
            else if (s.id == LV_GATE)
                c->unit = (int16_t)(L->gate * 256 / 100);
            else if (s.id == LV_INVERT)
                c->unit = (int16_t)((L->invert + LIVE_INV_MAX) * 256 / (2 * LIVE_INV_MAX));
            break;
        }
        case NV_MIX: {                /* the row's value of the knob's track, named over it ("5 BAS"); the selected
                                       * track's shows a held step's lock. A track out over MIDI has no strip (a
                                       * lock of its is a CC before the note: with a step held it shows) */
            uint32_t t = nav_mix_track(n, k), id = MIX_PID[n->bank[PAGE_MIX] % NAV_MIX_ROWS], i = 0, j;
            param_sel_t sel = project_sel(P, t, n->sound[t]);
            const param_def_t *d = params_def(&sel, id);
            const char *e = ENG_SHORT[P->trk[t].engine < ENG_COUNT ? P->trk[t].engine : 0];
            char lb[10];
            int li = -1, mine = nst && t == n->track;
            params_int_text((int32_t)t + 1, lb);
            while (lb[i])
                i++;
            lb[i++] = ' ';
            for (j = 0; e[j] && i < 9u; j++)
                lb[i++] = e[j];
            lb[i] = 0;
            if (!d || (nav_track_midi(n, t) && !mine)) {
                cell(c, lb, "MIDI", 0);
                break;
            }
            x = project_base(P, t, n->sound[t], id);
            if (mine) {
                li = pattern_lock_find(core_pat(n->c), nav_lane(n), steps[0], id);
                x = li >= 0 ? lock_value(core_pat(n->c)->lock[li])
                            : core_lock_base(n->c, n->track, nav_lane(n), steps[0], id);
            } else if (rec_turn(n, t, id)) {   /* (REC lit, playing, this knob turning: its value, as a lock) */
                x = n->rl_val;
                li = 0;
            }
            params_format(d, x, v);
            cell(c, lb, v, 1);
            c->locked = li >= 0;
            c->unit = unit_of(d, x);
            break;
        }
        case NV_HOME:
            switch (s.id) {
            case HV_BPM: params_int_text(P->bpm, v); break;
            case HV_SWING: params_int_text(P->swing, v); break;
            case HV_LEN: params_int_text((int32_t)track_len(n), v); break;
            default: reset_text(n, v); break;
            }
            /* (SCOPE ALL: LEN and RESET set every track: the labels say so) */
            cell(c, P->scope == SCOPE_ALL && s.id == HV_LEN ? "ALL LEN"
                    : P->scope == SCOPE_ALL && s.id == HV_RESET ? "ALL RST" : HOME_LABEL[s.id], v, 1);
            break;
        default:                      /* (a place with no value, GLO's DEVICE bank's three: blank, never a knob
                                       * with "--" on it; 0.3.11) */
            cell(c, "", "", 0);
            break;
        }
    }
}

/* ------------------------------------------------------------------ edits --- */
static void mark(nav_t *n)            /* the first edit after a press: what UNDO goes back to */
{
    n->c->gen_pend = 0;               /* (an edit by hand over a GEN preview: the preview stays, committed) */
    if (n->rec && n->c->seq.tp.playing) {   /* a take (0.3.13): one snapshot, before its first note or lock, so one
                                             * UNDO removes all of it (each key re-armed it: only the last note went) */
        if (!n->take)
            core_undo_mark(n->c);
        n->take = 1;
        n->undo_armed = 0;
        return;
    }
    if (n->undo_armed) {
        core_undo_mark(n->c);
        n->undo_armed = 0;
    }
}


static void turn_step(nav_t *n, uint32_t id, int32_t det)
{
    pattern_t *p = core_pat(n->c);
    uint32_t lane = nav_lane(n), i, cnt;
    uint8_t steps[16];
    cnt = target_steps(n, steps);
    if (!cnt) {
        steps[0] = n->sel_step;
        cnt = 1;
    }
    mark(n);
    n->held_used = 1;
    for (i = 0; i < cnt; i++) {
        step_t *st = pattern_step(p, lane, steps[i]);
        switch (id) {
        case SV_VEL: st->vel = (uint8_t)clampi(st->vel + det, 1, 127); break;
        case SV_LEN: st->len = (uint8_t)clampi(st->len + det, 1, (int32_t)STEP_LEN_MAX); break;
        case SV_MICRO: st->micro = (int8_t)clampi(st->micro + det, -STEP_MICRO_MAX, STEP_MICRO_MAX); break;
        case SV_PROB: st->prob = (uint8_t)clampi(st->prob + det, 0, 100); break;
        case SV_COND: st->cond = (uint8_t)clampi(st->cond + det, 0, (int32_t)COND_COUNT - 1); break;
        case SV_RATCH: step_set_ratchet(st, (uint32_t)clampi((int32_t)step_ratchet(st) + det, 1, 8)); break;
        case SV_RAMP:             /* (x1: no hits to ramp over, the knob is dimmed and turns nothing) */
            if (step_ratchet(st) > 1u)
                st->ramp = (int8_t)clampi(st->ramp + det * 5, -100, 100);
            break;
        case SV_ACCENT: st->flags = (uint8_t)(det > 0 ? st->flags | SF_ACCENT : st->flags & ~SF_ACCENT); break;
        case SV_SLIDE: st->flags = (uint8_t)(det > 0 ? st->flags | SF_SLIDE : st->flags & ~SF_SLIDE); break;
        default: break;
        }
    }
}

/* a GEN knob (EDIT's GEN banks): its value, then its tool written into the selected lane at once (core_gen: heard
 * while playing; MAP and BREAK: their parts' lanes). Every GEN 1 knob, TYPE too, writes the TYPE's fill with its
 * values; GEN 3's first three write HATS on a KIT. SHIFT and MUTATE act once a detent, REVERSE and INVERT once
 * an odd turn. ROTATE 0..LEN-1, not wrapping: a knob's way */
__attribute__((noinline)) static void turn_gen(nav_t *n, uint32_t slot, int32_t det)
{
    static const uint8_t HI[GK_COUNT] = {GT_COUNT - 1u, 0, 0, GEN_EVERY_PLACES - 1u, 0, 100, 0, 99, 0, 0, 0, 0, 100, 100,
                                         100, 100, 100, GS_COUNT - 1u, 100, 100, GN_COUNT - 1u, 99, 4,
                                         GEN_ACC_PLACES - 1u, 16, 50, 99, 127, 127, 127};
    core_t *c = n->c;
    uint32_t key = gen_key(n), len = track_len(n), id, op, mag = (uint32_t)(det < 0 ? -det : det), times = 1;
    uint8_t *v;
    int move;
    if (GN.visit != key) {            /* multiple events can arrive before nav_frame sees a lane change */
        if (GN.visit && (GN.visit >> 8) == (key >> 8))   /* pattern handovers already undo in core_poll */
            (void)core_gen_back(c);
        gen_end();
    }
    id = gen_val(n, slot);
    if (id == GEN_NONE || !gen_live(id))
        return;
    move = id >= GK_SHIFT && id <= GK_MUTATE;
    if (move)
        times = id == GK_REVERSE || id == GK_INVERT ? mag & 1u : mag;
    if (!times)
        return;
    if (!gen_pend(n)) {               /* do not offer a preview we cannot take back */
        core_undo_mark(c);
        if (!c->undo_len) {
            say(n, "TOO BIG", "NO PREVIEW");
            return;
        }
        c->gen_pend = 1;
        GN.g.src_ok = 0;
    }
    v = &GN.g.k[id];
    GN.visit = (uint16_t)key;
    n->held_used = n->dirty = 1;
    if (move) {
        GN.g.dir = (int8_t)(det < 0 ? -1 : 1);
        *v = (uint8_t)(id == GK_SHIFT ? *v + (uint32_t)det : id == GK_MUTATE ? *v : *v ^ times);
        op = id;
    } else {
        int32_t lo = id == GK_LENGTH ? 2 : id == GK_SEED || id == GK_ROLL || id == GK_RANGE || id == GK_NSEED
                                           || id == GK_STRONG || id == GK_SOFT;
        *v = (uint8_t)clampi(*v + det, lo, id == GK_HITS ? (int32_t)len : HI[id] ? HI[id] : (int32_t)len - 1);
        if (id == GK_EVERY || id == GK_TYPE || id == GK_STYLE)
            pick_show(n, &GEN_DEFS[id == GK_TYPE ? 1 : id == GK_STYLE ? 2 : 0], *v, 0);
        op = id < GK_NTYPE ? GK_TYPE : id == GK_ACCENT ? GK_ACCENT : id >= GK_STRONG ? GK_STRONG : GK_ROLL;
    }
    GN.g.op = (uint8_t)op;
    key = nav_lane(n);
    while (times--) {
        GN.g.k[GK_MUTATE] = (uint8_t)(GN.g.k[GK_MUTATE] + (op == GK_MUTATE));
        if (core_gen(c, n->track, key, &GN.g) == 2)
            say(n, "UNDER 3 NOTES", "LOOP INSTEAD");
    }
}

/* a held step's new NOTE heard while stopped (silent while playing): a short note on the track, at the step's
 * velocity; the next value ends it, else nav_frame after NAV_AUD_MS. It always ends on the track it began on */
static void note_aud_off(nav_t *n)
{
    if (n->aud_note > 127u)
        return;
    /* (a KIT's: ROLL's audition, the sound its note) */
    core_live(n->c, n->aud_track, project_is_kit(n->c->prj, n->aud_track) ? n->aud_note : 0u, n->aud_note, 0);
    n->aud_note = 0xFF;
}

static void note_audition(nav_t *n, uint32_t note, uint32_t vel)
{
    note_aud_off(n);
    n->aud_track = n->track;
    n->aud_note = (uint8_t)note;
    n->aud_ms = n->ms;
    core_live(n->c, n->track, is_kit(n) ? note : 0u, note, vel ? vel : 1u);
}

/* ROLL (0.4.0): SEL + OCT+ on a KIT sound whose model is one of the FX family's: a random sound of that model, each
 * of its parameters drawn from the model's recipe (engines/kit_fx.c kit_roll); LEVEL, PAN, the sends and the MODEL
 * stay. The values it replaced are kept (br_keep: the MODEL list's room, so a list opened since drops them):
 * SEL + OCT- puts them back, and again brings the roll back. No UNDO mark: UNDO is the pattern's. Heard at once
 * while stopped (playing, the pattern plays it). The dice: the clock at the press and a count of rolls, so no two
 * are alike on the device and a scripted run repeats */
static int32_t roll_model(const nav_t *n)
{
    int32_t m = is_kit(n) ? base_of(n, KP_MODEL) : -1;
    return m >= (int32_t)DRUM_FX0 && m < (int32_t)DRUM_FX_END ? m : -1;
}

static void roll(nav_t *n, int fresh)
{
    core_t *c = n->c;
    int32_t m = roll_model(n);
    uint32_t t = n->track, s = n->sound[t], lane = nav_lane(n) + 1u, k, cnt = kit_params((uint32_t)m), f;
    int16_t v[PID_DRUM_N];
    if (!n->sel_browsed && n->page == PAGE_SOUND)
        n->bank[PAGE_SOUND] = n->sel_bank0;   /* (SEL's press stepped the bank: put back, as a browse does) */
    n->sel_browsed = 1;
    if (fresh) {
        uint32_t r = (n->ms + 1u) * 2654435761u + c->prj->seed + ++n->rolls * 40503u;
        (void)kit_roll((uint32_t)m, &r, v);
    } else if (n->roll != lane || n->br_keep[PID_DRUM_N] != m) {
        say(n, "NO ROLL", "TO TAKE BACK");
        return;
    }
    f = core_lock(c);
    for (k = 0; k < cnt; k++) {       /* (taken back: the two sets change places) */
        int16_t was = (int16_t)project_base(c->prj, t, s, pid_drum(k));
        project_set_base(c->prj, t, s, pid_drum(k), fresh ? v[k] : n->br_keep[k]);
        n->br_keep[k] = was;
    }
    core_unlock(c, f);
    n->br_keep[PID_DRUM_N] = (int16_t)m;
    n->roll = (uint8_t)lane;
    n->dirty = 1;
    if (!c->seq.tp.playing)
        note_audition(n, s, 100);
    say(n, fresh ? "ROLL" : "ROLL BACK", DRUM_NAMES[m]);
}

static int lane_trigs(const pattern_t *p, uint32_t lane)   /* the lane has a trig somewhere */
{
    uint32_t s;
    for (s = 0; s < GROOVE_MAX_STEPS; s++)
        if (pattern_step_c(p, lane, s)->flags & SF_TRIG)
            return 1;
    return 0;
}

/* REC lit while playing, a parameter's knob: motion recorded as locks. A lock is read with its step's trig and no
 * other way (seq.c fire: the track's values, mix and inserts too), so one on a step without a trig would never be
 * heard: the turn writes on the steps with a trig it passes, and never makes a trig (until 0.3.11 it did: a turned
 * knob left notes behind). One turn (detents within NAV_RECLOCK_MS) is one sweep: it goes on from the value it
 * reached, not from each step's own, and says REC LOCK and the name once */
static void turn_rec(nav_t *n, const param_def_t *d, uint32_t id, int32_t det)
{
    core_t *c = n->c;
    pattern_t *p = core_pat(c);
    uint32_t lane = nav_lane(n);
    int rs = core_rec_step(c, n->track), li, go = rec_turn(n, n->track, id);
    int32_t v;
    if (rs < 0)
        return;
    if (!go && !lane_trigs(p, lane)) {   /* (nothing a lock could ride on) */
        say(n, "NO NOTES", "NOTHING TO LOCK");
        return;
    }
    li = pattern_lock_find(p, lane, (uint32_t)rs, id);
    v = go ? n->rl_val : li >= 0 ? lock_value(p->lock[li]) : core_lock_base(c, n->track, lane, (uint32_t)rs, id);
    v = pstep(n, d, v, det);
    n->rl_pid = (uint8_t)id, n->rl_track = n->track, n->rl_val = (int16_t)v, n->rl_ms = n->ms;
    if (!go)
        say(n, "REC LOCK", d->name);
    if (pattern_step(p, lane, (uint32_t)rs)->flags & SF_TRIG) {
        mark(n);
        if (core_lock_set(c, lane, (uint32_t)rs, id, v))
            say(n, "LOCKS FULL", "");
    }
}

static void turn_param(nav_t *n, uint32_t id, int32_t det)
{
    core_t *c = n->c;
    const param_def_t *d = pdef(n, id);
    uint32_t lane = nav_lane(n), i, cnt;
    uint8_t steps[16];
    int sel = 0;                      /* EDIT's NOTE with no step held: the selected step's (no trig made for it) */
    if (!d)
        return;
    cnt = target_steps(n, steps);
    if (id == PID_NOTE && n->page == PAGE_EDIT && !cnt) {
        steps[0] = n->sel_step;
        cnt = 1;
        sel = 1;
    }
    if (n->btn >> B_SAVE & 1u) {      /* SAVE + turn: that lock goes (the held steps', else the lane's) */
        uint32_t gone = 0;
        mark(n);
        n->save_used = 1;
        n->held_used = 1;
        if (cnt)
            for (i = 0; i < cnt; i++)
                gone += core_lock_clear(c, lane, steps[i], id);
        else
            gone = core_lock_clear(c, lane, -1, id);
        if (gone)
            say(n, "LOCK CLEARED", d->name);
        return;
    }
    if (cnt || (n->rec && c->seq.tp.playing)) {
        if (d->flags & PF_NOLOCK) {
            say(n, "NO LOCK", d->name);
            return;
        }
        if (!cnt) {                   /* recording: on the step playing */
            turn_rec(n, d, id, det);
            return;
        }
        mark(n);
        n->held_used = 1;
        for (i = 0; i < cnt; i++) {
            pattern_t *p = core_pat(c);
            int li = pattern_lock_find(p, lane, steps[i], id);
            int32_t v = li >= 0 ? lock_value(p->lock[li]) : core_lock_base(c, n->track, lane, steps[i], id);
            int32_t to = pstep(n, d, v, det);
            if (core_lock_set(c, lane, steps[i], id, to))
                say(n, "LOCKS FULL", "");
            if (!sel && !(pattern_step(p, lane, steps[i])->flags & SF_TRIG))   /* (a held step's lock: its trig) */
                core_step_toggle(c, n->track, lane, steps[i], STEP_VEL_DEFAULT);
            if (!i && id == PID_NOTE && to != v) {
                if (!c->seq.tp.playing)
                    note_audition(n, (uint32_t)to, pattern_step(p, lane, steps[0])->vel);
                if (n->page == PAGE_EDIT && lane < GROOVE_TRACKS)   /* .. and the note the next tapped step gets */
                    c->prj->trk[n->track].note = (uint8_t)to;
            }
        }
        return;
    }
    if (id == PID_INS1 || id == PID_INS2) {   /* an insert's TYPE: browse, then confirm (its own defaults) */
        br_open(n, NB_TYPE, n->turn_enc, n->track, id == PID_INS2, det);
        return;
    }
    if (id == KP_MODEL) {             /* a kit sound's MODEL: browse, then confirm (0.3.11: until then each detent
                                       * swapped the drum and reset its 8 values, with no way back) */
        br_open(n, NB_MODEL, n->turn_enc, n->track, n->sound[n->track], det);
        return;
    }
    {
        int32_t v = pstep(n, d, base_of(n, id), det);
        if (id == PID_FOLLOW) {       /* (0.5.5) a detent a choice, over the track itself and the KITs (no leader) */
            int32_t x = base_of(n, id), dir = det > 0 ? 1 : -1, k;
            for (k = det > 0 ? det : -det; k > 0; k--) {
                int32_t y = x + dir;
                while (y >= 1 && y <= (int32_t)GROOVE_TRACKS
                       && (y - 1 == (int32_t)n->track || project_is_kit(c->prj, (uint32_t)(y - 1))))
                    y += dir;
                if (y < 0 || y > FOL_COND)
                    break;
                x = y;
            }
            v = x;
        }
        pick_show(n, d, v, 0);
        project_set_base(c->prj, n->track, n->sound[n->track], id, v);
    }
}

/* a MIXER knob: the row's value of its track. The steps on the keys are the selected track's, so only its knob takes
 * a held step's lock (and SAVE + turn clears only its); REC lit while playing, each knob writes on its own track's
 * step playing. A track out over MIDI has nothing to mix: only a lock of it means something (a CC before the note) */
static void turn_mix(nav_t *n, uint32_t k, int32_t det)
{
    uint32_t t = nav_mix_track(n, k), sel = n->track, i = 6;
    int save = (n->btn >> B_SAVE & 1u) != 0u, rec = n->rec && n->c->seq.tp.playing;
    if (t != sel && (n->held || save)) {
        char w[16] = "TRACK ";
        params_int_text((int32_t)sel + 1, w + 6);
        while (w[i])
            i++;
        copy_txt(w + i, " ONLY", 6);
        n->held_used = 1;             /* (the steps were held for a lock: letting them go toggles nothing) */
        say(n, "LOCK", w);
        return;
    }
    if (nav_track_midi(n, t) && !n->held && !save && !rec) {
        say(n, "MIDI TRACK", "LOCKS SEND CC");
        return;
    }
    n->track = (uint8_t)t;            /* (as that track for the turn: its definition, its lane, its step playing) */
    turn_param(n, MIX_PID[n->bank[PAGE_MIX] % NAV_MIX_ROWS], det);
    n->track = (uint8_t)sel;
}

static void turn_track(nav_t *n, uint32_t id, int32_t det)
{
    core_t *c = n->c;
    track_t *t = &c->prj->trk[n->track];
    pattern_t *p = core_pat(c);
    switch (id) {
    case TV_LEN:
    case TV_RESET: {                  /* SCOPE ALL: the selected track's new value on every track */
        uint32_t k, x = id == TV_LEN ? (uint32_t)clampi((int32_t)track_len(n) + det, 1, GROOVE_MAX_STEPS)
                                     : (uint32_t)clampi((int32_t)track_reset(n) + det, 0, (int32_t)PTRACK_RESET_MAX);
        mark(n);
        for (k = 0; k < GROOVE_TRACKS; k++)
            if (k == n->track || c->prj->scope == SCOPE_ALL) {
                if (id == TV_LEN)
                    core_set_len(c, k, x);
                else
                    core_set_reset(c, k, x);
            }
        if (n->steppage >= pages_of(n))
            n->steppage = (uint8_t)(pages_of(n) - 1u);
        break;
    }
    case TV_SPEED: {                  /* along the knob's order (1/8x .. 2x); SCOPE ALL: every track's */
        uint32_t k, at = (uint32_t)clampi((int32_t)spd_place(p->trk[n->track].speed) + det, 0, SPD_COUNT - 1);
        mark(n);
        for (k = 0; k < GROOVE_TRACKS; k++)
            if (k == n->track || c->prj->scope == SCOPE_ALL)
                core_set_speed(c, k, SPD_ORDER[at]);
        pick_show(n, &SPEED_DEF, (int32_t)at, 0);   /* (7 choices: the picklist) */
        break;
    }
    case TV_SWING: {                  /* 49 stands for GLB: the project's swing */
        int32_t x = p->trk[n->track].swing ? p->trk[n->track].swing : 49;
        x = clampi(x + det, 49, 75);
        p->trk[n->track].swing = (uint8_t)(x == 49 ? 0 : x);
        break;
    }
    case TV_SWTYPE:                   /* (0.5.3) GLB, then its own: 7 choices, the picklist (a single byte: the
                                       * render reads it as it is) */
        t->swtype = (uint8_t)clampi(t->swtype + det, 0, SWT_COUNT);
        pick_show(n, &TSWTYPE_DEF, t->swtype, 0);
        break;
    case TV_LOCK:                     /* (0.5.3) the seed is the loop playing's: core_set_lock */
        core_set_lock(c, n->track, det > 0);
        say(n, "LOCK", t->lock ? "ON" : "OFF");
        break;
    case TV_ENGINE:                   /* the grouped list: browse, then confirm */
        br_open(n, NB_ENGINE, n->turn_enc, n->track, 0, det);
        break;
    case TV_ROUTE:
        if (t->engine != ENG_MIDI)    /* (the notes sounding end on the side they began: core_set_route) */
            core_set_route(c, n->track, det > 0 ? ROUTE_MIDI : ROUTE_INT);
        fit_sound(n);                 /* (out over MIDI: ENV has no PITCH ENV) */
        break;
    case TV_KSIZE:                    /* a KIT's SIZE: 22 takes the other kit slot (another KIT there: refused) */
        if (det > 0 && core_set_kit_size(c, n->track, GROOVE_KIT_MAX))
            say(n, "KIT SLOTS FULL", "");
        else if (det < 0) {
            core_set_kit_size(c, n->track, GROOVE_KIT_SOUNDS);
            n->sound[n->track] = (uint8_t)(n->sound[n->track] % GROOVE_KIT_SOUNDS);
            c->sel_sound = n->sound[n->track];
        }
        break;
    default:
        t->chan = (uint8_t)clampi(t->chan + det, 0, 15);
        break;
    }
}

uint32_t nav_chain_cur(const nav_t *n)
{
    uint32_t len = n->c->prj->chain.n;
    return len ? (n->chain_cur < len ? n->chain_cur : len - 1u) : 0u;
}

/* the CHAIN bank's knobs: every edit is said (the toast, the screen reader), and a running chain follows it */
static void turn_chain(nav_t *n, uint32_t id, int32_t det)
{
    project_chain_t *h = &n->c->prj->chain;
    uint32_t cur = nav_chain_cur(n);
    char t[4];
    switch (id) {
    case GV_CHAIN:
        h->on = det > 0;
        say(n, "CHAIN", h->on ? "ON" : "OFF");
        break;
    case GV_CHLEN:                    /* right: the pattern on PRESETS joins the end; left: the last entry goes
                                       * (a detent an entry: a quick turn left empties it) */
        for (; det > 0; det--) {
            if (h->n >= PRJ_CHAIN) {
                say(n, "CHAIN FULL", "");
                break;
            }
            h->pat[h->n] = (uint8_t)core_picked(n->c);
            project_pattern_name(h->pat[h->n++], t);
            say(n, "CHAIN ADD", t);
        }
        for (; det < 0 && h->n; det++) {
            project_pattern_name(h->pat[--h->n], t);
            say(n, h->n ? "CHAIN REMOVE" : "CHAIN EMPTY", h->n ? t : "");
        }
        break;
    case GV_CHSTEP:
        n->chain_cur = (uint8_t)clampi((int32_t)cur + det, 0, h->n ? (int32_t)h->n - 1 : 0);
        return;
    default:
        if (!h->n)
            return;
        h->pat[cur] = (uint8_t)clampi(h->pat[cur] + det, 0, (int32_t)GROOVE_PATTERNS - 1);
        break;
    }
    core_chain_changed(n->c);
}

const char *nav_chord_name(uint32_t chord) { return CHORD_NAMES[chord < CHD_COUNT ? chord : CHD_OFF]; }

uint32_t nav_cnd_cur(const nav_t *n)
{
    uint32_t len = core_pat(n->c)->cnd.n, i = n->cnd_cur;
    i = i < len ? i : len;
    return i < CND_MAX ? i : CND_MAX - 1u;
}

/* the COND bank's knobs (0.5.5): every edit one undo step, and said */
static void turn_cnd(nav_t *n, uint32_t id, int32_t det)
{
    const pcond_t *d = &core_pat(n->c)->cnd;
    uint32_t i = nav_cnd_cur(n), r, ty, len;
    char t[12];
    if (id == GV_CND) {               /* 1 .. the chords, then the free place (none when 16 are there) */
        n->cnd_cur = (uint8_t)clampi((int32_t)i + det, 0, d->n < CND_MAX ? (int32_t)d->n : (int32_t)CND_MAX - 1);
        return;
    }
    if (i >= d->n) {                  /* the free place: ROOT up from OFF adds a chord; the others have nothing */
        if (id != GV_CROOT || det <= 0)
            return;
        r = i ? cnd_root(d, i - 1u) : n->c->prj->root % 12u;
        ty = i ? cnd_type(d, i - 1u) : CHD_TRIAD;
        mark(n);
        if (!core_cnd_set(n->c, i, r, ty, CND_LEN_DEFAULT)) {
            copy_txt(t, ROOT_NAMES[r], 4);
            say(n, "COND ADD", t);
        }
        return;
    }
    r = cnd_root(d, i), ty = cnd_type(d, i), len = cnd_len(d, i);
    switch (id) {
    case GV_CROOT:                    /* C .. B; down from C: OFF, the chord goes */
        if ((int32_t)r + det < 0) {
            mark(n);
            core_cnd_del(n->c, i);
            say(n, "COND", "REMOVED");
            return;
        }
        r = (uint32_t)clampi((int32_t)r + det, 0, 11);
        break;
    case GV_CTYPE:                    /* (the list's order, OFF left out) */
        ty = nav_chord_at((uint32_t)clampi((int32_t)nav_chord_order(ty) + det, 1, CHD_COUNT - 1));
        pick_show(n, &CHORD_DEF, (int32_t)ty, NAV_PICK_CHORD);
        break;
    default:
        len = (uint32_t)clampi((int32_t)len + det * 4, 4, CND_LEN_MAX);
        break;
    }
    if (r == cnd_root(d, i) && ty == cnd_type(d, i) && len == cnd_len(d, i))
        return;
    mark(n);
    core_cnd_set(n->c, i, r, ty, len);
}

static void turn_global(nav_t *n, uint32_t id, int32_t det)
{
    project_t *P = n->c->prj;
    if (id >= GV_CND) {
        turn_cnd(n, id, det);
        return;
    }
    if (id == GV_SWTYPE) {            /* (0.5.3) the project's SWING TYPE: 6 choices, the picklist */
        P->lofi.swtype = (uint8_t)clampi(P->lofi.swtype + det, 0, SWT_COUNT - 1);
        pick_show(n, &SWTYPE_DEF, P->lofi.swtype, 0);
        return;
    }
    if (id >= GV_CHAIN) {
        turn_chain(n, id, det);
        return;
    }
    switch (id) {
    case GV_BPM: core_set_bpm(n->c, P->bpm + det); break;
    case GV_SWING: P->swing = (uint8_t)clampi(P->swing + det, 50, 75); break;
    case GV_SCALE: P->scale = (uint8_t)clampi(P->scale + det, 0, SCALE_COUNT - 1); break;
    case GV_ROOT: P->root = (uint8_t)((P->root + 12u + (uint32_t)(det % 12)) % 12u); break;
    case GV_CLOCK: P->clock = det > 0 ? CLOCK_EXT : CLOCK_INT; break;
    case GV_CLKOUT: P->clock_out = det > 0; break;
    case GV_QUANT:
        P->quant = (uint8_t)clampi(P->quant + det, 0, QG_COUNT - 1);
        pick_show(n, &QUANT_DEF, P->quant, 0);   /* (4 choices: the picklist) */
        break;
    case GV_QSTR: P->rec.qstr = (uint8_t)clampi(P->rec.qstr + det, 0, 100); break;
    case GV_COUNTIN: P->rec.count_in = (uint8_t)clampi(P->rec.count_in + det, 0, CI_COUNT - 1); break;
    case GV_CLICK: P->rec.click = (uint8_t)clampi(P->rec.click + det, 0, CK_COUNT - 1); break;
    case GV_RATE: P->lofi.rate = (uint8_t)clampi(P->lofi.rate + det, 0, LR_COUNT - 1); break;   /* (next notes) */
    case GV_GRIT: P->lofi.grit = det > 0 ? LG_GRIT : LG_CLEAN; break;
    case GV_MUTETM: P->perf.mute_tm = (uint8_t)clampi(P->perf.mute_tm + det, 0, MT_COUNT - 1); break;
    case GV_KEYVEL: {                 /* PLAYED, then 1 .. 127: the two stored fields under one knob (PLAYED keeps
                                       * the level it left) */
        int32_t x = clampi((P->perf.key_vel == KV_FIXED ? P->perf.key_lvl : 0) + det, 0, 127);
        P->perf.key_vel = x ? KV_FIXED : KV_ON;
        if (x)
            P->perf.key_lvl = (uint8_t)x;
        break;
    }
    case GV_KEYS: P->perf.keys = det > 0 ? KK_SCALE : KK_PIANO; break;
    case GV_SCOPE: P->scope = det > 0 ? SCOPE_ALL : SCOPE_TRACK; break;
    case GV_MUTES: core_set_mutes(n->c, det > 0 ? MM_PATTERN : MM_PROJECT); break;
    case GV_BEATS:
    case GV_UNIT: {                   /* the pattern's time signature: the lengths of whole bars follow it (an
                                       * undo snapshot first: UNDO brings them back) */
        const pattern_t *p = core_pat(n->c);
        uint32_t beats = pattern_beats(p), unit = p->unit < SIG_UNITS ? p->unit : SIG_4;
        if (id == GV_BEATS)
            beats = (uint32_t)clampi((int32_t)beats + det, 1, SIG_BEATS_MAX);
        else
            unit = (uint32_t)clampi((int32_t)unit + det, 0, SIG_UNITS - 1);
        if (beats == pattern_beats(p) && unit == p->unit)
            break;
        mark(n);
        core_set_sig(n->c, beats, unit);
        if (n->steppage >= pages_of(n))
            n->steppage = (uint8_t)(pages_of(n) - 1u);
        break;
    }
    case GV_CPU:                      /* (the render takes it at its next block; the app saves it once stopped) */
        n->c->cpu_mode = (uint8_t)(det > 0 ? CORE_CPU_LOWLAT : CORE_CPU_POWER);
        break;
    case GV_CLKOFS:                   /* (likewise: the render's next block, the app's save once stopped) */
        n->c->clk_ofs = (int8_t)clampi(n->c->clk_ofs + det, -CORE_CLK_OFS_MAX, CORE_CLK_OFS_MAX);
        break;
    case GV_PRG:                      /* (likewise) */
        n->c->prg = (uint8_t)clampi(n->c->prg + det, 0, 3);
        break;
    case GV_BEND: P->bend = (uint8_t)clampi(P->bend + det, PROJECT_BEND_MIN, PROJECT_BEND_MAX); break;
    default: P->rec.click_lvl = (uint8_t)clampi(P->rec.click_lvl + det, 0, 100); break;
    }
}

static void turn_live(nav_t *n, uint32_t id, int32_t det)   /* the track's live chord and arp */
{
    project_live_t *L = &n->c->prj->live[n->track];
    switch (id) {                     /* (single bytes the render reads as they are) */
    case LV_CHORD:                    /* (the list's order, not the ids') */
        L->chord = (uint8_t)nav_chord_at((uint32_t)clampi((int32_t)nav_chord_order(L->chord) + det, 0, CHD_COUNT - 1));
        pick_show(n, &CHORD_DEF, L->chord, NAV_PICK_CHORD);
        break;
    case LV_NOTES: live_set_notes(L, (uint32_t)clampi((int32_t)live_notes(L) + det, 1, LIVE_NOTES_MAX)); break;
    case LV_VOICING: live_set_voicing(L, (uint32_t)clampi((int32_t)live_voicing(L) + det, 0, CV_COUNT - 1)); break;
    case LV_INVERT: L->invert = (int8_t)clampi(L->invert + det, -LIVE_INV_MAX, LIVE_INV_MAX); break;
    case LV_ARP: L->arp = (uint8_t)clampi(L->arp + det, 0, LA_COUNT - 1); break;
    case LV_MODE:
        L->mode = (uint8_t)clampi(L->mode + det, ARP_UP, ARP_MODES - 1);
        pick_show(n, &LMODE_DEF, L->mode, 0);
        break;
    case LV_RATE:
        L->rate = (uint8_t)clampi(L->rate + det, 0, AR_COUNT - 1);
        pick_show(n, &LRATE_DEF, L->rate, 0);
        break;
    case LV_OCT: L->oct = (uint8_t)clampi(L->oct + det, 1, LIVE_OCT_MAX); break;
    default: L->gate = (uint8_t)clampi(L->gate + det * 5, LIVE_GATE_MIN, 100); break;
    }
}

/* the pattern `to` picked (PRESETS, a program change in): at once while stopped, at the end of the one playing */
static void pick_to(nav_t *n, int32_t to)
{
    core_t *c = n->c;
    char t[4];
    int r;
    if (to == (int32_t)core_picked(c))
        return;
    r = core_pick_pattern(c, (uint32_t)to);
    project_pattern_name((uint32_t)to, t);
    if (r < 0) {
        say(n, "MEMORY FULL", "");
    } else if (core_pattern_empty(c, (uint32_t)to)) {   /* (0.3.13: it holds nothing: said, "PATTERN A2" / "EMPTY") */
        char w[16];
        copy_txt(w, r ? "NEXT " : "PATTERN ", sizeof w);
        copy_txt(w + (r ? 5 : 8), t, 4);
        say(n, w, "EMPTY");
    } else {
        say(n, r ? "NEXT PATTERN" : "PATTERN", t);
    }
    n->held = 0;
}

static void pick_pattern(nav_t *n, int32_t det)
{
    pick_to(n, clampi((int32_t)core_picked(n->c) + det, 0, (int32_t)GROOVE_PATTERNS - 1));
}

void nav_time(nav_t *n, uint32_t ms) { n->ms = ms; }
int nav_pin_layer(const nav_t *n) { return n->fx_held || n->fx_latched; }

/* ---- the step-FX lane editor (docs/DESIGN.md § Punch-in and step FX): FX layer + SEQ ---- */
uint32_t nav_sfx_len(const nav_t *n)
{
    return pattern_sfx_len(pattern_master_len(core_pat(n->c)));   /* (the lane: 64 steps at most) */
}
static uint32_t sfx_pages(const nav_t *n) { return (nav_sfx_len(n) + GROOVE_PAGE_STEPS - 1u) / GROOVE_PAGE_STEPS; }
static uint32_t sfx_id(const nav_t *n) { return n->pin_sel < FXP_COUNT ? n->pin_sel : 0u; }

/* a step key (a lane's, the lane editor's) and how long it is held (0.3.13, NAV_STEP_TAP_MS): its press stamps the
 * clock; its release is a tap only within the time, counted from the newest step press, and never for a key
 * nav_frame saw held past it (held_long) */
static void step_down(nav_t *n, int w)
{
    n->step_ms = (uint16_t)n->ms;
    n->held_long &= (uint16_t)~(1u << w);
}
static int step_tap(nav_t *n, int w)
{
    int tap = !(n->held_long >> w & 1u) && (uint16_t)((uint16_t)n->ms - n->step_ms) <= NAV_STEP_TAP_MS;
    n->held_long &= (uint16_t)~(1u << w);
    return tap;
}

static void sfx_close(nav_t *n)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)         /* (a step still held: its release does nothing) */
        if (n->sfx_held >> i & 1u)
            n->keys &= ~(1u << WHITE[i]);
    n->sfx_edit = 0;
    n->sfx_held = 0;
    n->sfx_used = 0;
}

/* a tap: the punch-in placed for a step with the project's values (another one there replaced), or, where it
 * plays already (its own step or a span over it), taken out */
static void sfx_tap(nav_t *n, uint32_t step)
{
    uint32_t id = sfx_id(n);
    int at = core_sfx_find(n->c, id, step);
    mark(n);
    n->dirty = 1;
    if (at >= 0)
        core_sfx_del(n->c, (uint32_t)at);
    else
        core_sfx_put(n->c, step, id, SFX_LEN_UNIT, 0);
}

/* a held step and another: one entry over both and the steps between (its values kept if it starts on one) */
static void sfx_span(nav_t *n, uint32_t a, uint32_t b)
{
    uint32_t id = sfx_id(n), s0 = a < b ? a : b, s1 = a < b ? b : a;
    const sfx_t *e = &core_pat(n->c)->sfx[s0];
    uint8_t v[FXP_NPAR];
    uint32_t k;
    for (k = 0; k < FXP_NPAR; k++)
        v[k] = e->id == id + 1u ? e->v[k] : n->c->prj->pin[id][k];
    mark(n);
    n->dirty = 1;
    core_sfx_put(n->c, s0, id, (s1 - s0 + 1u) * SFX_LEN_UNIT, v);
}

/* held steps + K1-K4: the value of each one's entry (a step without one gets one first) */
static void sfx_turn(nav_t *n, uint32_t k, int32_t det)   /* (k: the value's slot, as stored) */
{
    uint32_t id = sfx_id(n), i;
    uint64_t done = 0;                /* (a span held on two of its steps: turned once) */
    const param_def_t *d = &FXP_PARAMS[id][k];
    int32_t v = 0;
    if (!fxp_has(id, k))
        return;
    mark(n);
    n->dirty = 1;
    n->sfx_used = 1;
    for (i = 0; i < 16u; i++) {
        uint32_t step = n->sfx_page * GROOVE_PAGE_STEPS + i;
        int at;
        if (!(n->sfx_held >> i & 1u))
            continue;
        at = core_sfx_find(n->c, id, step);
        if (at < 0) {
            core_sfx_put(n->c, step, id, SFX_LEN_UNIT, 0);
            at = (int)step;
        }
        if (done >> at & 1u)
            continue;
        done |= (uint64_t)1u << at;
        v = params_step(d, d->min + (int32_t)core_pat(n->c)->sfx[at].v[k], det);
        core_sfx_value(n->c, (uint32_t)at, k, v);
    }
    pick_show(n, d, v, 0);
}

static void sfx_key(nav_t *n, int w, int down)
{
    uint32_t step = n->sfx_page * GROOVE_PAGE_STEPS + (uint32_t)w, bit = 1u << w;
    if (down) {
        if (step >= nav_sfx_len(n))
            return;
        if (n->sfx_held) {            /* a step held already: a span from it to this one */
            sfx_span(n, n->sfx_first, step);
            n->sfx_used = 1;
        } else {
            n->sfx_first = (uint8_t)step;
            n->sfx_used = 0;
        }
        n->sfx_held |= (uint16_t)bit;
        step_down(n, w);
        return;
    }
    n->sfx_held &= (uint16_t)~bit;
    if (step_tap(n, w) && !n->sfx_used)   /* (a quick tap only, as a lane's step: a long hold changes nothing) */
        sfx_tap(n, step);
    if (!n->sfx_held)
        n->sfx_used = 0;
}

/* K1-K4 in the punch-in layer: the values of the punch-in held or touched last (the project's, live) */
static void turn_pin(nav_t *n, uint32_t k, int32_t det)
{
    uint32_t id = n->pin_sel < FXP_COUNT ? n->pin_sel : 0u;
    const param_def_t *d;
    int32_t v;
    k = pin_slot(id, k);              /* (the knob's value: the punch-in's k-th that exists) */
    if (k >= FXP_NPAR)                /* (past its values: a turn does nothing) */
        return;
    if (n->sfx_edit && n->sfx_held) { /* the lane editor's held steps: their entries' values */
        n->fx_used = 1;
        sfx_turn(n, k, det);
        return;
    }
    d = &FXP_PARAMS[id][k];
    v = params_step(d, core_pin_raw(n->c, id, k), det);
    core_pin_value(n->c, id, k, v);
    n->fx_used = 1;
    n->dirty = 1;
    pick_show(n, d, v, 0);
}

/* The dependent control is still editable. Point out its source while adjusting the base sound. */
static void sound_hint(nav_t *n, uint32_t id)
{
    uint32_t e = track_engine(n);
    const int16_t *v = n->c->prj->trk[n->track].p + PID_ENGINE;
    if (n->page != PAGE_SOUND || n->held || (n->btn >> B_SAVE & 1u))
        return;
    id -= PID_ENGINE;
    if (e == ENG_SUB && id == SUB_DTIME && !v[SUB_DROP])
        say(n, "D TIME", "RAISE DROP");
    if (e == ENG_SUB && id == SUB_CTONE && !v[SUB_CLICK])
        say(n, "CLICK TONE", "RAISE CLICK");
    if (e == ENG_ORGAN && (id == ORGAN_PDEC || id == ORGAN_PLVL) && !v[ORGAN_PERC])
        say(n, "PERC OFF", "TURN ON PERC");
    if (e == ENG_MALLETS && id == MAL_TRATE && !v[MAL_TREM])
        say(n, "T RATE", "RAISE TREM");
    if (e == ENG_FLUTE && (id == FL_VRATE || id == FL_VDELAY) && !v[FL_VIB])
        say(n, "VIB OFF", "RAISE VIB");
}

void nav_turn(nav_t *n, uint32_t enc, int32_t det)
{
    nav_slot_t s;
    if (!det)
        return;
    if (nav_home(n))
        n->home_tap = 0;              /* (HOME was held for this turn: its release is no tap) */
    else
        n->home_ms = n->ms;           /* (a knob: SEL's or SAVE's hints wait again) */
    n->dup_pat = 0;
    n->reset_ask = 0;                 /* (a knob takes RESET ALL's question back) */
    if (n->btn >> B_SAVE & 1u)
        n->save_used = 1;             /* SAVE held for a turn, whatever it turned: its release is no save (0.3.11: a
                                       * step value, an ARP or GLO knob changed and then the project was saved) */
    if (n->mode) {
        mode_turn(n, enc, det);
        return;
    }
    if (n->br) {                      /* a browse: its knob moves the cursor; another knob cancels it, then turns */
        if (enc == n->br_enc) {
            br_turn(n, det);
            return;
        }
        br_close(n);
    }
    n->turn_enc = (uint8_t)enc;
    if (enc == EN_PRESET && (n->btn >> B_SEL & 1u)) {
        browse(n, det);
        return;
    }
    if (nav_pin_layer(n) && enc >= EN_K1 && enc <= EN_K4) {
        turn_pin(n, enc - EN_K1, det);
        return;
    }
    if (enc == EN_ALGO && nav_pin_layer(n)) {   /* FX + ALGORITHM: the punch-ins' target */
        project_t *P = n->c->prj;
        char t[10];
        /* MASTER, then the tracks: from MASTER the first click right is the selected track (the one in hand), on
         * from there by one; left walks down to TRACK 1, then MASTER */
        if (det > 0 && !P->fx.pin_target)
            P->fx.pin_target = (uint8_t)clampi((int32_t)n->track + det, 1, GROOVE_TRACKS);
        else
            P->fx.pin_target = (uint8_t)clampi(P->fx.pin_target + det, 0, GROOVE_TRACKS);
        n->fx_used = 1;
        n->dirty = 1;
        nav_target_text(n, t);
        say(n, "PUNCH-IN", t);
        return;
    }
    switch (enc) {
    case EN_ALGO:
        n->kit_keep = 0;              /* (another track: a kit browse there keeps that track's kit) */
        n->track = (uint8_t)clampi(n->track + det, 0, GROOVE_TRACKS - 1);
        n->c->sel_track = n->track;
        n->c->sel_sound = n->sound[n->track];
        fit_sound(n);
        n->held = 0;
        if (n->steppage >= pages_of(n))
            n->steppage = 0;
        return;
    case EN_PRESET:
        pick_pattern(n, det);
        return;
    case EN_SELECT:
        det = clampi((int32_t)nav_bank(n) + det, 0, (int32_t)nav_banks(n) - 1);
        n->bank[n->page] = bank_at(n, (uint32_t)det);
        return;
    default:
        break;
    }
    if (enc < EN_K1 || enc > EN_K4)
        return;
    s = nav_slot(n, enc - EN_K1);
    if (s.kind != NV_NONE && s.kind != NV_GEN
        && !(s.kind == NV_PARAM && (s.id == PID_INS1 || s.id == PID_INS2))
        && !(s.kind == NV_FXG && (s.id == FXG(FXG_MINS1, 0) || s.id == FXG(FXG_MINS2, 0)))
        && !(s.kind == NV_GLOBAL && (s.id == GV_CPU || s.id == GV_CLKOFS || s.id == GV_PRG || s.id == GV_CHSTEP)))
        n->dirty = 1;                 /* (a turn that moved nothing counts too: SAVE lights a little early; CPU MODE,
                                       * CLK OFS and PRG CHG are the device's, not the project's; the chain's ENTRY is
                                       * a cursor) */
    switch (s.kind) {
    case NV_PARAM: turn_param(n, s.id, det); sound_hint(n, s.id); break;
    case NV_STEP: turn_step(n, s.id, det); break;
    case NV_TRACK: turn_track(n, s.id, det); break;
    case NV_GLOBAL: turn_global(n, s.id, det); break;
    case NV_FXG: turn_fxg(n, s.id, det); break;
    case NV_LIVE: turn_live(n, s.id, det); break;
    case NV_MIX: turn_mix(n, s.id, det); break;
    case NV_GEN: turn_gen(n, s.id, det); break;
    case NV_HOME:
        if (s.id == HV_BPM)
            turn_global(n, GV_BPM, det);
        else if (s.id == HV_SWING)
            turn_global(n, GV_SWING, det);
        else
            turn_track(n, s.id == HV_LEN ? TV_LEN : TV_RESET, det);
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------- buttons --- */
void nav_buttons(nav_t *n, uint32_t held)
{
    static const uint8_t PAGE_OF[NB] = {0, PAGE_SOUND + 1, PAGE_ENV + 1, PAGE_LFO + 1, PAGE_EDIT + 1,
                                        PAGE_GLO + 1, 0, 0, PAGE_ARP + 1, 0, 0, 0, 0, 0};
    uint32_t down = held & ~n->btn, up = n->btn & ~held, b;
    core_t *c = n->c;
    n->btn = held;
    for (b = 0; b < NB; b++) {
        int closed = 0;               /* this press cancelled a browse */
        int unl = 0;                  /* .. or closed a latched layer over the page it opens */
        if ((up >> b & 1u) && (n->eat_btn >> b & 1u)) {   /* its press confirmed a browse: nothing else */
            n->eat_btn &= ~(1u << b);
            continue;
        }
        if ((down >> b & 1u) && n->br) { /* a browse: SEL or the page's button confirms, any other cancels */
            if (b == B_SEL || (b == B_FX ? n->page == PAGE_FX : PAGE_OF[b] && PAGE_OF[b] - 1u == n->page)) {
                br_confirm(n);
                n->eat_btn |= 1u << b;
                continue;
            }
            br_close(n);              /* (then the button does its own) */
            closed = 1;
        }
        if (down >> b & 1u) {
            n->undo_armed = 1;
            n->reset_ask = 0;         /* (any button takes RESET ALL's question back) */
            /* HOME: a tap of it is the MIXER, unless this press closes something (the picker, the naming, a browse),
             * the punch-in layer is open or another button is in the chord; anything used while it is down: a hold */
            /* a latch ends with a page's button (which then opens its page) and with the other layer's button: HOME
             * closes a latched punch-in layer and is then HOME as ever, FX a latched HOME layer (0.4.1). A button
             * still held keeps its own layer */
            if ((n->home_latched & 1u) && (PAGE_OF[b] || b == B_FX)) {
                home_unlatch(n);
                unl = PAGE_OF[b] != 0u;
            }
            if (n->fx_latched && !n->fx_held && (PAGE_OF[b] || b == B_HOME)) {
                n->fx_latched = 0;
                sfx_close(n);
                unl = PAGE_OF[b] != 0u;
            }
            if (b == B_HOME && (n->home_latched & 1u)) {   /* latched: this press may be the tap that closes it */
                n->home_latched |= 2u;
                n->home_ms = n->ms;
                n->home_tap = 0;
            } else if (b == B_HOME) {
                n->home_ms = n->ms;
                n->home_tap = (uint8_t)(!n->mode && !closed && !nav_pin_layer(n) && !(held & ~(1u << B_HOME)));
            } else if (nav_home(n)) {
                n->home_tap = 0;
            }
            if (b != B_SAVE)
                n->prj_ask = 0;       /* (any other button takes the picker's CLEAR question back) */
            if (n->mode && (PAGE_OF[b] || b == B_HOME))
                n->mode = NM_NONE;    /* a page or HOME leaves the picker / the naming */
            if (b == B_SEL) {
                n->sel_bank0 = n->bank[PAGE_SOUND];
                n->sel_browsed = 0;
                n->kit_keep = 0;      /* (a browse keeps the kit of this hold, never an earlier one's) */
            }
            if ((b == B_SEL || b == B_SAVE || b == B_EDIT || b == B_GLO || b == B_ARP) && !nav_home(n))
                n->home_ms = n->ms;   /* (its hints count from here: nav_hint; HOME's own time is its press) */
            if (b == B_HOME && n->held)
                n->held_used = 1;     /* (steps held into HOME's layer are its targets, COPY's and PASTE's too:
                                       * letting them go toggles nothing, whichever is let go first) */
            if (b != B_HOME)
                n->dup_pat = 0;
            if (b == B_FX) {          /* held: the punch-in layer; a tap (released unused): the FX page */
                n->fx_held = 1;
                n->fx_used = 0;
                n->fx_down_ms = n->ms;
                n->fx_was_latched = n->fx_latched;
                if (n->mode)
                    n->mode = NM_NONE;
            }
            if (PAGE_OF[b]) {
                uint32_t pg = PAGE_OF[b] - 1u;
                if (unl)              /* (the layer hid the page: its button shows it as it was left) */
                    n->page = (uint8_t)pg;
                else if (n->page == pg)   /* again: the next section's first bank (SELECT walks every bank) */
                    next_section(n);
                else
                    n->page = (uint8_t)pg;
            }
            switch (b) {
            case B_PLAY:
                if (c->prj->clock == CLOCK_EXT)
                    say(n, "EXT CLOCK", "");
                else
                    core_play(c);
                break;
            case B_REC: {             /* armed: the keys are play keys (what REC records is what the hands play:
                                       * 0.3.11); off: the mode it took them from, unless SEQ was pressed meanwhile */
                int flip = n->rec ? n->rec_flip : n->stepmode;
                n->rec ^= 1u;
                core_set_rec(c, n->rec);      /* (playing: a punch-in at once; stopped: PLAY counts in) */
                if (flip) {           /* (the keys change their meaning: what they sound ends here, as SEQ's press) */
                    uint32_t k;
                    for (k = 0; k < 27u; k++)
                        live_off(n, k);
                    n->stepmode = (uint8_t)!n->rec;
                    n->held = 0;
                }
                n->rec_flip = (uint8_t)(n->rec && flip);
                say(n, n->rec ? "REC ON" : "REC OFF", n->rec ? "PLAY KEYS" : flip ? "STEP ENTRY" : "");
                break;
            }
            case B_SEQ:
                n->seq_flip = 0;
                if (nav_home(n))      /* HOME + SEQ: the mute timing's opposite for the taps (no step mode flip) */
                    break;
                if (nav_pin_layer(n)) {   /* the punch-in layer: the lane editor for the one touched last, or back */
                    static const char *const PN[FXP_COUNT] = FXP_NAMES;
                    uint32_t was = n->sfx_edit;
                    sfx_close(n);
                    n->sfx_edit = (uint8_t)!was;
                    n->fx_used = 1;
                    if (n->sfx_page >= sfx_pages(n))
                        n->sfx_page = 0;
                    say(n, was ? "PUNCH-IN" : "STEP FX", was ? "KEYS" : PN[sfx_id(n)]);
                    break;
                }
                {                     /* the keys become steps (or notes): what they sound ends here, not at a
                                       * release that will mean something else */
                    uint32_t k;
                    for (k = 0; k < 27u; k++)
                        live_off(n, k);
                }
                n->stepmode ^= 1u;
                n->seq_flip = 1;
                n->rec_flip = 0;      /* (the player's own choice now: REC off leaves it) */
                n->held = 0;
                say(n, n->stepmode ? "STEP ENTRY" : "PLAY KEYS", "");
                break;
            case B_OCTDN:
            case B_OCTUP: {
                int32_t d = b == B_OCTUP ? 1 : -1;
                int both = (held >> B_OCTDN & 1u) && (held >> B_OCTUP & 1u);
                if ((held >> B_SEL & 1u) && !nav_home(n) && !nav_pin_layer(n) && !n->mode && roll_model(n) >= 0) {
                    roll(n, b == B_OCTUP);   /* SEL + OCT+: ROLL; SEL + OCT-: the sound before it */
                    break;
                }
                if (nav_pin_layer(n) && n->sfx_edit) {   /* the lane editor: its pages */
                    n->sfx_page = (uint8_t)clampi(n->sfx_page + d, 0, (int32_t)sfx_pages(n) - 1);
                    n->sfx_held = 0;
                    n->sfx_used = 0;
                    n->fx_used = 1;
                    break;
                }
                if (nav_pin_layer(n)) {   /* the punch-ins' page: OCT+ the second 16, OCT- back */
                    n->pin_page = b == B_OCTUP ? 1u : 0u;
                    n->fx_used = 1;
                    break;
                }
                if (nav_home(n)) {    /* HOME: SOLO < HOME > SOUNDS (A > B: a SIZE 22 kit) along OCT- / OCT+ */
                    int t = nav_sounds_track(n);
                    int big = t >= 0 && project_lanes(c->prj, (uint32_t)t) > GROOVE_KIT_SOUNDS;
                    if (n->home_page == NH_HOME) {
                        n->home_page = b == B_OCTUP ? NH_SOUNDS : NH_SOLO;
                        n->home_sec = 0;
                        if (n->home_page == NH_SOUNDS && t < 0)
                            say(n, "NO KIT", "");
                    } else if (n->home_page == NH_SOLO) {
                        if (b == B_OCTUP)
                            n->home_page = NH_HOME;
                    } else if (b == B_OCTUP) {
                        if (big && !n->home_sec)
                            n->home_sec = 1;
                    } else if (n->home_sec) {
                        n->home_sec = 0;
                    } else {
                        n->home_page = NH_HOME;
                    }
                    break;
                }
                if (is_kit(n) && kit22(n) && (both || !n->stepmode)) {
                    /* a SIZE 22 kit's sections: play mode's OCT- / OCT+ (an octave means nothing on a kit), step
                     * entry's OCT- + OCT+ together (the first one's page move undone) */
                    uint32_t s = n->sound[n->track] % GROOVE_KIT_SOUNDS, sec = nav_section(n);
                    sec = both ? sec ^ 1u : b == B_OCTUP ? 1u : 0u;
                    if (both)
                        n->steppage = n->oct_page0;
                    n->sound[n->track] = (uint8_t)(sec * GROOVE_KIT_SOUNDS + s);
                    c->sel_sound = n->sound[n->track];
                    say(n, "SECTION", sec ? "B 12-22" : "A 1-11");
                    n->held = 0;
                    break;
                }
                if (n->stepmode) {
                    n->oct_page0 = n->steppage;
                    n->steppage = (uint8_t)clampi(n->steppage + d, 0, (int32_t)pages_of(n) - 1);
                } else {              /* play keys: the octave, said (the keys look the same) */
                    char o[4] = "+0";
                    n->oct = (int8_t)clampi(n->oct + d, -3, 3);
                    o[0] = n->oct < 0 ? '-' : '+';
                    o[1] = (char)('0' + (n->oct < 0 ? -n->oct : n->oct));
                    say(n, "OCTAVE", n->oct ? o : "0");
                }
                n->held = 0;
                break;
            }
            case B_SAVE:
                n->save_used = 0;
                break;
            default:
                break;
            }
        }
        if ((up >> b & 1u) && b == B_HOME && n->home_latched) {
            /* latched: the layer stays with HOME up; a press that began latched and was no long hold closes it
             * (and opens nothing: the MIXER is the next tap's), as FX's does */
            if (n->home_latched & 2u) {
                n->home_latched = 1u;
                if (n->ms - n->home_ms <= NAV_LATCH_MS) {
                    home_unlatch(n);
                    say(n, "HOME", "CLOSED");
                }
            }
            n->home_tap = 0;
        } else if ((up >> b & 1u) && b == B_HOME) {
            n->home_page = NH_HOME;   /* (the next HOME starts on the tracks) */
            n->home_sec = 0;
            n->reset_ask = 0;         /* (.. and RESET ALL's question goes with the layer) */
            if (n->home_tap && n->ms - n->home_ms <= NAV_HOME_TAP_MS) {   /* a tap: the MIXER, or back from it */
                if (n->page != PAGE_MIX) {
                    n->mix_back = n->page;
                    n->page = PAGE_MIX;
                } else {
                    n->page = n->mix_back < PAGE_MIX ? n->mix_back : PAGE_SOUND;
                }
            }
            n->home_tap = 0;
        }
        if ((up >> b & 1u) && b == B_SEQ)
            n->seq_flip = 0;
        if ((up >> b & 1u) && b == B_SAVE && !n->save_used)
            save_tap(n);              /* a tap of SAVE (not a SAVE + turn) */
        if ((up >> b & 1u) && b == B_FX) {
            uint32_t held_ms = n->ms - n->fx_down_ms;
            n->fx_held = 0;
            if (n->fx_was_latched) {  /* latched: a tap (any press under NAV_LATCH_MS) closes it */
                n->fx_was_latched = 0;
                if (held_ms <= NAV_LATCH_MS) {
                    n->fx_latched = 0;
                    say(n, "PUNCH-IN", "CLOSED");
                }
            } else if (n->fx_latched || held_ms > NAV_LATCH_MS) {   /* held over 2 s: it stays open */
                if (!n->fx_latched)
                    say(n, "PUNCH-IN", "LATCHED");
                n->fx_latched = 1;
            } else if (!n->fx_used) {
                if (n->page == PAGE_FX)
                    next_section(n);
                else
                    n->page = PAGE_FX;
            }
            if (!nav_pin_layer(n))
                sfx_close(n);         /* (the layer closed: the keys are punch-ins again next time) */
        }
    }
}

/* ------------------------------------------------------------------- keys --- */
static void tap_tempo(nav_t *n, uint32_t ms)
{
    uint32_t i, sum = 0;
    if (n->ntap && ms - n->tap[n->ntap - 1u] > 2000u)
        n->ntap = 0;
    if (n->ntap == 4u) {
        for (i = 0; i < 3u; i++)
            n->tap[i] = n->tap[i + 1u];
        n->ntap = 3;
    }
    n->tap[n->ntap++] = ms;
    if (n->ntap >= 2u) {
        for (i = 1; i < n->ntap; i++)
            sum += n->tap[i] - n->tap[i - 1u];
        sum /= n->ntap - 1u;
        if (sum)
            core_set_bpm(n->c, (int32_t)((60000u + sum / 2u) / sum));
    }
    {
        char b[8];                    /* (what the taps made of the tempo) */
        params_int_text(n->c->prj->bpm, b);
        say(n, "TAP", n->ntap >= 2u ? b : "");
    }
}

/* a mute or solo tapped in the HOME layer: at MUTE AT, SEQ held the opposite (its press's step mode flip undone) */
static void mute_tap(nav_t *n, uint32_t word, uint32_t bit, const char *what)
{
    static const char *const WHEN[MT_COUNT] = {"", " NEXT BAR", " PATTERN"};
    core_t *c = n->c;
    int inv = (n->btn >> B_SEQ & 1u) != 0u, r;
    uint32_t solo = word == SM_SOLO || (word >= SM_KSOLO && word < SM_N), tm = c->prj->perf.mute_tm % MT_COUNT;
    char m[16];
    uint32_t i = 0, k;
    if (inv && n->seq_flip) {
        n->stepmode ^= 1u;
        n->seq_flip = 0;
    }
    n->dirty = 1;                     /* (mutes and solos are saved with the project) */
    r = core_mute_tap(c, word, bit, inv);
    for (k = 0; what[k] && i < 6u; k++)
        m[i++] = what[k];
    if (r == CORE_MT_QUEUED) {        /* when it lands: MUTE AT, or SEQ's opposite (the pattern's start) */
        const char *w = WHEN[inv ? MT_PAT : tm];
        for (k = 0; w[k] && i < 15u; k++)
            m[i++] = w[k];
    }
    m[i] = 0;
    if (r == CORE_MT_CANCEL)
        say(n, "CANCEL", m);
    else
        say(n, (c->seq.want[word] >> bit & 1u) ? (solo ? "SOLO" : "MUTE") : (solo ? "UNSOLO" : "UNMUTE"), m);
}

/* the SOUNDS page (HOME + OCT+): black 1-11 mute the kit's sounds, white 1-11 solo them */
static void sounds_key(nav_t *n, int w, int bk)
{
    const project_t *P = n->c->prj;
    int t = nav_sounds_track(n);
    uint32_t s, kit, md;
    if (t < 0) {
        if (w >= 0 || bk >= 0)
            say(n, "NO KIT", "");
        return;
    }
    if (bk < 0 && (w < 0 || w >= (int)GROOVE_KIT_SOUNDS))
        return;
    s = (uint32_t)(bk >= 0 ? bk : w) + (project_lanes(P, (uint32_t)t) > GROOVE_KIT_SOUNDS ? n->home_sec : 0u)
        * GROOVE_KIT_SOUNDS;
    kit = project_track_lane(P, (uint32_t)t, s) - GROOVE_TRACKS;   /* (the sound's place: its slot's word, bit) */
    md = (uint32_t)project_base(P, (uint32_t)t, s, KP_MODEL);
    mute_tap(n, (bk >= 0 ? SM_KMUTE : SM_KSOLO) + kit / GROOVE_KIT_SOUNDS, kit % GROOVE_KIT_SOUNDS,
             DRUM_NAMES[md < DRUM_COUNT ? md : 0]);
}

static void home_key(nav_t *n, int w, int bk, uint32_t ms)
{
    core_t *c = n->c;
    uint8_t steps[16];
    uint32_t cnt = target_steps(n, steps), was_dup = n->dup_pat;
    char t[4];
    n->dup_pat = 0;                   /* (any other key of the layer: black 3 copies afresh) */
    if (n->home_page == NH_SOUNDS) {
        sounds_key(n, w, bk);
        return;
    }
    if (bk == HK_TAP || bk == HK_PASTE || bk == HK_UNDO || bk == HK_DOUBLE || bk == HK_CLEAR || bk == HK_CLEAR_PAT)
        n->dirty = 1;
    if (w >= 0) {                     /* white 1-12: the tracks' mutes (the SOLO page: their solos) */
        if (w >= (int)GROOVE_TRACKS) {   /* white 13-16: the pattern's bank A B C D, its number kept (A5 -> C5), as
                                          * PRESETS picks one: at once stopped, queued while playing */
            pick_to(n, (int32_t)((uint32_t)(w - (int)GROOVE_TRACKS) * 16u + core_picked(c) % 16u));
            return;
        }
        two_digits(t, (uint32_t)w + 1u);
        mute_tap(n, n->home_page == NH_SOLO ? SM_SOLO : SM_MUTE, (uint32_t)w, t);
        return;
    }
    switch (bk) {
    case HK_TAP:
        tap_tempo(n, ms);
        break;
    case HK_COPY:
        if (cnt) {
            core_copy_step(c, nav_lane(n), steps[0]);
            say(n, "COPY", "STEP");
        } else {
            core_copy_page(c, n->track, nav_lane(n), n->steppage);
            say(n, "COPY", "PAGE");
        }
        break;
    case HK_COPY_PAT:
        if (was_dup == c->pat_cur + 1u && c->clip_kind == CLIP_PATTERN) {
            /* black 3 again, nothing touched since: the copy goes into the next empty pattern, which is picked as
             * PRESETS would (at once stopped, at the pattern's end while playing) */
            int to = core_dup_pattern(c);
            char a[16], b[4];
            if (to < 0) {
                say(n, to == -1 ? "NO EMPTY" : "MEMORY FULL", to == -1 ? "PATTERN" : "");
                break;
            }
            project_pattern_name(c->pat_cur, b);
            pick_to(n, to);
            if (core_picked(c) != (uint32_t)to) {   /* (the pick refused: the bank is full; the copy taken back) */
                uint32_t f = core_lock(c);
                project_bank_put(c->prj, (uint32_t)to, 0, 0);
                core_unlock(c, f);
                break;
            }
            project_pattern_name((uint32_t)to, a);
            copy_txt(a + (a[2] ? 3 : 2), " = COPY OF", 11);
            n->dirty = 1;
            say(n, a, b);             /* "A2 = COPY OF" / "A1" */
            break;
        }
        if (core_copy_pattern(c)) {
            say(n, "TOO BIG", "PATTERN");
        } else {
            n->dup_pat = (uint8_t)(c->pat_cur + 1u);
            say(n, "COPY", "PATTERN");
        }
        break;
    case HK_PASTE: {                  /* (it says what went in: a step, a page, the pattern) */
        static const char *const WHAT[4] = {"", "STEP", "PAGE", "PATTERN"};
        uint32_t kind = c->clip_kind;
        if (kind != CLIP_NONE)        /* (nothing to paste: the snapshot UNDO holds stays) */
            core_undo_mark(c);
        if (core_paste(c, n->track, nav_lane(n), cnt ? steps[0] : n->sel_step, n->steppage))
            say(n, "NOTHING", "TO PASTE");
        else
            say(n, "PASTE", WHAT[kind & 3u]);
        break;
    }
    case HK_UNDO:
        if (core_undo(c))
            say(n, "NOTHING", "TO UNDO");
        else
            say(n, "UNDO", "");
        break;
    case HK_DOUBLE:                   /* SCOPE TRACK (the default since 0.3.2): the selected track; ALL: every one */
        core_undo_mark(c);
        if (c->prj->scope == SCOPE_ALL) {   /* (what it did: every track, some, or none: all over 32) */
            uint32_t did = core_double(c, GROOVE_TRACKS);
            char tw[12];
            params_int_text((int32_t)did, tw);
            copy_txt(tw + (did > 9u ? 2 : 1), " TRACKS", 8);
            say(n, did ? "DOUBLE" : "OVER 32", did == GROOVE_TRACKS || !did ? "ALL" : tw);
        } else {
            char tw[10] = "TRACK ";
            two_digits(tw + 6, (uint32_t)n->track + 1u);
            if (tw[6] == '0')
                tw[6] = tw[7], tw[7] = 0;
            say(n, core_double(c, n->track) ? "DOUBLE" : "OVER 32", tw);
        }
        break;
    case HK_CLEAR: {
        char tw[10] = "TRACK ";
        params_int_text((int32_t)n->track + 1, tw + 6);
        core_undo_mark(c);
        core_clear_track(c, n->track);
        say(n, "CLEAR", tw);
        break;
    }
    case HK_CLEAR_PAT:
        core_undo_mark(c);
        core_clear_pattern(c);
        say(n, "CLEAR", "PATTERN");
        break;
    case HK_QUANT:                    /* the grid + strength on the track (its held steps only, if any) */
        if (!QG_STEPS(c->prj->quant)) {
            say(n, "QUANT OFF", "");
            break;
        }
        core_undo_mark(c);
        core_quantize(c, n->track, steps, cnt);
        if (cnt)
            n->held_used = 1;         /* (the held steps were the target: letting them go toggles nothing) */
        n->dirty = 1;
        say(n, "QUANTIZE", QUANT_NAMES[c->prj->quant]);
        break;
    case HK_FILL:
        c->seq.fill = (uint8_t)!c->seq.fill;
        say(n, c->seq.fill ? "FILL ON" : "FILL OFF", "");
        break;
    case HK_RESET: {                  /* RESET ALL: the sounds' part has no UNDO, so it asks once; black 11 again does
                                       * it (any other control took the question back: nav_key, nav_turn, nav_buttons) */
        uint32_t t;
        int r;
        if (c->seq.tp.playing) {      /* stopped only (every engine and insert it changes walks the bank with the
                                       * render held off: nothing for a song under way): no question, nothing changed */
            n->reset_ask = 0;
            say(n, "STOP FIRST", "TO RESET ALL");
            break;
        }
        if (!n->reset_ask) {
            n->reset_ask = 1;
            say(n, "RESET ALL?", "BLACK 11 = YES");
            break;
        }
        n->reset_ask = 0;
        br_close(n);
        r = core_reset_all(c);
        for (t = 0; t < GROOVE_TRACKS; t++) {   /* (as after a new project: no kit preset, the first sounds) */
            n->preset_idx[t] = 0xFF;
            n->preset_name[t][0] = 0;
            n->sound[t] = 0;
        }
        n->kit_keep = 0;
        n->held = 0;
        n->steppage = 0;
        n->sel_step = 0;
        n->rl_pid = 0xFF;
        c->sel_sound = 0;
        fit_sound(n);
        n->dirty = 1;
        say(n, r ? "MEMORY FULL" : "RESET ALL", r ? "RESET IN PART" : "");
        break;
    }
    default:
        break;
    }
}

static void play_note(nav_t *n, uint32_t key, uint32_t sound, uint32_t note, uint32_t vel)
{
    core_t *c = n->c;
    n->key_track[key] = n->track;
    n->key_sound[key] = (uint8_t)sound;
    n->key_note[key] = (uint8_t)note;
    n->key_rec[key] = 0xFF;
    n->key_chord[key][0] = GROOVE_NOTE_NONE;   /* (a single note: key_note) */
    n->live_keys |= 1u << key;
    core_live(c, n->track, sound, note, vel);
    if (!is_kit(n))
        c->prj->trk[n->track].note = (uint8_t)note;
    if (n->rec && c->seq.tp.playing) {
        int st;
        mark(n);
        st = core_record(c, n->track, sound, note, vel);
        if (st >= 0) {
            n->dirty = 1;
            n->sel_step = (uint8_t)st;            /* the EDIT / ARP pages show what was just played in */
            n->key_rec[key] = (uint8_t)st;
            n->key_lane[key] = (uint8_t)core_lane(c, n->track, sound);
            n->key_on[key] = c->seq.frames;
        }
    }
}

/* a melodic key in play mode (docs/DESIGN.md § Live chords and arp): the track's live chord of the note (CHORD OFF:
 * the note), sounded, or held into the track's arp (ARP on: the render plays it, and live record takes the arp's
 * notes as they sound). Recording without the arp: the chord's notes onto the step, as a chord */
static void play_live(nav_t *n, uint32_t key, uint32_t root, uint32_t vel)
{
    core_t *c = n->c;
    project_t *P = c->prj;
    uint8_t ch[LIVE_CHORD_MAX];
    uint32_t cnt = live_chord(P, n->track, (int32_t)root, ch), i;
    int arp = P->live[n->track].arp != LA_OFF;
    n->key_track[key] = n->track;
    n->key_sound[key] = 0;
    n->key_note[key] = (uint8_t)root;
    n->key_rec[key] = 0xFF;
    n->key_arp[key] = (uint8_t)arp;
    n->live_keys |= 1u << key;
    for (i = 0; i < LIVE_CHORD_MAX; i++)
        n->key_chord[key][i] = n->live_chord[i] = i < cnt ? ch[i] : (uint8_t)GROOVE_NOTE_NONE;
    P->trk[n->track].note = (uint8_t)root;
    for (i = 0; i < cnt; i++) {
        if (arp)
            core_live_arp(c, n->track, ch[i], vel);
        else                          /* (its place in the chord: the track's STRUM spreads them, seq.c) */
            core_live_chord(c, n->track, ch[i], vel, i, cnt);
    }
    if (!arp && n->rec && c->seq.tp.playing) {
        int st = -1, r;
        mark(n);
        for (i = 0; i < cnt; i++) {   /* (the first note replaces the step's, the rest build the chord) */
            r = core_record(c, n->track, 0, ch[i], vel);
            st = i ? st : r;
        }
        if (st >= 0) {
            n->dirty = 1;
            n->sel_step = (uint8_t)st;
            n->key_rec[key] = (uint8_t)st;
            n->key_lane[key] = (uint8_t)core_lane(c, n->track, 0);
            n->key_on[key] = c->seq.frames;
        }
        P->trk[n->track].note = (uint8_t)root;   /* (the key's note, not the chord's last) */
    }
}

/* a play-mode key's note ends (its release, or the keys turning into steps under it): the note, the live chord's
 * notes or the arp's, on the track and with the notes it was pressed with; a recorded step gets its length */
static void live_off(nav_t *n, uint32_t key)
{
    core_t *c = n->c;
    uint32_t i;
    if (!(n->live_keys >> key & 1u))
        return;
    n->live_keys &= ~(1u << key);
    if (n->key_chord[key][0] == GROOVE_NOTE_NONE) {
        core_live(c, n->key_track[key], n->key_sound[key], n->key_note[key], 0);
    } else {                          /* a live chord's notes, or the arp's */
        for (i = 0; i < LIVE_CHORD_MAX && n->key_chord[key][i] != GROOVE_NOTE_NONE; i++) {
            if (n->key_arp[key])
                core_live_arp(c, n->key_track[key], n->key_chord[key][i], 0);
            else
                core_live(c, n->key_track[key], 0, n->key_chord[key][i], 0);
        }
        n->key_chord[key][0] = GROOVE_NOTE_NONE;
    }
    if (n->key_rec[key] != 0xFF && n->key_lane[key] < GROOVE_TRACKS)
        core_record_len(c, n->key_lane[key], n->key_rec[key], c->seq.frames - n->key_on[key]);
    n->key_rec[key] = 0xFF;
}

void nav_key(nav_t *n, uint32_t key, int down, uint32_t vel, uint32_t ms)
{
    int w = white_of(key), bk = black_of(key);
    core_t *c = n->c;
    if (key >= 27u)
        return;
    n->ms = ms;
    if (down && !nav_home(n)) {       /* (a key: SEL's or SAVE's hints wait again; HOME's black 3 copies afresh) */
        n->home_ms = ms;
        n->dup_pat = 0;
    }
    if (w >= 0 && !down && (n->eat_keys >> w & 1u)) {   /* its press confirmed a browse: nothing else */
        n->eat_keys &= ~(1u << w);
        return;
    }
    if (w >= 0 && down && n->br) {    /* a browse: a white key confirms (the black ones still play) */
        br_confirm(n);
        n->eat_keys |= 1u << w;
        return;
    }
    if (down) {
        n->prj_ask = 0;               /* (a key takes the picker's question back) */
        if (nav_home(n))
            n->home_tap = 0;          /* (HOME was held for this key: its release is no tap) */
        if (!(nav_home(n) && n->home_page != NH_SOUNDS && bk == HK_RESET))
            n->reset_ask = 0;         /* (.. and RESET ALL's, but black 11 itself) */
        if (n->mode)                  /* the project list, the naming: the keys do nothing there (0.3.11: they still
                                       * set steps and played under the list) */
            return;
        if ((n->btn >> B_SEL & 1u) && w >= 0 && w < (int)GROOVE_TRACKS && !nav_pin_layer(n) && !nav_home(n)) {
            /* SEL + white 1-12: that track, on its SOUND page (SEL's press went there; its bank step is undone, as
             * a browse does); no trig, no note, and the key's up does nothing */
            char tw[10] = "TRACK ";
            if (!n->sel_browsed)
                n->bank[PAGE_SOUND] = n->sel_bank0;
            n->sel_browsed = 1;
            n->kit_keep = 0;
            n->track = (uint8_t)w;
            c->sel_track = n->track;
            c->sel_sound = n->sound[n->track];
            fit_sound(n);
            n->held = 0;
            if (n->steppage >= pages_of(n))
                n->steppage = 0;
            n->eat_keys |= 1u << w;
            params_int_text(w + 1, tw + 6);
            say(n, tw, ENG_NAMES[track_engine(n) < ENG_COUNT ? track_engine(n) : 0]);
            return;
        }
        n->keys |= 1u << key;
        n->key_chord[key][0] = GROOVE_NOTE_NONE;   /* (play_live fills it) */
        n->key_vel[key] = (uint8_t)(vel ? vel : 100u);
        if (c->prj->perf.key_vel == KV_FIXED)   /* KEY VEL FIXED: every key at LEVEL (MIDI in keeps its own) */
            n->key_vel[key] = c->prj->perf.key_lvl;
        n->undo_armed = 1;
        if (nav_pin_layer(n)) {       /* the punch-in layer */
            n->fx_used = 1;
            if (w >= 0 && n->sfx_edit) {   /* the lane editor: a step */
                sfx_key(n, w, 1);
            } else if (w >= 0) {
                uint32_t id = (uint32_t)w + (n->pin_page ? FXP_PAGE : 0u);
                if (n->rec && c->seq.tp.playing) {
                    mark(n);
                    n->dirty = 1;
                }
                if (n->pin_keys >> w & 1u)   /* (held already: let the old one go first) */
                    core_punch(c, n->key_pin[w], 0, n->rec);
                n->pin_keys |= (uint16_t)(1u << w);
                n->key_pin[w] = (uint8_t)id;
                n->pin_sel = (uint8_t)id;
                core_punch(c, id, 1, n->rec);
            } else if (bk == HK_CLEAR) {
                mark(n);
                core_sfx_clear(c);
                n->dirty = 1;
                say(n, "CLEAR", "STEP FX");
            }
            return;
        }
        if (nav_home(n)) {
            home_key(n, w, bk, ms);
            return;
        }
        if (n->stepmode) {
            if (w >= 0) {
                uint32_t step = n->steppage * GROOVE_PAGE_STEPS + (uint32_t)w;
                if (step >= track_len(n))
                    return;
                n->held |= (uint16_t)(1u << w);
                n->sel_step = (uint8_t)step;
                n->held_used = 0;
                step_down(n, w);
            } else if (bk >= 0 && is_kit(n)) {
                uint32_t s = sec_sound(n, (uint32_t)bk);   /* (the section's) */
                if (n->br == NB_MODEL && s != n->br_slot)
                    br_close(n);      /* (another sound picked: the MODEL list was the last one's) */
                n->sound[n->track] = (uint8_t)s;
                c->sel_sound = (uint8_t)s;
                /* an audition: heard at the key's velocity, playing or not, and never recorded (REC is for
                 * play mode); the key's up ends it, on the track it was pressed on */
                n->key_track[key] = n->track;
                n->key_sound[key] = (uint8_t)s;
                n->key_note[key] = (uint8_t)s;
                n->key_rec[key] = 0xFF;
                n->aud_keys |= 1u << key;
                core_live(c, n->track, s, s, n->key_vel[key]);
            }
            return;
        }
        /* play mode */
        if (is_kit(n)) {
            int s = bk >= 0 ? bk : w < (int)GROOVE_KIT_SOUNDS ? w : -1;
            if (s < 0)
                return;
            s = (int)sec_sound(n, (uint32_t)s);   /* (a SIZE 22 kit: the section OCT- / OCT+ chose) */
            if (n->br == NB_MODEL && (uint32_t)s != n->br_slot)
                br_close(n);
            n->sound[n->track] = (uint8_t)s;
            c->sel_sound = (uint8_t)s;
            play_note(n, key, (uint32_t)s, (uint32_t)s, n->key_vel[key]);
        } else if (c->prj->perf.keys == KK_SCALE) {   /* KEYS SCALE: the white keys play the scale in order */
            if (w < 0) {              /* (the black keys are silent: their release does nothing either) */
                n->keys &= ~(1u << key);
                return;
            }
            play_live(n, key, (uint32_t)live_scale_key(c->prj, (uint32_t)w, n->oct), n->key_vel[key]);
        } else {
            const project_t *P = c->prj;
            int32_t note = 53 + (int32_t)key + 12 * n->oct;   /* F3 = MIDI 53 */
            note = scale_snap(P->scale, P->root, note < 0 ? 0 : note > 127 ? 127 : note);
            play_live(n, key, (uint32_t)note, n->key_vel[key]);
        }
        return;
    }
    /* up */
    if (!(n->keys >> key & 1u))
        return;
    n->keys &= ~(1u << key);
    if (w >= 0 && (n->sfx_held >> w & 1u)) {   /* a lane editor's step let go */
        sfx_key(n, w, 0);
        return;
    }
    if (w >= 0 && (n->pin_keys >> w & 1u)) {   /* a punch-in let go (FX itself may be up by now) */
        n->pin_keys &= (uint16_t)~(1u << w);
        core_punch(c, n->key_pin[w], 0, n->rec);
        return;
    }
    if (n->aud_keys >> key & 1u) {    /* a step entry audition let go (HOME or SEQ may have changed since) */
        n->aud_keys &= ~(1u << key);
        core_live(c, n->key_track[key], n->key_sound[key], n->key_note[key], 0);
        return;
    }
    if (n->live_keys >> key & 1u) {   /* a play-mode note let go: it ends, whatever is held or open by now (until
                                       * 0.2.17 HOME or FX held at the release, or SEQ tapped before it, left the
                                       * note sounding for good) */
        live_off(n, key);
        return;
    }
    if (nav_pin_layer(n)) {           /* (a step held into the punch-in layer and let go there: no longer held,
                                       * nothing toggled; until 0.3.13 it stayed held for good) */
        if (w >= 0)
            n->held &= (uint16_t)~(1u << w);
        if (!n->held)
            n->held_used = 0;
        return;
    }
    if (n->stepmode && w >= 0 && (n->held >> w & 1u)) {
        uint32_t step = n->steppage * GROOVE_PAGE_STEPS + (uint32_t)w;
        n->held &= (uint16_t)~(1u << w);
        /* a tap (quick, no knob turned meanwhile): the trig on / off. A step held longer and let go: as it was */
        if (step_tap(n, w) && !n->held_used && !nav_home(n)) {
            mark(n);
            n->dirty = 1;
            core_step_toggle(c, n->track, nav_lane(n), step, 127u);   /* (full: ghosts are set with VEL) */
        }
        if (!n->held)
            n->held_used = 0;
        return;
    }
}

void nav_frame(nav_t *n)
{
    core_t *c = n->c;
    uint32_t note, vel;
    n->tick = n->ms / 16u;            /* (a blink's frames by the clock: the app polls the input between frames too) */
    if (n->pick_on && n->ms - n->pick_ms >= NAV_PICK_MS)
        n->pick_on = 0;
    if (n->br == NB_TYPE && (c->mix.audition >> 24) && !c->seq.tp.playing)
        br_close(n);
    if (n->br && n->ms - n->br_ms >= NAV_BROWSE_MS)
        br_close(n);                  /* untouched: cancelled, nothing changed */
    if (n->fx_held && !n->fx_latched && !n->fx_was_latched && n->ms - n->fx_down_ms > NAV_LATCH_MS) {
        n->fx_latched = 1;            /* (shown as soon as it latches, FX still down) */
        say(n, "PUNCH-IN", "LATCHED");
    }
    /* HOME the same (0.4.1; home_ms is its press while it is down): whatever was used meanwhile. Not under the
     * picker or the naming, nor while the punch-in layer is open (one layer at a time) */
    if ((n->btn >> B_HOME & 1u) && !n->home_latched && !n->mode && !nav_pin_layer(n)
        && n->ms - n->home_ms > NAV_LATCH_MS) {
        n->home_latched = 1u;
        n->home_tap = 0;
        say(n, "HOME", "LATCHED");
    }
    if (n->aud_note <= 127u && n->ms - n->aud_ms >= NAV_AUD_MS)
        note_aud_off(n);              /* (a NOTE audition's end) */
    if (n->steppage >= pages_of(n)) { /* the pattern or the length changed under a later page (a pick, UNDO, PASTE, a
                                       * hand-over): back onto the track's last page, nothing held */
        n->steppage = (uint8_t)(pages_of(n) - 1u);
        n->held = 0;
    }
    if (!(n->rec && c->seq.tp.playing))
        n->take = 0;                  /* (REC off or stopped: the take is over, the next one marks again) */
    if (GN.visit && (n->page != PAGE_EDIT || n->bank[PAGE_EDIT] < NAV_EDIT_GEN || GN.visit != gen_key(n)
                     || n->mode)) {
        if (core_gen_back(c))         /* (the GEN visit is over: a preview not committed goes back) */
            say(n, "NOT COMMITTED", "GEN UNDONE");
        gen_end();
    }
    if ((n->held | n->sfx_held) && (uint16_t)((uint16_t)n->ms - n->step_ms) > NAV_STEP_TAP_MS)
        n->held_long |= (uint16_t)(n->held | n->sfx_held);   /* held, not tapped (before step_ms's 16 bits wrap) */
    if (n->save_wait && !c->seq.tp.playing) {   /* SAVES AT STOP: stopped now */
        n->save_wait = 0;
        if (n->br == NB_MODEL)        /* a MIDI stop can arrive with the temporary model still sounding */
            br_close(n);
        if (core_gen_back(c))         /* never write a preview the player has not committed */
            gen_end();
        quick_save(n);
    }
    /* the capture's pre-roll while the layer is open (bit 1: the editor's punch-in pads on show, core/edit.c) */
    c->mix.pin.arm = (uint32_t)nav_pin_layer(n) | (c->mix.pin.arm & 2u);
    if (n->sfx_edit && !nav_pin_layer(n))
        sfx_close(n);                 /* (the layer closed: the keys are punch-ins again next time) */
    core_set_rec(c, n->rec);          /* (a core_reload starts the core over) */
    core_poll(c);
    if (core_take_full(c))            /* (a hand-over or the chain found no room in the bank: nothing was dropped) */
        say(n, "MEMORY FULL", "");
    if (c->set_gen != n->set_gen) {   /* 0.4.0: another pattern's sounds are the ones playing now (a hand-over, a
                                       * pick, a pattern pasted or its paste undone, RESET ALL). What was kept of
                                       * the sounds before is not this pattern's: a list open on an engine, a type
                                       * or a model closes with nothing put back, the EDITED kit and ROLL's values
                                       * go, a kit's name too; the page fits the track's kind as after a load */
        uint32_t i;
        n->set_gen = c->set_gen;
        nav_cancel_audition(n);
        n->br = NB_NONE;
        n->kit_keep = n->kit_edit = 0;
        n->roll = 0;
        for (i = 0; i < GROOVE_TRACKS; i++) {
            n->preset_idx[i] = 0xFF;
            n->preset_name[i][0] = 0;
            if (n->sound[i] >= project_lanes(c->prj, i))
                n->sound[i] = 0;
        }
        fit_sound(n);
        n->rl_pid = 0xFF;
        c->sel_sound = n->sound[n->track];
    }
    if (c->chain_pos != n->chain_was) {   /* the chain left for a pattern it does not hold: said once */
        if (c->chain_pos == CORE_CHAIN_PAUSED)
            say(n, "CHAIN PAUSED", "");
        n->chain_was = c->chain_pos;
    }
    {
        int pc = core_take_pc(c);     /* a program change in (PRG CHG IN / BOTH): as PRESETS would pick it */
        if (pc >= 0)
            pick_to(n, pc);
    }
    if (c->seq.arec_r != c->seq.arec_w) {   /* the live arp's notes heard while recording: into the steps */
        mark(n);
        if (core_record_arps(c))
            n->dirty = 1;
    }
    while (core_take_midi_note(c, &note, &vel))   /* MIDI in already sounds (the render); here it records */
        if (vel && n->rec && c->seq.tp.playing) {
            uint32_t sound = 0;
            mark(n);
            if (is_kit(n))
                sound = c->sel_sound;
            if (core_record(c, n->track, sound, note, vel) >= 0)
                n->dirty = 1;
        }
}

/* ---- the editor's (0.5.0, core/edit.h): an edit made on a computer, the panel kept as its own edits keep it ---- */
void nav_fit(nav_t *n)
{
    uint32_t i;
    for (i = 0; i < GROOVE_TRACKS; i++)
        if (n->sound[i] >= project_lanes(n->c->prj, i))
            n->sound[i] = 0;
    fit_sound(n);
    if (n->steppage >= pages_of(n))
        n->steppage = (uint8_t)(pages_of(n) - 1u);
    n->c->sel_sound = n->sound[n->track];
}

void nav_select(nav_t *n, uint32_t track, uint32_t sound)
{
    if (track >= GROOVE_TRACKS)
        return;
    if (track != n->track) {          /* (another track, as ALGORITHM: nothing held, no kit browse kept) */
        n->kit_keep = 0;
        n->held = 0;
    }
    n->track = (uint8_t)track;
    n->sound[track] = (uint8_t)(sound < project_lanes(n->c->prj, track) ? sound : 0u);
    n->c->sel_track = n->track;
    nav_fit(n);
}

int nav_set_engine(nav_t *n, uint32_t track, uint32_t engine)
{
    int r;
    if (track >= GROOVE_TRACKS || !ENG_TAKES(engine))
        return -1;
    if (engine == n->c->prj->trk[track].engine)
        return 0;
    if (n->br)
        br_close(n);                  /* (a list open on the panel: it was for the engine as it was) */
    r = core_set_engine(n->c, track, engine);
    if (r)
        return r;
    n->preset_idx[track] = 0xFF;
    n->preset_name[track][0] = 0;
    n->sound[track] = 0;
    n->dirty = 1;
    nav_fit(n);
    return 0;
}

void nav_set_model(nav_t *n, uint32_t track, uint32_t sound, uint32_t model)
{
    if (n->br)
        br_close(n);
    model_put(n, track, sound, (int32_t)model, 0);
    n->roll = 0;
    n->dirty = 1;
    nav_fit(n);
}

#ifdef GRV_EDIT_VIEW
const param_def_t *nav_def(uint32_t which)
{
    static const param_def_t *const D[] = {&QUANT_DEF, &CHORD_DEF, &LMODE_DEF, &LRATE_DEF, &SPEED_DEF, &ENGINE_DEF,
                                           &SWTYPE_DEF, &TSWTYPE_DEF};
    return which < sizeof D / sizeof D[0] ? D[which] : 0;
}
#endif

/* ------------------------------------------------------------------- LEDs --- */
/* the keys of one mute / solo word: a mute's key lit while it plays, dim muted; a solo's lit soloed, else dark;
 * a change waiting for its boundary blinks (lit, dark) */
/* a row of mute keys (mute: lit what plays, dim what is muted; while anything of the row's group is soloed, what is
 * heard: only the soloed ones lit, a soloed one muted dim, the rest dark) or of solo keys (lit: soloed); a change
 * waiting for its boundary blinks over it */
static void mute_leds(const nav_t *n, nav_leds_t *o, uint32_t word, const uint8_t *key, uint32_t cnt, int mute,
                      uint32_t solo)
{
    uint32_t v = core_mute_view(n->c, word), wt = core_mute_waiting(n->c, word), i;
    int blink = (n->tick / NAV_BLINK_FRAMES & 1u) != 0u;
    for (i = 0; i < cnt; i++) {
        if (wt >> i & 1u) {
            if (blink)
                o->keys |= 1u << key[i];
        } else if (mute && solo && !(solo >> i & 1u)) {
            continue;                 /* (not heard while another is soloed: dark) */
        } else if (mute ? !(v >> i & 1u) : (v >> i & 1u)) {
            o->keys |= 1u << key[i];
        } else if (mute) {
            o->dim_keys |= 1u << key[i];
        }
    }
}

void nav_leds(const nav_t *n, nav_leds_t *o)
{
    static const uint8_t PAGE_BTN[PAGE_COUNT] = {B_SEL, B_ENV, B_LFO, B_FX, B_GLO, B_EDIT, B_ARP,
                                                 B_HOME};   /* (the MIXER: HOME lit, a tap of it leaves) */
    const core_t *c = n->c;
    const pattern_t *p = c->slot[c->seq.cur & 1u];
    uint32_t i, lane = nav_lane(n), len = p->trk[n->track].len;
    o->btn = o->keys = o->mid_btn = o->mid_keys = o->dim_btn = o->dim_keys = 0;
    if (c->seq.tp.playing)            /* PLAY: green playing, red recording */
        o->btn |= n->rec ? 1u << B_PLAY : LED_PLAY_GREEN;
    if (n->rec)
        o->btn |= 1u << B_REC;
    if (n->stepmode)
        o->btn |= 1u << B_SEQ;
    o->btn |= 1u << PAGE_BTN[n->page];
    if (n->fx_held)
        o->btn |= 1u << B_FX;
    else if (n->fx_latched)
        o->mid_btn |= 1u << B_FX;    /* latched: the middle level */
    if (n->btn >> B_HOME & 1u) {
        o->btn |= 1u << B_HOME;
    } else if (n->home_latched) {     /* latched: the middle level, as FX (over the MIXER's own light too) */
        o->btn &= ~(1u << B_HOME);
        o->mid_btn |= 1u << B_HOME;
    }
    if (nav_home(n)) {                /* HOME: SOLO < HOME > SOUNDS (> its section B): where there is a page */
        int t = nav_sounds_track(n);
        int big = t >= 0 && project_lanes(c->prj, (uint32_t)t) > GROOVE_KIT_SOUNDS;
        if (n->home_page != NH_SOLO)
            o->btn |= 1u << B_OCTDN;
        if (n->home_page == NH_HOME || n->home_page == NH_SOLO || (big && !n->home_sec))
            o->btn |= 1u << B_OCTUP;
    } else if (is_kit(n) && kit22(n) && !n->stepmode) {   /* a SIZE 22 kit's sections: the other one's way */
        o->btn |= 1u << (nav_section(n) ? B_OCTDN : B_OCTUP);
    } else {
        if (n->stepmode ? n->steppage > 0u : n->oct < 0)
            o->btn |= 1u << B_OCTDN;
        if (n->stepmode ? n->steppage + 1u < pages_of(n) : n->oct > 0)
            o->btn |= 1u << B_OCTUP;
    }
    o->dim_btn = ((1u << NB) - 1u) & ~o->btn & ~(o->btn & LED_PLAY_GREEN ? 1u << B_PLAY : 0u);
    o->dim_btn &= ~o->mid_btn;
    if (nav_home(n) && n->home_page == NH_SOUNDS) {   /* a kit's sounds: playing lit, muted dim; solos lit */
        int t = nav_sounds_track(n);
        if (t >= 0) {
            uint32_t kit = c->prj->trk[t].kit, w, so;
            if (project_lanes(c->prj, (uint32_t)t) > GROOVE_KIT_SOUNDS) {   /* SIZE 22: the section's slot */
                w = n->home_sec ? kit ^ 1u : kit;
                so = core_mute_view(c, SM_KSOLO + w);
                if (!so && core_mute_view(c, SM_KSOLO + (w ^ 1u)))
                    so = 1u << 31;    /* (a solo in the other section: none of these is heard) */
            } else {
                w = kit;
                so = core_mute_view(c, SM_KSOLO + w);
            }
            mute_leds(n, o, SM_KMUTE + w, BLACK, GROOVE_KIT_SOUNDS, 1, so);
            mute_leds(n, o, SM_KSOLO + w, WHITE, GROOVE_KIT_SOUNDS, 0, 0);
        }
        return;
    }
    if (nav_home(n)) {                /* the shift layer: the tracks' mutes (the SOLO page: solos), the functions */
        if (n->home_page == NH_SOLO)
            mute_leds(n, o, SM_SOLO, WHITE, GROOVE_TRACKS, 0, 0);
        else
            mute_leds(n, o, SM_MUTE, WHITE, GROOVE_TRACKS, 1, core_mute_view(c, SM_SOLO));
        for (i = 0; i <= HK_RESET; i++)
            o->dim_keys |= 1u << BLACK[i];
        if (c->seq.fill)
            o->keys |= 1u << BLACK[HK_FILL];
        if (n->reset_ask && (n->tick / NAV_BLINK_FRAMES & 1u))   /* RESET ALL asked: black 11 blinks */
            o->keys |= 1u << BLACK[HK_RESET];
        for (i = 0; i < 4u; i++)      /* white 13-16: the pattern's bank A B C D, the one PRESETS stands in lit */
            if (core_picked(c) / 16u == i)
                o->keys |= 1u << WHITE[GROOVE_TRACKS + i];
            else
                o->dim_keys |= 1u << WHITE[GROOVE_TRACKS + i];
        return;
    }
    if (nav_pin_layer(n) && n->sfx_edit) {   /* the lane editor: like step entry's (docs § Punch-in and step FX) */
        uint32_t ml = nav_sfx_len(n), s0 = n->sfx_page * GROOVE_PAGE_STEPS, pages = sfx_pages(n);
        uint32_t ph = c->seq.tp.playing ? pattern_sfx_step(pattern_master_len(core_pat((core_t *)c)), c->seq.now_pstep)
                                           : 0xFFu;
        uint16_t mine, other;
        core_sfx_cover(c, sfx_id(n), s0, &mine, &other);
        o->btn &= ~(1u << B_OCTDN | 1u << B_OCTUP);
        o->btn |= 1u << B_SEQ;        /* (SEQ lit: the editor is open; again: back) */
        if (n->sfx_page > 0u)
            o->btn |= 1u << B_OCTDN;
        if (n->sfx_page + 1u < pages)
            o->btn |= 1u << B_OCTUP;
        o->dim_btn = ((1u << NB) - 1u) & ~o->btn & ~(o->btn & LED_PLAY_GREEN ? 1u << B_PLAY : 0u) & ~o->mid_btn;
        for (i = 0; i < 16u; i++) {
            uint32_t s = s0 + i;
            if (s >= ml)
                continue;             /* past the length: dark */
            if (s == ph || (n->sfx_held >> i & 1u))
                o->keys |= 1u << WHITE[i];
            else if (mine >> i & 1u)
                o->mid_keys |= 1u << WHITE[i];
            else if (other >> i & 1u)
                o->dim_keys |= 1u << WHITE[i];
        }
        o->dim_keys |= 1u << BLACK[HK_CLEAR];
        return;
    }
    if (nav_pin_layer(n)) {           /* the punch-in layer: the page's ones sounding bright, the others dim */
        uint32_t on = (fxp_sounding(&c->mix.pin) | c->mix.key_on) >> (n->pin_page ? FXP_PAGE : 0u);
        o->btn &= ~(1u << B_OCTDN | 1u << B_OCTUP);
        o->btn |= 1u << (n->pin_page ? B_OCTDN : B_OCTUP);   /* where the other page is */
        o->dim_btn &= ~(1u << (n->pin_page ? B_OCTDN : B_OCTUP));
        for (i = 0; i < 16u; i++) {
            if (on >> i & 1u)
                o->keys |= 1u << WHITE[i];
            else
                o->dim_keys |= 1u << WHITE[i];
        }
        o->dim_keys |= 1u << BLACK[HK_CLEAR];
        return;
    }
    if (n->stepmode) {
        uint32_t ph = c->seq.tp.playing ? seq_track_step(&c->seq, n->track) : 0xFFu;
        for (i = 0; i < 16u; i++) {
            uint32_t s = n->steppage * GROOVE_PAGE_STEPS + i;
            if (s >= len)
                continue;
            uint32_t f = pattern_step_c(p, lane, s)->flags;
            if (s == ph || (n->held >> i & 1u))
                o->keys |= 1u << WHITE[i];     /* the playhead, the held steps: bright */
            else if (f & SF_TRIG)          /* a trig, with p-locks or not: lit (the middle level; the screen's step
                                            * grid marks the locks) */
                o->mid_keys |= 1u << WHITE[i];
        }
    }
    if (is_kit(n)) {                  /* the section's sounds: the selected one bright, the ones with trigs here dim */
        uint32_t s, k;
        for (s = 0; s < GROOVE_KIT_SOUNDS; s++) {
            uint32_t l = project_track_lane(c->prj, n->track, sec_sound(n, s));
            if (sec_sound(n, s) == n->sound[n->track]) {
                o->keys |= 1u << BLACK[s];
                continue;
            }
            for (k = 0; k < 16u; k++)
                if (pattern_step_c(p, l, n->steppage * GROOVE_PAGE_STEPS + k)->flags & SF_TRIG) {
                    o->dim_keys |= 1u << BLACK[s];
                    break;
                }
        }
    }
    if (!n->stepmode)
        o->keys |= n->keys;           /* the keys being played */
}

/* --------------------------------------------------------------- picklist --- */
void nav_target_text(const nav_t *n, char *o)
{
    uint32_t t = n->c->prj->fx.pin_target;
    if (!t || t > GROOVE_TRACKS) {
        copy_txt(o, "MASTER", 8);
        return;
    }
    copy_txt(o, "TRACK ", 8);
    if (t >= 10u) {
        o[6] = (char)('0' + t / 10u);
        o[7] = (char)('0' + t % 10u);
        o[8] = 0;
    } else {
        o[6] = (char)('0' + t);
        o[7] = 0;
    }
}

/* the DEST picklist: OFF, then the groups (TRACK ENGINE FILTER .. MIXER, a KIT's DRUM KIT), each under its heading */
static void nav_pick_dest(const nav_t *n, nav_pick_t *o)
{
    uint8_t ids[PID_COUNT];
    uint32_t cnt = dest_list(n, ids);
    int32_t sel = dest_pos(ids, cnt, n->pick_val), first, i, tot = (int32_t)cnt + 1;
    copy_txt(o->title, "DEST", sizeof o->title);
    first = sel - (int32_t)NAV_PICK_ROWS / 2;
    first = first > tot - (int32_t)NAV_PICK_ROWS ? tot - (int32_t)NAV_PICK_ROWS : first;
    first = first < 0 ? 0 : first;
    for (i = 0; i < (int32_t)NAV_PICK_ROWS && first + i < tot; i++) {
        int32_t at = first + i;
        o->group[i][0] = 0;
        if (!at) {
            copy_txt(o->item[i], "OFF", sizeof o->item[i]);
        } else {
            const param_def_t *d = pdef(n, ids[at - 1]);
            uint32_t g = core_dest_group(ids[at - 1]);
            copy_txt(o->item[i], d ? d->name : "?", sizeof o->item[i]);
            if (i == 0 || at == 1 || core_dest_group(ids[at - 2]) != g)
                copy_txt(o->group[i], CORE_DEST_GROUPS[g], sizeof o->group[i]);
        }
        if (at == sel)
            o->sel = (uint8_t)i;
    }
    o->n = (uint8_t)i;
}

void nav_pick(const nav_t *n, nav_pick_t *o)
{
    const param_def_t *d = n->pick_def;
    int32_t cnt, first, i, sel;
    o->n = o->sel = 0;
    o->title[0] = o->hint[0] = 0;
    o->warn = 0;
    if ((!n->pick_on && !n->br) || !d || n->mode)
        return;
    if (n->br) {
        copy_txt(o->hint, n->br_hot ? "CPU HIGH" : n->c->mix.audition ? "HEAR  SEL=OK" : "SEL/KEY = OK", sizeof o->hint);
        o->warn = n->br_hot;
    }
    if (n->pick_grouped == NAV_PICK_DEST) {
        nav_pick_dest(n, o);
        return;
    }
    if (!d->labels)
        return;
    copy_txt(o->title, d->name, sizeof o->title);
    cnt = n->pick_grouped == NAV_PICK_ENGINE ? (int32_t)ENG_LISTED : d->max - d->min + 1;
    sel = n->pick_grouped == NAV_PICK_FX       ? (int32_t)nav_fx_order((uint32_t)n->pick_val)
          : n->pick_grouped == NAV_PICK_ENGINE ? (int32_t)nav_eng_order((uint32_t)n->pick_val)
          : n->pick_grouped == NAV_PICK_CHORD  ? (int32_t)nav_chord_order((uint32_t)n->pick_val)
                                               : n->pick_val - d->min;
    first = sel - (int32_t)NAV_PICK_ROWS / 2;
    first = first > cnt - (int32_t)NAV_PICK_ROWS ? cnt - (int32_t)NAV_PICK_ROWS : first;
    first = first < 0 ? 0 : first;
    for (i = 0; i < (int32_t)NAV_PICK_ROWS && first + i < cnt; i++) {
        int32_t at = first + i, v = d->min + at;
        const char *const *grp = 0;
        if (n->pick_grouped == NAV_PICK_FX) {
            v = (int32_t)nav_fx_at((uint32_t)at);
            grp = FX_GROUPS;
        } else if (n->pick_grouped == NAV_PICK_ENGINE) {
            v = (int32_t)nav_eng_at((uint32_t)at);
            grp = ENG_GROUPS;
        } else if (n->pick_grouped == NAV_PICK_CHORD) {
            v = (int32_t)nav_chord_at((uint32_t)at);
            grp = CHORD_GROUPS;       /* (OFF, IN KEY, TRIADS, 6 + 7, 9THS, 11 + 13) */
        }
        copy_txt(o->item[i], d->labels[v - d->min], sizeof o->item[i]);
        o->group[i][0] = 0;
        if (n->pick_grouped == NAV_PICK_DRUM) {   /* (in id order: each family's models appended together) */
            if (i == 0 || drum_group((uint32_t)at) != drum_group((uint32_t)at - 1u))
                copy_txt(o->group[i], DRUM_GROUP_NAMES[drum_group((uint32_t)at)], sizeof o->group[i]);
        } else if (grp && (i == 0 || grp[at][0] != grp[at - 1][0] || grp[at][1] != grp[at - 1][1])) {
            copy_txt(o->group[i], grp[at], sizeof o->group[i]);
        }
        if (at == sel)
            o->sel = (uint8_t)i;
    }
    o->n = (uint8_t)i;
}
