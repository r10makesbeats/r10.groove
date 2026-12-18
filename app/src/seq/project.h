/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The project: the 12 tracks (engine, output, base parameter values), the kit sounds, the global settings, and the
 * bank: all 64 patterns, packed (seq/pattern.h pattern_pack) one after another. Plain POD with a magic + version,
 * so slice 6 can store it as it is (docs/DESIGN.md § Storage).
 *
 * Two patterns are unpacked at a time (core.h): the playing one and the queued one. The bank's copy of the playing
 * pattern is refreshed when another takes over and before a save (core_commit). Pure: no platform calls. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "params.h"
#include "pattern.h"

#define PROJECT_MAGIC 0x50524731u     /* "1GRP" little-endian */
/* The one place to bump: any change to project_t (or to what it holds: track_t, ksound_t) changes PROJECT_VERSION
 * and PROJECT_BYTES together. store/projfile.c fails the build when sizeof (project_t) != PROJECT_BYTES, and
 * tests/unit/test_store.c pins the field offsets of this version. A saved project of another version or size is
 * refused cleanly except versions 2 to 24, which store/projfile.c migrates with an empty name (14 to 24 share
 * a layout, 16's MUTES byte spare; 11 to 13 use the 24,576-byte bank; 10
 * lacks the pattern chain: empty and off, the bank moved up by its 20 bytes; 9:
 * 8 tracks and 16 patterns: tracks 9-12 come in empty (ORGAN MALLETS TEXTURE MIDI), patterns 17-64 empty; 8 has the
 * old knobs of the sweeps, HALF TIME, VOWEL and DOUBLE TIME: their defaults; 7 lacks the punch-ins' values: their
 * defaults; 6 has a spare byte where BEND RANGE is: 2 semitones; 5 lacks project_live_t, 4 project_perf_t too, 3
 * project_lofi_t too, 2 project_rec_t too). Keep the bank the last field (a save writes the struct up to the bank's
 * used bytes). */
#define PROJECT_NAME 8u
#define PROJECT_VERSION 25u           /* 25 (1.0): eight name bytes immediately before the bank.
                                       * 24 (0.5.6): the ACID engine (id 18: engines/engine.h ENG_ACID) and a step's
                                       * SLIDE (seq/pattern.h SF_SLIDE, a bit of the flags byte never set before).
                                       * The same layout and size: a 14 to 23 loads as it is (no step slides, no
                                       * track is on 18); older firmware refuses a 24 rather than play a SLIDE step
                                       * short or an ACID track on the test voice;
                                       * 23 (0.5.5): FOLLOW and FIT (the TRACK group's ids 102 and 103: seq/params.h
                                       * PID_FOLLOW) and the patterns' conductor (PATTERN_VERSION 13). The same
                                       * layout and size: a 14 to 22 loads as it is, those ids held 0 (FOLLOW OFF:
                                       * the notes as written); older firmware refuses a 23 rather than play a
                                       * following track as written;
                                       * 22 (0.5.3): SWING TYPE and LOCK (track_t.swtype, track_t.lock in the
                                       * track's two spare bytes, LOCK's seed in its words 110 and 111: PID_LSEED;
                                       * the project's SWING TYPE in project_lofi_t's spare byte), the conditions
                                       * LAST / NOT LAST and five arp modes (seq/pattern.h). The same layout and
                                       * size: a 14 to 21 loads as it is, those bytes held 0 (STRAIGHT, GLB, OFF:
                                       * the swing and the dice as they were); older firmware refuses a 22 rather
                                       * than play a shuffle straight or a locked track's dice free;
                                       * 21 (0.5.2): the WAVETABLE engine went (id 14 retired: engines/engine.h
                                       * ENG_RETIRED14); a track on it moves to VA (project_retired, its locks
                                       * too: core.c old_migrate). The same layout and size: a 14 to 20 loads as
                                       * it is; older firmware refuses a 21 (OLD PROJECT);
                                       * 20 (0.5.0): the struck and plucked engines' own release knobs went (BASS
                                       * RELEASE, KEYS RELEASE, PIANO RELEASE, MALLETS DAMP: engines/engine.h
                                       * engine_damp), the amp REL is their release; their places hold new knobs
                                       * (BODY, RING, STRIKE, SPREAD). The same layout and size: a 14 to 19 loads as
                                       * it is and core_reload carries each such track's release to the REL that
                                       * plays it (project_rel_track; its locks and every pattern's sounds too: core.c
                                       * old_migrate); older firmware refuses a 20 rather than read BODY as RELEASE;
                                       * 19 (0.4.2): the bank's patterns in PATTERN_VERSION 12 (a step's 6 notes),
                                       * NOTES in the high bits of project_live_t.voicing, the tracks' STRUM in the
                                       * TRACK ids 97..101 (all 0 in an 18: every note, no strum) and STRINGS
                                       * without its own STRUM and DIR (ids 12, 13: an 18 that had them set
                                       * carries them to the track's, project_strum_old). The same layout and
                                       * size: a 14 to 18 loads as it is; older firmware refuses a 19 rather than
                                       * drop a chord's fifth and sixth notes;
                                       * 18 (0.4.0): each pattern's own sound set behind its bytes in the bank
                                       * (seq/sset.h, PATTERN_VERSION 11; the layout as it was: the sound fields
                                       * below are the playing pattern's set; an older project's patterns each get
                                       * its one set when it loads, core.c sets_migrate); a kit sound's twelve model parameters (ksound_t: the same bytes;
                                       * MODEL in the low byte of its old word, parameter 9 in the high byte,
                                       * 10-12 in the three spare words: a 14 to 17 loads as it is, its FX-family
                                       * sounds, never released, at the reworked models' defaults; older firmware
                                       * refuses an 18 rather than read a model out of that word);
                                       * 17 (0.3.9): MUTES (project_t.mutes, the old spare byte: the same size; a 16
                                       * loads with MUTES PROJECT) and the bank's patterns in PATTERN_VERSION 10 (a
                                       * pattern's own mutes; the same layout: a 14 to 16 loads as it is and its
                                       * bank is repacked, the same bytes or fewer; older firmware refuses a 17
                                       * rather than play a PATTERN project with one set of mutes);
                                       * 16 (0.3.8): the bank's patterns in PATTERN_VERSION 9 (the tracks' SPEEDs,
                                       * the time signature; the same layout: a 14 or a 15 loads as it is and its
                                       * bank is repacked, the same bytes or fewer; older firmware refuses a 16
                                       * rather than play a 2x track at 1x);
                                       * 15 (0.3.6): the bank's patterns in PATTERN_VERSION 8 (the same layout: a 14
                                       * loads as it is and its bank is repacked, project_bank_repack, which can
                                       * only shrink it; older firmware refuses a 15 rather than misread its bank);
                                       * 14 (0.3.5): the bank is 40,000 B (24,576 before: the last field, so a 13 is
                                       * this layout with a shorter bank and loads as it is; older firmware
                                       * refuses a 14); 13 (0.3.2): SCOPE (project_t.scope, the old spare byte: the same size; a 12
                                       * loads with SCOPE TRACK) and the bank's patterns in PATTERN_VERSION 7 (a
                                       * track's RESET: older firmware refuses a 13 rather than drop it); 12 (0.3.1): the bank's patterns in PATTERN_VERSION 6 (the same layout: an 11
                                       * loads as it is and its bank is repacked, project_bank_repack; older firmware
                                       * refuses a 12 rather than misread its bank); 11: the pattern chain (project_chain_t, between bank_len and the bank);
                                       * 10: 12 tracks (trk, live), 64 patterns (bank_len), the tracks' mutes and
                                       * solos 16 bits, a KIT's SIZE (track_t.kit22, a spare byte before); 9: LP / HP
                                       * FILTER, HALF TIME, VOWEL, DOUBLE TIME's new knobs (fx/fx.h FXP_V4_IDS), KEYS
                                       * (project_perf_t.keys, the old spare byte: the same size);
                                       * 8: the punch-ins' values (project_t.pin); 7: BEND RANGE (project_t.bend, the old spare byte: the same size); 6: the
                                       * tracks' live chords and arps (project_live_t); 5: the kit sounds'
                                       * mutes and solos, MUTE TIMING, KEY VEL (project_perf_t); 4: the lo-fi rate's
                                       * globals (project_lofi_t); 3: live record's settings (project_rec_t); 2: the
                                       * FX state, the step-FX lane */
#define PROJECT_BYTES 44004u          /* sizeof (project_t) at PROJECT_VERSION (43,996 at 14 to 24; 28,572 at 11, 12 and 13;
                                       * 28,552 at 10, 27,492 at 9) */
#define KIT_NONE 0xFFu
#define PROJECT_BEND_MIN 1u           /* BEND RANGE: semitones (the common receivers' default: 2) */
#define PROJECT_BEND_MAX 24u
#define PROJECT_BEND_DEFAULT 2u

enum { ROUTE_INT, ROUTE_MIDI, ROUTE_COUNT };
/* SCOPE (0.3.2, GLO's TRACK bank): what LEN, RESET, SPEED (0.3.8) and DOUBLE act on: the selected track, or every
 * track at once */
enum { SCOPE_TRACK, SCOPE_ALL, SCOPE_COUNT };   /* a track plays its engine, or sends MIDI out (USB + BLE) */
/* MUTES (0.3.9, GLO's PERFORM bank, docs/DESIGN.md § Mutes): one set of track mutes and kit sound mutes for the whole
 * project, or each pattern its own (seq/pattern.h pattern_t.mute / kmute). The solos are the project's in both */
enum { MM_PROJECT, MM_PATTERN, MM_COUNT };
enum { CLOCK_INT, CLOCK_EXT };                 /* the tempo: our own, or MIDI clock in */
/* live record (docs/DESIGN.md § Live record): the quantise grid (project_t.quant; version 2's 1 / 0 read as 1/16 /
 * OFF), the count-in, the click */
enum { QG_OFF, QG_16, QG_8, QG_4, QG_COUNT };
enum { CI_OFF, CI_1BAR, CI_2BARS, CI_COUNT };
enum { CK_OFF, CK_REC, CK_ALWAYS, CK_COUNT };
#define QG_STEPS(g) ((g) == QG_4 ? 4u : (g) == QG_8 ? 2u : (g) == QG_16 ? 1u : 0u)   /* steps between grid points */

typedef struct {
    uint8_t engine;                   /* engine_id_t */
    uint8_t route;                    /* ROUTE_* */
    uint8_t chan;                     /* MIDI channel 0..15 */
    uint8_t kit;                      /* the kit slot of a KIT track, else KIT_NONE */
    uint8_t note;                     /* the note a new step gets (the last one played) */
    uint8_t kit22;                    /* a KIT's SIZE 22: its slot's 11 sounds (section A), then the other slot's
                                       * (B: sounds 12-22); both slots taken. 0: SIZE 11 (version 9: spare, 0) */
    uint8_t swtype;                   /* (22) SWING TYPE: 0 GLB (the project's), else 1 + SWT_* (21 and older: spare, 0) */
    uint8_t lock;                     /* (22) LOCK: 1 the track's dice repeat every loop from its seed (PID_LSEED) */
    int16_t p[PID_TRACK_COUNT];       /* base values, ids 0..111 */
} track_t;

/* A kit sound's base values: p[id - 112] for ids 112..127, but p[8] (id 120's word, MODEL's until 0.4.0): its low
 * byte is the sound's MODEL, its high byte the model's parameter 9 (id 120; every registered range fits a byte:
 * param_def_t). So the struct, the project and a kit preset are the bytes they always were, and a file from before
 * reads as a sound with parameter 9 at 0. Read and write through ks_model / ks_get / ks_set (rows of a kit preset
 * too: kit_preset_t.p[s] is the same 16 words) */
typedef struct { int16_t p[PID_KIT_N]; } ksound_t;
#define KS_MODEL_AT 8u
static inline uint32_t ks_model(const int16_t *p) { return (uint32_t)p[KS_MODEL_AT] & 0xFFu; }
static inline void ks_set_model(int16_t *p, uint32_t m)
{
    p[KS_MODEL_AT] = (int16_t)(((uint32_t)p[KS_MODEL_AT] & 0xFF00u) | (m & 0xFFu));
}
static inline int32_t ks_get(const int16_t *p, uint32_t id)   /* id 112..127 */
{
    return id == PID_KIT ? (int8_t)((uint32_t)(uint16_t)p[KS_MODEL_AT] >> 8) : p[id - PID_DRUM];
}
static inline void ks_set(int16_t *p, uint32_t id, int32_t v)
{
    if (id == PID_KIT)
        p[KS_MODEL_AT] = (int16_t)(((uint32_t)p[KS_MODEL_AT] & 0xFFu) | ((uint32_t)v & 0xFFu) << 8);
    else
        p[id - PID_DRUM] = (int16_t)v;
}

/* the FX that are not a track's parameters (fx/fx.h's tables; core/mix.c checks the counts): the send buses'
 * settings, the master's two slots (TYPE, then 7 values, like a track's) and its fixed chain, the punch-in target.
 * Raw values as the tables define them; the inserts and the mixer of a track are its parameters (ids 64-87) */
#define PRJ_DLY_N 8u
#define PRJ_REV_N 7u
#define PRJ_MST_N 12u
#define PRJ_MINS_N 8u
#define PRJ_PIN_MASTER 0u             /* pin_target: 0 the master, 1..12 a track */
#define PRJ_PINS 32u                  /* (fx/fx.h FXP_COUNT, FXP_NPAR: project.c checks) */
#define PRJ_PIN_VALS 4u
typedef struct {
    int16_t dly[PRJ_DLY_N];           /* DELAY (FXD_PARAMS) */
    int16_t rev[PRJ_REV_N];           /* REVERB (FXR_PARAMS) */
    int16_t mst[PRJ_MST_N];           /* the master's EQ, glue COMP, LIMITER (FXM_PARAMS) */
    int16_t mins[2][PRJ_MINS_N];      /* the master's insert slots: TYPE, then its 7 values */
    uint8_t pin_target;               /* where the punch-ins play (PRJ_PIN_MASTER or a track + 1) */
    uint8_t rsv;
} project_fx_t;

typedef struct {                      /* live record's settings beside project_t.quant (the grid) */
    uint8_t qstr;                     /* the quantise strength, 0..100 %: that share of the way to the grid */
    uint8_t count_in;                 /* CI_*: bars of click before a recording starts from stopped */
    uint8_t click;                    /* CK_*: the metronome: off, while recording, always */
    uint8_t click_lvl;                /* its level, 0..100 % */
} project_rec_t;

/* the lo-fi rate's globals (docs/DESIGN.md § Lo-fi rate): what a track's RATE / GRIT at GLOBAL plays */
enum { LR_44, LR_22, LR_11, LR_COUNT };       /* the voices' rate: GROOVE_SR / 2^rate (engines/engine.h rsh) */
enum { LG_CLEAN, LG_GRIT, LG_COUNT };         /* back to 44.1 kHz: band-limited, or sample repeat */
typedef struct {
    uint8_t rate;                     /* LR_* */
    uint8_t grit;                     /* LG_* */
    uint8_t swtype;                   /* (22) the project's SWING TYPE (SWT_*, seq/pattern.h): not a lo-fi setting,
                                       * the struct's spare byte (in the sound set: per pattern like the swing) */
    uint8_t rsv;
} project_lofi_t;

/* performance (docs/DESIGN.md § Mutes): the kit sounds' mutes and solos (a bit per sound, by kit slot, as saved: the
 * seq's), when a mute or solo lands (MUTE TIMING), and the FM-1's own keys' velocity (KEY VEL, its LEVEL) */
enum { MT_NOW, MT_BAR, MT_PAT, MT_COUNT };    /* at once; at the next bar; at the pattern's start (its end) */
enum { KV_ON, KV_FIXED, KV_COUNT };           /* the keys play their touch velocity, or LEVEL */
enum { KK_PIANO, KK_SCALE, KK_COUNT };        /* KEYS: a melodic track's keys as a keyboard, or its scale in order */
#define KEY_LVL_DEFAULT 127u
typedef struct {
    uint16_t kmute[GROOVE_KIT_SLOTS], ksolo[GROOVE_KIT_SLOTS];
    uint8_t mute_tm;                  /* MT_* */
    uint8_t key_vel;                  /* KV_* */
    uint8_t key_lvl;                  /* 1..127: what a key plays at KV_FIXED */
    uint8_t keys;                     /* KK_*: the white keys on a melodic track in play mode (version 8: spare, 0) */
} project_perf_t;

/* live chords and the live arp (docs/DESIGN.md § Live chords and arp), per track: what a key played in play mode
 * makes (seq/live.h live_chord) and the arp the held notes run (seq.c, in the render's event timing). A KIT ignores
 * them. CHORD: OFF; IN KEY (stacked in the project's scale: TRIAD, 7TH, 9TH); SHAPES (the same on any key) */
enum { CHD_OFF, CHD_TRIAD, CHD_7TH, CHD_9TH, CHD_MAJ, CHD_MIN, CHD_MAJ7, CHD_MIN7, CHD_DOM7, CHD_MIN9, CHD_SUS2,
       CHD_SUS4, CHD_POWER, CHD_OCT,
       /* 0.4.2 (stored: appended; the list's order is nav.c's CHORD_ORDER): IN KEY's 11TH and 13TH, then shapes */
       CHD_11TH, CHD_13TH, CHD_ADD9, CHD_MADD9, CHD_6, CHD_MIN6, CHD_MAJ9, CHD_DOM9, CHD_DOM11, CHD_MIN11, CHD_MAJ13,
       CHD_DOM13, CHD_MIN13, CHD_COUNT };
typedef char prj_cnd_types[CHD_COUNT == CND_TYPES ? 1 : -1];   /* (a conductor's chord: seq/pattern.h) */
#define CHD_IN_KEY(c) ((c) == CHD_TRIAD || (c) == CHD_7TH || (c) == CHD_9TH || (c) == CHD_11TH || (c) == CHD_13TH)
enum { CV_CLOSE, CV_SPREAD, CV_DROP, CV_COUNT };   /* VOICING: as stacked; the 2nd and 4th up an octave; drop-2 */
#define LIVE_NOTES_MAX GROOVE_CHORD   /* NOTES 1..6 (0.4.2): the chord's first notes from the root up that play */
enum { LA_OFF, LA_ON, LA_LATCH, LA_COUNT };         /* ARP: off, while keys are held, held on after they go */
enum { AR_4, AR_8, AR_8T, AR_16, AR_16T, AR_32, AR_COUNT };   /* the arp's RATE: 1/4 .. 1/32 (a 1/16 is a step) */
#define LIVE_INV_MAX 3                /* INVERT -3..+3: + the lowest note up an octave per step, - the highest down */
#define LIVE_OCT_MAX 4u               /* OCTAVES 1..4 */
#define LIVE_GATE_MIN 5u              /* GATE 5..100 % of the note's slot (100: legato, the next one starts first) */
#define LIVE_GATE_DEFAULT 50u
typedef struct {
    uint8_t chord;                    /* CHD_* */
    uint8_t voicing;                  /* bits 0..3: CV_*; bits 4..6 (0.4.2): NOTES as the notes left out, 0..5
                                       * (0: all six, what every project from before holds): live_voicing,
                                       * live_notes */
    int8_t invert;                    /* -LIVE_INV_MAX..LIVE_INV_MAX */
    uint8_t arp;                      /* LA_* */
    uint8_t mode;                     /* ARP_UP..ARP_WALK (seq/pattern.h: the step arp's; ARP_MODES - 1) */
    uint8_t rate;                     /* AR_* */
    uint8_t oct;                      /* 1..LIVE_OCT_MAX */
    uint8_t gate;                     /* LIVE_GATE_MIN..100 % */
} project_live_t;
static inline uint32_t live_voicing(const project_live_t *l) { return l->voicing & 15u; }
static inline uint32_t live_notes(const project_live_t *l)
{
    uint32_t d = l->voicing >> 4;
    return d < LIVE_NOTES_MAX ? LIVE_NOTES_MAX - d : 1u;
}
static inline void live_set_voicing(project_live_t *l, uint32_t v) { l->voicing = (uint8_t)((l->voicing & 0xF0u) | (v & 15u)); }
static inline void live_set_notes(project_live_t *l, uint32_t n)
{
    n = n < 1u ? 1u : n > LIVE_NOTES_MAX ? LIVE_NOTES_MAX : n;
    l->voicing = (uint8_t)((l->voicing & 15u) | (LIVE_NOTES_MAX - n) << 4);
}

/* the pattern chain (0.2.21, docs/DESIGN.md § Sequencer): the patterns PLAY runs through in order while CHAIN is
 * on, looping at the end; the same pattern twice in a row is that pattern played twice */
#define PRJ_CHAIN 16u
typedef struct {
    uint8_t n, on;                    /* entries used, 0..PRJ_CHAIN; CHAIN ON */
    uint8_t pat[PRJ_CHAIN];           /* each a pattern, 0..GROOVE_PATTERNS - 1 */
    uint8_t mig;                      /* (0.5.0) a load's note to core_reload: PRJ_MIG_REL, the releases still to
                                       * carry over, PRJ_MIG_RETIRED (0.5.2) the retired engine's tracks (an older
                                       * file); 0 in every file saved (core_reload clears it) */
    uint8_t rsv;
} project_chain_t;
#define PRJ_MIG_REL 1u
#define PRJ_MIG_RETIRED 2u            /* (0.5.2) the tracks on the retired engine id 14 still to move to VA */

typedef struct {
    uint32_t magic;
    uint16_t version, size;
    uint16_t bpm;
    uint8_t swing;                    /* 50..75 %: the global swing */
    uint8_t scale, root;              /* in-key: SCALE_* (SCALE_OFF: chromatic) and its root 0..11 */
    uint8_t clock;                    /* CLOCK_* */
    uint8_t clock_out;                /* send MIDI clock (and start / stop) while it runs on its own */
    uint8_t quant;                    /* live record's quantise grid: QG_* (QG_OFF: the micro-timing as played) */
    uint8_t pattern;                  /* the pattern playing */
    uint8_t bend;                     /* BEND RANGE: the semitones a MIDI track's full pitch bend means to its
                                       * receiver (PROJECT_BEND_MIN..MAX; the track's PITCH / FINE send bend) */
    uint16_t mute, solo;              /* the mutes and solos (seq_t's) as saved: a bit per track (MUTES PATTERN:
                                       * the mutes the playing pattern had at the save; a load plays the pattern's) */
    uint8_t scope;                    /* SCOPE_* (13; 12 and older: the spare byte, read as SCOPE_TRACK) */
    uint8_t mutes;                    /* MM_* (17; 16 and older: the spare byte, read as MM_PROJECT) */
    uint32_t seed;                    /* the probability dice's seed at each start: repeatable */
    track_t trk[GROOVE_TRACKS];
    ksound_t ks[GROOVE_KIT_SLOTS][GROOVE_KIT_SOUNDS];
    project_fx_t fx;
    project_rec_t rec;
    project_lofi_t lofi;
    project_perf_t perf;
    project_live_t live[GROOVE_TRACKS];
    uint8_t pin[PRJ_PINS][PRJ_PIN_VALS];   /* each punch-in's knobs, project-wide (fx/fx.h FXP_PARAMS: raw - min) */
    uint16_t bank_len[GROOVE_PATTERNS];
    project_chain_t chain;            /* (11; after bank_len: a version 10 file's head is this one's up to here) */
    char name[PROJECT_NAME];          /* zero padded, no terminator at full length */
    uint8_t bank[GROOVE_BANK_BYTES];
} project_t;

/* SWING TYPE (0.5.3): what track t plays (its own, else the project's), SWT_* */
static inline uint32_t project_swtype(const project_t *p, uint32_t t)
{
    uint32_t x = p->trk[t].swtype;
    return x && x <= SWT_COUNT ? x - 1u : p->lofi.swtype < SWT_COUNT ? p->lofi.swtype : SWT_STRAIGHT;
}
/* LOCK's seed (0.5.3): the dice's state at the start of the loop it keeps, in the track's words PID_LSEED (low half)
 * and PID_LSEED + 1 (seq/params.h: never a parameter) */
static inline uint32_t project_lock_seed(const project_t *p, uint32_t t)
{
    return (uint32_t)(uint16_t)p->trk[t].p[PID_LSEED] | (uint32_t)(uint16_t)p->trk[t].p[PID_LSEED + 1u] << 16;
}
static inline void project_set_lock_seed(project_t *p, uint32_t t, uint32_t seed)
{
    p->trk[t].p[PID_LSEED] = (int16_t)(uint16_t)(seed & 0xFFFFu);
    p->trk[t].p[PID_LSEED + 1u] = (int16_t)(uint16_t)(seed >> 16);
}

/* in-key scales */
enum { SCALE_OFF, SCALE_MAJOR, SCALE_MINOR, SCALE_DORIAN, SCALE_PHRYGIAN, SCALE_MIXOLYDIAN, SCALE_HARMMINOR,
       SCALE_MINPENTA, SCALE_MAJPENTA, SCALE_BLUES, SCALE_COUNT };
extern const char *const SCALE_NAMES[SCALE_COUNT];
extern const char *const ROOT_NAMES[12];
int32_t scale_snap(uint32_t scale, uint32_t root, int32_t note);   /* the nearest note of the scale (ties down) */
int32_t scale_move(uint32_t scale, uint32_t root, int32_t note, int32_t steps);   /* steps along the scale */

/* the param selector of a track (sound: the kit sound, for ids >= 112) */
param_sel_t project_sel(const project_t *p, uint32_t track, uint32_t sound);
int32_t project_base(const project_t *p, uint32_t track, uint32_t sound, uint32_t pid);
void project_set_base(project_t *p, uint32_t track, uint32_t sound, uint32_t pid, int32_t v);
int project_is_kit(const project_t *p, uint32_t track);
/* A KIT's sounds and lanes (docs/DESIGN.md § Kit track): SIZE 11, its kit slot's; SIZE 22, its slot's 11 (section A)
 * then the other slot's 11 (section B). Sound i's lane is GROOVE_TRACKS + (slot * 11 + i) % 22, its ksound_t the
 * same place in ks (a lane's kit sound is always ks's flat [lane - GROOVE_TRACKS], whichever track owns it), so a
 * section's 11 lanes are always in a row (project_lane0 + 11 * section) */
uint32_t project_lane0(const project_t *p, uint32_t track);   /* a track's first lane (a KIT: section A's first) */
uint32_t project_lanes(const project_t *p, uint32_t track);   /* 11 or 22 on a KIT track, else 1 */
uint32_t project_track_lane(const project_t *p, uint32_t track, uint32_t sound);   /* sound's lane (melodic: track) */
uint32_t project_lane_sound(const project_t *p, uint32_t lane);   /* a kit lane's sound in its track (0..21), else 0 */
uint32_t project_lane_track(const project_t *p, uint32_t lane);   /* the track a lane plays on (GROOVE_TRACKS: none) */
uint32_t project_kit_used(const project_t *p);   /* the kit slots taken: a bit each */
/* the track's selectors (sound 1's) as project_set_engine would leave them with this engine, nothing changed: what
 * a change of engine is checked against before it is made (core.c: the bank's room for the locks under new ids) */
param_sel_t project_sel_engine(const project_t *p, uint32_t track, uint32_t engine);
/* a lane's kit sound (ids 112..127: ks_get; its model: ks_model), NULL: not a kit lane */
static inline const ksound_t *project_lane_ks(const project_t *p, uint32_t lane)
{
    return lane >= GROOVE_TRACKS && lane < GROOVE_LANES ? &p->ks[0][0] + (lane - GROOVE_TRACKS) : 0;
}
/* a parameter's base on a lane: the track's (ids 0..111) or the lane's kit sound's (112..127, 0 on a melodic lane) */
int32_t project_lane_base(const project_t *p, uint32_t track, uint32_t lane, uint32_t pid);
/* a KIT's SIZE (11 or 22): 22 takes the other kit slot too (-1: it is taken, nothing changed), 11 lets it go (its
 * sounds and lanes stay with the slot, as a KIT's do) */
int project_set_kit_size(project_t *p, uint32_t track, uint32_t sounds);

/* STRINGS' own STRUM and DIR (engine ids 12 and 13 until 0.4.2) as the track's STRUM (seq/params.h PID_STRUM): a
 * STRINGS track that still holds a STRUM there gets TIME from it (the same ms: first string to last), MODE from DIR
 * (low string first is UP, high first DOWN, ALT ALT) and the engine's old softening along the hand as TAPER; the
 * two old values go (nothing is registered there: project_clamp). A project of this version holds 0 in both, so
 * project_clamp runs it on every load and on every sound set read from the bank */
void project_strum_old(project_t *p);
/* (0.5.0) a track of a project from before (or a head) whose engine had a release of its own (engines/engine.h
 * engine_damp): its amp REL set to the one that plays the release it had (engine_rel_match, from its REL and the old
 * knob's value), the old knob's place at the new knob's default, an LFO that went to the old knob sent to REL. 1:
 * something changed. Run once, on the load of an older file (core.c old_migrate) */
int project_rel_track(project_t *p, uint32_t t);
/* (0.5.2) the retired engine id 14 (WAVETABLE until 0.5.2: engines/engine.h ENG_RETIRED14): each track on it moves
 * to VA at VA's defaults (two saws) but OCT, which carries; its level, pan, sends, inserts, filter, envelopes, LFOs
 * and tuning stay, an LFO on one of its other knobs turns OFF. The tracks moved, a bit each. project_clamp keeps such
 * a track's engine ids as they are for this. Run by core_reload on an older file (core.c old_migrate, which moves
 * the patterns' locks too: project_retired_id) and on every sound set read from the bank */
uint32_t project_retired(project_t *p);
/* a lock's or an LFO's id on a track that left the retired engine: VA's OCT for its OCT (*v held to -2..+2), -1 for
 * its other knobs (the lock goes, the LFO turns OFF), any other id as it is */
int32_t project_retired_id(uint32_t id, int32_t *v);
/* a project from before version 18: its FX-family sounds (models 46-52, reworked in 0.4.0 and never released) get
 * their model's twelve parameters at the new defaults; LEVEL, PAN and the sends stay (store/projfile.c) */
void project_fx_sounds_old(project_t *p);

/* defaults (after the engines registered their parameters) */
void project_defaults(project_t *p);
/* .. its sound set alone (0.4.0, seq/sset.h: what every pattern has of its own), as a new project has it: the tempo,
 * swing and key, the tracks' engines and values, both kits, the FX and the master, the punch-ins, the lo-fi rates,
 * the live chords and arps. Writes nothing past the punch-ins' values: p may be a head (SSET_HEAD bytes), zeroed */
void project_set_defaults(project_t *p);
int project_set_valid(const project_t *p);   /* a sound set's ranges (a head will do): project_valid's part */
/* tracks from .. 11 as a new project has them: 9 ORGAN, 10 MALLETS, 11 TEXTURE, 12 MIDI (channel 12), the mix's
 * headroom; no steps (a version 9 project's migration: store/projfile.c) */
void project_new_tracks(project_t *p, uint32_t from);
uint32_t project_default_engine(uint32_t track);   /* a new project's engine on the track */
/* RESET ALL's part past the engines and the inserts' types (the core's: core_reset_all, with the bank's locks): every
 * track's values, where it plays, its note, its live chord and arp, both kits' sounds, the DELAY, the REVERB, the
 * master chain, the punch-ins' values and target and the lo-fi rates as a new project has them */
void project_reset_sounds(project_t *p);
void project_reset_engine(project_t *p, uint32_t track);   /* engine ids 0..15 to the engine's defaults */
void project_reset_sound(project_t *p, uint32_t slot, uint32_t sound, uint32_t model);
/* an insert slot's type (slot 0 / 1 of a track; track GROOVE_TRACKS: the master's): the type and its defaults */
void project_set_insert(project_t *p, uint32_t track, uint32_t slot, uint32_t type);
void project_fx_defaults(project_t *p);   /* the sends', the master's and the punch-in target's defaults */
void project_rec_defaults(project_t *p);  /* live record's: 1/16 at 100 %, a bar of count-in, click when recording */
void project_perf_defaults(project_t *p); /* nothing muted, MUTE TIMING NOW, KEY VEL ON at LEVEL 127, KEYS PIANO */
void project_live_defaults(project_t *p); /* every track: CHORD OFF, ARP OFF (UP 1/16, 1 octave, GATE 50 %) */
void project_pin_defaults(project_t *p);  /* every punch-in's values at its defaults */
/* change a track's engine: a KIT takes a free kit slot (-1: none left, nothing changed) */
int project_set_engine(project_t *p, uint32_t track, uint32_t engine);
int project_valid(const project_t *p);   /* the ranges a load must hold (store/projfile.c) */
void project_clamp(project_t *p);     /* every base value into its parameter's range (a load from the flash) */

/* a pattern's name: its bank letter and number, A1 .. D16 (patterns 0..63; 4 bytes with the 0) */
void project_pattern_name(uint32_t idx, char *o);

/* the bank: 0 ok, -1 no room (nothing changed); an entry of 0 bytes is an empty pattern (never written) */
const uint8_t *project_bank_get(const project_t *p, uint32_t idx, uint32_t *len);
/* make entry idx len bytes long (the rest shifted), *at its bytes to write */
int project_bank_resize(project_t *p, uint32_t idx, uint32_t len, uint8_t **at);
int project_bank_put(project_t *p, uint32_t idx, const uint8_t *data, uint32_t len);
uint32_t project_bank_used(const project_t *p);
/* every entry packed by an older PATTERN_VERSION packed again as this one's, in place (scratch: any pattern, left
 * cleared), an empty pattern as no bytes, whatever the older version kept for it. After it every entry is this
 * version's or 0 bytes, but one that does not unpack, and one that takes more bytes now (a version 2 pattern of 21
 * step-FX entries or more) in a bank with no room for the difference: those stay as they are. The entries
 * converted */
uint32_t project_bank_repack(project_t *p, pattern_t *scratch);
