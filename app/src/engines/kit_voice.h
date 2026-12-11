/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The KIT's voice, shared by its six families' files (kit.c CLASSIC, kit_analog.c, kit_fm.c, kit_modal.c, kit_fx.c,
 * kit_circuit.c): a
 * 24-byte head every model uses the same way, then a union each family lays out for itself (KIT_U_BYTES, checked in
 * each file). Private to the KIT: nothing outside engines/kit*.c includes it. */
#pragma once
#include "kit.h"
#include "dsp_kit.h"
#include "../voice/gmath.h"

#define KIT_SILENT 1e-4f              /* -80 dB: the voice is done (was -94: tails rang on, inaudible, for CPU) */

typedef struct {                      /* KICK */
    float ph, inc, pe, pk, pamt;      /* body phase, base increment, pitch envelope, its decay, sweep depth */
    float ce, clp, clc, clvl;         /* click envelope, its low-pass state and coefficient, level */
    float knock, cek;                 /* the knock's level; the click's decay (TONE lengthens it at the dark end) */
    uint32_t hold;                    /* samples left at full level */
} kick_t;

typedef struct {                      /* SNARE */
    float ph1, ph2, inc, be, bk;      /* two shell modes, the shell's envelope and decay */
    float pe, pamt;                   /* the pitch drop (and the crack's envelope) */
    float hs, hc, ls, lc;             /* wires: high-pass state / coefficient, low-pass state / coefficient */
    float crack;
} snare_t;

typedef struct {                      /* CLAP: aux = bursts left, u16 = burst spacing (samples) */
    dsp_bp_t bp;
    float be, bk;                     /* the burst envelope */
    uint32_t cnt;                     /* samples to the next burst */
    float prev, snap, tail, gain;
} clap_t;

typedef struct {                      /* HAT: the six squares' 16-bit phases and increments (SPREAD and TUNE in them) */
    uint16_t ph[6], inc[6];
    dsp_bp_t bp;
    float hs, mg, ng, te;             /* high-pass state; metal and noise gains; the stick's envelope (from TICK) */
} hat_t;

typedef struct {                      /* NOISE: u16 = tick period (0: random beads) */
    dsp_bp_t bp;
    float ae, ak;                     /* attack: amplitude is env * (1 - ae) */
    float bead, grain;
    uint32_t cnt;
    float prev, air;
    float bk, bch;                    /* a bead's decay and its chance a frame (GRAIN past its top: sparser, shorter) */
} noise_t;

typedef struct {                      /* MODAL: mode 1's envelope is the voice's; aux = click 0..255, u16 = pitch decay */
    float ph1, inc1, ph2, inc2, e2, k2, ph3, inc3, e3, k3;
    float pe, pamt, cg;               /* (cg: the stick's level) */
} modal_t;

typedef struct {
    float env, k;                     /* the main envelope (it carries the velocity) and its per-sample decay */
    uint32_t rng;
    uint8_t model, aux;
    uint16_t u16;
    uint8_t rsh, rsv[3];              /* the voice's rate (engine.h): the loops' fixed constants follow it */
    float sr;
    union {
        kick_t kick;
        snare_t sn;
        clap_t clap;
        hat_t hat;
        noise_t nz;
        modal_t md;
        float f[(ENGINE_VOICE_BYTES - 24u) / 4u];   /* (the new families' layouts) */
    } u;
} kit_voice_t;

typedef char grv_kit_voice_fits[sizeof(kit_voice_t) <= ENGINE_VOICE_BYTES ? 1 : -1];

/* the parameter tables' rows (kit_tables.c and the families' files): exponential knobs have 128 steps; a
 * default's raw value is 127 * ln(def / lo) / ln(hi / lo) */
#define HZ(nm, d, lo, hi) {nm, 0, 127, d, PF_HZ, PC_EXP, 0, 0, 0, lo, hi}
#define MS(nm, d, lo, hi) {nm, 0, 127, d, PF_MS, PC_EXP, 0, 0, 0, lo, hi}
#define PCT(nm, d) {nm, 0, 100, d, PF_PCT, PC_LIN, 0, 0, 0, 0.0f, 1.0f}
#define QX(nm, d, lo, hi) {nm, 0, 127, d, PF_PCT, PC_EXP, 0, 0, 0, lo, hi}   /* a filter's Q, shown as a % */
#define ST(nm, mn, mx, d) {nm, mn, mx, d, PF_ST, PC_LIN, 0, 0, 0, (float)(mn), (float)(mx)}
#define INT(nm, mn, mx, d) {nm, mn, mx, d, PF_INT, PC_LIN, 0, 0, 0, (float)(mn), (float)(mx)}
/* a widened knob whose unit would not say what plays at its ends (kit_kw past lo..hi): shown as a plain % or +-100 */
#define HZW(nm, d, lo, hi) {nm, 0, 127, d, PF_HZ, PC_EXP, 0, PF_PLAIN, 0, lo, hi}
#define MSW(nm, d, lo, hi) {nm, 0, 127, d, PF_MS, PC_EXP, 0, PF_PLAIN, 0, lo, hi}
#define STW(nm, mn, mx, d) {nm, mn, mx, d, PF_ST, PC_LIN, 0, PF_PLAIN, 0, (float)(mn), (float)(mx)}

#define KIT_U_BYTES (ENGINE_VOICE_BYTES - 24u)   /* the union's room */
typedef char grv_kit_head[sizeof(kit_voice_t) == ENGINE_VOICE_BYTES ? 1 : -1];

/* a parameter's physical value (locks applied) by its model's table (kit_tables.c), and its raw value */
float kit_kp(const engine_note_t *n, uint32_t m, uint32_t i);
/* the track's tuning on a model's TUNE (parameter 0, engine_note_t.pitch: kit_kp applies it): semitones added, Hz
 * scaled; down to two octaves under the knob's range, up to its top (the region the kit's tests hold stable) */
float kit_tune(const param_def_t *d, float x, float st);
/* a widened knob's value (kit_tables.c): the default exactly as kit_kp, the ends lo / hi of the range further out
 * (fractions of the registered range; 0: that end as registered). Note-on only */
float kit_kw(const engine_note_t *n, uint32_t m, uint32_t i, float lo, float hi);
static inline int32_t kit_raw(const engine_note_t *n, uint32_t i) { return n->get(n->ctx, pid_drum(i)); }

/* a per-hit humanise factor around 1 (amt: its full spread) */
static inline float kit_vary(uint32_t *r, float amt) { return 1.0f + amt * (dsp_rand01(r) - 0.5f); }

/* note-on maths out of line (kit_tables.c): fastmath's and dsp_kit.h's helpers are static inline, and dozens of
 * call sites in the newer families' note-ons would each carry a copy (flash, not speed: note-on runs once a hit) */
float kit_t60(float ms, float sr);
float kit_tau(float ms, float sr);
float kit_lp1(float hz, float sr);
/* (0.4.3) four of them are the shared copies (voice/gmath.c): kit_tables.c's were the same code to the byte, or a jump
 * there (the flash pass's) */
#define kit_pow gm_powf
#define kit_exp2 gm_exp2f
#define kit_sqrt gm_sqrtf
#define kit_rsqrt gm_rsqrtf
void kit_bp_set(dsp_bp_t *f, float hz, float q, float sr);
float kit_bp_gain(float hz, float q, float sr);

/* the families past CLASSIC: note-on fills the voice (its head's model, rsh, sr and rng already set; g the level,
 * 0.82 or 1 accented; hv how hard, 0.45..1), render adds n frames and says whether it still sounds. Flash code */
void kan_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv);
int kan_run(kit_voice_t *v, float *out, uint32_t n);
void kfm_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv);
int kfm_run(kit_voice_t *v, float *out, uint32_t n);
void kmd_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv);
int kmd_run(kit_voice_t *v, float *out, uint32_t n);
void kfx_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv);
int kfx_run(kit_voice_t *v, float *out, uint32_t n);
void kfx_off(kit_voice_t *v);         /* the note let go (a held model's release; nothing on the others) */
/* their parameter tables (kit_tables.c joins them into KIT_TABLES) */
extern const param_def_t KAN_TABLES[DRUM_FM0 - DRUM_ANALOG0][KIT_PARAMS];
extern const param_def_t KFM_TABLES[DRUM_MODAL0 - DRUM_FM0][KIT_PARAMS];
extern const param_def_t KMD_TABLES[DRUM_FX0 - DRUM_MODAL0][KIT_PARAMS];
/* (the FX family's, each model its own count: KFX_N) */
extern const param_def_t KFX_LASER[12], KFX_SIREN[12], KFX_AIRHORN[11], KFX_RISER[10], KFX_ARCADE[12], KFX_ALARM[10],
    KFX_IMPACT[10];
extern const uint8_t KFX_N[DRUM_FX_END - DRUM_FX0];
/* the CIRCUIT family (kit_circuit.c): eight knobs a model, one loop a model */
void kci_on(kit_voice_t *v, const engine_note_t *n, uint32_t m, float g, float hv);
int kci_run(kit_voice_t *v, float *out, uint32_t n);
extern const param_def_t KCI_TABLES[DRUM_COUNT - DRUM_CIRC0][KIT_PARAMS];
/* (0.5.9) the third kit's hats' shared blocks (kit_circuit.c), all given back: kit_seed_reset */
void kci_reset(void);
