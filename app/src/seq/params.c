/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "params.h"
#include "fastmath.h"

static const struct { uint8_t first, n, key; } GROUP[PG_COUNT] = {
    {PID_ENGINE, 16, PK_ENGINE}, {PID_FILTER, 8, PK_NONE}, {PID_FENV, 8, PK_NONE}, {PID_AENV, 8, PK_NONE},
    {PID_LFO1, 8, PK_NONE}, {PID_LFO2, 8, PK_NONE}, {PID_LFO3, 8, PK_NONE}, {PID_INS1, 8, PK_FX},
    {PID_INS2, 8, PK_FX}, {PID_MIX, 8, PK_NONE}, {PID_TRACK, 24, PK_NONE}, {PID_DRUM, 8, PK_DRUM},
    {PID_KIT, 8, PK_NONE},
};

/* the tables: unkeyed groups one each; keyed ones one per key (the two insert slots share the FX tables) */
static const param_def_t *plain[PG_COUNT];
static uint8_t plain_n[PG_COUNT];
static const param_def_t *keyed[3][PARAM_KEYS];   /* [PK_ENGINE - 1 .. PK_DRUM - 1][key] */
static uint8_t keyed_n[3][PARAM_KEYS];

void params_reset(void)
{
    uint32_t g, k;
    for (g = 0; g < PG_COUNT; g++) {
        plain[g] = 0;
        plain_n[g] = 0;
    }
    for (g = 0; g < 3u; g++)
        for (k = 0; k < PARAM_KEYS; k++) {
            keyed[g][k] = 0;
            keyed_n[g][k] = 0;
        }
}

int params_register(uint32_t group, uint32_t key, const param_def_t *defs, uint32_t n)
{
    if (group >= PG_COUNT || n > (group == PG_DRUM ? PID_DRUM_N : GROUP[group].n) || (n && !defs))
        return -1;
    if (GROUP[group].key == PK_NONE) {
        plain[group] = defs;
        plain_n[group] = (uint8_t)n;
    } else {
        if (key >= PARAM_KEYS)
            return -1;
        keyed[GROUP[group].key - 1u][key] = defs;
        keyed_n[GROUP[group].key - 1u][key] = (uint8_t)n;
    }
    return 0;
}

uint32_t params_group(uint32_t id)
{
    uint32_t g;
    if (pid_drum_k(id) >= 8)          /* (a drum model's 9-12, among the KIT group's ids) */
        return PG_DRUM;
    for (g = PG_COUNT; g-- > 0;)
        if (id >= GROUP[g].first)
            return g;
    return 0;
}

uint32_t params_first(uint32_t group) { return group < PG_COUNT ? GROUP[group].first : 0u; }
uint32_t params_size(uint32_t group) { return group < PG_COUNT ? GROUP[group].n : 0u; }

const param_def_t *params_def(const param_sel_t *sel, uint32_t id)
{
    uint32_t g, i, key = 0;
    if (id == KP_MODEL)               /* (a kit sound's MODEL: the KIT table's first entry, no id of its own) */
        return plain_n[PG_KIT] ? &plain[PG_KIT][0] : 0;
    if (id >= PID_COUNT)
        return 0;
    g = params_group(id);
    i = g == PG_DRUM ? (uint32_t)pid_drum_k(id) : id - GROUP[g].first;
    if (GROUP[g].key == PK_NONE)
        return i < plain_n[g] ? &plain[g][i] : 0;
    if (!sel)
        return 0;
    key = GROUP[g].key == PK_ENGINE ? sel->engine : GROUP[g].key == PK_DRUM ? sel->drum : sel->ins[g == PG_INS2];
    if (key >= PARAM_KEYS || i >= keyed_n[GROUP[g].key - 1u][key])
        return 0;
    return &keyed[GROUP[g].key - 1u][key][i];
}

int32_t params_clamp(const param_def_t *d, int32_t v) { return v < d->min ? d->min : v > d->max ? d->max : v; }

int32_t params_step(const param_def_t *d, int32_t v, int32_t det)
{
    int32_t span = d->max - d->min, k = 1;
    if (span >= 1000)                  /* a detent is about 1/250 of the range: a wide one goes in bigger steps */
        k = span / 250;
    else if (span > 400)
        k = 2;
    return params_clamp(d, v + det * k);
}

float params_unit(const param_def_t *d, int32_t v)
{
    if (d->max <= d->min)
        return 0.0f;
    return (float)(params_clamp(d, v) - d->min) / (float)(d->max - d->min);
}

float params_phys(const param_def_t *d, int32_t v) { return params_physf(d, (float)v); }

float params_physf(const param_def_t *d, float v)
{
    if (d->fmt == PF_RATE) {          /* (the free half only: a division reads 0) */
        float u = d->max > 0 ? fm_clampf(v / (float)d->max, 0.0f, 1.0f) : 0.0f;
        return v < 0.0f || d->lo <= 0.0f ? 0.0f : d->lo * fm_powf(d->hi / d->lo, u);
    }
    float u = d->max > d->min ? fm_clampf((v - (float)d->min) / (float)(d->max - d->min), 0.0f, 1.0f) : 0.0f;
    if (d->curve == PC_EXP && d->lo > 0.0f && d->hi > 0.0f)
        return d->lo * fm_powf(d->hi / d->lo, u);
    if (d->curve == PC_SQR)
        u *= u;
    return d->lo + (d->hi - d->lo) * u;
}

uint32_t params_cc_value(const param_def_t *d, int32_t v)
{
    if (d->max <= d->min)
        return 0;
    return (uint32_t)((params_clamp(d, v) - d->min) * 127 / (d->max - d->min));
}

void params_int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

void params_note_text(int32_t note, char *b)
{
    static const char NAME[12][3] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const char *s;
    if (note < 0 || note > 127) {
        b[0] = '-', b[1] = '-', b[2] = 0;
        return;
    }
    for (s = NAME[note % 12]; *s;)
        *b++ = *s++;
    params_int_text(note / 12 - 1, b);   /* MIDI 60 = C4 */
}

static char *cat(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

void params_format(const param_def_t *d, int32_t v, char *out)
{
    char *e = out;
    int32_t i;
    v = params_clamp(d, v);
    out[0] = 0;
    if (d->fmt == PF_INT && d->labels && v == d->min) {   /* (its minimum's name: GATE SWING's TRACK) */
        for (i = 0; i < 7 && d->labels[0][i]; i++)
            out[i] = d->labels[0][i];
        out[i] = 0;
        return;
    }
    if (d->flags & PF_PLAIN) {        /* (what plays is past the unit's numbers: say where the knob is, not a unit) */
        int32_t h = d->min < 0 ? (d->max > -d->min ? d->max : -d->min) : d->max - d->min;
        if (d->min < 0 && v > 0)
            *e++ = '+';
        params_int_text((d->min < 0 ? v : v - d->min) * 100 / (h > 0 ? h : 1), e);
        if (d->min >= 0) {
            for (; *e; e++)
                ;
            cat(e, "%");
        }
        return;
    }
    switch (d->fmt) {
    case PF_PCT:
        params_int_text((v - d->min) * 100 / (d->max > d->min ? d->max - d->min : 1), out);
        for (e = out; *e; e++)
            ;
        cat(e, "%");
        break;
    case PF_BIP:
    case PF_ST:
        if (v > 0)
            *e++ = '+';
        params_int_text(v, e);
        break;
    case PF_PAN:
        if (v == 0) {
            cat(out, "C");
        } else {
            *e++ = v < 0 ? 'L' : 'R';
            params_int_text(v < 0 ? -v : v, e);
        }
        break;
    case PF_ENUM:
        if (d->labels) {
            const char *s = d->labels[v - d->min];
            for (i = 0; i < 7 && s[i]; i++)
                out[i] = s[i];
            out[i] = 0;
        } else {
            params_int_text(v, out);
        }
        break;
    case PF_ONOFF:
        cat(out, v ? "ON" : "OFF");
        break;
    case PF_VOWEL:
        out[0] = "AEIOU"[d->max > d->min ? ((v - d->min) * 4 + (d->max - d->min) / 2) / (d->max - d->min) : 0];
        out[1] = 0;
        break;
    case PF_NOTE:
        params_note_text(v, out);
        break;
    case PF_DEST:                     /* (the UI shows the destination's name: nav.c) */
        if (v < 0) {
            cat(out, "OFF");
        } else {
            out[0] = '#';
            params_int_text(v, out + 1);
        }
        break;
    case PF_MS: {
        int32_t ms = (int32_t)(params_phys(d, v) + 0.5f);
        if (ms >= 10000) {
            params_int_text(ms / 1000, out);
            for (e = out; *e; e++)
                ;
            cat(e, "s");
        } else {
            params_int_text(ms, out);
            for (e = out; *e; e++)
                ;
            if (ms < 1000)
                cat(e, "ms");
        }
        break;
    }
    case PF_RATE:
        if (v < 0) {
            const char *s = d->labels ? d->labels[v - d->min] : "SYNC";
            for (i = 0; i < 7 && s[i]; i++)
                out[i] = s[i];
            out[i] = 0;
            break;
        }
        /* fall through - free Hz */
    case PF_HZ: {
        float f = params_phys(d, v);
        int32_t hz = (int32_t)(f + 0.5f);
        if (f < 9.95f) {               /* slow LFO rates: one decimal (two below 1 Hz) */
            int32_t c = (int32_t)(f * 100.0f + 0.5f);
            params_int_text(c / 100, out);
            for (e = out; *e; e++)
                ;
            *e++ = '.';
            *e++ = (char)('0' + c / 10 % 10);
            if (f < 0.995f)
                *e++ = (char)('0' + c % 10);
            *e = 0;
        } else if (hz >= 1000) {
            params_int_text(hz / 1000, out);
            for (e = out; *e; e++)
                ;
            *e++ = '.';
            *e++ = (char)('0' + hz / 100 % 10);
            cat(e, "k");
        } else {
            params_int_text(hz, out);
        }
        break;
    }
    default:
        params_int_text(v, out);
        break;
    }
}
