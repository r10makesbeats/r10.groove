/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The engine catalogue (docs/DESIGN.md § Engines) and the voice contract every engine meets. Engine and drum-model
 * ids are stored in projects: append only, never renumber.
 *
 * The contract: a voice is ENGINE_VOICE_BYTES of state the engine owns. note_on starts it (it reads the parameters
 * it needs through the note's get(), which gives the p-locked value when the step has one); note_off releases it;
 * render adds n frames (mono, about +-1 full scale) into out and returns 0 once it is silent. Slice 2 points every
 * engine at the test voice (engines/testvoice.h); slice 3 swaps real engines in at engine_ops() without touching
 * the sequencer.
 *
 * Slice 3 (voice/pool.h) adds, both optional for an engine: a control hook (engine_control: kept out of
 * engine_ops_t so the four-field tables stand), called once per control tick (GROOVE_CTL frames)
 * while the voice sounds, with the same note (get / getf give the live value: the lock, plus the track's LFOs), so
 * a continuous parameter can move under a held note (set a target there, ramp to it in render: no zipper); and
 * getf, the value as a float before rounding (LFO moves finer than one raw step). render is called with n <=
 * ENGINE_CTL(rsh) frames. The amp envelope, filter, velocity and pan are the voice chain's (voice/), not the engine's.
 *
 * The voice's rate (docs/DESIGN.md § Lo-fi rate): a voice renders at GROOVE_SR / 2^rsh (rsh 0: 44.1 kHz, 1: 22 kHz,
 * 2: 11 kHz; the track's RATE at the note-on, fixed for the voice's life: a legato note keeps it). The note carries
 * it: n->rsh, n->sr (Hz) and n->dt (1 / sr). Every per-sample constant an engine makes (pitch increments, decays,
 * one-pole and filter coefficients, polyBLEP's dt, Nyquist guards, sample counts of ms, a Karplus-Strong period)
 * comes from n->sr / n->dt, never from GROOVE_SR; an engine whose render needs the rate keeps rsh or sr in its
 * state. render's n counts frames at that rate (a control tick is ENGINE_CTL(rsh) of them). Envelopes run on
 * env_run with the tick's full-rate frames (GROOVE_CTL: env.h's times are GROOVE_SR's), so they need nothing.
 * Times in ms, Hz and cents stay what they say at every rate; tests/unit/test_rate.c holds every engine in tune
 * at all three. The pool brings a lowered voice back to the full rate (CLEAN: halfband interpolation per track;
 * GRIT: sample repeat) before the track's inserts. */
#pragma once
#include <stdint.h>
#include "../groove.h"
#include "../seq/params.h"

typedef enum {
    ENG_KIT,                         /* 11 drum sounds, one per black key, each with its own sub-sequence */
    ENG_BASS,                        /* modelled string bass: finger / pick / slap */
    ENG_VA,                          /* two-oscillator virtual analog */
    ENG_FM2,                         /* two-operator FM */
    ENG_STRINGS,                     /* modelled bowed and plucked strings */
    ENG_BRASS,                       /* modelled trumpet / horn / trombone */
    ENG_KEYS,                        /* tine and reed electric pianos, clav-like keys */
    ENG_MIDI,                        /* no sound: the track's notes go out over USB and BLE MIDI */
    ENG_SUB,                         /* 8: a tonal sub bass (sine .. rounded square, pitch drop, glide, click) */
    ENG_ORGAN,                       /* 9: a drawbar tonewheel organ (9 drawbars, percussion, scanner vibrato) */
    ENG_MALLETS,                     /* 10: modal struck bars and tines (marimba .. xylophone) */
    ENG_ENSEMBLE,                    /* 11: a divide-down string-machine pad with its three-phase ensemble */
    ENG_FLUTE,                       /* 12: the breath-driven flute family (flute, alto, pan pipe, recorder, whistle) */
    ENG_CHOIR,                       /* 13: a small section of formant voices (vowels, gender, size) */
    ENG_RETIRED14,                   /* 14: retired, never reused (WAVETABLE until 0.5.2: removed for the flash, r10's
                                      * call; a project's track on it loads on VA, seq/project.h project_retired) */
    ENG_TEXTURE,                     /* 15: a played lo-fi bed (vinyl, tape, rain, room, radio, fire) */
    ENG_PIANO,                       /* 16: a felt upright (a modal bank: partials, twins, the hammer's thump) */
    ENG_HORN,                        /* 17: a horn section as a synth (one to three reeds through a band: 0.4.0) */
    ENG_ACID,                        /* 18: a squelchy mono bass synth (saw / square into a resonant ladder: 0.5.6) */
    ENG_COUNT
} engine_id_t;

/* engine ids stay below 32: the ENGINE parameter group is keyed per engine (seq/params.h PARAM_KEYS: 72), and the
 * core keeps a bit an engine in a word (the note-ons' cold / warm count). It was 16 while the preset store had a bank
 * for every id but MIDI's (until 2026-12-01: presets are kits only) */
#define ENGINE_IDS 32u
typedef char grv_engine_ids[ENG_COUNT <= ENGINE_IDS ? 1 : -1];
/* an id a track can take: every one below ENG_COUNT but the retired 14; the ENGINE list has ENG_LISTED of them */
#define ENG_TAKES(e) ((uint32_t)(e) < ENG_COUNT && (uint32_t)(e) != ENG_RETIRED14)
#define ENG_LISTED (ENG_COUNT - 1u)

#define ENGINE_NAMES {"KIT", "BASS", "VA", "FM2", "STRINGS", "BRASS", "KEYS", "MIDI", "SUB", "ORGAN", "MALLETS", \
                      "ENSEMBLE", "FLUTE", "CHOIR", "-", "TEXTURE", "PIANO", "HORN", "ACID"}
/* .. by three letters: the mixer's strips and knobs, the header when the room is short */
#define ENGINE_SHORT {"KIT", "BAS", "VA", "FM2", "STR", "BRS", "KEY", "MID", "SUB", "ORG", "MAL", "ENS", "FLU", "CHO", \
                      "-", "TEX", "PNO", "HRN", "ACD"}

/* the kit's drum models (a kit sound's MODEL), stored in projects: append only. Five families (the MODEL picklist's
 * groups, drum_group): CLASSIC (0-20, engines/kit.c), ANALOG (21-33, circuit-style drums, engines/kit_analog.c), FM
 * DRUM (34-39, engines/kit_fm.c), MODAL (40-45, physical modal drums, engines/kit_modal.c) and FX (46-52, sound
 * effects, engines/kit_fx.c: 0.3.12; reworked in 0.4.0: DRUM_HORN, id 48, is the AIRHORN, and the horn it was is
 * the HORN engine); 0.5.7: CIRCUIT (53-66, component-level drum circuits ported from GPL-3.0 modules,
 * engines/kit_circuit.c; 0.5.9: its four hats, 67-70) */
typedef enum {
    DRUM_KICK, DRUM_SNARE, DRUM_CLAP, DRUM_CHAT, DRUM_OHAT, DRUM_SHAKER, DRUM_LTOM, DRUM_MTOM, DRUM_HTOM, DRUM_CONGA,
    DRUM_BONGO, DRUM_COWBELL, DRUM_CLAVE, DRUM_RIM, DRUM_TAMB, DRUM_TIMBALE, DRUM_GUIRO, DRUM_CABASA, DRUM_TRIANGLE,
    DRUM_WOODBLOCK, DRUM_SNAP,
    /* ANALOG (2026-11-29) */
    DRUM_THUMP, DRUM_BOOM, DRUM_KNOCK, DRUM_SMACK, DRUM_HANDS, DRUM_TOCK, DRUM_THUD, DRUM_CLANG, DRUM_CLACK,
    DRUM_RATTLE, DRUM_TIGHT, DRUM_LOOSE, DRUM_WASH,
    /* FM DRUM */
    DRUM_ZAP, DRUM_BEND, DRUM_SPARK, DRUM_CHIP, DRUM_GLASS, DRUM_SHEEN,
    /* MODAL */
    DRUM_SKIN, DRUM_SHELL, DRUM_TAUT, DRUM_SEEDS, DRUM_EDGE, DRUM_BRONZE,
    /* FX (0.3.12) */
    DRUM_LASER, DRUM_SIREN, DRUM_HORN, DRUM_RISER, DRUM_ARCADE, DRUM_ALARM, DRUM_IMPACT,
    /* CIRCUIT (0.5.7): the first kit's kick, snare, clap, tom, rim; the second kit's kick and snare */
    DRUM_PUNCH, DRUM_BITE, DRUM_SLAP, DRUM_SWOOP, DRUM_STICK, DRUM_PUCK, DRUM_SNIP,
    /* the second kit's tom; the third kit's kick, snare, clap, cowbell, tom and conga */
    DRUM_BONK, DRUM_BLOOM, DRUM_SHOT, DRUM_CROWD, DRUM_DONK, DRUM_PLUNK, DRUM_PALM,
    /* (0.5.9) the first kit's closed and open hat (its recording), the third kit's closed and open hat (its circuit) */
    DRUM_SNICK, DRUM_FIZZ, DRUM_CHICK, DRUM_SWISH,
    DRUM_COUNT
} drum_model_t;
#define DRUM_CLASSIC_N DRUM_THUMP     /* the first family's models: 0 .. DRUM_CLASSIC_N - 1 */
#define DRUM_ANALOG0 DRUM_THUMP
#define DRUM_FM0 DRUM_ZAP
#define DRUM_MODAL0 DRUM_SKIN
#define DRUM_FX0 DRUM_LASER
#define DRUM_CIRC0 DRUM_PUNCH
#define DRUM_FX_END DRUM_CIRC0        /* (the FX family's end: its models are DRUM_FX0 .. DRUM_FX_END - 1) */
enum { DRUM_GRP_CLASSIC, DRUM_GRP_ANALOG, DRUM_GRP_FM, DRUM_GRP_MODAL, DRUM_GRP_FX, DRUM_GRP_CIRCUIT, DRUM_GROUPS };
extern const char *const DRUM_GROUP_NAMES[DRUM_GROUPS];   /* the picklist's headings */
static inline uint32_t drum_group(uint32_t m)
{
    return m < DRUM_ANALOG0 ? DRUM_GRP_CLASSIC : m < DRUM_FM0 ? DRUM_GRP_ANALOG : m < DRUM_MODAL0 ? DRUM_GRP_FM
         : m < DRUM_FX0 ? DRUM_GRP_MODAL : m < DRUM_CIRC0 ? DRUM_GRP_FX : DRUM_GRP_CIRCUIT;
}
extern const char *const DRUM_NAMES[DRUM_COUNT];   /* short names (6 characters) for the screen */
extern const uint8_t DRUM_GM_NOTE[DRUM_COUNT];     /* the General MIDI percussion note a MIDI kit sends */
extern const uint8_t KIT_DEFAULT_MODELS[11];       /* a new kit's sounds, black key 1..11 */
/* choke groups: a hit of a model in group g > 0 fades out (~5 ms) the ringing voices of the same kit in group g
 * (the closed hat cuts the open hat). 0: none. Every family's hats share group 1: one kit has one hi-hat */
extern const uint8_t DRUM_CHOKE[DRUM_COUNT];

#define ENGINE_VOICE_BYTES 128u           /* slice 3: 64 -> 128 (VA, FM2 keep ramp targets) */

#define ENGINE_RATES 3u              /* voice rates: GROOVE_SR >> rsh, rsh 0..2 (44.1, 22.05, 11.03 kHz) */
#define ENGINE_CTL(rsh) (GROOVE_CTL >> (rsh))   /* a control tick in a voice's frames at its rate */

/* engine_note_t.legato: how the note came (voice/pool.c sets it). NONE a fresh voice (zeroed state), no other note of
 * the track sounding through its attack; HELD a fresh voice while another note of the track is held and past its
 * start (a legato group's later note: an organ's single-trigger percussion skips it; the notes of one chord all
 * come as NONE); SLIDE the voice that sounds, its state kept, moved to the new note (no new attack: BASS with GLIDE,
 * SUB LEGATO); RETRIG the voice that sounds, its state kept, a new attack from the pitch it had (SUB RETRIG: the
 * glide from the last note; the chain's envelopes restart from their level) */
enum { ENGINE_LEGATO_NONE, ENGINE_LEGATO_HELD, ENGINE_LEGATO_SLIDE, ENGINE_LEGATO_RETRIG };

typedef struct {
    uint8_t note, vel, accent;
    uint8_t kit, lane;                /* a kit sound (lane: which, 0..10), else a melodic note */
    uint8_t legato, rsv[2];           /* ENGINE_LEGATO_*; rsv[0] (0.5.9): the voice's track + 1 (0: not told), by
                                       * which the KIT's CIRCUIT hats lend their shared blocks (a block of the same
                                       * track's hat is the one this hit chokes); rsv[1] 0 */
    int32_t (*get)(const void *ctx, uint32_t pid);   /* a parameter's value for this note (locks applied) */
    const void *ctx;
    float (*getf)(const void *ctx, uint32_t pid);    /* the same unrounded (LFO moves between raw steps) */
    uint32_t rsh;                     /* the voice's rate: GROOVE_SR / 2^rsh (engine_note_rate sets these three) */
    float sr, dt;                     /* that rate in Hz, and its sample period 1 / sr */
    float pitch;                      /* the track's PITCH + FINE in semitones (locks and LFOs in): see below */
    float rel;                        /* the chain's amp REL, ms (0: not given): ENGINE_REL_MS below */
} engine_note_t;

/* The amp envelope is the chain's, its release too (0.2.18). An engine with a breath or a bow of its own (BRASS, FLUTE,
 * CHOIR, bowed STRINGS) lets it go no faster than the chain fades: its own release (a T60, ms) is the instrument's
 * natural one or three times the amp REL, whichever is longer. Its two-stage breath has then fallen 3 dB half way
 * through the chain's release and 8 dB at its end: the level heard is the chain's envelope, the tone darkens under
 * it as a player's does letting a note go, and REL is heard over its whole range. Read at the note-on (and when
 * the control hook runs): a REL turned under a held note counts from the next one */
#define ENGINE_REL_MS(n, natural) ((n)->rel * 3.0f > (natural) ? (n)->rel * 3.0f : (natural))

/* The struck and plucked engines (0.5.0: BASS, KEYS, PIANO, MALLETS, plucked STRINGS) have no release of their own
 * either: the amp REL is their release over its whole range. At the note-off their damper (a T60) is the one their
 * own knob held at its default, scaled by REL against the REL the engine's track starts with (the registry's 152 ms;
 * PIANO's start 517 ms): engine_rel_q is that ratio (1 when the note gives no REL). So a track at its start values
 * plays as it did to the bit, a short REL stops the string, tine or bar the way a hand or a felt does (the upper
 * partials first, never a click: every damper eases its loop gain or rate), and a long one lets it ring out at the
 * instrument's own decay (a damper is never slower than the note was dying already). Read at the note-on, as the
 * breath engines read theirs: a REL turned under a held note counts from the next one */
float engine_rel_q(const engine_note_t *n, uint32_t engine);
/* the damper a struck or plucked engine's track has at the note-off, for the migration of an old project (0.5.0,
 * core.c old_migrate) and engine_rel_q: t_def the damper's T60 at the start REL rel_def (ms); cap the instrument's
 * own ring after the note-off where it is shorter (a plucked string's: STRINGS; else a large number); old the knob
 * a project from before 0.5.0 held in slot (BASS RELEASE, KEYS RELEASE, PIANO RELEASE, MALLETS DAMP: its curve, to
 * read the stored value; NULL: plucked STRINGS, which had none). p: the track's values (STRINGS' MODE and DECAY).
 * 0: the engine's release is the chain's alone (every other engine, and bowed STRINGS) */
typedef struct {
    float t_def, rel_def, cap;
    const param_def_t *old;
    uint32_t slot;
} engine_damp_t;
int engine_damp(uint32_t engine, const int16_t *p, engine_damp_t *d);
/* an old track's release in the new terms: the amp REL (raw) whose release (the chain's envelope at REL, over the
 * damper at t_def x REL / rel_def) carries the energy the old one did (the envelope at ra_ms over a damper of
 * t_old ms), its D CRV dcrv. Raw 0..127 */
int32_t engine_rel_match(const engine_damp_t *d, float ra_ms, float t_old, float dcrv);

/* The track's tuning (engine_note_t.pitch, 2026-11-30): the pool works out the track's PITCH (-24..+24 semitones,
 * unrounded: an LFO on it is a vibrato) plus FINE / 100 for the voice's lane at its note-on and at every control
 * tick its hook runs (the hook's skip re-runs while it moves: voice/pool.c eng_gen). Every engine adds it to its
 * note wherever it makes its pitch: at the note-on, and in its control hook the way it takes its own tuning or
 * glide (a new increment or rotation for the next call: phase continuous, stepped once a tick at most, as a glide
 * steps; a delay-line engine's period eases there). A kit voice takes it at its hit, on each model's TUNE
 * (kit_tune: Hz scaled, semitones added). 0: the engine as it always was. */

/* What a note-on may ask besides parameters (0.3.12), through the note's get / getf with an id past the registry's
 * 128: the tempo and the bar, for a sound whose length is in beats (the KIT's FX family: kit_fx.c). The pool answers
 * (voice/pool.c ctx_getf) with seq_spp (frames a 16th at the full rate: the project's tempo while stopped, the clock's
 * on EXT) and seq_bar (the playing pattern's bar in 16ths); a caller that knows neither answers 0 or anything out of
 * range, and the engine takes 120 BPM in 4/4. Read at the note-on only: the render's timing is untouched */
#define ENGINE_Q_STEP 128u
#define ENGINE_Q_BAR 129u

extern const float ENGINE_SR[ENGINE_RATES];   /* GROOVE_SR, its half, its quarter (exact: powers of two) */
extern const float ENGINE_DT[ENGINE_RATES];   /* 1 / each */
void engine_note_rate(engine_note_t *n, uint32_t rsh);   /* rsh (clamped to 0..2), sr, dt */

typedef struct {
    const char *name;
    void (*note_on)(void *voice, const engine_note_t *n);
    void (*note_off)(void *voice);
    int (*render)(void *voice, float *out, uint32_t n);
} engine_ops_t;

typedef void (*engine_control_fn)(void *voice, const engine_note_t *n);

const engine_ops_t *engine_ops(uint32_t engine);   /* never NULL (an unknown id: the test voice) */
engine_control_fn engine_control(uint32_t engine);   /* the engine's control hook (above), NULL: none */

/* The post hook (optional, per track, after the voices: docs/DESIGN.md § Engines): an engine whose sound needs one
 * process over the track's sum rather than one per voice (ENSEMBLE's three-phase ensemble, ORGAN's scanner vibrato)
 * gives one. The mix (core/mix.c mix_tracks, on the core of the track's group, once a block, before the track's
 * inserts: so its code, like an engine's, touches only its own memory) runs it on the
 * track's mono voice sum at the full rate (ENGINE_SR[0]: the pool has brought lowered voices back up): x holds n
 * frames (n <= GROOVE_BLOCK) in, and comes back as the left channel; y (n frames, written whole) the right. mem is
 * the track's ENGINE_POST_BYTES (word aligned, the pool: MIX_MEM_BYTES has one per track), state and line in one;
 * reset makes it silent (boot, a load, the track's engine changed to this one). get reads the track's live value
 * of a parameter id (the base or the track lane's lock, plus the LFOs: the control rate, once a block), ctx its
 * context. run returns 1 while it still sounds: once the voices have stopped the mix keeps calling it with x zeroed
 * until it returns 0 (its tail). pm: its cost, per mille of one core, a track (tools/bench.sh). No allocation, no
 * locks, bounded work; float only, the same rules as render */
#define ENGINE_POST_BYTES 568u         /* the biggest block to the byte (ENSEMBLE's 568; ORGAN's 536): each engine's
                                       * fits-check; 12 of them in MIX_MEM_BYTES */
typedef float (*engine_getf_fn)(const void *ctx, uint32_t pid);
typedef struct {
    void (*reset)(void *mem);
    int (*run)(void *mem, float *x, float *y, uint32_t n, engine_getf_fn get, const void *ctx);
    uint16_t pm;
} engine_post_t;
const engine_post_t *engine_post(uint32_t engine);   /* NULL: the engine has none */

/* An engine's own start for the chain (0.2.21, docs/DESIGN.md § Per-track voice chain): the chain's values a track
 * starts from when it gets the engine, where the engine names them (a parameter id of the chain and its raw value);
 * every other id starts at the registry's default as before. PIANO names the amp REL: long enough for its damper
 * and its note-off noise to be heard under it (the registry's 152 ms cuts a note 60 ms after the key). The project
 * applies it (seq/project.c project_set_engine): a value the user moved off the engine's start is kept across an
 * engine change, and a saved project loads as saved */
typedef struct { uint8_t pid; int16_t raw; } engine_start_t;
const engine_start_t *engine_start(uint32_t engine, uint32_t *n);   /* n of them (0: none: never NULL then read) */
void engine_register_params(void);                 /* every engine's parameter tables into the registry */
