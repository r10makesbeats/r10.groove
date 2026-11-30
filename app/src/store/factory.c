/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The factory presets (read only, in the image): 8 sounds per sound engine (slice 3's engines append theirs here) and 4 kits, for hip hop. Each lists only
 * what differs from the registered defaults (the engines' tables, voice/chain.c, engines/kit_tables.c), as raw
 * values: an exponential knob's raw value is 127 * ln(v / lo) / ln(hi / lo) (AMP ENV DEC / REL: 1..20000 ms, so
 * 64 is about 150 ms, 77 400 ms, 89 1 s, 98 2 s; ATK: 0.5..10000 ms, 52 about 30 ms, 77 200 ms, 93 700 ms; CUTOFF
 * 20 Hz..18 kHz: 60 about 500 Hz, 76 1.2 kHz, 86 2 kHz, 103 5 kHz, 112 8 kHz). Generic names only. The modelled
 * instruments stay in their clean, played-well region; no preset leans on dirt (FX do that). */
#include "preset.h"
#include "../engines/engine.h"
#include "../engines/bass.h"
#include "../engines/va.h"
#include "../engines/fm2.h"
#include "../engines/strings.h"
#include "../engines/brass.h"
#include "../engines/keys.h"
#include "../engines/sub.h"
#include "../engines/organ.h"
#include "../engines/mallets.h"
#include "../engines/ensemble.h"
#include "../engines/flute.h"
#include "../engines/choir.h"
#include "../engines/wavetable.h"
#include "../engines/texture.h"
#include "../voice/chain.h"

#define P(id, v) {(uint8_t)((id) + 1u), (int16_t)(v)}
#define E(i, v) P(PID_ENGINE + (i), v)
#define FLT(i, v) P(PID_FILTER + (i), v)
#define FE(i, v) P(PID_FENV + (i), v)
#define AE(i, v) P(PID_AENV + (i), v)
#define L1(i, v) P(PID_LFO1 + (i), v)
#define D(i, v) P(PID_DRUM + (i), v)
#define LV(v) P(KP_LEVEL, v)
#define PN(v) P(KP_PAN, v)

const factory_sound_t FACTORY_SOUNDS[] = {
    /* BASS: the string bass model, played low (the track's notes sit around C2) */
    {"DEEP RND", ENG_BASS, {E(BASS_STYLE, BASS_FINGER), E(BASS_BRIGHT, 22), E(BASS_PLUCK, 50), E(BASS_PICKUP, 10),
                            E(BASS_TONE, 58), E(BASS_MUTE, 8), E(BASS_NOISE, 8), E(BASS_DECAY, 95),
                            E(BASS_RELEASE, 55), E(BASS_VELO, 30), FLT(CH_CUTOFF, 93)}},
    {"SLAP", ENG_BASS, {E(BASS_STYLE, BASS_SLAP), E(BASS_BRIGHT, 70), E(BASS_PLUCK, 18), E(BASS_PICKUP, 65),
                        E(BASS_TONE, 105), E(BASS_NOISE, 30), E(BASS_DECAY, 78), E(BASS_VELO, 75)}},
    {"PICKED", ENG_BASS, {E(BASS_STYLE, BASS_PICK), E(BASS_BRIGHT, 58), E(BASS_PLUCK, 25), E(BASS_PICKUP, 55),
                          E(BASS_TONE, 92), E(BASS_NOISE, 22), E(BASS_DECAY, 82)}},
    {"PALM MUT", ENG_BASS, {E(BASS_STYLE, BASS_PICK), E(BASS_MUTE, 70), E(BASS_BRIGHT, 40), E(BASS_TONE, 70),
                            E(BASS_DECAY, 70), E(BASS_RELEASE, 40)}},
    {"DUB SUB", ENG_BASS, {E(BASS_STYLE, BASS_FINGER), E(BASS_BRIGHT, 10), E(BASS_PLUCK, 60), E(BASS_PICKUP, 0),
                           E(BASS_TONE, 40), E(BASS_NOISE, 4), E(BASS_DECAY, 105), E(BASS_RELEASE, 70),
                           FLT(CH_CUTOFF, 80)}},
    {"SLIDE", ENG_BASS, {E(BASS_STYLE, BASS_FINGER), E(BASS_GLIDE, 55), E(BASS_BRIGHT, 38), E(BASS_PLUCK, 40),
                         E(BASS_DECAY, 100)}},
    {"WOODY", ENG_BASS, {E(BASS_STYLE, BASS_FINGER), E(BASS_BRIGHT, 48), E(BASS_PLUCK, 30), E(BASS_PICKUP, 25),
                         E(BASS_TONE, 68), E(BASS_NOISE, 45), E(BASS_DECAY, 62), E(BASS_MUTE, 15),
                         E(BASS_RELEASE, 68)}},
    {"POPPED", ENG_BASS, {E(BASS_STYLE, BASS_SLAP), E(BASS_BRIGHT, 55), E(BASS_TONE, 88), E(BASS_MUTE, 22),
                          E(BASS_DECAY, 66), E(BASS_PICKUP, 45)}},

    /* VA: leads, pads, basses (the bass ones an octave down: the track's notes sit around C4) */
    {"SAW LEAD", ENG_VA, {E(VA_WAVE1, VA_SAW), E(VA_WAVE2, VA_SAW), E(VA_MIX, 50), E(VA_DETUNE, 12),
                          FLT(CH_CUTOFF, 100), FLT(CH_RESO, 22), FLT(CH_ENVAMT, 25), FE(CH_DEC, 72), AE(CH_REL, 60)}},
    {"SQR LEAD", ENG_VA, {E(VA_WAVE1, VA_PULSE), E(VA_WAVE2, VA_PULSE), E(VA_SHAPE, 30), E(VA_OCT2, 1),
                          E(VA_MIX, 25), FLT(CH_CUTOFF, 96), FLT(CH_RESO, 15), AE(CH_REL, 58)}},
    {"WARM PAD", ENG_VA, {E(VA_WAVE1, VA_SAW), E(VA_WAVE2, VA_SAW), E(VA_MIX, 50), E(VA_DETUNE, 18),
                          FLT(CH_CUTOFF, 74), FLT(CH_RESO, 10), AE(CH_ATK, 88), AE(CH_DEC, 95), AE(CH_SUS, 85),
                          AE(CH_REL, 96), L1(CH_DEPTH, 12), L1(CH_RATE, 30)}},
    {"SUB BASS", ENG_VA, {E(VA_WAVE1, VA_SINE), E(VA_MIX, 0), E(VA_SUB, 45), E(VA_OCT, -1), FLT(CH_CUTOFF, 66),
                          AE(CH_DEC, 80), AE(CH_SUS, 80), AE(CH_REL, 48)}},
    {"SQUELCH", ENG_VA, {E(VA_WAVE1, VA_SAW), E(VA_MIX, 0), E(VA_OCT, -1), FLT(CH_CUTOFF, 45), FLT(CH_RESO, 68),
                         FLT(CH_ENVAMT, 55), FE(CH_DEC, 62), AE(CH_DEC, 72), AE(CH_SUS, 60), AE(CH_REL, 45)}},
    {"SYNC LD", ENG_VA, {E(VA_WAVE1, VA_SAW), E(VA_WAVE2, VA_SAW), E(VA_SYNC, 1), E(VA_SEMI2, 7), E(VA_MIX, 70),
                         FLT(CH_CUTOFF, 108), FLT(CH_ENVAMT, 20), FE(CH_DEC, 70), AE(CH_REL, 60)}},
    {"PLUCK", ENG_VA, {E(VA_WAVE1, VA_SAW), E(VA_WAVE2, VA_PULSE), E(VA_MIX, 40), E(VA_DETUNE, 10),
                       FLT(CH_CUTOFF, 52), FLT(CH_ENVAMT, 55), FE(CH_DEC, 62), AE(CH_DEC, 66), AE(CH_SUS, 0),
                       AE(CH_REL, 62)}},
    {"WOBBLE", ENG_VA, {E(VA_WAVE1, VA_SAW), E(VA_WAVE2, VA_SAW), E(VA_DETUNE, 6), E(VA_OCT, -1), E(VA_SUB, 30),
                        FLT(CH_CUTOFF, 58), FLT(CH_RESO, 40), L1(CH_DEPTH, 55), L1(CH_RATE, 62), AE(CH_REL, 50)}},

    /* FM2: bells, basses, keys. C RAT / M RAT are indices (fm2.c: C 1 = x1; M 2 = x1, 3 = x2, 4 = x3 ...) */
    {"BELL", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 4), E(FM2_MFINE, 50), E(FM2_INDEX, 22), E(FM2_ENVAMT, 55),
                       E(FM2_EDEC, 92), E(FM2_VEL, 60), AE(CH_DEC, 104), AE(CH_SUS, 0), AE(CH_REL, 92)}},
    {"GLASS", ENG_FM2, {E(FM2_CRATIO, 2), E(FM2_MRATIO, 9), E(FM2_INDEX, 14), E(FM2_ENVAMT, 35), E(FM2_EDEC, 66),
                        E(FM2_KEY, -20), E(FM2_OCT, -1), AE(CH_DEC, 98), AE(CH_SUS, 0), AE(CH_REL, 88)}},
    {"FM BASS", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 2), E(FM2_INDEX, 30), E(FM2_ENVAMT, 50), E(FM2_EDEC, 55),
                          E(FM2_FEEDBK, 35), E(FM2_OCT, -1), AE(CH_DEC, 76), AE(CH_SUS, 55), AE(CH_REL, 45)}},
    {"MARIMBA", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 5), E(FM2_INDEX, 18), E(FM2_ENVAMT, 50), E(FM2_EDEC, 40),
                          AE(CH_DEC, 70), AE(CH_SUS, 0), AE(CH_REL, 55)}},
    {"GROWL", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 2), E(FM2_INDEX, 45), E(FM2_ENVAMT, 10), E(FM2_FEEDBK, 55),
                        E(FM2_MWAVE, FM2_HALF), E(FM2_OCT, -1), L1(CH_DEST, PID_ENGINE + FM2_INDEX), L1(CH_DEPTH, 35),
                        L1(CH_RATE, 58), AE(CH_SUS, 90), AE(CH_REL, 48)}},
    {"FM HORN", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 2), E(FM2_INDEX, 24), E(FM2_ENVAMT, 35), E(FM2_EATK, 62),
                          E(FM2_EDEC, 72), E(FM2_ESUS, 55), AE(CH_ATK, 48), AE(CH_REL, 62)}},
    {"MUSICBOX", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 8), E(FM2_INDEX, 10), E(FM2_ENVAMT, 30), E(FM2_EDEC, 50),
                           E(FM2_KEY, -30), E(FM2_OCT, 1), AE(CH_DEC, 92), AE(CH_SUS, 0), AE(CH_REL, 80)}},
    {"FM ORGAN", ENG_FM2, {E(FM2_CRATIO, 1), E(FM2_MRATIO, 3), E(FM2_INDEX, 16), E(FM2_ENVAMT, 0), E(FM2_ESUS, 100),
                           E(FM2_VEL, 10), AE(CH_ATK, 30), AE(CH_SUS, 100), AE(CH_REL, 56)}},

    /* STRINGS: bowed sections and solos, plucked */
    {"STR PAD", ENG_STRINGS, {E(STR_MODE, STR_BOWED), E(STR_SIZE, 40), E(STR_ONSET, 98), E(STR_BRIGHT, 30),
                              E(STR_VIB, 35), E(STR_ENSEM, 85), AE(CH_ATK, 70), AE(CH_REL, 92)}},
    {"PIZZ", ENG_STRINGS, {E(STR_MODE, STR_PLUCKED), E(STR_SIZE, 45), E(STR_ONSET, 30), E(STR_BRIGHT, 40),
                           E(STR_DECAY, 52), E(STR_NOISE, 20), AE(CH_REL, 58)}},
    {"CELLO", ENG_STRINGS, {E(STR_MODE, STR_BOWED), E(STR_OCT, -1), E(STR_SIZE, 72), E(STR_ENSEM, 0),
                            E(STR_ONSET, 62), E(STR_BRIGHT, 40), E(STR_VIB, 45), E(STR_VDELAY, 60)}},
    {"SOLO VLN", ENG_STRINGS, {E(STR_MODE, STR_BOWED), E(STR_SIZE, 8), E(STR_ENSEM, 0), E(STR_VIB, 50),
                               E(STR_VDELAY, 70), E(STR_BRIGHT, 45), E(STR_ONSET, 55)}},
    {"STAB STR", ENG_STRINGS, {E(STR_MODE, STR_BOWED), E(STR_ONSET, 12), E(STR_ENSEM, 80), E(STR_BRIGHT, 50),
                               AE(CH_DEC, 74), AE(CH_SUS, 15), AE(CH_REL, 52)}},
    {"DBL BASS", ENG_STRINGS, {E(STR_MODE, STR_PLUCKED), E(STR_OCT, -1), E(STR_SIZE, 100), E(STR_DECAY, 72),
                               E(STR_BRIGHT, 25), E(STR_NOISE, 30)}},
    {"HARP", ENG_STRINGS, {E(STR_MODE, STR_PLUCKED), E(STR_SIZE, 20), E(STR_BRIGHT, 62), E(STR_DECAY, 88),
                           E(STR_ONSET, 18), E(STR_NOISE, 10)}},
    {"DARK STR", ENG_STRINGS, {E(STR_MODE, STR_BOWED), E(STR_SIZE, 55), E(STR_BRIGHT, 15), E(STR_POS, 62),
                               E(STR_ENSEM, 92), E(STR_ONSET, 90), FLT(CH_CUTOFF, 92), AE(CH_ATK, 64),
                               AE(CH_REL, 90)}},

    /* BRASS: stabs, sections, solos */
    {"MUTE TPT", ENG_BRASS, {E(BR_INSTR, BR_TRUMPET), E(BR_MUTE, BR_HARMON), E(BR_BRIGHT, 45), E(BR_ATTACK, 60),
                             E(BR_ENSEM, 0), E(BR_VIB, 15), AE(CH_DEC, 72), AE(CH_SUS, 35), AE(CH_REL, 52)}},
    {"HORN SEC", ENG_BRASS, {E(BR_INSTR, BR_TRUMPET), E(BR_ENSEM, 100), E(BR_BRIGHT, 52), E(BR_ATTACK, 65),
                             E(BR_SCOOP, 25), E(BR_DYN, 70)}},
    {"SOFT HRN", ENG_BRASS, {E(BR_INSTR, BR_HORN), E(BR_BRIGHT, 22), E(BR_ATTACK, 25), E(BR_ENSEM, 50),
                             E(BR_BREATH, 30), AE(CH_ATK, 50)}},
    {"BONE", ENG_BRASS, {E(BR_INSTR, BR_TROMBONE), E(BR_BRIGHT, 40), E(BR_SCOOP, 30), E(BR_ENSEM, 20)}},
    {"TUBA", ENG_BRASS, {E(BR_INSTR, BR_TUBA), E(BR_BRIGHT, 25), E(BR_ATTACK, 40)}},
    {"SAX", ENG_BRASS, {E(BR_INSTR, BR_SAX), E(BR_BREATH, 40), E(BR_VIB, 35), E(BR_BRIGHT, 42), E(BR_ENSEM, 0),
                        E(BR_SCOOP, 25)}},
    {"CUP TPT", ENG_BRASS, {E(BR_INSTR, BR_TRUMPET), E(BR_MUTE, BR_CUP), E(BR_ENSEM, 0), E(BR_VIB, 30),
                            E(BR_BRIGHT, 38)}},
    {"STABS", ENG_BRASS, {E(BR_INSTR, BR_TRUMPET), E(BR_ENSEM, 90), E(BR_ATTACK, 85), E(BR_BRIGHT, 62),
                          AE(CH_DEC, 74), AE(CH_SUS, 20), AE(CH_REL, 50)}},

    /* KEYS: tine and reed electric pianos, clav, toy bell */
    {"DARK EP", ENG_KEYS, {E(KEYS_MODEL, KEYS_TINE), E(KEYS_TONE, 18), E(KEYS_BARK, 15), E(KEYS_HAMMER, 25),
                           E(KEYS_BELL, 28), E(KEYS_TREM, 20), FLT(CH_CUTOFF, 96)}},
    {"REED EP", ENG_KEYS, {E(KEYS_MODEL, KEYS_REED), E(KEYS_TONE, 50), E(KEYS_BARK, 45), E(KEYS_HAMMER, 40)}},
    {"BRIGHTEP", ENG_KEYS, {E(KEYS_MODEL, KEYS_TINE), E(KEYS_TONE, 72), E(KEYS_BARK, 50), E(KEYS_BELL, 62),
                            E(KEYS_HAMMER, 52), E(KEYS_TREM, 0)}},
    {"TREM EP", ENG_KEYS, {E(KEYS_MODEL, KEYS_TINE), E(KEYS_TREM, 70), E(KEYS_TRATE, 82), E(KEYS_TONE, 40)}},
    {"CLAV FNK", ENG_KEYS, {E(KEYS_MODEL, KEYS_CLAV), E(KEYS_TONE, 60), E(KEYS_BARK, 55), E(KEYS_BELL, 50)}},
    {"TOY BELL", ENG_KEYS, {E(KEYS_MODEL, KEYS_TOY), E(KEYS_BELL, 60), E(KEYS_DECAY, 60)}},
    {"MELLOW", ENG_KEYS, {E(KEYS_MODEL, KEYS_TINE), E(KEYS_TONE, 30), E(KEYS_BARK, 10), E(KEYS_HAMMER, 20),
                          E(KEYS_BELL, 20), E(KEYS_DECAY, 40), FLT(CH_CUTOFF, 84)}},
    {"REED TRM", ENG_KEYS, {E(KEYS_MODEL, KEYS_REED), E(KEYS_TREM, 50), E(KEYS_TONE, 35), E(KEYS_BARK, 30)}},
    /* SUB: the tonal sub bass, played low (the track's notes sit around C2: OCT 0 plays them where they are) */
    {"DEEP SUB", ENG_SUB, {E(SUB_HARM, 10), E(SUB_CLICK, 10), E(SUB_TONE, 70), AE(CH_REL, 70)}},
    {"GLIDE", ENG_SUB, {E(SUB_GLIDE, 70), E(SUB_WAVE, 15), E(SUB_HARM, 30), E(SUB_CLICK, 15), AE(CH_REL, 66)}},
    {"KNOCK", ENG_SUB, {E(SUB_MODE, SUB_RETRIG), E(SUB_DROP, 12), E(SUB_DTIME, 40), E(SUB_CLICK, 70),
                        E(SUB_CTONE, 60), E(SUB_WAVE, 10), E(SUB_HARM, 25), AE(CH_DEC, 80), AE(CH_SUS, 40),
                        AE(CH_REL, 68)}},
    {"BOOM", ENG_SUB, {E(SUB_MODE, SUB_RETRIG), E(SUB_DROP, 7), E(SUB_DTIME, 95), E(SUB_HARM, 15), E(SUB_CLICK, 30),
                       E(SUB_CTONE, 40), AE(CH_DEC, 92), AE(CH_SUS, 0), AE(CH_REL, 85)}},
    {"ROUND SQ", ENG_SUB, {E(SUB_WAVE, 85), E(SUB_HARM, 0), E(SUB_TONE, 65), E(SUB_CLICK, 20)}},
    {"WARM", ENG_SUB, {E(SUB_WAVE, 30), E(SUB_HARM, 30), E(SUB_DRIVE, 25), E(SUB_TONE, 80), E(SUB_GLIDE, 40)}},
    {"POLY SUB", ENG_SUB, {E(SUB_MODE, SUB_POLY), E(SUB_WAVE, 50), E(SUB_HARM, 15), E(SUB_CLICK, 5), AE(CH_ATK, 40),
                           AE(CH_REL, 80)}},
    {"BRIGHT", ENG_SUB, {E(SUB_MODE, SUB_RETRIG), E(SUB_HARM, 85), E(SUB_WAVE, 25), E(SUB_TONE, 115),
                         E(SUB_CLICK, 35), E(SUB_CTONE, 90), E(SUB_GLIDE, 30)}},
    /* ORGAN: drawbar registrations (the defaults: 88 8000 000, PERC OFF, CLICK 35, LEAK 15, VIB C3); every sound
     * with an organ's quick release and no velocity on the level (an organ has none) */
    {"GOSPEL", ENG_ORGAN, {E(ORGAN_DB4, 8), E(ORGAN_DB1, 8), E(ORGAN_PERC, ORGAN_PERC_3RD), E(ORGAN_CLICK, 50),
                           E(ORGAN_LEAK, 20), AE(CH_REL, 47), AE(CH_AVEL, 0)}},
    {"JAZZ PRC", ENG_ORGAN, {E(ORGAN_PERC, ORGAN_PERC_3RD), E(ORGAN_PLVL, 75), E(ORGAN_VIB, ORGAN_VIB_C2),
                             E(ORGAN_CLICK, 45), AE(CH_REL, 45), AE(CH_AVEL, 0)}},
    {"SOUL BAR", ENG_ORGAN, {E(ORGAN_DB4, 8), E(ORGAN_CLICK, 55), E(ORGAN_LEAK, 25), AE(CH_REL, 47),
                             AE(CH_AVEL, 0)}},
    {"FULL", ENG_ORGAN, {E(ORGAN_DB4, 8), E(ORGAN_DB223, 8), E(ORGAN_DB2, 8), E(ORGAN_DB135, 8), E(ORGAN_DB113, 8),
                         E(ORGAN_DB1, 8), E(ORGAN_VIB, ORGAN_VIB_V3), E(ORGAN_CLICK, 40), E(ORGAN_LEAK, 20),
                         AE(CH_REL, 50), AE(CH_AVEL, 0)}},
    {"MELLOW", ENG_ORGAN, {E(ORGAN_DB16, 0), E(ORGAN_DB513, 0), E(ORGAN_DB8, 5), E(ORGAN_DB4, 3), E(ORGAN_DB223, 2),
                           E(ORGAN_VIB, ORGAN_VIB_C1), E(ORGAN_CLICK, 15), E(ORGAN_LEAK, 10), AE(CH_REL, 55),
                           AE(CH_AVEL, 0)}},
    {"SMOKY", ENG_ORGAN, {E(ORGAN_DB16, 6), E(ORGAN_DB513, 0), E(ORGAN_DB4, 4), E(ORGAN_VIB, ORGAN_VIB_C2),
                          E(ORGAN_CLICK, 20), E(ORGAN_LEAK, 35), FLT(CH_CUTOFF, 96), AE(CH_REL, 52), AE(CH_AVEL, 0)}},
    {"CHIME", ENG_ORGAN, {E(ORGAN_DB16, 0), E(ORGAN_DB513, 0), E(ORGAN_PERC, ORGAN_PERC_2ND),
                          E(ORGAN_PDEC, ORGAN_PDEC_SLOW), E(ORGAN_PLVL, 80), E(ORGAN_VIB, ORGAN_VIB_OFF),
                          E(ORGAN_CLICK, 30), AE(CH_REL, 60), AE(CH_AVEL, 0)}},
    {"ORG BASS", ENG_ORGAN, {E(ORGAN_DB513, 0), E(ORGAN_OCT, -1), E(ORGAN_PERC, ORGAN_PERC_2ND), E(ORGAN_PLVL, 50),
                             E(ORGAN_VIB, ORGAN_VIB_OFF), E(ORGAN_CLICK, 50), AE(CH_REL, 42), AE(CH_AVEL, 0)}},
    /* MALLETS: struck bars and tines for lo-fi melodies (the chain's release long: the engine's DAMP and decays
     * shape the note; AMP ENV REL 89 is about 1 s, DAMP raw 89 about 1 s, 104 2 s, 112 3 s) */
    {"MARIMBA", ENG_MALLETS, {E(MAL_HARD, 30), E(MAL_POS, 15), E(MAL_RESON, 70), AE(CH_REL, 89)}},
    {"LO VIBES", ENG_MALLETS, {E(MAL_MODEL, MAL_VIBES), E(MAL_HARD, 25), E(MAL_TREM, 45), E(MAL_TRATE, 55),
                               E(MAL_RESON, 80), E(MAL_DECAY, 60), E(MAL_DAMP, 104), AE(CH_REL, 95),
                               FLT(CH_CUTOFF, 86)}},
    {"KALIMBA", ENG_MALLETS, {E(MAL_MODEL, MAL_KALIMBA), E(MAL_HARD, 55), E(MAL_RESON, 60), E(MAL_DECAY, 45),
                              AE(CH_REL, 86)}},
    {"SUN PAN", ENG_MALLETS, {E(MAL_MODEL, MAL_STEELPAN), E(MAL_HARD, 45), E(MAL_POS, 35), E(MAL_RESON, 70),
                              E(MAL_DAMP, 100), AE(CH_REL, 92)}},
    {"MUSICBOX", ENG_MALLETS, {E(MAL_MODEL, MAL_GLOCK), E(MAL_HARD, 60), E(MAL_POS, 40), E(MAL_DECAY, 40),
                               E(MAL_RESON, 20), E(MAL_OCT, 1), E(MAL_DAMP, 110), AE(CH_REL, 95),
                               FLT(CH_CUTOFF, 103)}},
    {"XYLO", ENG_MALLETS, {E(MAL_MODEL, MAL_XYLO), E(MAL_HARD, 70), E(MAL_RESON, 60), AE(CH_REL, 80)}},
    {"WOODY", ENG_MALLETS, {E(MAL_HARD, 10), E(MAL_POS, 5), E(MAL_RESON, 90), E(MAL_DECAY, 65), E(MAL_VEL, 40),
                            AE(CH_REL, 95)}},
    {"TREMBELL", ENG_MALLETS, {E(MAL_MODEL, MAL_VIBES), E(MAL_HARD, 55), E(MAL_TREM, 70), E(MAL_TRATE, 85),
                               E(MAL_DECAY, 75), E(MAL_RESON, 60), E(MAL_DAMP, 112), AE(CH_REL, 98)}},
    /* ENSEMBLE: the string machine's pads; the slow swell and release are the AMP ENV's (ATK raw 86 about 400 ms,
     * 93 700 ms, 104 1.7 s; REL raw 88 1 s, 94 1.5 s, 100 2.5 s) */
    {"STR MACH", ENG_ENSEMBLE, {E(ENS_VIOLIN, 80), E(ENS_VIOLA, 60), E(ENS_CELLO, 40), AE(CH_ATK, 86), AE(CH_REL, 92)}},
    {"VIOLINS", ENG_ENSEMBLE, {E(ENS_VIOLIN, 100), E(ENS_VIOLA, 20), E(ENS_CELLO, 0), E(ENS_TONE, 70),
                               AE(CH_ATK, 80), AE(CH_REL, 88)}},
    {"CELLOS", ENG_ENSEMBLE, {E(ENS_VIOLIN, 0), E(ENS_VIOLA, 40), E(ENS_CELLO, 100), E(ENS_TONE, 40),
                              E(ENS_BODY, 60), E(ENS_OCT, -1), AE(CH_ATK, 82), AE(CH_REL, 90)}},
    {"LUSH", ENG_ENSEMBLE, {E(ENS_VIOLIN, 75), E(ENS_VIOLA, 60), E(ENS_CELLO, 50), E(ENS_DEPTH, 100),
                            E(ENS_RATE, 90), AE(CH_ATK, 93), AE(CH_REL, 100)}},
    {"DUSTY", ENG_ENSEMBLE, {E(ENS_CELLO, 50), E(ENS_TONE, 25), E(ENS_BODY, 70), E(ENS_DEPTH, 55),
                             AE(CH_ATK, 88), AE(CH_REL, 94)}},
    {"SWELL", ENG_ENSEMBLE, {E(ENS_VIOLA, 60), E(ENS_DEPTH, 85), E(ENS_RATE, 85), AE(CH_ATK, 104),
                             AE(CH_REL, 102)}},
    {"BRIGHT", ENG_ENSEMBLE, {E(ENS_VIOLIN, 100), E(ENS_VIOLA, 50), E(ENS_CELLO, 10), E(ENS_TONE, 85),
                              E(ENS_DEPTH, 80), E(ENS_RATE, 110), AE(CH_ATK, 70), AE(CH_REL, 85)}},
    {"STAB", ENG_ENSEMBLE, {E(ENS_TONE, 65), E(ENS_DEPTH, 60), AE(CH_ATK, 30), AE(CH_DEC, 64), AE(CH_SUS, 40),
                            AE(CH_REL, 70)}},
    /* FLUTE: played in its register (the track's notes around C5: the models fold a note into their own range);
     * LEGATO slurs overlapping notes. AMP ENV REL 64 is about 150 ms (the breath's own release under it) */
    {"CONCERT", ENG_FLUTE, {E(FL_VIB, 30), AE(CH_REL, 64)}},
    {"BREATHY", ENG_FLUTE, {E(FL_BREATH, 70), E(FL_TONE, 35), E(FL_CHIFF, 50), E(FL_VIB, 35), AE(CH_REL, 66)}},
    {"LO FLUTE", ENG_FLUTE, {E(FL_MODEL, FL_ALTO), E(FL_OCT, -1), E(FL_BREATH, 50), E(FL_VIB, 25), AE(CH_REL, 68)}},
    {"PAN PIPE", ENG_FLUTE, {E(FL_MODEL, FL_PAN), E(FL_BREATH, 55), E(FL_CHIFF, 70), E(FL_VIB, 15),
                             AE(CH_REL, 64)}},
    {"RECORDER", ENG_FLUTE, {E(FL_MODEL, FL_RECORDER), E(FL_BREATH, 20), E(FL_CHIFF, 45), E(FL_VIB, 10),
                             E(FL_TONE, 55), AE(CH_REL, 60)}},
    {"WHISTLE", ENG_FLUTE, {E(FL_MODEL, FL_WHISTLE), E(FL_OCT, 1), E(FL_BREATH, 25), E(FL_VIB, 35),
                            E(FL_VDELAY, 30), E(FL_SLUR, 30), AE(CH_REL, 60)}},
    {"OCTAVE", ENG_FLUTE, {E(FL_OVER, 70), E(FL_TONE, 62), E(FL_BREATH, 40), E(FL_VIB, 30), AE(CH_REL, 64)}},
    {"SOFT AIR", ENG_FLUTE, {E(FL_BREATH, 85), E(FL_TONE, 20), E(FL_CHIFF, 15), E(FL_VIB, 20), E(FL_MODE, FL_POLY),
                             AE(CH_ATK, 60), AE(CH_REL, 80)}},
    /* CHOIR: sung pads (VOWEL 0 OO, 20 OH, 40 AH, 60 EH, 80 EE, 100 MM); the swell and release are the AMP ENV's
     * (ATK raw 77 about 200 ms, 86 400 ms; REL 88 1 s, 94 1.5 s) */
    {"AAH", ENG_CHOIR, {AE(CH_ATK, 77), AE(CH_REL, 92)}},
    {"OOH", ENG_CHOIR, {E(CHR_VOWEL, 0), E(CHR_GENDER, 55), E(CHR_SOFT, 60), AE(CH_ATK, 80), AE(CH_REL, 94)}},
    {"MEN", ENG_CHOIR, {E(CHR_GENDER, 5), E(CHR_VOWEL, 30), E(CHR_OCT, -1), E(CHR_SIZE, 4), AE(CH_ATK, 80),
                        AE(CH_REL, 92)}},
    {"WOMEN", ENG_CHOIR, {E(CHR_GENDER, 95), E(CHR_SIZE, 4), E(CHR_VIB, 35), AE(CH_ATK, 80), AE(CH_REL, 92)}},
    {"HUM", ENG_CHOIR, {E(CHR_VOWEL, 100), E(CHR_SOFT, 70), E(CHR_BREATH, 10), AE(CH_ATK, 86), AE(CH_REL, 94)}},
    {"SOLO", ENG_CHOIR, {E(CHR_SIZE, 1), E(CHR_VIB, 45), E(CHR_VOWEL, 45), E(CHR_GENDER, 70), E(CHR_SOFT, 25),
                         AE(CH_ATK, 70), AE(CH_REL, 86)}},
    {"AIRY", ENG_CHOIR, {E(CHR_BREATH, 60), E(CHR_VOWEL, 20), E(CHR_TONE, 35), E(CHR_SPREAD, 70), AE(CH_ATK, 86),
                         AE(CH_REL, 96)}},
    {"BRIGHT", ENG_CHOIR, {E(CHR_VOWEL, 60), E(CHR_TONE, 80), E(CHR_GENDER, 60), AE(CH_ATK, 77), AE(CH_REL, 90)}},
    /* WAVETABLE: leads, pads and a bass; the pads' LFO 1 moves POS slowly (the morph is the sound) */
    {"SAW LEAD", ENG_WAVETABLE, {E(WT_POS, 67), E(WT_UNISON, 2), E(WT_DETUNE, 20), FLT(CH_CUTOFF, 100),
                                 AE(CH_REL, 60)}},
    {"PWM PAD", ENG_WAVETABLE, {E(WT_TABLE, 1), E(WT_POS, 30), E(WT_UNISON, 3), E(WT_DETUNE, 35),
                                L1(CH_DEST, PID_ENGINE + WT_POS), L1(CH_DEPTH, 40), L1(CH_RATE, 25), AE(CH_ATK, 86),
                                AE(CH_REL, 94)}},
    {"VOX PAD", ENG_WAVETABLE, {E(WT_TABLE, 3), E(WT_POS, 40), E(WT_UNISON, 3), E(WT_DETUNE, 25),
                                L1(CH_DEST, PID_ENGINE + WT_POS), L1(CH_DEPTH, 45), L1(CH_RATE, 20), AE(CH_ATK, 86),
                                AE(CH_REL, 94)}},
    {"FORMANT", ENG_WAVETABLE, {E(WT_TABLE, 2), E(WT_POS, 30), L1(CH_DEST, PID_ENGINE + WT_POS), L1(CH_DEPTH, 50),
                                L1(CH_RATE, 40), AE(CH_REL, 60)}},
    {"WARM BS", ENG_WAVETABLE, {E(WT_TABLE, 10), E(WT_POS, 70), E(WT_OCT, -1), E(WT_SUB, 60), FLT(CH_CUTOFF, 90),
                                AE(CH_REL, 55)}},
    {"DIGI KEY", ENG_WAVETABLE, {E(WT_TABLE, 7), E(WT_POS, 50), AE(CH_DEC, 70), AE(CH_SUS, 40), AE(CH_REL, 70)}},
    {"SYNC LD", ENG_WAVETABLE, {E(WT_POS, 67), E(WT_WMODE, WT_SYNC), E(WT_WARP, 45), L1(CH_DEST, PID_ENGINE + WT_WARP),
                                L1(CH_DEPTH, 30), L1(CH_RATE, 35), AE(CH_REL, 60)}},
    {"GLASS", ENG_WAVETABLE, {E(WT_TABLE, 11), E(WT_POS, 50), E(WT_UNISON, 2), E(WT_DETUNE, 12), AE(CH_REL, 90)}},
    /* TEXTURE: beds to hold under a loop (a held note is a running bed; ATK 70 fades it in, REL 85 out) */
    {"VINYL", ENG_TEXTURE, {AE(CH_ATK, 70), AE(CH_REL, 85), AE(CH_AVEL, 0)}},
    {"TAPE", ENG_TEXTURE, {E(TX_MODEL, TX_TAPE), E(TX_MOTION, 50), AE(CH_ATK, 70), AE(CH_REL, 85), AE(CH_AVEL, 0)}},
    {"RAIN", ENG_TEXTURE, {E(TX_MODEL, TX_RAIN), E(TX_DENSITY, 55), AE(CH_ATK, 80), AE(CH_REL, 88), AE(CH_AVEL, 0)}},
    {"ROOM", ENG_TEXTURE, {E(TX_MODEL, TX_ROOM), E(TX_LEVEL, 85), AE(CH_ATK, 80), AE(CH_REL, 88), AE(CH_AVEL, 0)}},
    {"RADIO", ENG_TEXTURE, {E(TX_MODEL, TX_RADIO), E(TX_MOTION, 55), AE(CH_ATK, 70), AE(CH_REL, 80),
                            AE(CH_AVEL, 0)}},
    {"FIRE", ENG_TEXTURE, {E(TX_MODEL, TX_FIRE), E(TX_DENSITY, 50), AE(CH_ATK, 80), AE(CH_REL, 88), AE(CH_AVEL, 0)}},
    {"DUSTY", ENG_TEXTURE, {E(TX_DENSITY, 80), E(TX_TONE, 30), E(TX_MIX, 65), AE(CH_ATK, 70), AE(CH_REL, 85),
                            AE(CH_AVEL, 0)}},
    {"STORM", ENG_TEXTURE, {E(TX_MODEL, TX_RAIN), E(TX_DENSITY, 90), E(TX_TONE, 40), E(TX_MOTION, 70),
                            AE(CH_ATK, 86), AE(CH_REL, 92), AE(CH_AVEL, 0)}},
};
const uint32_t FACTORY_SOUNDS_N = sizeof FACTORY_SOUNDS / sizeof FACTORY_SOUNDS[0];

/* the kits, black key 1..11. Per model the parameters are (engines/kit_tables.c): KICK TUNE DECAY PITCH PTIME CLICK
 * TONE PUNCH KNOCK; SNARE TUNE DECAY BODY SNAP TONE BDECAY PITCH CRACK; CLAP TUNE DECAY SPREAD COUNT RES TAIL SNAP
 * BURST; HATS TUNE DECAY METAL COLOR RES TICK SPREAD VARY; the noise family TUNE DECAY RES ATTACK GRAIN RATE TONE
 * VARY; the modal family TUNE DECAY PITCH CLICK TONE DAMP SHAPE VARY */
const factory_kit_t FACTORY_KITS[KIT_FACTORY] = {
    {"BOOM", {   /* a long, deep kick with a slow sweep, a fat snare, a wide clap */
        {DRUM_KICK, {D(0, 36), D(1, 94), D(2, 24), D(3, 66), D(4, 22), D(5, 32), D(6, 28), LV(112)}},
        {DRUM_SNARE, {D(0, 56), D(1, 68), D(2, 58), D(3, 30), D(4, 36), D(5, 68), D(7, 46)}},
        {DRUM_CLAP, {D(1, 80), D(3, 4), D(5, 72)}},
        {DRUM_CHAT, {D(1, 74), D(3, 82)}},
        {DRUM_OHAT, {D(1, 72), D(3, 74)}},
        {DRUM_LTOM, {D(1, 80)}},
        {DRUM_MTOM, {D(1, 74)}},
        {DRUM_HTOM, {D(1, 72)}},
        {DRUM_RIM, {LV(90)}},
        {DRUM_COWBELL, {LV(80)}},
        {DRUM_SHAKER, {LV(85)}},
    }},
    {"DUSTY", {  /* dark and short: a knocking kick, a muffled snare, a snap, soft hats */
        {DRUM_KICK, {D(0, 50), D(1, 62), D(2, 16), D(4, 48), D(5, 22), D(6, 14), D(7, 40)}},
        {DRUM_SNARE, {D(0, 70), D(1, 56), D(2, 50), D(3, 24), D(4, 18), D(7, 30)}},
        {DRUM_SNAP, {D(1, 60)}},
        {DRUM_CHAT, {D(1, 70), D(3, 62), D(5, 20), D(7, 30), LV(85)}},
        {DRUM_OHAT, {D(1, 62), D(3, 58), LV(80)}},
        {DRUM_LTOM, {D(4, 25)}},
        {DRUM_HTOM, {D(4, 25)}},
        {DRUM_RIM, {D(3, 45), D(4, 40)}},
        {DRUM_SHAKER, {D(6, 15), LV(80)}},
        {DRUM_TAMB, {D(6, 20), LV(70)}},
        {DRUM_WOODBLOCK, {LV(85)}},
    }},
    {"CRISP", {  /* tight and bright: a clicky kick, a cracking snare, sharp hats */
        {DRUM_KICK, {D(0, 56), D(1, 56), D(2, 28), D(3, 44), D(4, 72), D(5, 78), D(6, 6), D(7, 26)}},
        {DRUM_SNARE, {D(0, 72), D(1, 50), D(2, 34), D(3, 58), D(4, 72), D(5, 50), D(7, 72)}},
        {DRUM_CLAP, {D(2, 55), D(5, 45), D(6, 50)}},
        {DRUM_CHAT, {D(1, 60), D(3, 104), D(5, 60), D(7, 10)}},
        {DRUM_OHAT, {D(1, 55), D(3, 100)}},
        {DRUM_LTOM, {D(3, 40)}},
        {DRUM_MTOM, {D(3, 40)}},
        {DRUM_HTOM, {D(3, 40)}},
        {DRUM_RIM, {D(3, 72)}},
        {DRUM_COWBELL, {LV(80)}},
        {DRUM_SHAKER, {D(6, 50)}},
    }},
    {"LATIN", {  /* hand percussion spread across the stereo field over a soft kick */
        {DRUM_KICK, {D(0, 44), D(1, 60), D(4, 20), D(5, 30), LV(95)}},
        {DRUM_RIM, {PN(-10)}},
        {DRUM_CLAVE, {PN(-20)}},
        {DRUM_CHAT, {D(1, 62), LV(80), PN(15)}},
        {DRUM_SHAKER, {PN(25)}},
        {DRUM_CONGA, {D(0, 55), PN(-25)}},
        {DRUM_CONGA, {D(0, 72), PN(-10)}},
        {DRUM_BONGO, {PN(20)}},
        {DRUM_TIMBALE, {PN(30)}},
        {DRUM_COWBELL, {LV(85), PN(-30)}},
        {DRUM_GUIRO, {LV(85), PN(10)}},
    }},
    /* the newer families (engines/kit_tables.c and each family's file for their parameters): ANALOG's THUMP TUNE
     * DECAY RAMP RTIME CLICK NOISE HARM CLIP, BOOM TUNE DECAY RAMP HOLD TICK NOISE DIRT DRIVE, KNOCK / THUD TUNE DECAY
     * RAMP RTIME DAMP CLICK DRIVE HPF, SMACK TUNE DECAY BDECAY BUMP SNAP WIRES RING CLIP, HANDS TUNE DECAY COUNT RATE
     * HARD RICH ROOM RES, TOCK TUNE DECAY RIM RTUNE RLEN TONE BODY DRIVE, CLANG TUNE DECAY TONE BODY DAMP BUMP BEAT
     * LINE, CLACK TUNE DECAY DUAL HARD SECOND RATIO CLICK BEND, RATTLE TUNE DECAY ATTACK RETURN GRAIN GLEN DAMP RES,
     * TIGHT / LOOSE TUNE DECAY GAP HPF LPF METAL TICK RING, WASH TUNE DECAY TOP TTUNE SIZE RICH PEAK TDEC; FM DRUM's
     * ZAP TUNE DECAY PITCH PTIME FM RATIO CLICK DRIVE (BEND: FILTER last), SPARK TUNE DECAY PITCH PTIME NOISE FILTER
     * RES CLICK, CHIP / GLASS TUNE DECAY FM RATIO NOISE FILTER RES CLICK, SHEEN TUNE DECAY FM1 RATIO1 FM2 RATIO2
     * FILTER NOISE; MODAL's SKIN TUNE DECAY TENS TTIME HAMMER STRIKE MODE2 DAMP, SHELL TUNE DECAY RATIO POS SIZE
     * SHELL DAMP HARD, TAUT TUNE DECAY TENS RING WIRES WDECAY HARD TONE, SEEDS TUNE DECAY GRAINS GLEN HARD ATTACK
     * HISS VARY, EDGE TUNE DECAY CRACK CTONE RIM HEAD SPREAD DAMP, BRONZE TUNE DECAY BRIGHT RING SPREAD NOISE GRAB
     * STRIKE */
    {"CIRCUIT", {  /* ANALOG: a long thumping kick with a little clip, a ringing snare, toms, a boom under it */
        {DRUM_THUMP, {D(0, 36), D(1, 74), D(2, 45), D(4, 60), D(7, 20), LV(110)}},
        {DRUM_SMACK, {D(0, 70), D(1, 70), D(4, 55), D(5, 70)}},
        {DRUM_HANDS, {D(2, 5), D(6, 65)}},
        {DRUM_TIGHT, {D(1, 40), D(5, 70)}},
        {DRUM_LOOSE, {D(1, 70), D(2, 80)}},
        {DRUM_THUD, {D(0, 30), D(1, 80)}},
        {DRUM_THUD, {D(0, 62)}},
        {DRUM_TOCK, {D(2, 70), LV(90)}},
        {DRUM_CLANG, {D(3, 70), LV(80)}},
        {DRUM_BOOM, {D(0, 40), D(3, 60), LV(100)}},
        {DRUM_WASH, {D(1, 80), LV(80)}},
    }},
    {"FM BITS", {  /* FM DRUM: a zapping kick, a bright snare, glassy hats, toms, a ringing cymbal */
        {DRUM_ZAP, {D(2, 36), D(4, 25), D(7, 15), LV(110)}},
        {DRUM_SPARK, {D(4, 70), D(5, 90), D(7, 50)}},
        {DRUM_SPARK, {D(0, 100), D(1, 50), D(4, 30), PN(20)}},
        {DRUM_CHIP, {D(1, 52), D(2, 70)}},
        {DRUM_GLASS, {D(1, 70), D(2, 70)}},
        {DRUM_BEND, {D(0, 40), D(2, 16)}},
        {DRUM_BEND, {D(0, 70), D(2, 16)}},
        {DRUM_ZAP, {D(0, 90), D(1, 30), D(4, 60), D(5, 19), LV(85)}},
        {DRUM_CHIP, {D(0, 100), D(2, 85), PN(-20)}},
        {DRUM_SHEEN, {D(1, 80), LV(80)}},
        {DRUM_GLASS, {D(0, 30), D(1, 100), D(6, 60), LV(75)}},
    }},
    {"MODAL", {    /* MODAL: a two-mode kick, a wired snare, shells, a rim, seeds and a bronze */
        {DRUM_SKIN, {D(0, 40), D(1, 80), D(2, 55), LV(110)}},
        {DRUM_TAUT, {D(4, 75), D(5, 80)}},
        {DRUM_EDGE, {D(2, 75)}},
        {DRUM_SEEDS, {D(1, 50), D(2, 65)}},
        {DRUM_SEEDS, {D(1, 90), D(3, 70), D(4, 50)}},
        {DRUM_SHELL, {D(0, 25), D(1, 85)}},
        {DRUM_SHELL, {D(0, 50)}},
        {DRUM_SHELL, {D(0, 75), D(1, 60)}},
        {DRUM_TAUT, {D(0, 100), D(1, 40), D(4, 20), PN(15)}},
        {DRUM_BRONZE, {D(1, 80), LV(80)}},
        {DRUM_SKIN, {D(0, 20), D(1, 110), D(5, 20), LV(100)}},
    }},
    {"MIXTAPE", {  /* the families mixed for a hip-hop kit: ANALOG kick and open hat, MODAL snare, FM closed hat
                    * (the two hats choke each other: one hi-hat) */
        {DRUM_THUMP, {D(0, 40), D(1, 80), D(4, 40), D(6, 25), LV(112)}},
        {DRUM_TAUT, {D(0, 70), D(4, 80), D(5, 70), D(6, 70)}},
        {DRUM_HANDS, {D(3, 70), D(6, 45)}},
        {DRUM_CHIP, {D(1, 50), D(5, 80), LV(85)}},
        {DRUM_LOOSE, {D(1, 60), LV(80)}},
        {DRUM_SKIN, {D(0, 25), D(1, 100), D(4, 80), LV(105)}},
        {DRUM_SHELL, {D(0, 55)}},
        {DRUM_EDGE, {LV(90)}},
        {DRUM_SEEDS, {PN(20)}},
        {DRUM_ZAP, {D(0, 80), D(1, 25), D(5, 12), PN(-15), LV(80)}},
        {DRUM_BRONZE, {D(2, 70), D(6, 40), LV(75)}},
    }},
};
