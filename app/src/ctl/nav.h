/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
/* The control map (docs/DESIGN.md § Controls) as a state machine kept apart from the hardware, so the unit tests
 * drive it like hands on the panel: nav_buttons (what is held), nav_key (a key down / up with its velocity),
 * nav_turn (encoder detents), and read back what the LEDs and the screen should show (nav_leds, nav_cells, the
 * fields below). It edits the model through core.h only; the app turns its wants (save, a message) into platform
 * calls. Uses plat.h for the panel's enums (B_*, EN_*, the key layout) only: no platform calls.
 *
 * The map, in short:
 *   white keys   steps 1-16 of the page (SEQ lit: step entry; a tap: a trig at 127), else notes (melodic) or the
 *                kit's sounds 1-11 (KIT; a SIZE 22 kit: its section's)
 *   black keys   KIT: pick the sound and play it (step entry: an audition, never recorded); melodic play mode: notes
 *   OCT- / OCT+  step entry: the page (1-16 .. 49-64, within the track's length); play mode: the octave (a SIZE 22
 *                KIT: section A, sounds 1-11 / B, 12-22); step entry on a SIZE 22 KIT: both together flip the
 *                selected sound's section (the first one's page move undone)
 *   ALGORITHM    track 1-12  PRESETS  pattern A1-D16 (playing: queued)      SELECT  the page's bank of 4 values
 *   K1-K4        the 4 values shown; hold steps + turn = p-lock them; hold SAVE + turn = clear that lock
 *   SEL ENV LFO FX GLO EDIT ARP   the pages (again: the next section's first bank, wrapping: nav_page_sections;
 *                SELECT walks every bank)
 *   HOME tapped  (down and up within NAV_HOME_TAP_MS, nothing else touched, and not the press that closed the picker,
 *                the naming or a browse): the MIXER page, from anywhere; again: back to the page it was opened from.
 *                MIXER: all 12 tracks; SELECT its row (LEVEL, PAN, DLY SEND, REV SEND), K1-K4 that row's value of four
 *                tracks, the selected track's four (1-4, 5-8, 9-12: ALGORITHM moves them). Held steps + the selected
 *                track's knob: a p-lock (the other three: LOCK / TRACK n ONLY); SAVE + that knob clears it; REC lit
 *                while playing: each knob writes on its own track. A track whose OUT is MIDI has no strip to mix
 *   HOME held    (on the screen once used or held NAV_HOME_SHOW_MS, so a tap does not flash it) white 1-12 mute
 *                tracks 1-12 (OCT-: the SOLO page, white 1-12 solo them; OCT+ back); black 1 TAP,
 *                2 COPY (a held step, else the page), 3 COPY PATTERN, 4 PASTE, 5 UNDO, 6 DOUBLE, 7 CLEAR TRACK,
 *                8 FILL, 9 CLEAR PATTERN, 10 QUANTIZE (the track, or its held steps, to the grid), 11 RESET ALL (stopped
 *                only: STOP FIRST; asked once: black 11 again does it; the pattern on PRESETS and every sound, mixer
 *                and FX as new); white 13-16
 *                the pattern's bank A B C D, its number kept (as a PRESETS turn: queued while playing);
 *                K1 BPM K2 SWING K3 LEN K4 RESET (0.3.2: PATTERN is PRESETS'; LEN, RESET and DOUBLE act on the
 *                selected track, or on every track with GLO's SCOPE ALL); OCT+ the SOUNDS page (OCT- or letting HOME go: back): the kit's
 *                black 1-11 mute its sounds, white 1-11 solo them (the selected track's kit, else the first KIT's;
 *                a SIZE 22 kit: OCT+ again its section B, sounds 12-22; OCT- back to A).
 *                A mute or solo lands at GLO's MUTE AT (NOW, NEXT BAR, PATTERN: the pattern's start); hold SEQ too
 *                for the opposite on that tap (NOW: the pattern's start; the others: now); a waiting one blinks,
 *                tapped again it is cancelled.
 *                Held over 2 s (NAV_LATCH_MS, whatever was used meanwhile): the layer stays open with HOME up
 *                (LATCHED, HOME lit at the middle level), everything above as while held. A tap of HOME closes it
 *                (and opens no MIXER); so does a page's button or FX, which then does its own. Opening the picker
 *                or loading a project closes it too
 *   PLAY REC SEQ SAVE (a tap: save the project; while playing SAVES AT STOP: it waits for the stop, a second tap
 *                cancels); PLAY from stopped with REC: the count-in first.
 *                REC armed turns the keys into play keys (REC ON / PLAY KEYS; off: the mode before, unless SEQ was
 *                pressed meanwhile). REC lit while playing, a parameter's knob: a lock on each step with a trig the
 *                turn passes (REC LOCK and its name, once a turn; never a new trig)
 *   EDIT page    NOTE (a KIT: ACCENT) VEL NOTE LEN MICRO, then PROB COND RATCH RAMP: the held steps', else the selected
 *                step's. NOTE is a NOTE lock (heard while stopped). Then ACCENT+SLIDE on melodic tracks, then GEN 1
 *                RHYTHM, GEN 2 MOVE, GEN 3 NOTES (a KIT: HATS). SAVE keeps a preview, one UNDO takes it back.
 *   SEL page     the engine's banks, then TUNE (PITCH FINE). A KIT: DRUM 1-4, DRUM 5-8, MIX, KIT (NAV_KIT_BANKS)
 *   HOME + SAVE  the project picker (NM_PROJECT): PRESETS or K1 the slot, K2 LOAD / SAVE / NEW / CLEAR,
 *                K3 position and K4 character on SAVE. Replacing an unrelated saved project asks first
 *                (CLEAR destroys saved work: the first SAVE asks, "CLEAR 03?" / "SAVE = YES", the second does it;
 *                LOAD and NEW over unsaved changes ask the same way, "UNSAVED" / "SAVE = LOAD 02"; a knob, a key or
 *                any other button takes the question back). Playing: STOP FIRST, the list stays. The keys do nothing
 *                under the list or the naming
 *   SEL + PRESETS  a KIT track: browse the kits (factory, then user), each turn loads one; before the first: EDITED,
 *                the kit as it stood when the browse began (KIT_KEEP), then ENGINE..., the ENGINE list. Other tracks: the ENGINE list (browse, then confirm: below)
 *   SEL + white 1-12   that track, on its SOUND page (no trig, no note; SEL's own bank step undone)
 *   SEL + SAVE   a KIT track: save the kit as a user preset (NM_NAME; others: NO PRESETS): K1 the letter's place, K2 the
 *                letter, K3 or PRESETS the user slot, SAVE does it. A page button or HOME leaves either mode
 *   FX held      the punch-in layer: the 16 white keys are the punch-ins (held: engaged; REC on and playing: into
 *                the step-FX lane), OCT+ / OCT- their page (1: STUTTER .. ROLL, 2: SCRATCH .. DOUBLE), K1-K4
 *                the values of the one held or touched last (saved with the project; closed up over an empty slot:
 *                pin_slot), ALGORITHM the target (MASTER, track 1-12; from MASTER the first click right is the
 *                selected track), black 7 clears the step-FX lane. SEQ: the lane editor for the punch-in
 *                touched last (white keys: its steps; a tap, under NAV_STEP_TAP_MS, places / removes it, a held step + a later one a span,
 *                held steps + K1-K4 their values; OCT- / OCT+ the pages; SEQ again or the layer closing: back). Held over 2 s (NAV_LATCH_MS): the layer
 *                stays open after FX goes up (LATCHED, FX lit at the middle level; the keys still play while
 *                held), a tap of FX closes it; so does a page's button (SEL ENV LFO EDIT GLO ARP: its page opens)
 *                and HOME (then HOME as ever: a tap the MIXER, a hold its layer). A tap of FX (not latched): the
 *                FX page
 *   FX page      INSERT 1 (TYPE + 3, then 4), INSERT 2 (the same), DELAY (2 banks), REVERB (2): 8 banks (the track's
 *                sends are the MIXER's rows since 0.3.11)
 *   ARP page     LIVE CHORD (CHORD VOICING INVERT ARP: OFF ON LATCH), LIVE ARP (MODE RATE OCTAVES GATE): the track's,
 *                for play mode's keys (a step's own chord and arp are stored and played, not edited here)
 *   GLO page     its sections and banks: NAV_GLO_BANKS below. KEYS SCALE plays the project's scale in order on a
 *                melodic track's white keys; KEY VEL is one knob: PLAYED, then 1-127 (every key at that velocity).
 *                A list of more than 3 choices shows as a picklist while turned (NAV_PICK_MS after the last
 *                detent). The big changes, the track's ENGINE and an insert's TYPE (grouped), browse, then confirm
 *                (nav_t.br): a turn previews a safe TYPE. SEL, the page's button or a white key confirms;
 *                another knob, another button or NAV_BROWSE_MS untouched cancels (nothing changed). A kit sound's
 *                MODEL is such a list chosen by ear: the model under the cursor plays; a cancel puts back the old
 *                model and its 8 values (nav_t.br_keep) */
#pragma once
#include <stdint.h>
#include "../core/core.h"
#include "../store/preset.h"

enum { PAGE_SOUND, PAGE_ENV, PAGE_LFO, PAGE_FX, PAGE_GLO, PAGE_EDIT, PAGE_ARP,
       PAGE_MIX,                      /* the MIXER (0.3.11): no button of its own, a tap of HOME (its bank: the row) */
       PAGE_COUNT };
enum { NV_NONE, NV_PARAM, NV_STEP, NV_TRACK, NV_GLOBAL, NV_HOME, NV_FXG, NV_LIVE,
       NV_MIX,                        /* the MIXER's knob k: the row's value of track nav_mix_track(k) */
       NV_GEN };                      /* EDIT's GEN banks: a tool on the selected lane (GK_*; seq/gen.h) */
/* EDIT's banks: NOTE VEL NOTE LEN MICRO, PROB COND RATCH RAMP, ACCENT SLIDE (0.5.6: a melodic or MIDI track's; a
 * KIT's ACCENT stays its first bank's K1, SLIDE blank there), then GEN 1 RHYTHM, GEN 2 MOVE, GEN 3 NOTES or HATS (each knob
 * one tool on the selected lane, written into its steps at once: nav.c turn_gen; the knobs: seq/gen.h GK_*) */
#define NAV_EDIT_ACC 2u
#define NAV_EDIT_GEN 3u
#define NAV_EDIT_GEN3 (NAV_EDIT_GEN + 2u)
#define NAV_EDIT_BANKS 6u
/* NV_FXG ids: a project-level FX value, group << 4 | index (seq/project.h project_fx_t) */
enum { FXG_DLY, FXG_REV, FXG_MST, FXG_MINS1, FXG_MINS2 };
#define FXG(g, i) ((uint8_t)((g) << 4 | (i)))
enum { SV_VEL, SV_LEN, SV_MICRO, SV_PROB, SV_COND, SV_RATCH, SV_RAMP, SV_ACCENT, SV_SLIDE };
enum { TV_LEN, TV_SWING, TV_ENGINE, TV_ROUTE, TV_CHAN, TV_KSIZE,   /* TV_KSIZE: a KIT's SIZE 11 / 22 (SEL) */
       TV_RESET,                      /* RESET (0.3.2): OFF, 1..128 pattern steps (PTRACK_RESET_MAX; 64 until 0.3.13) (seq/pattern.h ptrack_t.reset) */
       TV_SPEED,                      /* SPEED (0.3.8): 1/8x .. 2x (seq/pattern.h ptrack_t.speed, SPD_ORDER) */
       TV_SWTYPE,                     /* TRK TYPE (0.5.3): the track's SWING TYPE, GLB or its own (track_t.swtype) */
       TV_LOCK };                     /* LOCK (0.5.3): its dice repeat every loop (track_t.lock, core_set_lock) */
enum { GV_BPM, GV_SWING, GV_SCALE, GV_ROOT, GV_CLOCK, GV_CLKOUT, GV_QUANT, GV_QSTR, GV_COUNTIN, GV_CLICK,
       GV_CLICKLVL, GV_RATE, GV_GRIT, GV_MUTETM,
       GV_KEYVEL,                     /* KEY VEL, one knob since 0.3.11: PLAYED, then 1 .. 127 (project_perf_t's key_vel
                                       * and key_lvl under it) */
       GV_KEYLVL,                     /* (no knob of its own since 0.3.11: KEY VEL's) */
       GV_BEND, GV_KEYS,
       GV_CPU,                        /* CPU MODE: the device's setting (core.h CORE_CPU_*), not the project's */
       GV_CLKOFS,                     /* CLK OFS: the device's too (core.h core_t.clk_ofs, ms) */
       GV_PRG,                        /* PRG CHG: the device's too (core.h CORE_PRG_*: OFF IN OUT BOTH) */
       GV_SCOPE,                      /* SCOPE (0.3.2, project_t.scope): LEN, RESET, SPEED, DOUBLE on the track or ALL */
       GV_BEATS, GV_UNIT,             /* the pattern's time signature (0.3.8, pattern_t.beats / unit): BEATS 1..16
                                       * over UNIT 4 8 16 */
       GV_MUTES,                      /* MUTES (0.3.9, project_t.mutes): PROJECT, or each PATTERN its own mutes */
       /* the pattern chain (GLO's CHAIN bank, project_chain_t): CHAIN on / off; LENGTH (right: the pattern on
        * PRESETS joins the end; left: the last entry goes); ENTRY (the entry PATTERN edits; GV_CHSTEP); PATTERN (its
        * pattern) */
       GV_CHAIN, GV_CHLEN, GV_CHSTEP, GV_CHPAT,
       GV_SWTYPE,                     /* TYPE (0.5.3, GLO's FEEL): the project's SWING TYPE (project_lofi_t.swtype) */
       /* COND (0.5.5, GLO's COND bank: the playing pattern's conductor, seq/pattern.h pcond_t): CHORD (the chord the
        * other three edit: nav_t.cnd_cur, 1 .. its chords + 1, the place a new one goes), ROOT (OFF C .. B: up from OFF
        * on the free place adds a chord, down to OFF removes one), TYPE (the chord picklist without OFF), LEN (4 .. 64
        * steps in fours) */
       GV_CND, GV_CROOT, GV_CTYPE, GV_CLEN };
enum { HV_BPM, HV_SWING, HV_LEN, HV_RESET };   /* (0.3.2: LEN and RESET side by side; PATTERN was K3) */
/* the ARP page's banks (0.4.2): LIVE CHORD (CHORD NOTES VOICING INVERT), STRUM (TIME MODE SHAPE HUMAN: the track's
 * parameters, seq/params.h PID_STRUM: step chords too), LIVE ARP (ARP MODE RATE OCTAVES), GATE+TAPER (the arp's
 * GATE, the strum's TAPER). The LV_* are the track's project_live_t (what the keys make: "LIVE"). A step's own chord and arp (recorded chords, fast arps) are played and
 * stored, not edited here */
enum { LV_CHORD, LV_VOICING, LV_INVERT, LV_ARP, LV_MODE, LV_RATE, LV_OCT, LV_GATE, LV_NOTES };
#define NAV_ARP_BANKS 5u              /* (0.5.5: FOLLOW, the fifth: FOLLOW FIT, two blank places) */
/* GLO's banks (0.3.11: regrouped into sections, SELECT walks them all, GLO again jumps to the next section's first):
 *   TRACK (the selected track's)   TRACK: LEN RESET SPEED SCOPE; ENGINE: ENGINE OUT CHAN BEND RNG; LO-FI: RATE GRIT GLB
 *                                  RATE GLB GRIT
 *   SONG                           TEMPO: BPM CLICK LEVEL COUNT-IN; GROOVE: SWING TRK SWING QUANT STRENGTH; FEEL
 *                                  (0.5.3): TYPE TRK TYPE LOCK (the project's SWING TYPE, the track's, its LOCK); KEY+TIME:
 *                                  SCALE ROOT BEATS UNIT; COND (0.5.5): CHORD ROOT TYPE LEN (the pattern's
 *                                  conductor); PERFORM: MUTE AT MUTES KEY VEL KEYS; MIDI: CLOCK CLK OUT CLK
 *                                  OFS PRG CHG
 *   MASTER                         MASTER 1 (2 banks), MASTER 2 (2), EQ, COMP, COMP + LIMIT
 *   CHAIN                          CHAIN LENGTH ENTRY PATTERN
 *   DEVICE                         CPU MODE (the device's own; three blank places, not knobs) */
#define NAV_GLO_BANKS 19u
enum { NAV_GLO_TRACK, NAV_GLO_ENGINE, NAV_GLO_LOFI, NAV_GLO_TEMPO, NAV_GLO_GROOVE, NAV_GLO_FEEL, NAV_GLO_KEYTIME,
       NAV_GLO_COND, NAV_GLO_PERF, NAV_GLO_MIDI, NAV_GLO_MASTER0, NAV_GLO_CHAIN = 17, NAV_GLO_DEVICE };
/* the MIXER page's rows (its banks, SELECT): each a track value (seq/params.h PID_VOL ..) */
enum { NAV_MIX_LEVEL, NAV_MIX_PAN, NAV_MIX_DLY, NAV_MIX_REV, NAV_MIX_ROWS };
#define NAV_HOME_TAP_MS 350u          /* HOME down and up within this, nothing else touched: a tap (the MIXER) */
#define NAV_STEP_TAP_MS 350u          /* a step key (a lane's, the lane editor's) down and up within this, no knob
                                       * turned: a tap, its trig on / off. Held longer it was held to look at or to
                                       * lock: letting it go changes nothing (0.3.13) */
#define NAV_HINT_MS 500u              /* SEL or SAVE held alone and unused this long: its hints (nav_hint) */
/* what the other controls do while SEL or SAVE is held (0.3.13): only what works on the track and page on show */
enum { NAV_HINT_NONE, NAV_HINT_SEL, NAV_HINT_SAVE, NAV_HINT_EDIT, NAV_HINT_GLO, NAV_HINT_ARP };
enum { NI_END, NI_KITS, NI_ENGINE, NI_TRACK, NI_KITSAVE, NI_UNLOCK, NI_SAVE, NI_SAVEWAIT, NI_SAVENOT,
       NI_ROLL,                       /* SEL + OCT+ / OCT-: ROLL an FX sound, take it back (0.4.0) */
       NI_COMMIT, NI_SELECT, NI_GEN, NI_LOCK, NI_EDIT, NI_GLO, NI_SONG, NI_DEVICE, NI_ARP, NI_ARP_PLAY, NI_ARP_KEYS, NI_ARP_KIT,
       NI_COUNT };
#define NAV_HINTS 4u
#define NAV_ENV_PITCH 6u              /* ENV's seventh bank, PITCH ENV (0.3.13): only on a melodic track that plays
                                       * inside (a KIT or a track out over MIDI has ENV's six: nav_banks) */
#define NAV_HOME_SHOW_MS 200u         /* HOME's layer shows once it is used or held this long (a tap: no flash of it) */
/* HOME's black keys */
enum { HK_TAP, HK_COPY, HK_COPY_PAT, HK_PASTE, HK_UNDO, HK_DOUBLE, HK_CLEAR, HK_FILL, HK_CLEAR_PAT, HK_QUANT,
       HK_RESET };                    /* black 11: RESET ALL (0.3.11; asked once: nav_t.reset_ask, core_reset_all) */
/* the HOME layer's pages, OCT- / OCT+ along them: SOLO < HOME (mutes, the functions) > SOUNDS (a kit's; a SIZE 22
 * kit's section B one more OCT+ on: home_sec) */
enum { NH_HOME, NH_SOUNDS, NH_SOLO };
#define NAV_BLINK_FRAMES 8u           /* a waiting mute's key: 8 frames lit, 8 dark (about 4 a second) */
enum { NM_NONE, NM_PROJECT, NM_NAME };                     /* the modes (above) */
enum { NW_NONE, NW_PRJ_LOAD, NW_PRJ_SAVE, NW_PRJ_NEW, NW_PRJ_CLEAR, NW_PRESET_SAVE };   /* what the app does */
enum { PA_LOAD, PA_SAVE, PA_NEW, PA_CLEAR, PA_COUNT };     /* the picker's actions */
#define NAV_PRJ_SLOTS 4u              /* (store/flash_map.h FMAP_PRJ_SLOTS: app.c checks they agree) */
#define NAV_NAME_CHARS " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"
typedef const preset_bank_t *(*nav_bank_fn)(uint32_t engine);   /* an engine's user bank, 0: none yet */

typedef struct { uint8_t kind, id; } nav_slot_t;
typedef struct {
    char label[10], value[10];
    uint8_t used;                     /* a value is there */
    uint8_t locked;                   /* it shows a held step's lock */
    int16_t unit;                     /* the value's place in its range, 0..256 (the knob's LED bar); -1 none */
} nav_cell_t;
/* the lights: bright, the middle level (plat_lights_mid), dim; LED_PLAY_GREEN (bit NB) in btn: PLAY green */
typedef struct { uint32_t btn, keys, mid_btn, mid_keys, dim_btn, dim_keys; } nav_leds_t;
#define NAV_PICK_ROWS 6u
enum { NAV_PICK_PLAIN, NAV_PICK_FX, NAV_PICK_ENGINE, NAV_PICK_CHORD, NAV_PICK_DRUM,
       NAV_PICK_DEST };               /* nav_t.pick_grouped (DEST: an LFO's, core_dests' list, OFF first) */
#define NAV_KIT_BANKS 4u              /* a KIT's SEL banks (0.3.11): DRUM 1-4, DRUM 5-8 (the selected sound's model's 8),
                                       * MIX (its LEVEL PAN DLY SEND REV SEND), KIT (its MODEL: a list heard as it is
                                       * browsed, then confirmed; the track's PITCH FINE; SIZE) */
#define NAV_KIT_WIDE 4u               /* .. and a fifth, DRUM 9-12, shown third, only for a sound whose model has
                                       * those parameters (0.4.0: the FX family). nav_t.bank[PAGE_SOUND] holds this
                                       * for it and 0..3 for the others as before; nav_bank is its place on show */
#define NAV_SND_TUNE 4u               /* the SEL page's last bank on the other engines: the track's TUNE (PITCH FINE;
                                       * a step's NOTE is EDIT's first knob since 0.3.11),
                                       * every engine's */
#define NAV_AUD_MS 250u               /* a held step's NOTE audition: how long it sounds */
typedef struct {                      /* a picklist on screen while a choice of more than 3 is turned */
    char title[8];
    char item[NAV_PICK_ROWS][10], group[NAV_PICK_ROWS][10];   /* group: a heading above the item, or empty */
    uint8_t n, sel;                   /* rows shown (0: no list), the chosen one */
    char hint[14];                    /* a browse: how to confirm (else empty), or CPU HIGH */
    uint8_t warn;                     /* the hint in the warning colour: the choice under the cursor would put a core's
                                       * fixed cost over CORE_FIXED_HIGH_PM (still allowed) */
} nav_pick_t;
enum { NB_NONE, NB_ENGINE, NB_TYPE,   /* nav_t.br: a browse-then-confirm list open */
       NB_MODEL };                    /* .. a kit sound's MODEL (0.3.11). Chosen by ear: the model under the cursor is
                                       * the one that plays (its own 8 values) while the list is open; a confirm keeps
                                       * it, a cancel or the time-out puts the old model and its 8 values back as they
                                       * were (nav_t.br_keep) */
#define NAV_RECLOCK_MS 700u           /* REC lit, playing: detents this close are one turn (said once, one sweep) */
#define NAV_PICK_MS 1500u             /* a live picklist stays up this long after the last detent */
#define NAV_BROWSE_MS 8000u           /* a browse untouched this long: cancelled (4 s until 0.3.11: too short to listen) */

typedef struct {
    core_t *c;
    uint8_t page, bank[PAGE_COUNT];
    uint8_t track, sound[GROOVE_TRACKS];
    uint8_t steppage, stepmode, rec;
    uint8_t rec_flip;                 /* REC's press took the keys from step entry to play keys: REC off puts them back
                                       * (SEQ pressed meanwhile: the player's own choice, kept) */
    /* REC lit while playing, a knob turned: the turn under way (NAV_RECLOCK_MS): its parameter, its track, the value
     * it has reached (written as a lock on each step with a trig it passes; the knob strip shows it in glow) */
    uint8_t rl_pid, rl_track;
    int16_t rl_val;
    uint32_t rl_ms;
    uint8_t home_page;                /* NH_*: HOME + OCT+ the SOUNDS page, OCT- the SOLO page; HOME let go: back */
    uint8_t home_sec;                 /* the SOUNDS page's section (a SIZE 22 kit: 0 sounds 1-11, 1 12-22) */
    uint8_t home_tap;                 /* HOME is down and may still be a tap (nothing used since its press) */
    uint8_t mix_back;                 /* the page the MIXER was opened from (a second tap of HOME: back there) */
    uint32_t home_ms;                 /* when HOME went down (nav_time's clock) */
    uint8_t oct_page0;                /* step entry: the page before an OCT press (OCT- + OCT+ undoes its move) */
    uint8_t seq_flip;                 /* SEQ's press flipped the step mode (a mute tap with SEQ held puts it back) */
    uint16_t step_ms;                 /* when the newest step key went down (nav_time's clock, its low 16 bits:
                                       * NAV_STEP_TAP_MS; nav_frame turns a longer hold into held_long before they
                                       * wrap). In the two bytes the layout left here: nav_t is no bigger */
    uint32_t tick;                    /* frames (a waiting mute's blink) */
    int8_t oct;
    uint8_t sel_step;                 /* the step the EDIT / ARP pages show without one held */
    uint16_t held;                    /* the page's steps held (bit per white key) */
    uint8_t held_used, save_used, undo_armed, want_save;
    uint32_t btn, keys;
    uint32_t tap[4];
    uint8_t ntap;
    uint8_t dup_pat;                  /* HOME + black 3 just copied this pattern (its index + 1; 0: something else
                                       * came since): black 3 again duplicates it (0.3.13; a byte the layout left) */
    uint8_t key_vel[27], key_note[27], key_sound[27], key_track[27], key_rec[27], key_lane[27];
    uint32_t key_on[27];              /* the seq's frame count at the press (a recorded note's length) */
    uint8_t key_chord[27][GROOVE_CHORD];   /* play mode: the notes a key sounds (its live chord; GROOVE_NOTE_NONE) */
    uint8_t key_arp[27];              /* .. into the track's live arp, not as notes */
    uint8_t live_chord[GROOVE_CHORD]; /* the live chord played last (the ARP page's keyboard) */
    uint8_t take;                     /* REC lit and playing, the take's UNDO snapshot taken: one UNDO removes the
                                       * whole take (0.3.13; nav_frame ends it with REC or the transport) */
    uint32_t aud_keys;                /* step entry: the black keys sounding a kit audition (let go: its off) */
    uint8_t aud_note, aud_track;      /* step entry: a held step's NOTE heard (0xFF none), on that track, since aud_ms */
    uint16_t held_long;               /* the step keys (a bit per white key: held's or sfx_held's) held past
                                       * NAV_STEP_TAP_MS: their release is no tap (two spare bytes here too) */
    uint32_t aud_ms;
    uint32_t live_keys;               /* play mode: the keys sounding a note, a chord or holding the arp's (0.2.18).
                                       * Their release ends what they began (key_track / key_note / key_chord, as
                                       * pressed) whatever the keys mean by then: SEQ, HOME or FX in between */
    char msg[2][16];
    uint8_t msg_new;
    /* storage (slice 6) */
    uint8_t dirty;                    /* the project changed since it was saved or loaded (SAVE lit) */
    uint8_t mode;                     /* NM_* */
    uint8_t want, want_slot;          /* NW_*: for the app (want_slot: the project slot, or the user preset slot) */
    uint8_t prj_slot, prj_action;     /* the picker: the slot shown, PA_* */
    uint8_t prj_ask;                  /* .. its CLEAR asked once and waits for the second SAVE (0.2.14); 0.3.11: LOAD
                                       * and NEW too, while the project has unsaved changes */
    uint8_t reset_ask;                /* HOME + black 11 asked RESET ALL? once: black 11 again does it, anything else
                                       * takes the question back */
    uint8_t save_wait;                /* SAVE tapped while playing: SAVES AT STOP (the save waits for the stop; SAVE
                                       * again: not after all) */
    uint8_t kit_keep, kit_edit;       /* SEL + PRESETS on a KIT: the kit as it was before the browse is kept as the
                                       * list's EDITED entry (kit_keep: its track + 1, 0 none); kit_edit: the browse
                                       * stands on it */
    uint8_t prj_cur;                  /* the slot the project lives in (the app keeps it) */
    uint8_t prj_guard;                /* RAM is unrelated to the saved current slot: ask before replacing it */
    uint32_t prj_used;                /* a bit per slot that holds a project (the app keeps it) */
    uint8_t name_pos, name_slot;      /* NM_NAME: the letter's place, the user slot */
    char name[PRESET_NAME + 1];
    uint8_t preset_idx[GROOVE_TRACKS];   /* each track's place in its preset list (0xFF: none yet) */
    char preset_name[GROOVE_TRACKS][PRESET_NAME + 1];   /* the preset each track last loaded or saved */
    uint8_t sel_bank0, sel_browsed;   /* SEL's bank before its press (a browse puts it back) */
    nav_bank_fn user;                 /* the user preset banks (the app's: read in place from the flash) */
    /* FX (slice 5B) */
    uint8_t fx_held, fx_used;         /* FX is down; a key or a turn made it the punch-in layer, not a tap */
    uint16_t pin_keys;                /* the white keys holding a punch-in (each lets its own go) */
    uint8_t fx_latched;               /* the punch-in layer stays open with FX up (FX held over NAV_LATCH_MS) */
    uint8_t fx_was_latched;           /* FX went down while latched: a short press closes the latch */
    uint8_t pin_page, pin_sel;        /* the white keys' page of punch-ins (0, 1); the one the knobs edit */
    uint8_t key_pin[16];              /* the punch-in each white key engaged (a page flip keeps its release) */
    /* the step-FX lane editor (FX layer + SEQ): the white keys are the lane's steps for pin_sel */
    uint8_t sfx_edit;                 /* open */
    uint8_t sfx_page;                 /* its page of 16 (OCT- / OCT+, within the pattern's master length) */
    uint16_t sfx_held;                /* the page's steps held (bit per white key) */
    uint8_t sfx_used;                 /* a span or a turn used the held steps (their release is no tap) */
    uint8_t sfx_first;                /* the step held first (a span's start) */
    uint32_t ms, fx_down_ms;          /* nav_time's clock; when FX went down */
    uint8_t pick_on;                  /* the picklist is up (since pick_ms: nav_time's clock, not frames: the
                                       * app polls the input between frames too) */
    uint32_t pick_ms;
    uint8_t pick_grouped;             /* NAV_PICK_*: an insert's TYPE or the ENGINE (grouped), else plain */
    int16_t pick_val;
    const param_def_t *pick_def;
    /* browse, then confirm (NB_*): the ENGINE or an insert's TYPE under a cursor, nothing changed until confirmed */
    uint8_t br, br_enc;               /* NB_*; the knob that moves the cursor */
    uint8_t br_track, br_slot;        /* the track (GROOVE_TRACKS: the master), the insert slot */
    uint8_t br_hot;                   /* the choice under the cursor: CPU HIGH (core_cpu_high) */
    uint8_t roll;                     /* ROLL (0.4.0): the lane + 1 of the kit sound whose values before its last
                                       * roll br_keep holds (0: none). In the byte the layout left here */
    int16_t br_pos;                   /* the cursor: a place in the grouped list */
    uint32_t br_ms;                   /* its last touch */
    int16_t br_keep[PID_DRUM_N + 1u]; /* a MODEL list: the sound's values and its model as the list found them (or a
                                       * ROLL: the values and the model before it) */
    uint8_t turn_enc;                 /* the knob turning now (a browse remembers it) */
    uint8_t chain_cur;                /* the CHAIN bank's ENTRY: the entry PATTERN edits */
    uint8_t chain_was;                /* the chain's place last frame (core_t.chain_pos): a pause is said once */
    uint8_t rolls;                    /* ROLLs so far (the dice's count) */
    uint8_t set_gen;                  /* core_t.set_gen as last followed (0.4.0: nav_frame) */
    uint8_t home_latched;             /* bit 0: HOME's layer stays open with HOME up (held over NAV_LATCH_MS, 0.4.1);
                                       * bit 1: HOME went down while latched (a short press closes it). In the byte
                                       * the layout left here: nav_t is no bigger */
    uint8_t cnd_cur;                  /* (0.5.5) the COND bank's CHORD: 0 .. the chords (that one: the free place).
                                       * In the bytes the layout left here: nav_t is no bigger */
    uint32_t eat_btn, eat_keys;       /* buttons / white keys whose press confirmed: their release does nothing */
} nav_t;

void nav_cancel_audition(nav_t *n);
int nav_gen_multi(const nav_t *n);
uint32_t nav_bank(const nav_t *n);    /* the page's bank as shown (a KIT's SEL: its place among the banks on show) */
uint32_t nav_chain_cur(const nav_t *n);   /* the CHAIN bank's ENTRY inside the chain as it is (0: an empty one) */
uint32_t nav_cnd_cur(const nav_t *n);     /* the COND bank's CHORD inside the conductor as it is (its count: the free
                                           * place; never past CND_MAX - 1) */
/* a page's sections: a bit per bank that is a section's first (kit: the SOUND page of a KIT track). The page's button
 * pressed again goes to the next one; the title's bank dots stand in these groups */
uint32_t nav_page_sections(uint32_t page, int kit);

#define NAV_LATCH_MS 2000u            /* FX held longer than this latches the punch-in layer, HOME its own (0.4.1) */
uint32_t nav_sfx_len(const nav_t *n); /* the lane editor's steps: the playing pattern's master length */

void nav_init(nav_t *n, core_t *c);
void nav_time(nav_t *n, uint32_t ms); /* the clock (ms), before nav_buttons: the latch's timing */
int nav_pin_layer(const nav_t *n);    /* the punch-in layer is open (FX held, or latched) */
void nav_buttons(nav_t *n, uint32_t held);
void nav_key(nav_t *n, uint32_t key, int down, uint32_t vel, uint32_t ms);
void nav_turn(nav_t *n, uint32_t enc, int32_t det);
void nav_frame(nav_t *n);             /* every frame: a queued pattern's takeover, MIDI notes in to record */

void nav_leds(const nav_t *n, nav_leds_t *o);
void nav_cells(const nav_t *n, nav_cell_t out[4]);
nav_slot_t nav_slot(const nav_t *n, uint32_t k);
const char *nav_page_name(const nav_t *n);
uint32_t nav_banks(const nav_t *n);
uint32_t nav_env_bank(const nav_t *n);   /* ENV's bank on show (a MIDI track: 0 FILTER or 4 AMP ENV, nav.c env_midi) */
uint32_t nav_lane(const nav_t *n);    /* the lane on the keys: the track's, or its selected sound's */
uint32_t nav_section(const nav_t *n); /* a KIT's section on the keys: the selected sound's (0 A, 1 B: SIZE 22) */
uint32_t nav_kit_slot(const nav_t *n);   /* the kit slot of that section (a kit preset loads into it), else 0 */
int nav_home(const nav_t *n);         /* HOME's layer is open (HOME held, or latched) */
int nav_home_shown(const nav_t *n);   /* .. and its layer is on the screen (used, or held NAV_HOME_SHOW_MS) */
uint32_t nav_mix_track(const nav_t *n, uint32_t k);   /* the MIXER: the track on knob k (the selected track's four) */
int nav_track_midi(const nav_t *n, uint32_t t);       /* track t plays out over MIDI (nothing of it in the mix) */
uint32_t nav_hint(const nav_t *n, uint8_t ids[NAV_HINTS]);   /* NAV_HINT_*, its entries (NI_*, NI_END after the last) */
int nav_sounds_track(const nav_t *n); /* the SOUNDS page's kit track: the selected one if a KIT, else the first; -1 */
void nav_loaded(nav_t *n);            /* after a project load (or a new one): nothing held, the presets forgotten */
int nav_mode_text(const nav_t *n, char *a, char *b);   /* a mode's two header lines (23 characters): 1 in a mode */
void nav_pick(const nav_t *n, nav_pick_t *o);   /* the picklist to show (o->n 0: none) */
void nav_target_text(const nav_t *n, char *o);  /* the punch-ins' target: MASTER, TRACK 3, TRACK 12 (9 bytes) */
/* an insert type's place in the grouped list, and back (fx/fx.h ids are stored: the list order is the UI's) */
uint32_t nav_fx_order(uint32_t type);
uint32_t nav_fx_at(uint32_t pos);
uint32_t nav_eng_order(uint32_t engine);   /* the ENGINE picklist's order (the ids are stored, not this) */
uint32_t nav_eng_at(uint32_t pos);
uint32_t nav_chord_order(uint32_t chord);   /* the CHORD picklist's order (the ids are stored, not this) */
uint32_t nav_chord_at(uint32_t pos);
const char *nav_chord_name(uint32_t chord);   /* a chord type's name (CHD_*: the CHORD list's) */

/* the editor's (0.5.0, core/edit.h): what an edit made on a computer does to the panel's own state */
void nav_select(nav_t *n, uint32_t track, uint32_t sound);   /* that track on show (as ALGORITHM), its kit sound */
int nav_set_engine(nav_t *n, uint32_t track, uint32_t engine);   /* as the ENGINE list's confirm: 0; -1 KIT SLOTS
                                                                  * FULL, -2 MEMORY FULL (nothing changed) */
void nav_set_model(nav_t *n, uint32_t track, uint32_t sound, uint32_t model);   /* a kit sound's MODEL, its mix kept */
void nav_fit(nav_t *n);               /* after an edit from elsewhere: the sounds, the banks, the step page in range */
#ifdef GRV_EDIT_VIEW
/* the browser's copy only (tools/edit_wasm.c): definitions for the editor's picklists */
const param_def_t *nav_def(uint32_t which);              /* QUANT, CHORD, MODE, RATE, SPEED, ENGINE's lending defs,
                                                          * then (0.5.3) TYPE's, TRK TYPE's */
#endif
