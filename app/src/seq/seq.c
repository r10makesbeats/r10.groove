/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 r10makesbeats */
#include "seq.h"
#include "live.h"
#include "follow.h"

#define CLOCKS_PER_STEP 6u            /* MIDI clock: 24 a quarter note */

void seq_init(seq_t *s, const project_t *prj, const pattern_t *a, const pattern_t *b)
{
    uint8_t *p = (uint8_t *)s;
    uint32_t i;
    for (i = 0; i < (uint32_t)sizeof *s; i++)
        p[i] = 0;
    s->prj = prj;
    s->slot[0] = a;
    s->slot[1] = b;
    transport_init(&s->tp, prj->bpm);
    s->rng = prj->seed | 1u;
    s->arng = 0x6A09E667u;
    for (i = 0; i < GROOVE_TRACKS; i++)
        s->lk_loop[i] = 0xFFFFFFFFu;
}

static uint32_t xs32(uint32_t x)
{
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

static uint32_t rnd(seq_t *s)          /* xorshift32: repeatable from the seed */
{
    return s->rng = xs32(s->rng);
}

/* a draw of track t's dice (LOCK, docs/DESIGN.md § Sequencer): the one xorshift steps as it always did, so an
 * unlocked track draws exactly what it did before LOCK existed; every locked track's copy steps with it (as the dice
 * stepped in the loop its seed was taken from), and a track locked since its loop's start takes its copy's draw */
static uint32_t rnd_t(seq_t *s, uint32_t t)
{
    uint32_t x = rnd(s), m = s->lk_on, k;
    if (!m)
        return x;
    for (k = 0; m; k++, m >>= 1)
        if (m & 1u)
            s->lk_rng[k] = xs32(s->lk_rng[k]);
    return t < GROOVE_TRACKS && (s->lk_on >> t & 1u) && s->prj->trk[t].lock ? s->lk_rng[t] : x;
}

/* track t at its loop `loop` (ptrack_step's, ptrack_at's): a new loop notes the dice's state (what LOCK turned on
 * keeps) and, locked, restarts the track's copy of the dice from its seed */
static void lock_loop(seq_t *s, uint32_t t, uint32_t loop)
{
    uint32_t b = 1u << t;
    if (loop == s->lk_loop[t])
        return;
    s->lk_loop[t] = loop;
    s->lk_cap[t] = s->rng;
    s->lk_arst = (uint16_t)(s->lk_arst | b);
    if (s->prj->trk[t].lock) {
        uint32_t sd = project_lock_seed(s->prj, t);
        s->lk_rng[t] = sd ? sd : 1u;
        s->lk_on = (uint16_t)(s->lk_on | b);
    } else {
        s->lk_on = (uint16_t)(s->lk_on & ~b);
    }
}

/* LAST (0.5.3): the pass playing ends in another pattern, one queued (by hand, a program change, the chain's next)
 * or, before the chain has armed its next, the main loop's word for this pass (last_arm, latched at its start) */
static int seq_last(const seq_t *s)
{
    return s->last_pass || (s->queue_on && s->queue_gen != s->queue_done);
}

float seq_spp(const seq_t *s)
{
    return s->prj->clock == CLOCK_EXT && s->ext_spp > 1.0f ? s->ext_spp : s->tp.samples_per_step;
}

/* ------------------------------------------------------------------ queue --- */
/* the last block's events still sit at the queue's head (seq_block_view hands them out in place; the core reads them
 * there for the whole block): out before anything is queued, sorted or counted again. Only the render calls the
 * three entries that queue (seq_block*, seq_note_now, seq_midi_rt), each between blocks: each starts with this */
static void out_drop(seq_t *s)
{
    uint32_t i, k = s->nout;
    if (!k)
        return;
    for (i = k; i < s->nq; i++)
        s->q[i - k] = s->q[i];
    s->nq = (uint16_t)(s->nq - k);
    s->nout = 0;
}

static int room(const seq_t *s, uint32_t n) { return s->nq + n <= SEQ_QUEUE; }

static void push(seq_t *s, float at, uint32_t type, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel,
                 uint32_t pid, int32_t value)
{
    int32_t t = at < 0.0f ? 0 : (int32_t)at;
    uint32_t i;
    if (s->nq >= SEQ_QUEUE) {
        s->drops++;
        return;
    }
    for (i = s->nq; i > 0 && s->q[i - 1u].at > t; i--)   /* stable: after the events of the same frame */
        s->q[i] = s->q[i - 1u];
    s->q[i].at = t;
    s->q[i].type = (uint8_t)type;
    s->q[i].track = (uint8_t)track;
    s->q[i].lane = (uint8_t)lane;
    s->q[i].note = (uint8_t)note;
    s->q[i].vel = (uint8_t)vel;
    s->q[i].pid = (uint8_t)pid;
    s->q[i].value = (int16_t)value;
    s->nq++;
}

/* A kit sound struck again while its last hit's note-off is still to come (a step longer than the gap to the next):
 * that note-off moves up to this hit, just before it (0.4.0). A sound the note holds (the KIT's SIREN and AIRHORN) is
 * then let go by the hit that takes over, and the new hit's own note-off is the next one to arrive: a long step's
 * end never cuts the step struck over it. One-shots hear no difference; a kit out over MIDI gets the same note-offs,
 * the cut one's at the new note */
static void offs_to(seq_t *s, uint32_t lane, float at)
{
    int32_t t = at < 0.0f ? 0 : (int32_t)at;
    uint32_t i, j;
    for (i = 0; i < s->nq; i++)
        if (s->q[i].type == EV_NOTE_OFF && s->q[i].lane == lane && s->q[i].at > t) {
            seq_ev_t e = s->q[i];
            e.at = t;
            for (j = i; j > 0 && s->q[j - 1u].at > t; j--)
                s->q[j] = s->q[j - 1u];
            s->q[j] = e;
        }
}

/* ------------------------------------------------------------------ steps --- */
static int cond_pass(seq_t *s, const step_t *st, uint32_t t, uint32_t lane, uint32_t loop)
{
    int pass = 1, judged = 0;
    uint32_t a, b;
    if (st->prob < 100u) {
        pass = rnd_t(s, t) % 100u < st->prob;
        judged = 1;
    }
    switch (st->cond) {
    case COND_NONE:
        break;
    case COND_FILL:
    case COND_NFILL:
        pass &= (st->cond == COND_FILL) == (s->fill != 0);
        judged = 1;
        break;
    case COND_FIRST:
    case COND_NFIRST:
        pass &= (st->cond == COND_FIRST) == (loop == 0u);
        judged = 1;
        break;
    case COND_PRE:                    /* PRE and NOT PRE read the last judged result and are not judged themselves */
    case COND_NPRE:
        pass &= (st->cond == COND_PRE) == (s->pre[lane] != 0);
        break;
    case COND_LAST:
    case COND_NLAST:
        pass &= (st->cond == COND_LAST) == seq_last(s);
        judged = 1;
        break;
    default:
        if (cond_ab_parts(st->cond, &a, &b)) {
            pass &= loop % b == a - 1u;
            judged = 1;
        }
        break;
    }
    if (judged)
        s->pre[lane] = (uint8_t)pass;
    return pass;
}

static uint32_t arp_pick(seq_t *s, uint32_t t, uint32_t mode, uint32_t i, uint32_t n, uint32_t prev)
{
    uint32_t x = live_arp_draws(mode, n, prev) ? rnd_t(s, t) : 0u;   /* (the track's dice: LOCK freezes them) */
    return live_arp_place(mode, i, n, prev, x);   /* (the live arp's orders: one meaning for both) */
}

/* ------------------------------------------------------------------ strum --- */
/* STRUM (docs/DESIGN.md § Strum; seq/params.h PID_STRUM, seq/live.h live_strum): a chord's notes each at their own
 * frame, so the pool, the governor's admission and a MIDI track's receiver get every note when it sounds. Step
 * chords (fire) and live chords (seq_block_view's drain); never an arp's notes, which are one at a time already.
 * v: the five values as stored. 0: no strum at all (TIME 0, HUMAN 0, TAPER 0: the chord as it always played) */
static int strum_of(const int32_t v[ST_N], live_strum_t *p)
{
    if (v[ST_TIME] <= 0 && v[ST_HUMAN] <= 0 && !v[ST_TAPER])
        return 0;
    p->time = (float)(v[ST_TIME] > 0 ? v[ST_TIME] : 0) * ((float)ST_TIME_MS * 0.001f * GROOVE_SR);
    p->mode = (uint8_t)(v[ST_MODE] > 0 && v[ST_MODE] < (int32_t)STM_COUNT ? v[ST_MODE] : STM_UP);
    p->shape = (float)v[ST_SHAPE] * 0.01f;
    p->human = (float)(v[ST_HUMAN] > 0 ? v[ST_HUMAN] : 0) * 0.01f;
    p->taper = (float)v[ST_TAPER] * 0.01f;
    return 1;
}

/* this chord's way on track t: DOWN, or ALT's turn (a bit a track: it flips with every chord) */
static int strum_down(seq_t *s, uint32_t t, const live_strum_t *p)
{
    int down = p->mode == STM_DOWN;
    if (p->mode == STM_ALT) {
        down = s->salt >> t & 1u;
        s->salt = (uint16_t)(s->salt ^ 1u << t);
    }
    return down;
}

static uint32_t strum_vel(uint32_t vel, float lvl)
{
    int32_t v = (int32_t)((float)vel * lvl + 0.5f);
    return (uint32_t)(v < 1 ? 1 : v > 127 ? 127 : v);
}

/* A live note-off (the key let go) while the note's own start still waits in the queue (its place in a strum): it
 * lands a short hold after that start, never before it. 0: nothing waits, the note ends now. Only a live strum's
 * note-ons are marked (value SEQ_LIVE_HELD): a step's note of the same pitch queued ahead is not this key's */
static float live_off_at(const seq_t *s, uint32_t lane, uint32_t note)
{
    uint32_t i;
    for (i = s->nq; i-- > 0;)
        if (s->q[i].type == EV_NOTE_ON && s->q[i].value == SEQ_LIVE_HELD && s->q[i].lane == lane
            && s->q[i].note == note)
            return (float)s->q[i].at + SEQ_STRUM_HOLD;
    return 0.0f;
}

static void q_cut(seq_t *s, uint32_t j)   /* the queue's event j out */
{
    for (; j + 1u < s->nq; j++)
        s->q[j] = s->q[j + 1u];
    s->nq--;
}

/* STRUM's join (0.4.3, docs/DESIGN.md § Strum): single notes on a track with STRUM TIME (a played key's, MIDI in's)
 * that arrive within SEQ_STRUM_JOIN of the last one are one chord, strummed by the track's live STRUM over the notes
 * gathered so far (MODE by pitch, as a step's chord): each one's place from the first one's frame, never before it
 * arrived. The first sounds at once and a note alone is untouched; notes that arrive on one frame (a chord over MIDI
 * in) are one chord of that frame. A note still waiting in the queue moves to its new place as others join (a
 * note-off of its key queued since moves with it: SEQ_STRUM_HOLD after its start at least); one handed out stays.
 * 0: no join (TIME 0, a kit's lane, a full queue): the caller plays the note at once, as ever */
static int strum_join(seq_t *s, uint32_t t, uint32_t lane, uint32_t note, uint32_t vel)
{
    int32_t sv[ST_N];
    live_strum_t sp;
    uint32_t now = s->frames, d, i, j, k, n;
    if (lane >= GROOVE_TRACKS || !room(s, 2) || seq_value(s, t, lane, PID_STRUM + ST_TIME) <= 0)
        return 0;
    for (i = 0; i < ST_N; i++)
        sv[i] = seq_value(s, t, lane, PID_STRUM + i);
    strum_of(sv, &sp);
    d = now - s->sj.at;
    if (!s->sj.n || s->sj.lane != lane || s->sj.n >= GROOVE_CHORD || d > 0xFFFFu
        || d - s->sj.arr[s->sj.n - 1u] > SEQ_STRUM_JOIN) {   /* a new chord: its way and its dice */
        s->sj.n = 0;
        s->sj.at = now;
        s->sj.lane = (uint8_t)lane;
        s->sj.down = (uint8_t)strum_down(s, t, &sp);
        s->arng = s->arng ? s->arng : 1u;
        s->arng ^= s->arng << 13, s->arng ^= s->arng >> 17, s->arng ^= s->arng << 5;
        s->sj.seed = s->arng;
        d = 0;
    }
    k = s->sj.n;
    n = k + 1u;
    s->sj.note[k] = (uint8_t)note;
    s->sj.vel[k] = (uint8_t)vel;
    s->sj.arr[k] = (uint16_t)d;
    s->sj.n = (uint8_t)n;
    if (n == 1u) {                    /* (alone so far: at once, as played; marked, so one more on this frame moves it) */
        push(s, 0.0f, EV_NOTE_ON, t, lane, note, vel, 0, SEQ_LIVE_HELD);
        return 1;
    }
    for (i = 0; i < n; i++) {
        uint32_t r = 0, nt = s->sj.note[i];
        int32_t was = -1;
        float off, lv, at;
        if (i < k) {                  /* gathered before: still waiting in the queue? */
            for (j = 0; j < s->nq; j++)
                if (s->q[j].type == EV_NOTE_ON && s->q[j].value == SEQ_LIVE_HELD && s->q[j].lane == lane
                    && s->q[j].note == nt)
                    break;
            if (j == s->nq)
                continue;             /* (sounding already: it keeps its place) */
            was = s->q[j].at;
            q_cut(s, j);
        }
        for (j = 0; j < n; j++)
            r += s->sj.note[j] < nt || (s->sj.note[j] == nt && j < i);
        live_strum(&sp, r, n, s->sj.down, s->sj.seed, &off, &lv);
        if (off < (float)s->sj.arr[i])
            off = (float)s->sj.arr[i];
        at = off - (float)d;
        at = at > 0.0f ? at : 0.0f;
        push(s, at, EV_NOTE_ON, t, lane, nt, strum_vel(s->sj.vel[i], lv), 0, SEQ_LIVE_HELD);
        if (was >= 0)                 /* its key let go meanwhile: the note-off follows it */
            for (j = 0; j < s->nq; j++)
                if (s->q[j].type == EV_NOTE_OFF && s->q[j].lane == lane && s->q[j].note == nt
                    && s->q[j].at >= was && (float)s->q[j].at < at + SEQ_STRUM_HOLD) {
                    uint32_t ov = s->q[j].vel;
                    q_cut(s, j);
                    push(s, at + SEQ_STRUM_HOLD, EV_NOTE_OFF, t, lane, nt, ov, 0, 0);
                    break;
                }
    }
    return 1;
}

/* SLIDE (0.5.6, shared spec § 4): a melodic step with SF_SLIDE holds its last note past its own length, to a step
 * after the lane's next trig at most (slide_end; the fallback when that trig does not play: a PROB, a condition, a
 * mute), its note-off marked SEQ_OFF_SLIDE. The next trig that plays takes it over here, before its own notes: a held
 * note of a pitch the trig plays again is tied (its note-off goes, the trig's note-on is skipped and its note-off
 * ends the held one: bit k of the result, the trig's note k); any other is let go one frame after the trig's note-on,
 * so a gliding engine (voice/pool.c legato_voice) slides from the held voice and the rest play legato with no gap */
static uint32_t slide_into(seq_t *s, uint32_t lane, float at, const uint8_t *notes, uint32_t n)
{
    int32_t t0 = at < 0.0f ? 0 : (int32_t)at;
    uint32_t j = 0, k, tie = 0;
    while (j < s->nq) {
        seq_ev_t e = s->q[j];
        uint32_t same = 0;
        if (e.type != EV_NOTE_OFF || e.lane != lane || e.pid != SEQ_OFF_SLIDE || e.at < t0) {
            j++;
            continue;
        }
        for (k = 0; k < n; k++)
            if (notes[k] == e.note && !(tie >> k & 1u)) {
                tie |= 1u << k;
                same = 1;
                break;
            }
        q_cut(s, j);
        if (!same)                    /* (pid 0 now: the loop passes it if it lands further on) */
            push(s, at + 1.0f, EV_NOTE_OFF, e.track, lane, e.note, e.vel, 0, 0);
    }
    return tie;
}

/* a SLIDE step's note-off: one step past the lane's next trig (its own step's, a whole LEN on, when it is the only
 * one), so the note sounds into that trig however late its micro-timing */
static float slide_end(const pattern_t *pat, uint32_t lane, uint32_t st_i, float at, float spp)
{
    uint32_t len = pat->trk[lane].len, d;
    len = len < 1u ? 1u : len > GROOVE_MAX_STEPS ? GROOVE_MAX_STEPS : len;
    for (d = 1; d < len; d++)
        if (pattern_step_c(pat, lane, (st_i + d) % len)->flags & SF_TRIG)
            break;
    return at + (float)(d + 1u) * spp;
}

/* FOLLOW (0.5.5, seq/follow.h): a melodic trig's notes (n of them) moved into its leader's chord when the track
 * follows one that has a chord (a track's last step played, else its lane's last step; or the pattern's conductor on
 * the 16th being judged), then the chord they make kept as the track's own lead. The count left. Only while some
 * track follows (seq_t.fol_on): otherwise fire never calls it */
static __attribute__((noinline)) uint32_t fol_fire(seq_t *s, const pattern_t *pat, uint32_t t, uint8_t *notes,
                                                   uint32_t n)
{
    const project_t *P = s->prj;
    uint32_t f = (uint32_t)P->trk[t].p[PID_FOLLOW], ref;
    fol_chord_t L, me;
    int ok = 0;
    if (f && !(s->fol_cyc >> t & 1u)) {
        int32_t l = fol_leader(P, t);
        if (f == FOL_COND)
            ok = fol_cond(P, pat, s->fol_ps, &L);
        else if (l >= 0 && s->lead_pc[l])
            L.pc = s->lead_pc[l], L.root = s->lead_root[l], ok = 1;
        else if (l >= 0)
            ok = fol_last(pat, (uint32_t)l, pat->trk[l].len, &L);
        if (ok && fol_ref(pat, t, pat->trk[t].len, &ref))
            n = fol_apply(notes, n, ref, &L, P->trk[t].p[PID_FIT] == FIT_TONES ? FIT_TONES : FIT_ROOT);
    }
    fol_of_notes(notes, n, &me);
    s->lead_pc[t] = me.pc;
    s->lead_root[t] = me.root;
    return n;
}

static void fire(seq_t *s, const pattern_t *pat, uint32_t t, uint32_t lane, uint32_t sound, uint32_t st_i,
                 uint32_t loop, float t0, float spp)
{
    const step_t *st = pattern_step_c(pat, lane, st_i);
    uint8_t notes[GROOVE_CHORD];
    uint32_t n = 0, i, k, acc, tie = 0;
    int32_t nlock = -1;               /* a NOTE lock: the trig's lowest note (its chord moves with it) */
    int32_t sv[ST_N] = {0, 0, 0, 0, 0};   /* the track's STRUM, this trig's locks on top */
    float at, len;
    if (!(st->flags & SF_TRIG) || !cond_pass(s, st, t, lane, loop))
        return;
    if (lane < GROOVE_TRACKS)
        for (i = 0; i < ST_N; i++)
            sv[i] = s->prj->trk[t].p[PID_STRUM + i];
    at = t0 + (float)st->micro * spp * (1.0f / 24.0f);
    if (s->tearly && at < s->tmin)    /* (SWING TYPE's early offset and the micro-timing: half a step at most) */
        at = s->tmin;
    if (at < 0.0f)
        at = 0.0f;
    /* the trig's locks, just before its notes; a trig without any drops the last one's */
    if (st->flags & SF_LOCKS) {
        push(s, at, EV_LOCK_CLEAR, t, lane, 0, 0, 0, 0);
        for (i = pattern_lock_first(pat, lane, st_i); i < pat->nlock; i++) {
            uint32_t e = pat->lock[i];
            if (LOCK_LANE(e) != lane || LOCK_STEP(e) != st_i)
                break;
            if (LOCK_PID(e) == PID_NOTE)   /* (the trig's own: it moves the notes below, nothing to hold on to) */
                nlock = lock_value(e);
            else
                push(s, at, EV_LOCK, t, lane, 0, 0, LOCK_PID(e), lock_value(e));
            if (LOCK_PID(e) >= PID_STRUM && LOCK_PID(e) < PID_STRUM + ST_N && lane < GROOVE_TRACKS)
                sv[LOCK_PID(e) - PID_STRUM] = lock_value(e);   /* (.. and this chord's strum: read here, not live) */
        }
        s->had_locks[lane] = 1;
    } else if (s->had_locks[lane]) {
        push(s, at, EV_LOCK_CLEAR, t, lane, 0, 0, 0, 0);
        s->had_locks[lane] = 0;
    }
    if (lane < GROOVE_TRACKS) {
        const uint8_t *nt = pat->note[lane][st_i];
        for (k = 0; k < GROOVE_CHORD; k++)
            if (nt[k] <= 127u)
                notes[n++] = nt[k];
        if (nlock >= 0)               /* the chord's shape kept, as entered (ORDER plays it so) */
            notes_move(notes, n, nlock);
        if (s->fol_on && n)           /* (FOLLOW: as heard from here on; nothing runs while no track follows) */
            n = fol_fire(s, pat, t, notes, n);
    } else {
        notes[n++] = (uint8_t)sound;
    }
    if (!n)
        return;
    acc = (st->flags & SF_ACCENT) != 0u;
    len = (float)st->len * spp * (1.0f / (float)STEP_LEN_UNIT);
    if (lane >= GROOVE_TRACKS)        /* (a kit sound struck again: the hit before lets go here) */
        offs_to(s, lane, at);
    else if (s->slide_on >> lane & 1u) {   /* (SLIDE: the step before holds into this one; an arp ties nothing) */
        s->slide_on = (uint16_t)(s->slide_on & ~(1u << lane));
        tie = slide_into(s, lane, at, notes, ARP_MODE(st->arp) != ARP_OFF ? 0u : n);
    }
    if (ARP_MODE(st->arp) != ARP_OFF && lane < GROOVE_TRACKS) {
        uint32_t mode = ARP_MODE(st->arp), cnt, prev = 0xFFu;
        float iv = spp * arp_rate_iv(ARP_RATE(st->arp));
        if (mode != ARP_ORDER)        /* sorted for the directions; ORDER plays them as entered */
            for (i = 1; i < n; i++)
                for (k = i; k > 0 && notes[k - 1u] > notes[k]; k--) {
                    uint8_t x = notes[k];
                    notes[k] = notes[k - 1u];
                    notes[k - 1u] = x;
                }
        cnt = (uint32_t)(len / iv + 0.001f);   /* (x1.5's 2/3 step: 3 in a 2-step length) */
        cnt = cnt < 1u ? 1u : cnt > 64u ? 64u : cnt;
        for (i = 0; i < cnt && room(s, 2); i++) {
            uint32_t nn;
            prev = arp_pick(s, t, mode, i, n, prev);
            nn = notes[prev];
            push(s, at + (float)i * iv, EV_NOTE_ON, t, lane, nn, st->vel, acc, 0);
            push(s, at + (float)i * iv + iv * 0.75f, EV_NOTE_OFF, t, lane, nn, 0, 0, 0);
        }
    } else {
        uint32_t r = step_ratchet(st);
        float iv = spp / (float)r, hl = r > 1u && len > iv * 0.75f ? iv * 0.75f : len;
        live_strum_t sp;
        uint8_t rank[GROOVE_CHORD];
        int strum = n > 1u && strum_of(sv, &sp);
        int slide = lane < GROOVE_TRACKS && (st->flags & SF_SLIDE);
        float send = slide ? slide_end(pat, lane, st_i, at, spp) : 0.0f;
        if (slide)
            s->slide_on = (uint16_t)(s->slide_on | 1u << lane);
        if (strum) {
            /* each note's place by pitch (the chord is stored as entered); a ratchet's every hit is strummed, its
             * spread inside the first half of the hit so the next hit never meets it (ALT: a hit each way) */
            for (k = 0; k < n; k++) {
                rank[k] = 0;
                for (i = 0; i < n; i++)
                    rank[k] = (uint8_t)(rank[k] + (notes[i] < notes[k] || (notes[i] == notes[k] && i < k)));
            }
            if (r > 1u && sp.time > iv * 0.5f)
                sp.time = iv * 0.5f;
        }
        for (i = 0; i < r; i++) {
            int32_t v = st->vel;
            float h0 = at + (float)i * iv, hold = hl < SEQ_STRUM_HOLD ? hl : SEQ_STRUM_HOLD;
            uint32_t seed = 0;
            int down = 0;
            if (r > 1u && st->ramp)   /* the ramp: from the step's velocity to (1 + ramp) times it, last hit */
                v += (int32_t)st->vel * st->ramp * (int32_t)i / (100 * (int32_t)(r - 1u));
            v = v < 1 ? 1 : v > 127 ? 127 : v;
            if (strum) {
                down = strum_down(s, t, &sp);
                if (sp.mode == STM_RANDOM || sp.human > 0.0f)   /* (the dice only where the strum throws them) */
                    seed = rnd_t(s, t);
            }
            for (k = 0; k < n && room(s, 2); k++) {
                float on = h0, off = h0 + hl, lv = 1.0f;
                if (strum) {
                    live_strum(&sp, rank[k], n, down, seed, &on, &lv);
                    if (r > 1u && on > iv * 0.5f)
                        on = iv * 0.5f;
                    on += h0;
                    if (off < on + hold)   /* a note-off never overtakes its note: a short hold at least */
                        off = on + hold;
                    if (i + 1u < r && off > h0 + iv - 1.0f)   /* (.. and is out before the next hit's same note) */
                        off = h0 + iv - 1.0f;
                }
                if (slide && i + 1u == r && off < send)   /* SLIDE: the last hit holds into the next trig */
                    off = send;
                if (!i && (tie >> k & 1u))   /* (tied: the held note goes on; this off ends it) */
                    push(s, off, EV_NOTE_OFF, t, lane, notes[k], 0, slide && i + 1u == r ? SEQ_OFF_SLIDE : 0u, 0);
                else {
                    push(s, on, EV_NOTE_ON, t, lane, notes[k], strum ? strum_vel((uint32_t)v, lv) : (uint32_t)v, acc,
                         0);
                    push(s, off, EV_NOTE_OFF, t, lane, notes[k], 0, slide && i + 1u == r ? SEQ_OFF_SLIDE : 0u, 0);
                }
            }
        }
    }
}

/* word i's changes asked for and not yet landed. MUTES PATTERN: none on a pattern's own words while want is still
 * the pattern before's (seq.h: mtake, mseen) */
static uint32_t mutes_diff(const seq_t *s, uint32_t i)
{
    if (SM_PAT(i) && s->mtake != s->mseen)
        return 0;
    return (uint32_t)(s->want[i] ^ s->on[i]);
}

/* the main loop's mutes and solos into on: a waiting bit on its boundary (bar, pat: this step is one), the rest now */
static void mutes_land(seq_t *s, int bar, int pat)
{
    uint32_t i;
    for (i = 0; i < SM_N; i++) {
        uint32_t d = mutes_diff(s, i), wb = s->at_bar[i], wp = s->at_pat[i];
        if (d)
            s->on[i] = (uint16_t)(s->on[i] ^ ((d & ~(wb | wp)) | (bar ? d & wb : 0u) | (pat ? d & wp : 0u)));
    }
}

/* MUTES PATTERN: pat took over. Its own mutes are what plays from this step (before its trigs are judged); a
 * change still waiting lands on top with the value it asked for; what the pattern left ended with is kept for the
 * main loop (mleft), which follows with want (mtake) */
static void mutes_take(seq_t *s, const pattern_t *pat)
{
    uint32_t k;
    for (k = 0; k < SM_PAT_N; k++) {
        uint32_t w = SM_PAT_W(k), d = mutes_diff(s, w);
        s->mleft[k] = s->on[w];
        s->on[w] = (uint16_t)((pattern_mutes(pat, k) & ~d) | (s->want[w] & d));
    }
    s->mtake = (uint8_t)(s->mtake + 1u);
}

/* a kit lane muted, or out by another's solo: the lane's slot's words (a SIZE 22 kit's section B is the other slot's);
 * so: the kit's solos, both words of a SIZE 22 (any solo in the kit: only those) */
static int lane_out(const uint16_t *on, uint32_t lane, uint32_t so)
{
    uint32_t k = lane - GROOVE_TRACKS, w = k / GROOVE_KIT_SOUNDS, b = k % GROOVE_KIT_SOUNDS;
    return (on[SM_KMUTE + w] >> b & 1u) || (so && !(on[SM_KSOLO + w] >> b & 1u));
}

/* track t's step st (pass loop) at frame t0, its steps tsp frames long: every lane of it the mutes and solos (on)
 * let play */
static void track_fire(seq_t *s, const pattern_t *pat, const uint16_t *on, uint32_t t, uint32_t st, uint32_t loop,
                       float t0, float tsp)
{
    const project_t *P = s->prj;
    uint32_t l, nl, kit = P->trk[t].kit, so;
    if ((on[SM_MUTE] >> t & 1u) || (on[SM_SOLO] && !(on[SM_SOLO] >> t & 1u)))
        return;
    if (kit >= GROOVE_KIT_SLOTS) {
        fire(s, pat, t, t, 0, st, loop, t0, tsp);
        return;
    }
    nl = project_lanes(P, t);
    so = on[SM_KSOLO + kit] | (P->trk[t].kit22 ? on[SM_KSOLO + (kit ^ 1u)] : 0u);
    for (l = 0; l < nl; l++) {
        uint32_t lane = project_track_lane(P, t, l);
        if (!lane_out(on, lane, so))
            fire(s, pat, t, lane, l, st, loop, t0, tsp);
    }
}

/* A track at another SPEED (docs/DESIGN.md § Sequencer), on pattern 16th pnext at frame T: its steps that start
 * from where the last call left off (seq_t.done) to the end of this 16th, and as far past it as a step's
 * micro-timing can pull it early beyond the look-ahead (ptrack_early: a slower track only). A faster track's one or
 * two steps sit inside the 16th at their tick; a slower track's step is queued up to 3.5 16ths before its own, with
 * the mutes as they will stand there (the changes waiting for a bar or the pattern's start that lies between
 * landed). end: the tick of the pattern's coming end. A step at or past it is the next pattern's when one is
 * queued: held back (it is processed on that pattern's first 16th, or on this one's next pass if the queue goes);
 * with none queued it runs on, and the end then takes no pattern over (seq_t.edge: one pass later). Swing: the
 * odd points of the track's speed grid on the global tick (at 1x that is the global off-beat 16th), delayed by the
 * swing share of its own step */
enum { EDGE_NONE, EDGE_RAN, EDGE_HELD };
static __attribute__((noinline)) void speed_fire(seq_t *s, const pattern_t *pat, uint32_t t, float T, float spp,
                                                 uint32_t end, uint32_t bar, uint32_t ml)
{
    const ptrack_t *pt = &pat->trk[t];
    uint32_t d = ptrack_ticks(pt), p24 = s->pnext * PTICKS, hi = p24 + PTICKS + ptrack_early(pt);
    uint32_t lo = s->done[t] > p24 ? s->done[t] : p24, goff = (s->gnext - s->pnext) * PTICKS, at, n, loop, st, i;
    uint32_t sw = pt->swing ? pt->swing : s->prj->swing, ty = project_swtype(s->prj, t);
    float tsp = spp * SPD_MULT[pt->speed < SPD_COUNT ? pt->speed : 0u];
    uint16_t on2[SM_N];
    for (at = ptrack_next(pt, lo), n = 0; at < hi && n < 4u; at = ptrack_next(pt, at + 1u), n++) {
        const uint16_t *on = s->on;
        uint32_t q = at / PTICKS;     /* (the 16th it starts in) */
        float t0 = T + (float)(at - p24) * spp * (1.0f / (float)PTICKS);
        if (at >= end) {
            if (s->edge == EDGE_NONE)
                s->edge = s->queue_on && s->queue_gen != s->queue_done ? EDGE_HELD : EDGE_RAN;
            if (s->edge == EDGE_HELD) {
                hi = end;
                break;
            }
        }
        if (q > s->pnext) {           /* early: the mutes of its own 16th */
            int b = q / bar != s->pnext / bar, e = q / ml != s->pnext / ml;
            for (i = 0; i < SM_N; i++) {
                uint32_t x = mutes_diff(s, i);
                on2[i] = (uint16_t)(s->on[i] ^ ((b ? x & s->at_bar[i] : 0u) | (e ? x & s->at_pat[i] : 0u)));
            }
            on = on2;
        }
        s->tearly = 0;
        if (ty == SWT_STRAIGHT) {
            if (((at + goff) / d) & 1u)
                t0 += (float)((int32_t)sw - 50) * tsp * (1.0f / 50.0f);
        } else {                      /* SWING TYPE: its template on the track's own steps from the pattern's start */
            float o = swt_steps(ty, at / d, sw) * tsp;
            s->tmin = t0 - 0.5f * tsp;
            s->tearly = o < 0.0f;
            t0 += o;
        }
        st = ptrack_at(pt, at, &loop, 0);
        lock_loop(s, t, loop);
        s->fol_ps = q;                /* (FOLLOW COND: the 16th it starts in) */
        track_fire(s, pat, on, t, st, loop, t0, tsp);
    }
    s->done[t] = hi > lo ? hi : lo;
}

static void process_step(seq_t *s, float T, float spp)
{
    const project_t *P = s->prj;
    const pattern_t *pat;
    uint32_t t, odd = s->gnext & 1u, r, ml, bar, beat, end = 0, was = s->pnext, i;
    uint8_t ord[GROOVE_TRACKS];
    ml = s->pnext % pattern_master_len(s->slot[s->cur]);   /* (0: the pattern's end, or its very first step) */
    if (s->pnext && !ml)
        s->ends = (uint8_t)(s->ends + 1u);
    if (!ml) {
        /* the queued pattern takes over at the end of this one, unless a slower track's steps past the end are
         * out already (EDGE_RAN: then at the next end) */
        if (s->queue_on && s->queue_gen != s->queue_done && s->edge != EDGE_RAN) {
            s->cur ^= 1u;
            s->queue_done = s->queue_gen;
            s->pnext = 0;
            for (t = 0; t < GROOVE_LANES; t++)
                s->pre[t] = 0;
            for (t = 0; t < GROOVE_TRACKS; t++)
                s->done[t] = 0, s->lk_loop[t] = 0xFFFFFFFFu;   /* (every track's loop starts: LOCK) */
            if (P->mutes == MM_PATTERN)
                mutes_take(s, s->slot[s->cur]);
        }
        s->edge = EDGE_NONE;
        if (was)                      /* a new pass: LAST as the main loop armed it (start: at PLAY) */
            s->last_pass = s->last_arm;
    }
    pat = s->slot[s->cur];
    ml = pattern_master_len(pat);
    bar = pattern_bar(pat);
    beat = pattern_beat(pat);
    mutes_land(s, s->pnext % bar == 0u, s->pnext % ml == 0u);   /* (before this step's trigs) */
    r = s->sring_w++ & 7u;
    s->sring[r].pstep = s->pnext;
    s->sring[r].gstep = s->gnext;
    s->sring[r].slot = s->cur;
    for (t = 0; t < SM_N; t++)
        s->sring[r].m[t] = s->on[t];
    push(s, T, EV_STEP, 0, 0, 0, 0, 0, (int32_t)r);
    /* the click: a beat of the pattern's signature, counted from its start; pid 1: a bar's first */
    if (s->pnext % beat == 0u && (P->rec.click == CK_ALWAYS || (P->rec.click == CK_REC && s->rec)))
        push(s, T, EV_CLICK, 0, 0, 0, 0, s->pnext % bar == 0u, 0);
    if (P->clock == CLOCK_INT && P->clock_out)
        for (t = 0; t < CLOCKS_PER_STEP; t++)
            push(s, T + (float)t * spp * (1.0f / (float)CLOCKS_PER_STEP), EV_CLOCK, 0, 0, 0, 0, 0, 0);
    /* FOLLOW: the tracks another follows first, so on one step the chord comes before the note that follows it; with
     * none following, the order 1..12 it always was */
    s->fol_on = (uint8_t)fol_order(P, ord, &s->fol_cyc);
    for (i = 0; i < GROOVE_TRACKS; i++) {
        const ptrack_t *pt;
        uint32_t sw, loop, st, ty;
        float delay;
        t = s->fol_on ? ord[i] : i;
        pt = &pat->trk[t];
        s->fol_ps = s->pnext;
        if (pt->speed) {              /* another SPEED: its own steps, by the tick */
            if (!end)
                end = (s->pnext / ml + 1u) * ml * PTICKS;
            speed_fire(s, pat, t, T, spp, end, bar, ml);
            continue;
        }
        s->done[t] = (s->pnext + 1u) * PTICKS;
        st = ptrack_step(pt, s->pnext, &loop);   /* (its LEN and RESET; a KIT's lanes all follow it) */
        lock_loop(s, t, loop);        /* (muted too: a locked copy keeps in step) */
        if ((s->on[SM_MUTE] >> t & 1u) || (s->on[SM_SOLO] && !(s->on[SM_SOLO] >> t & 1u)))
            continue;
        sw = pt->swing ? pt->swing : P->swing;
        ty = project_swtype(P, t);
        s->tearly = 0;
        if (ty == SWT_STRAIGHT) {     /* (the swing as it always was, to the float) */
            delay = odd ? (float)((int32_t)sw - 50) * spp * (1.0f / 50.0f) : 0.0f;
        } else {                      /* SWING TYPE: its template on the pattern's 16th */
            delay = swt_steps(ty, s->pnext, sw) * spp;
            s->tmin = T - 0.5f * spp;
            s->tearly = delay < 0.0f;
        }
        track_fire(s, pat, s->on, t, st, loop, T + delay, spp);
    }
    s->gnext++;
    s->pnext++;
}

/* -------------------------------------------------------------- live arp --- */
/* docs/DESIGN.md § Live chords and arp. The main loop sends each key's notes (or its chord's) held and let go
 * (seq_live_arp); the arp plays them in the track's order at its rate, in the render's event timing: on the global
 * step grid while playing (with the track's swing, so a 1/16 arp lands where its steps do), on its own clock at the
 * tempo while stopped. The first note of a run sounds at once, the next on the grid at least half a note later */
static void arp_remove(seq_arp_t *a, uint32_t i)
{
    for (; i + 1u < a->n; i++) {
        a->note[i] = a->note[i + 1u];
        a->ref[i] = a->ref[i + 1u];
        a->vel[i] = a->vel[i + 1u];
    }
    a->n--;
}

static void arp_key(seq_t *s, uint32_t t, uint32_t note, uint32_t vel)
{
    seq_arp_t *a = &s->arp[t];
    const project_live_t *L = &s->prj->live[t];
    uint32_t i;
    if (L->arp == LA_OFF || project_is_kit(s->prj, t))
        return;
    if (vel && !a->held) {            /* nothing held: the new keys replace what LATCH kept, from the start */
        a->n = 0;
        a->go = 1;
        a->cyc = 0;
    }
    for (i = 0; i < a->n && a->note[i] != note; i++)
        ;
    if (vel) {
        if (i < a->n) {
            a->ref[i]++;
            a->vel[i] = (uint8_t)vel;
        } else if (a->n < SEQ_ARP_NOTES) {
            a->note[a->n] = (uint8_t)note;
            a->ref[a->n] = 1;
            a->vel[a->n++] = (uint8_t)vel;
        } else {
            return;                   /* (full: that note is not in it, and its let-go finds nothing) */
        }
        a->held++;
        a->chg = 1;
        return;
    }
    if (i >= a->n || !a->ref[i])
        return;
    a->ref[i]--;
    a->held--;
    if (!a->ref[i] && L->arp != LA_LATCH) {
        arp_remove(a, i);
        a->chg = 1;
    }
}

static float ceil_to(float x, float iv)   /* the grid of iv's first point at or after x */
{
    return -live_floor(-x / iv) * iv;
}

/* one note of the arp at frame f (gp: its place on the grid, for live record), off after GATE of its slot */
static void arp_note(seq_t *s, uint32_t t, seq_arp_t *a, const project_live_t *L, float f, float ifr, float gp,
                     int first)
{
    uint8_t idx[SEQ_ARP_NOTES];
    uint32_t i, k, nn = a->n, len = nn * (L->oct ? L->oct : 1u), j, note;
    float off;
    for (i = 0; i < nn; i++)
        idx[i] = (uint8_t)i;
    if (L->mode != ARP_ORDER)         /* by pitch for the directions; ORDER as played */
        for (i = 1; i < nn; i++)
            for (k = i; k > 0 && a->note[idx[k - 1u]] > a->note[idx[k]]; k--) {
                uint8_t x = idx[k];
                idx[k] = idx[k - 1u];
                idx[k - 1u] = x;
            }
    {   /* (a locked track: its own dice from its seed, again at its loop's start and a run's first note, the walk
         * from the bottom then) */
        uint32_t *rg = &s->arng, b = 1u << t, prev = first ? 0xFFu : a->last;
        if (s->prj->trk[t].lock) {
            if (first || (s->lk_arst & b)) {
                s->lk_arp[t] = project_lock_seed(s->prj, t) ^ 0x9E3779B9u;
                prev = 0xFFu;
            }
            rg = &s->lk_arp[t];
        }
        s->lk_arst = (uint16_t)(s->lk_arst & ~b);
        j = live_arp_pick(rg, L->mode, a->cyc, len, prev);
    }
    note = a->note[idx[j % nn]] + 12u * (j / nn);   /* OCTAVES: the list again an octave up */
    while (note > 127u)
        note -= 12u;
    off = L->gate >= 100u ? f + ifr + 1.0f : f + ifr * (float)L->gate * 0.01f;   /* legato: after the next on */
    if (room(s, 2)) {
        push(s, f, EV_NOTE_ON, t, t, note, a->vel[idx[j % nn]], 0, 0);
        push(s, off, EV_NOTE_OFF, t, t, note, 0, 0, 0);
    }
    a->last = (uint8_t)j;
    a->cyc = (uint8_t)((a->cyc + 1u) % live_arp_cycle(L->mode, len));
    if (s->tp.playing && s->rec && (uint8_t)(s->arec_w - s->arec_r) < SEQ_AREC) {   /* for live record */
        seq_arec_t *e = &s->arec[s->arec_w % SEQ_AREC];
        float x = (gp - (float)s->gnext + (float)s->pnext) * (float)QUANT_TICKS;
        e->tick = (int32_t)(x >= 0.0f ? x + 0.5f : x - 0.5f);
        e->track = (uint8_t)t;
        e->note = (uint8_t)note;
        e->vel = a->vel[idx[j % nn]];
        e->flags = (uint8_t)((first ? ARF_START : 0) | (a->chg ? ARF_CHG : 0));
        s->arec_w = (uint8_t)(s->arec_w + 1u);
    }
    a->chg = 0;
}

/* the live arp's place on the grid moved by the track's swing: STRAIGHT as live_swing always did; another SWING TYPE
 * by its template's points (the pattern's 16ths, as process_step plays them), the places between stretched */
static float arp_swing(const seq_t *s, float pos, uint32_t sw, uint32_t ty)
{
    float k, r, a, b;
    uint32_t q;
    if (ty == SWT_STRAIGHT)
        return live_swing(pos, sw);
    k = live_floor(pos);
    r = pos - k;
    q = (uint32_t)(int32_t)k - (s->gnext - s->pnext);   /* (the tables' periods are powers of 2: a wrap is a place) */
    a = swt_steps(ty, q, sw);
    b = swt_steps(ty, q + 1u, sw);
    return k + a + r * (1.0f + b - a);
}

static void arp_run(seq_t *s, uint32_t n, float spp)
{
    const project_t *P = s->prj;
    const pattern_t *pat = s->slot[s->cur];
    int grid = s->tp.playing != 0;
    float g0 = grid ? (float)s->gnext - s->next / spp : 0.0f;   /* the grid's place at the block's first frame */
    uint32_t t, i, k;
    for (t = 0; t < GROOVE_TRACKS; t++) {
        seq_arp_t *a = &s->arp[t];
        const project_live_t *L = &P->live[t];
        uint32_t sw = pat->trk[t].swing ? pat->trk[t].swing : P->swing, ty = project_swtype(P, t);
        float iv, ifr, f = 0.0f;
        if (a->n && (L->arp == LA_OFF || project_is_kit(P, t)))
            a->n = a->held = 0;       /* ARP turned off (or the track a KIT): it stops */
        if (a->n && L->arp != LA_LATCH)   /* LATCH turned off: what it kept goes */
            for (i = a->n; i > 0; i--)
                if (!a->ref[i - 1u])
                    arp_remove(a, i - 1u);
        if (!a->n) {
            a->go = 0;
            a->grid = (uint8_t)grid;
            continue;
        }
        iv = live_rate_steps(L->rate);
        ifr = iv * spp;
        if (!a->go && grid && !a->grid)   /* PLAY: from its own clock onto the grid, at the next of its points */
            a->pos = ceil_to(g0 + (a->fr > 0.0f ? a->fr : 0.0f) / spp, iv);
        a->grid = (uint8_t)grid;
        for (k = 0; k < 16u; k++) {
            float gp = g0;
            int first = a->go;
            if (first)
                f = 0.0f;
            else if (grid)
                f = (arp_swing(s, a->pos, sw, ty) - g0) * spp, gp = a->pos;
            else
                f = a->fr;
            if (f >= (float)n)
                break;
            if (f < 0.0f)
                f = 0.0f;
            arp_note(s, t, a, L, f, ifr, gp, first);
            if (first) {
                a->go = 0;
                if (grid)
                    a->pos = ceil_to(g0 + 0.5f * iv, iv);
                else
                    a->fr = ifr;
            } else if (grid) {
                a->pos += iv;
            } else {
                a->fr = f + ifr;
            }
        }
        a->fr = grid ? (arp_swing(s, a->pos, sw, ty) - g0) * spp - (float)n : a->fr - (float)n;
    }
}

/* ----------------------------------------------------------------- block --- */
static void start(seq_t *s)
{
    uint32_t l;
    s->next = 0.0f;
    s->gnext = s->pnext = 0;
    s->rng = s->prj->seed | 1u;
    s->edge = 0;
    s->salt = 0;                      /* (STRUM ALT: a run starts low note first) */
    s->lk_on = s->lk_arst = 0;        /* (LOCK: every track's first loop starts with step 0) */
    s->last_pass = s->last_arm;       /* (LAST: the first pass, as core_play armed it) */
    for (l = 0; l < GROOVE_TRACKS; l++)   /* (FOLLOW: no leader has played yet: each lane's last step stands in) */
        s->lead_pc[l] = 0;
    for (l = 0; l < GROOVE_LANES; l++)
        s->pre[l] = s->had_locks[l] = s->nact[l] = 0;
    for (l = 0; l < GROOVE_TRACKS; l++)
        s->done[l] = 0, s->lk_loop[l] = 0xFFFFFFFFu;
}

static void stop(seq_t *s)
{
    uint32_t i, k = 0, l;
    s->counting = 0;
    for (i = 0; i < s->nq; i++)       /* the notes that sound get their note-offs now; the rest is dropped */
        if (s->q[i].type == EV_NOTE_OFF) {
            s->q[k] = s->q[i];
            s->q[k++].at = 0;
        }
    s->nq = (uint16_t)k;
    for (l = 0; l < GROOVE_LANES; l++)
        s->nact[l] = s->had_locks[l] = 0;
}

/* a live lock (seq_t.act): the param id over 9 bits of value (the lane is the row; half a pattern lock's word) */
static uint16_t act_make(uint32_t pid, int32_t v)
{
    v = v < SEQ_ACT_VMIN ? SEQ_ACT_VMIN : v > SEQ_ACT_VMAX ? SEQ_ACT_VMAX : v;
    return (uint16_t)((pid & 127u) << 9 | ((uint32_t)v & 0x1FFu));
}
static uint32_t act_pid(uint16_t a) { return (uint32_t)a >> 9; }
static int32_t act_value(uint16_t a) { return (int32_t)((uint32_t)a << 23) >> 23; }

static void apply_lock(seq_t *s, const seq_ev_t *e)
{
    uint32_t l = e->lane, i;
    if (l >= GROOVE_LANES)
        return;
    if (e->type == EV_LOCK_CLEAR) {
        s->nact[l] = 0;
        return;
    }
    for (i = 0; i < s->nact[l]; i++)
        if (act_pid(s->act[l][i]) == e->pid) {
            s->act[l][i] = act_make(e->pid, e->value);
            return;
        }
    if (s->nact[l] < SEQ_ACT)
        s->act[l][s->nact[l]++] = act_make(e->pid, e->value);
}

uint32_t seq_block_view(seq_t *s, uint32_t n, const seq_ev_t **out)
{
    const project_t *P = s->prj;
    uint32_t r, got = 0, i, k;
    float spp;
    out_drop(s);
    mutes_land(s, !s->tp.playing, !s->tp.playing);   /* stopped: everything at once; playing: what does not wait */
    if (!s->tp.playing)
        for (i = 0; i < SM_N; i++)
            s->shown[i] = s->on[i];
    r = transport_apply(&s->tp);
    if (r == TRANSPORT_STARTED) {
        uint32_t pre = s->tp.req_pre;
        s->tp.req_pre = 0;
        start(s);
        if (P->clock == CLOCK_EXT) {  /* (the clock in starts it: PLAY waits for it) */
            s->tp.playing = 0;
        } else {
            if (pre) {                /* the count-in: step 0 pre steps ahead, a click on each beat of the pattern
                                       * about to play, a bar's first accented */
                uint32_t beat = pattern_beat(s->slot[s->cur]), beats = pattern_beats(s->slot[s->cur]);
                float bt = (float)beat * seq_spp(s);
                s->next = (float)pre * seq_spp(s);
                s->cnt_at = s->frames + (uint32_t)s->next;
                s->counting = 1;
                s->now_pstep = 0;
                s->step_frame = s->frames;
                if (P->rec.click != CK_OFF)
                    for (i = 0; i < pre / beat; i++)
                        push(s, (float)i * bt, EV_CLICK, 0, 0, 0, 0, i % beats == 0u, 0);
            }
            if (P->clock_out)         /* (after a count-in: with step 0) */
                push(s, s->next, EV_START, 0, 0, 0, 0, 0, 0);
        }
    } else if (r == TRANSPORT_STOPPED) {
        s->tp.req_pre = 0;
        stop(s);
        s->ext_run = 0;
        if (P->clock == CLOCK_INT && P->clock_out)
            push(s, 0.0f, EV_STOP, 0, 0, 0, 0, 0, 0);
    }
    while (s->live_r != s->live_w) {  /* the main loop's live notes, on the first frame */
        uint32_t e = s->live[s->live_r++ % SEQ_LIVE];
        uint32_t t = GROOVE_TRK(e & 15u), lane = e >> 22 & 63u, note = e >> 15 & 127u, vel = e >> 8 & 127u;
        if (e & SEQ_LIVE_ARP) {
            arp_key(s, t, note, vel);
        } else if (!room(s, 1)) {
            continue;                 /* (a full queue: dropped, as it always was) */
        } else if (!(e >> 31)) {      /* (let go inside its strum: after its start, live_off_at) */
            push(s, live_off_at(s, lane, note), EV_NOTE_OFF, t, lane, note, vel, 0, 0);
        } else if ((e >> 4 & 7u) == 0u) {   /* a single note: a played key's (place 1) may join (strum_join) */
            if (!((e >> 28 & 7u) == 1u && strum_join(s, t, lane, note, vel)))
                push(s, 0.0f, EV_NOTE_ON, t, lane, note, vel, 0, 0);
        } else {
            uint32_t cn = (e >> 4 & 7u) + 1u, ck = e >> 28 & 7u;
            int32_t sv[ST_N];
            live_strum_t sp;
            float on = 0.0f, lv = 1.0f;
            for (i = 0; i < ST_N; i++)
                sv[i] = cn > 1u ? seq_value(s, t, lane, PID_STRUM + i) : 0;
            if (cn > 1u && strum_of(sv, &sp)) {   /* a live chord's note k of cn, low to high: its place */
                if (!ck) {            /* (the chord's first entry: its way and its dice, kept for the rest) */
                    s->lst_down = (uint8_t)strum_down(s, t, &sp);
                    s->arng = s->arng ? s->arng : 1u;
                    s->arng ^= s->arng << 13, s->arng ^= s->arng >> 17, s->arng ^= s->arng << 5;
                    s->lst_seed = s->arng;
                }
                live_strum(&sp, ck, cn, s->lst_down, s->lst_seed, &on, &lv);
                push(s, on, EV_NOTE_ON, t, lane, note, strum_vel(vel, lv), 0, on >= 1.0f ? SEQ_LIVE_HELD : 0);
            } else {
                push(s, 0.0f, EV_NOTE_ON, t, lane, note, vel, 0, 0);
            }
        }
    }
    spp = seq_spp(s);
    if (s->tp.playing) {
        if (P->clock == CLOCK_EXT) {
            if (s->gnext == s->ext_k + 1u)   /* the next step: a step after the last boundary, at today's tempo */
                s->next = s->ext_bfr + spp;
            while (s->gnext < s->ext_limit && s->next - 0.5f * spp < (float)n) {
                process_step(s, s->next, spp);
                s->next += spp;
            }
        } else {
            while (s->next - 0.5f * spp < (float)n) {
                process_step(s, s->next, spp);
                s->next += spp;
            }
        }
    }
    arp_run(s, n, spp);
    /* hand out what falls in this block, in order */
    for (i = 0; i < s->nq && s->q[i].at < (int32_t)n; i++) {
        seq_ev_t *e = &s->q[i];
        if (e->type == EV_LOCK || e->type == EV_LOCK_CLEAR)
            apply_lock(s, e);
        else if (e->type == EV_STEP) {
            uint32_t ri = (uint32_t)e->value & 7u;
            s->counting = 0;
            s->now_pstep = s->sring[ri].pstep;
            s->now_slot = s->sring[ri].slot;
            for (k = 0; k < SM_N; k++)
                s->shown[k] = s->sring[ri].m[k];
            s->tp.step = s->sring[ri].gstep;
            s->tp.steps_fired++;
            s->step_frame = s->frames + (uint32_t)e->at;
        } else if (e->type == EV_NOTE_ON)
            s->notes_on++;
        got++;
    }
    for (; i < s->nq; i++)            /* (the rest keep their places behind this block's: out_drop closes up) */
        s->q[i].at -= (int32_t)n;
    s->nout = (uint16_t)got;
    *out = s->q;
    if (s->tp.playing)
        s->next -= (float)n;
    s->ext_bfr -= (float)n;
    s->frames += n;
    s->now_frames = s->frames - s->step_frame;
    return got;
}

uint32_t seq_block(seq_t *s, uint32_t n, seq_ev_t *out, uint32_t max)
{
    const seq_ev_t *e;
    uint32_t got = seq_block_view(s, n, &e), i;
    if (got > max)
        got = max;
    for (i = 0; i < got; i++)
        out[i] = e[i];
    return got;
}

void seq_midi_rt(seq_t *s, uint32_t byte, uint32_t frame)
{
    uint32_t now = s->frames + frame, k;
    out_drop(s);                      /* (a Stop empties the queue: the last block's events first) */
    if (s->prj->clock != CLOCK_EXT)
        return;
    switch (byte) {
    case 0xFA:                        /* start: from the top, step 0 on the first clock */
        start(s);
        s->tp.playing = 1;
        s->tp.req_play = 0;
        s->ext_run = 1;
        s->clk_count = 0;
        s->ext_limit = 0;
        s->ext_k = 0xFFFFFFFFu;
        break;
    case 0xFB:                        /* continue: from the step it stopped at */
        s->tp.playing = 1;
        s->tp.req_play = 0;
        s->ext_run = 1;
        s->clk_count = s->gnext * CLOCKS_PER_STEP;
        s->ext_limit = s->gnext;
        s->ext_k = 0xFFFFFFFFu;
        break;
    case 0xFC:
        if (s->tp.playing)
            stop(s);
        s->tp.playing = 0;
        s->ext_run = 0;
        break;
    case 0xF8:
        if (s->clk_last && now > s->clk_last) {
            float iv = (float)(now - s->clk_last);
            if (iv > 50.0f && iv < 20000.0f) {   /* 13 .. 5000 BPM worth: else a gap, not a tempo */
                s->clk_iv = s->clk_iv > 0.0f ? s->clk_iv + (iv - s->clk_iv) * 0.25f : iv;
                s->ext_spp = s->clk_iv * (float)CLOCKS_PER_STEP;
                s->ext_bpm = GROOVE_SR * 2.5f / s->clk_iv;
            }
        }
        s->clk_last = now;
        if (!s->ext_run)
            break;
        if (s->clk_count % CLOCKS_PER_STEP == 0u) {
            float o = (float)s->ext_ofs, spp = seq_spp(s);
            k = s->clk_count / CLOCKS_PER_STEP;   /* step k's boundary */
            s->ext_limit = k + 2u;    /* it, and the next one's lookahead */
            s->ext_k = k;
            /* CLK OFS (0.2.14): the boundary taken that far from its clock. The steps after it are placed from the
             * boundary at the measured tempo as before (seq_block), so earlier needs no more guessing than no
             * offset does: the reach from the last clock is shorter, not longer. Bounded at half a step early (a
             * trig's own micro-timing may pull it another half: a whole step before its clock is the last one's
             * arrival). A step no clock came before (the first after Start, one the lookahead had not reached)
             * cannot sound before its clock: at its arrival, the next ones in their offset places. And with no
             * tempo measured yet (the first clocks since power-on) nothing goes early: the step after would be
             * placed by the project's own tempo, not the master's */
            if (o < -0.5f * spp)
                o = -0.5f * spp;
            if (o < 0.0f && !(s->clk_iv > 0.0f))
                o = 0.0f;
            s->ext_bfr = (float)frame + o;
            if (s->gnext <= k)
                s->next = o > 0.0f ? (float)frame + o : (float)frame;   /* not processed yet: now (or + later) */
        }
        s->clk_count++;
        break;
    default:
        break;
    }
}

void seq_note_now(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel)
{
    out_drop(s);                      /* (the last block's events are not the coming block's) */
    if (!room(s, 1))
        return;
    if (!vel)                         /* (a note still waiting its place in a strum: after it, live_off_at) */
        push(s, live_off_at(s, lane, note), EV_NOTE_OFF, track, lane, note, 0, 0, 0);
    else if (!strum_join(s, track, lane, note, vel))
        push(s, 0.0f, EV_NOTE_ON, track, lane, note, vel, 0, 0);
}

int32_t seq_value(const seq_t *s, uint32_t track, uint32_t lane, uint32_t pid)
{
    uint32_t i;
    if (lane < GROOVE_LANES)
        for (i = 0; i < s->nact[lane]; i++)
            if (act_pid(s->act[lane][i]) == pid)
                return act_value(s->act[lane][i]);
    return project_lane_base(s->prj, track, lane, pid);
}

/* ------------------------------------------------------------- main loop --- */
static void live_put(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel, uint32_t k, uint32_t n)
{
    uint8_t w = s->live_w;
    if ((uint8_t)(w - s->live_r) >= SEQ_LIVE)
        return;                       /* (a full ring: the render is not running) */
    s->live[w % SEQ_LIVE] = (vel ? 1u << 31 : 0u) | k << 28 | (lane & 63u) << 22 | (note & 127u) << 15
        | (vel & 127u) << 8 | (n - 1u) << 4 | GROOVE_TRK(track);
    s->live_w = (uint8_t)(w + 1u);
}

void seq_live_chord(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel, uint32_t k, uint32_t n)
{
    n = n < 1u ? 1u : n > GROOVE_CHORD ? GROOVE_CHORD : n;
    live_put(s, track, lane, note, vel, n == 1u ? 1u : k < n ? k : 0u, n);   /* (a key's single note: place 1) */
}

void seq_live(seq_t *s, uint32_t track, uint32_t lane, uint32_t note, uint32_t vel)
{
    live_put(s, track, lane, note, vel, 0, 1);
}

void seq_live_arp(seq_t *s, uint32_t track, uint32_t note, uint32_t vel)
{
    uint8_t w = s->live_w;
    if ((uint8_t)(w - s->live_r) >= SEQ_LIVE)
        return;
    s->live[w % SEQ_LIVE] = GROOVE_TRK(track) << 22 | (note & 127u) << 15 | (vel & 127u) << 8 | SEQ_LIVE_ARP
        | GROOVE_TRK(track);
    s->live_w = (uint8_t)(w + 1u);
}

int seq_take_arec(seq_t *s, seq_arec_t *e)
{
    if (s->arec_r == s->arec_w)
        return 0;
    *e = s->arec[s->arec_r % SEQ_AREC];
    s->arec_r = (uint8_t)(s->arec_r + 1u);
    return 1;
}

void seq_req_queue(seq_t *s)
{
    s->queue_on = 1;
    s->queue_gen = (uint8_t)(s->queue_done + 1u);
}

void seq_req_unqueue(seq_t *s) { s->queue_on = 0; }

int seq_queued(const seq_t *s) { return s->queue_on && s->queue_gen != s->queue_done; }

uint32_t seq_now_tick(const seq_t *s)
{
    float spp = seq_spp(s);
    uint32_t k = spp > 1.0f ? (uint32_t)((float)s->now_frames * (float)PTICKS / spp) : 0u;
    return s->now_pstep * PTICKS + (k < PTICKS ? k : PTICKS - 1u);
}

uint32_t seq_track_step(const seq_t *s, uint32_t track)
{
    const ptrack_t *t = &s->slot[s->now_slot & 1u]->trk[GROOVE_TRK(track)];
    return t->speed ? ptrack_at(t, seq_now_tick(s), 0, 0) : ptrack_step(t, s->now_pstep, 0);
}

uint32_t seq_bar(const seq_t *s) { return pattern_bar(s->slot[s->cur & 1u]); }
