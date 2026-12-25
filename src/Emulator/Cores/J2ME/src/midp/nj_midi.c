/*
 * nano_j2me - nj_midi.c
 *
 * A Standard MIDI File player: enough of the format to make the music in the
 * corpus audible.
 *
 * ---------------------------------------------------------------------------
 * WHY THIS EXISTS
 * ---------------------------------------------------------------------------
 * 105 of the 238 titles in tests/games/ hand a .mid file to
 * Manager.createPlayer() within their first 200 frames, and 107 of them ship
 * no other audio at all - so before this file those games were silent, by
 * design: the runtime says "this runtime does not synthesise MIDI" and hands
 * back a Player that never makes a sound.  Saying so was right; leaving it
 * there was not.
 *
 * ---------------------------------------------------------------------------
 * RENDERING
 * ---------------------------------------------------------------------------
 * Streams keep the event timeline and synth state across pulls. NJ_MIDI_GM
 * enables the original shared wavetable bank in nj_gm.c. The compact
 * oscillators handle builds without the bank and low-memory streams.
 * Both paths support signed little-endian PCM, optional stereo pan, chorus
 * and reverb sends, live events, tempo changes, seeking and restart.
 * The whole-file helpers pull the same stream into a bounded PCM buffer.
 *
 * There is no file-scope mutable state here, deliberately: two VMs in one
 * process must not be able to see each other.
 */

#include "nj_midi.h"
#if NJ_MIDI_GM
#  include "nj_gm.h"
#endif

#if NJ_USE_LIBC
#  include <string.h>
#endif

#if NJ_ENABLE_MIDI

/* A minute of music.  Beyond that a title is looping, and the loop is better
 * served by the Player's own repeat than by a longer buffer. */

/* Sixteen notes at once is more than any of these titles asks for; a cap is
 * what keeps the per-sample loop bounded. */
/*
 * Thirty-two voices, not the twelve this started with: measured over the 1445
 * .mid files inside tests/games/, the median file peaks at nine notes at once
 * but 29.8% of them pass twelve, 11.8% pass sixteen and 1.6% pass twenty-four,
 * so twelve voices made nearly a third of the corpus drop notes it wrote.  An
 * inactive voice costs a compare in the mix loop, so the ceiling is nearly
 * free; the four files that pass forty-eight still steal.
 */
#define NJ_MIDI_VOICES 32

/*
 * Vibrato: CC1 is how deep, and 5 Hz is the rate a phone synth wobbled at.
 * Full depth is half a semitone, the usual General MIDI figure.  The phase
 * advances once per 64 samples - 2.9 ms, sixty steps per cycle - so the step
 * is recomputed about as often as a wobble can be heard.
 */
#define NJ_MIDI_VIBRATO_HZ   5u
#define NJ_MIDI_VIBRATO_MAX  1920u          /* Q16 ratio at CC1 = 127 (2.9%) */
#define NJ_MIDI_VIBRATO_STEP \
    ((nj_u4)((((nj_u8)1u << 32) / (NJ_MIDI_RATE / 64u)) * NJ_MIDI_VIBRATO_HZ))

/*
 * Reverb: CC91 is how much of a channel goes into the room.  Two feedback
 * combs - 59 ms and 32 ms - are what a cheap box had, and they are enough to
 * stop a chord sounding like it was played in a vacuum.  The send defaults to
 * nothing, so a file that never asks for reverb sounds exactly as it did.
 */
#define NJ_MIDI_REV_A      (NJ_MIDI_RATE * 1300u / 22050u) /* 59 ms */
#define NJ_MIDI_REV_B      (NJ_MIDI_RATE * 700u / 22050u)  /* 32 ms */
#define NJ_MIDI_REV_LEN    (NJ_MIDI_REV_A + NJ_MIDI_REV_B)
#define NJ_MIDI_REV_FB_A  15000         /* Q15: 0.46 */
#define NJ_MIDI_REV_FB_B  12000         /* Q15: 0.37 */
#define NJ_MIDI_REV_TAIL  (NJ_MIDI_RATE / 2u)

/*
 * CC93 is a chorus send (1,260 events in the corpus).  A chorus is the note
 * again a few milliseconds later and slightly out of tune with itself, so the
 * bus is a short delay whose length drifts between eight and sixteen
 * milliseconds.
 */
#define NJ_MIDI_CHORUS_LEN  (NJ_MIDI_RATE / 62u)
#define NJ_MIDI_CHORUS_TAIL (NJ_MIDI_RATE / 50u)

/* Note on and off each need a slot. Long arrangements and continuous
 * wheel movements can exceed the compact budget. Hosted arrays grow on
 * demand and keep their original small initial allocations. */
#if NJ_PLATFORM_HOSTED
#  define NJ_MIDI_MAX_EVENTS 32768u
#  define NJ_MIDI_MAX_TEMPOS 256u
#  define NJ_MIDI_MAX_CTLS 16384u
#else
#  define NJ_MIDI_MAX_EVENTS 8192u
#  define NJ_MIDI_MAX_TEMPOS 64u
#  define NJ_MIDI_MAX_CTLS 2048u
#endif

/* Channel events the renderer follows while the notes play. */
#define MID_CTL_BEND  0u
#define MID_CTL_PEDAL 1u
#define MID_CTL_RANGE 2u
#define MID_CTL_MOD   3u            /* CC1: how deep the vibrato goes */
#define MID_CTL_REVERB 4u           /* CC91: how much of the note goes to the room */
#define MID_CTL_PAN   5u            /* CC10: where the note sits between the speakers */
#define MID_CTL_CHORUS 6u           /* CC93: how much of the note goes to the chorus */
/*
 * The four below only move the renderer's idea of where the channel is, so
 * that a note injected later (MIDIControl) is built the way the file's own
 * notes were at that point.  A file's CC7/CC11 is not applied to notes that
 * are already sounding - the gain was folded in when the note started, and
 * changing that would alter every song that fades with a controller.  A
 * MIDIControl call, which is a live instruction, scales what is sounding at
 * the moment it is made (see nj_midi_stream_event) and then moves the same
 * value, so both paths end up with the same state.
 */
#define MID_CTL_VOL   7u            /* CC7: the channel's volume from here on */
#define MID_CTL_EXPR  8u            /* CC11: its expression from here on */
#define MID_CTL_PROG  9u            /* program change: which timbre from here on */
#define MID_CTL_MODE  11u           /* channel mode messages */
#define MID_CTL_BANK  10u           /* CC0: the bank select MSB */

/* Pitch bend: 14 bits, 8192 is no bend. */
#define MID_BEND_CENTRE 8192u
#define MID_BEND_DEFAULT_RANGE 2u

/* The percussion channel of a General MIDI file. */
#define MID_CHANNEL_DRUMS 9u

/* Waveforms.  Square is the cheapest; the others cost one compare and one
 * multiply, and they are what keeps a bass line from sounding like a buzzer. */
#define MID_W_SQUARE   0u
#define MID_W_TRIANGLE 1u
#define MID_W_SAW      2u
#define MID_W_NOISE    3u
#define MID_W_DRUM     4u      /* noise with a tone body under it */

typedef struct {
    nj_u1 wave;
    nj_u2 decay_ms;             /* 0 = the note holds until it is released */
    nj_u2 attack_ms;            /* how long it takes to reach full level */
    nj_u2 release_ms;           /* how long it takes to fall silent */
    nj_u1 sustain;              /* 0..127: the level the decay settles on */
    nj_u1 pitch_drop;           /* 128 = starts an octave high (a kick) */
    nj_u2 pitch_ms;             /* how long the pitch takes to fall */
    nj_u1 tone;                 /* MID_W_DRUM: the tone's share, 0..127 */
    nj_u1 vib;                  /* default vibrato depth, 0..127, no CC1 needed */
    /*
     * Instrument attenuation, 0..127: the balance a phone synth got from
     * its per-instrument tables.  Without it every note has the same
     * amplitude, so a ten-note chord buries the single note carrying the
     * melody and the tune is heard as chords, then melody, never together.
     */
    nj_u1 att;
} mid_timbre;

/*
 * One entry per General MIDI program block of eight: piano, chromatic
 * percussion, organ, guitar, bass, strings, ensemble, brass, reed, pipe, synth
 * lead, synth pad, effects, ethnic, percussive, sound effects.
 *
 * The choices are what the corpus rewards: a piano and a guitar are struck and
 * decay, strings and organs hold, a bass is a triangle because its fundamental
 * is what carries, and the effect banks are noise because there is nothing
 * else honest to make of them.
 */
/*
 * The General MIDI "effects" block (96..103) is not a sound effect: composers
 * use it for pads and bells, and 仙剑奇侠传 puts BOTH of its 160-note melody
 * lines on program 99.  Rendering that block as noise turned the theme into a
 * hiss, so a player heard the drums and the string chords and no melody.
 * Noise is kept for the true sound-effect block (120..127) and for drums.
 */
static const mid_timbre mid_timbres[16] = {
    { MID_W_TRIANGLE, 1400u,   2u, 140u,   0u ,   0u, 0u , 0u , 0u , 110u },   /* piano: struck, dies away */
    { MID_W_TRIANGLE,  900u,   1u, 120u,   0u ,   0u, 0u , 0u , 0u , 110u },   /* chromatic percussion */
    { MID_W_SQUARE,      0u,   6u,  40u, 110u ,   0u, 0u , 0u , 0u , 90u },   /* organ: instant, holds */
    { MID_W_SAW,      1200u,   3u, 130u,   0u ,   0u, 0u , 0u , 0u , 110u },   /* guitar */
    { MID_W_TRIANGLE,  700u,   2u,  90u,   0u ,   0u, 0u , 0u , 0u , 110u },   /* bass */
    { MID_W_SAW,         0u,  45u, 180u, 100u ,   0u, 0u , 0u , 30u , 96u },   /* strings: slow, sustained */
    { MID_W_SAW,         0u,  55u, 200u, 100u ,   0u, 0u , 0u , 26u , 96u },   /* ensemble */
    { MID_W_SQUARE,      0u,  25u,  90u, 105u ,   0u, 0u , 0u , 20u , 96u },   /* brass: a small swell */
    { MID_W_SQUARE,      0u,  20u,  80u, 110u ,   0u, 0u , 0u , 22u , 127u },   /* reed */
    { MID_W_TRIANGLE,    0u,  30u,  70u, 105u ,   0u, 0u , 0u , 18u , 127u },   /* pipe */
    { MID_W_SAW,         0u,   8u,  80u, 100u ,   0u, 0u , 0u , 28u , 127u },   /* synth lead */
    { MID_W_TRIANGLE,    0u, 120u, 300u,  95u ,   0u, 0u , 0u , 16u , 90u },   /* synth pad: the slowest */
    { MID_W_TRIANGLE,    0u,  40u, 250u,  90u ,   0u, 0u , 0u , 0u , 127u },   /* effects: the corpus puts MELODIES here */
    { MID_W_TRIANGLE,  900u,   5u, 120u,   0u ,   0u, 0u , 0u , 0u , 110u },   /* ethnic */
    { MID_W_TRIANGLE,  600u,   1u, 120u,   0u ,   0u, 0u , 0u , 0u , 110u },   /* percussive: bells, boxes */
    { MID_W_NOISE,     250u,   2u, 150u,   0u ,   0u, 0u , 0u , 0u , 90u }    /* sound effects */
};

static void mid_drum(nj_u4 note, mid_timbre *t)
{
    t->att = 95u;    /* loud enough without being the loudest thing */
    /*
     * A drum is a skin and a rattle.  The skins - kick and toms - start high
     * and fall, which is what makes them sound struck rather than tuned; the
     * metal is noise, and the open pieces ring far longer than the closed
     * ones.  Everything here is short, ends silent, and has no sustain.
     */
    t->wave = MID_W_NOISE;
    t->decay_ms = 90u;
    t->attack_ms = 1u;
    t->release_ms = 40u;
    t->sustain = 0u;
    t->pitch_drop = 0u;
    t->pitch_ms = 0u;
    t->tone = 0u;

    if (note == 35u || note == 36u) {               /* kick */
        t->wave = MID_W_TRIANGLE;
        t->decay_ms = 120u;
        t->pitch_drop = 128u;                       /* an octave above the note */
        t->pitch_ms = 60u;
    } else if (note == 37u) {                       /* side stick */
        t->decay_ms = 40u;
        t->release_ms = 20u;
    } else if (note == 38u || note == 40u) {        /* snare */
        t->wave = MID_W_DRUM;                       /* wires over a 180 Hz head */
        t->tone = 70u;
        t->decay_ms = 130u;
        t->release_ms = 30u;
    } else if (note == 39u) {                       /* hand clap */
        t->decay_ms = 100u;
        t->release_ms = 30u;
    } else if (note == 42u || note == 44u) {        /* closed and pedal hat */
        t->decay_ms = 45u;
        t->release_ms = 15u;
    } else if (note == 46u) {                       /* open hat: it rings */
        t->decay_ms = 300u;
        t->release_ms = 60u;
    } else if (note == 49u || note == 57u) {        /* crash */
        t->decay_ms = 900u;
        t->release_ms = 120u;
    } else if (note == 51u || note == 59u) {        /* ride */
        t->decay_ms = 700u;
        t->release_ms = 120u;
    } else if (note == 52u) {                       /* china */
        t->decay_ms = 800u;
        t->release_ms = 120u;
    } else if (note == 53u) {                       /* bell */
        t->wave = MID_W_TRIANGLE;
        t->decay_ms = 600u;
        t->release_ms = 120u;
    } else if (note == 54u) {                       /* tambourine */
        t->decay_ms = 200u;
        t->release_ms = 40u;
    } else if (note == 55u) {                       /* splash */
        t->decay_ms = 400u;
        t->release_ms = 80u;
    } else if (note == 56u) {                       /* cowbell */
        t->wave = MID_W_SQUARE;
        t->decay_ms = 250u;
        t->release_ms = 60u;
    } else if (note >= 41u && note <= 50u) {        /* toms */
        t->wave = MID_W_TRIANGLE;
        t->decay_ms = (note >= 50u) ? 160u : 200u;
        t->release_ms = 50u;
        t->pitch_drop = 96u;                        /* a fifth and a half up */
        t->pitch_ms = 120u;
    }
}

/* ------------------------------------------------------------------ */
/* Reading the file                                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    const nj_u1 *p;
    nj_u4        n;
    nj_u4        i;
} mid_rd;

static int mid_u8(mid_rd *r, nj_u4 *out)
{
    if (r->i >= r->n) {
        return 0;
    }
    *out = r->p[r->i++];
    return 1;
}

static int mid_u16(mid_rd *r, nj_u4 *out)
{
    nj_u4 a, b;
    if (!mid_u8(r, &a) || !mid_u8(r, &b)) {
        return 0;
    }
    *out = (a << 8) | b;
    return 1;
}

static int mid_u32(mid_rd *r, nj_u4 *out)
{
    nj_u4 a, b, c, d;
    if (!mid_u8(r, &a) || !mid_u8(r, &b) || !mid_u8(r, &c) || !mid_u8(r, &d)) {
        return 0;
    }
    *out = (a << 24) | (b << 16) | (c << 8) | d;
    return 1;
}

/* Variable-length quantity: seven bits per byte, high bit means "more". */
static int mid_vlq(mid_rd *r, nj_u4 *out)
{
    nj_u4 v = 0u;
    int i;

    for (i = 0; i < 4; i++) {
        nj_u4 b;
        if (!mid_u8(r, &b)) {
            return 0;
        }
        v = (v << 7) | (b & 0x7Fu);
        if ((b & 0x80u) == 0u) {
            *out = v;
            return 1;
        }
    }
    return 0;                   /* five bytes of continuation is not a delta */
}

static int mid_skip(mid_rd *r, nj_u4 n)
{
    if (n > r->n - r->i) {
        return 0;
    }
    r->i += n;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Collected events                                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    nj_u4 tick;
    nj_u4 order;                /* tie-break same-tick channel messages */
    nj_u4 note;                 /* 0..127 */
    nj_u4 velocity;
    nj_u4 chan;
    nj_u1 wave;                 /* resolved from the channel's program */
    nj_u1 tone;                 /* MID_W_DRUM: the tone's share, 0..127 */
    nj_u1 vib;                  /* the family's default vibrato, 0..127 */
    nj_u2 decay_ms;             /* 0 = held */
    nj_u1 pitch_drop;           /* a drum's skin starts above its note */
    nj_u2 pitch_ms;
    nj_u2 attack_ms;
    nj_u2 release_ms;
    nj_u1 sustain;              /* 0..127 of full level */
    nj_u4 gain;                 /* channel volume * expression, 0..127 */
    int   on;
} mid_note;

/* A bend, a pedal or a bend-range change: things that happen to notes that are
 * already sounding, so they cannot live in the note list. */
typedef struct {
    nj_u4 tick;
    nj_u4 chan;
    nj_u4 order;
    nj_u4 kind;
    nj_u4 a;                    /* bend: the 14-bit value; else the value */
} mid_ctl;

typedef struct {
    nj_u4 tick;
    nj_u4 us_per_qn;
} mid_tempo;

typedef struct {
    mid_note  *notes;
    nj_u4      nnotes;
    nj_u4      capnotes;

    mid_ctl   *ctls;
    nj_u4      nctls;
    nj_u4      capctls;

    mid_tempo  tempos[NJ_MIDI_MAX_TEMPOS];
    nj_u4      ntempos;

    nj_u4      end_tick;
    nj_u4      division;        /* ticks per quarter note */
    int        smpte;           /* division was SMPTE frames instead */

    /* Channel state, shared by every track: a format 1 file sets a program in
     * one track and plays it in another. */
    nj_u4      program[16];
    nj_u4      volume[16];      /* controller 7, 100 is the General MIDI default */
    nj_u4      expr[16];        /* controller 11, 127 is the default */
    nj_u4      bend[16];        /* last pitch bend seen, 14 bits */
    nj_u4      bend_range[16];  /* semitones at full deflection, from RPN 0 */
    nj_u4      pedal[16];       /* sustain pedal state at the end of the file */
    nj_u4      mod[16];         /* CC1 vibrato depth at the end of the file */
    nj_u4      reverb[16];      /* CC91 send at the end of the file */
    nj_u4      chorus[16];      /* CC93 send at the end of the file */
    nj_u4      rpn[16];         /* the registered parameter being selected */
    nj_u4      pan[16];         /* CC10 at the end of the file, 64 is centre */
    int        pan_used;        /* any CC10 at all: only then is the mix stereo */
    nj_u2      max_release_ms;  /* the longest release any note asked for */
} mid_song;

static int mid_add_note(mid_song *s, const nj_midi_mem *mem,
                        nj_u4 tick, nj_u4 note, nj_u4 vel, int on,
                        const mid_timbre *t, nj_u4 gain, nj_u4 chan)
{
    /*
     * The bank's attenuation, folded into the note's own gain: every note used
     * to carry the same amplitude, so a chord of ten notes was ten times the
     * energy of the single note holding the melody and buried it.  Folding it
     * into the gain keeps the note struct unchanged - adding a field there
     * shifted positional initializers and crashed.
     */
    if (t != NULL) {
        gain = (nj_u4)((nj_u8)gain * (nj_u8)t->att / 127u);
    }
    if (s->nnotes == s->capnotes) {
        nj_u4 cap = (s->capnotes == 0u) ? 256u : s->capnotes * 2u;
        mid_note *n;
        if (cap > NJ_MIDI_MAX_EVENTS) {
            cap = NJ_MIDI_MAX_EVENTS;
        }
        if (s->nnotes >= cap) {
            return 1;           /* full: keep what we have, do not fail */
        }
        n = (mid_note *)mem->alloc(mem->ud, (nj_size)cap * sizeof(*n));
        if (n == NULL) {
            return 0;
        }
        if (s->notes != NULL) {
            memcpy(n, s->notes, (nj_size)s->nnotes * sizeof(*n));
            mem->free(mem->ud, s->notes);
        }
        s->notes = n;
        s->capnotes = cap;
    }
    s->notes[s->nnotes].order = s->nnotes + s->nctls;
    s->notes[s->nnotes].tick = tick;
    s->notes[s->nnotes].note = note;
    s->notes[s->nnotes].velocity = vel;
    s->notes[s->nnotes].chan = chan;
    s->notes[s->nnotes].wave = (t != NULL) ? t->wave : 0u;
    s->notes[s->nnotes].tone = (t != NULL) ? t->tone : 0u;
    s->notes[s->nnotes].vib = (t != NULL) ? t->vib : 0u;
    s->notes[s->nnotes].decay_ms = (t != NULL) ? t->decay_ms : 0u;
    s->notes[s->nnotes].attack_ms = (t != NULL) ? t->attack_ms : 0u;
    s->notes[s->nnotes].release_ms = (t != NULL) ? t->release_ms : 0u;
    s->notes[s->nnotes].sustain = (t != NULL) ? t->sustain : 0u;
    s->notes[s->nnotes].pitch_drop = (t != NULL) ? t->pitch_drop : 0u;
    s->notes[s->nnotes].pitch_ms = (t != NULL) ? t->pitch_ms : 0u;
    if (t != NULL && t->release_ms > s->max_release_ms) {
        s->max_release_ms = t->release_ms;      /* the render has to outlast it */
    }
    s->notes[s->nnotes].gain = gain;
    s->notes[s->nnotes].on = on;
    s->nnotes++;
    return 1;
}

static int mid_add_ctl(mid_song *s, const nj_midi_mem *mem,
                       nj_u4 tick, nj_u4 chan, nj_u4 kind, nj_u4 a)
{
    if (s->nctls == s->capctls) {
        nj_u4 cap = (s->capctls == 0u) ? 64u : s->capctls * 2u;
        mid_ctl *c;
        if (cap > NJ_MIDI_MAX_CTLS) {
            cap = NJ_MIDI_MAX_CTLS;
        }
        if (s->nctls >= cap) {
            return 1;           /* full: keep what we have, do not fail */
        }
        c = (mid_ctl *)mem->alloc(mem->ud, (nj_size)cap * sizeof(*c));
        if (c == NULL) {
            return 0;
        }
        if (s->ctls != NULL) {
            memcpy(c, s->ctls, (nj_size)s->nctls * sizeof(*c));
            mem->free(mem->ud, s->ctls);
        }
        s->ctls = c;
        s->capctls = cap;
    }
    s->ctls[s->nctls].order = s->nnotes + s->nctls;
    s->ctls[s->nctls].tick = tick;
    s->ctls[s->nctls].chan = chan;
    s->ctls[s->nctls].kind = kind;
    s->ctls[s->nctls].a = a;
    s->nctls++;
    return 1;
}

static void mid_add_tempo(mid_song *s, nj_u4 tick, nj_u4 us)
{
    nj_u4 i;

    if (us == 0u) {
        return;
    }
    if (s->ntempos >= NJ_MIDI_MAX_TEMPOS) {
        return;
    }
    /* Keep the list sorted by tick; it is tiny and this runs once per tempo. */
    i = s->ntempos;
    while (i > 0u && s->tempos[i - 1u].tick > tick) {
        s->tempos[i] = s->tempos[i - 1u];
        i--;
    }
    s->tempos[i].tick = tick;
    s->tempos[i].us_per_qn = us;
    s->ntempos++;
}

/* Walk one MTrk chunk and collect its notes and tempo changes. */
static void mid_program_timbre(nj_u4 prog, mid_timbre *t);

static void mid_track(mid_song *s, const nj_midi_mem *mem, mid_rd *r, nj_u4 len)
{
    nj_u4 end = r->i + len;
    nj_u4 tick = 0u;
    nj_u4 status = 0u;
    int running = 0;

    if (end > r->n) {
        end = r->n;
    }
    while (r->i < end) {
        nj_u4 delta;
        nj_u4 b;

        if (!mid_vlq(r, &delta)) {
            return;
        }
        if (delta > 0xffffffffu - tick) return;
        tick += delta;
        if (!mid_u8(r, &b)) {
            return;
        }
        if (b & 0x80u) {
            if (b < 0xf0u) {
                status = b;
                running = 1;
            } else if (b != 0xffu) {
                running = 0;
            }
        } else if (running) {
            r->i--;             /* running status: the byte was data */
        } else {
            return;
        }

        if (b == 0xFFu) {  /* meta */
            nj_u4 type, mlen;
            if (!mid_u8(r, &type) || !mid_vlq(r, &mlen)) {
                return;
            }
            if (type == 0x51u && mlen == 3u) {
                nj_u4 a, c, d;
                if (!mid_u8(r, &a) || !mid_u8(r, &c) || !mid_u8(r, &d)) {
                    return;
                }
                mid_add_tempo(s, tick, (a << 16) | (c << 8) | d);
            } else if (type == 0x2Fu) {
                if (tick > s->end_tick) s->end_tick = tick;
                return;         /* end of track */
            } else if (!mid_skip(r, mlen)) {
                /* Only the meta events this reader does not look at are
                 * skipped: the tempo event's three bytes were read above, and
                 * skipping them again walked into the next event. */
                return;
            }
            continue;
        }
        if (b == 0xF0u || b == 0xF7u) {   /* sysex */
            nj_u4 mlen;
            if (!mid_vlq(r, &mlen) || !mid_skip(r, mlen)) {
                return;
            }
            continue;
        }

        if (b >= 0xf0u) return;
        {
            nj_u4 hi = status & 0xF0u;
            nj_u4 chan = status & 0x0Fu;
            nj_u4 d1, d2;

            if (!mid_u8(r, &d1)) {
                return;
            }
            if (hi == 0xC0u) {          /* program change: one data byte */
                s->program[chan] = d1 & 0x7Fu;
                if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_PROG,
                                 d1 & 0x7Fu)) {
                    return;
                }
                continue;
            }
            if (hi == 0xD0u) {
                continue;       /* channel pressure: one data byte, ignored */
            }
            if (!mid_u8(r, &d2)) {
                return;
            }
            if (hi == 0xE0u) {          /* pitch bend: 14 bits, centre 8192 */
                nj_u4 val = ((d2 & 0x7Fu) << 7) | (d1 & 0x7Fu);
                s->bend[chan] = val;
                if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_BEND, val)) {
                    return;
                }
            } else if (hi == 0xB0u) {   /* control change */
                nj_u4 cc = d1 & 0x7Fu;
                /* Some legacy scores encode hard right as 128. Wrapping
                 * that value to zero sends the part to the opposite ear. */
                nj_u4 val = cc == 10u && d2 == 128u ? 127u : d2 & 0x7Fu;
                if (cc == 7u) {
                    s->volume[chan] = val;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_VOL, val)) {
                        return;
                    }
                } else if (cc == 11u) {
                    s->expr[chan] = val;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_EXPR, val)) {
                        return;
                    }
                } else if (cc == 0u) {          /* bank select MSB */
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_BANK, val)) {
                        return;
                    }
                } else if (cc == 64u) {         /* sustain pedal */
                    s->pedal[chan] = (val >= 64u) ? 1u : 0u;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_PEDAL, val)) {
                        return;
                    }
                } else if (cc == 1u) {          /* modulation: vibrato depth */
                    s->mod[chan] = val;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_MOD, val)) {
                        return;
                    }
                } else if (cc == 93u) {         /* chorus send */
                    s->chorus[chan] = val;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_CHORUS, val)) {
                        return;
                    }
                } else if (cc == 91u) {         /* reverb send */
                    s->reverb[chan] = val;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_REVERB, val)) {
                        return;
                    }
                } else if (cc == 10u) {         /* pan: left 0, centre 64, right 127 */
                    s->pan[chan] = val;
                    s->pan_used = 1;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_PAN, val)) {
                        return;
                    }
                } else if (cc == 120u || cc == 123u) {
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_MODE, cc)) return;
                } else if (cc == 121u) {        /* reset all controllers */
                    /*
                     * RP-015: a reset puts volume back to 100, expression to
                     * 127, pan to centre, modulation to nothing, the pedal up
                     * and the wheel centred.  518 of the corpus's controller
                     * messages are this one, and ignoring it left a channel
                     * quiet or off to one side for the rest of the song.
                     */
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_VOL, 100u) ||
                        !mid_add_ctl(s, mem, tick, chan, MID_CTL_EXPR, 127u)) return;
                    s->volume[chan] = 100u;
                    s->expr[chan] = 127u;
                    s->mod[chan] = 0u;
                    s->rpn[chan] = 0x3fffu;
                    s->reverb[chan] = 0u;
                    s->pedal[chan] = 0u;
                    s->bend[chan] = MID_BEND_CENTRE;
                    if (s->pan_used) {
                        s->pan[chan] = 64u;
                        if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_PAN, 64u)) {
                            return;
                        }
                    }
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_BEND, MID_BEND_CENTRE)) {
                        return;
                    }
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_PEDAL, 0u)) {
                        return;
                    }
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_MOD, 0u)) {
                        return;
                    }
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_REVERB, 0u)) {
                        return;
                    }
                    s->chorus[chan] = 0u;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_CHORUS, 0u)) {
                        return;
                    }
                } else if (cc == 101u) {        /* RPN MSB */
                    s->rpn[chan] = (s->rpn[chan] & 0x7Fu) | (val << 7);
                } else if (cc == 100u) {        /* RPN LSB */
                    s->rpn[chan] = (s->rpn[chan] & 0x3F80u) | val;
                } else if (cc == 6u && s->rpn[chan] == 0u) {
                    /* Data entry on RPN 0: how many semitones full deflection
                     * means.  A file that says 12 is asking for an octave. */
                    nj_u4 range = val > 24u ? 24u : val;
                    s->bend_range[chan] = range;
                    if (!mid_add_ctl(s, mem, tick, chan, MID_CTL_RANGE, range)) {
                        return;
                    }
                }
            } else if (hi == 0x90u && d2 != 0u) {
                mid_timbre t = mid_timbres[0];   /* every field set */
                nj_u4 gain;
                nj_u4 note = d1 & 0x7Fu;

                if (chan == MID_CHANNEL_DRUMS) {
                    mid_drum(note, &t);
                } else {
                    t = mid_timbres[(s->program[chan] & 0x7Fu) / 8u];
                    mid_program_timbre(s->program[chan] & 0x7Fu, &t);
                }
                gain = (s->volume[chan] & 0x7Fu) * (s->expr[chan] & 0x7Fu) / 127u;
                if (!mid_add_note(s, mem, tick, note, d2 & 0x7Fu, 1,
                                  &t, gain, chan)) {
                    return;
                }
            } else if (hi == 0x80u || hi == 0x90u) {
                if (!mid_add_note(s, mem, tick, d1 & 0x7Fu, 0u, 0,
                                  NULL, 0u, chan)) {
                    return;
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Ticks to samples                                                    */
/* ------------------------------------------------------------------ */

/* Sample number for a tick, integrating the tempo changes up to it. */
static nj_u4 mid_sample_at(const mid_song *s, nj_u4 tick)
{
    nj_u4 i;
    nj_u4 done_ticks = 0u;
    nj_u8 elapsed = 0u, units = (nj_u8)s->division * 1000000u;
    nj_u4 us = 500000u;

    if (s->division == 0u) {
        return 0u;
    }
    for (i = 0u; i <= s->ntempos; i++) {
        nj_u4 next = (i < s->ntempos) ? s->tempos[i].tick : tick;
        nj_u4 span;
        nj_u8 acc;

        if (next > tick) {
            next = tick;
        }
        if (next > done_ticks) {
            span = next - done_ticks;
            acc = (nj_u8)span * us;
            if (acc > ~(nj_u8)0 - elapsed) return 0xffffffffu;
            elapsed += acc;
            done_ticks = next;
        }
        if (i < s->ntempos) {
            us = s->tempos[i].us_per_qn;
        }
        if (done_ticks >= tick) {
            break;
        }
    }
    /* Carry sub-sample remainders across tempo boundaries. Splitting the
     * division first keeps a long rest from overflowing the product. */
    elapsed = (elapsed / units) * NJ_MIDI_RATE +
              ((elapsed % units) * NJ_MIDI_RATE + units / 2u) / units;
    return elapsed > 0xffffffffu ? 0xffffffffu : (nj_u4)elapsed;
}

/* ------------------------------------------------------------------ */
/* Rendering                                                           */
/* ------------------------------------------------------------------ */

typedef struct {
    int   active;
    int   sustained;            /* the pedal is holding this note down */
    nj_u4 note;
    nj_u4 chan;
    nj_u4 note_step;            /* the note's own step, before the bend */
    nj_u4 base_step;            /* phase increment before the bend */
    nj_u4 pitch_mul;            /* Q16: the pitch envelope's multiplier */
    nj_u4 pitch_dec;            /* how much it falls per sample */
    nj_u4 pitch_left;           /* samples of fall left (0 = at the note) */
    nj_u4 lfo;                  /* vibrato phase, 32 bits */
    nj_u4 mod;                  /* vibrato depth, Q16, from the channel */
    nj_u4 rev;                  /* CC91 send, Q15, from the channel */
    nj_u4 chor;                 /* CC93 send, Q15, from the channel */
    nj_u1 wave;
    nj_u1 tone;                 /* MID_W_DRUM: the tone's share */
    nj_u4 filt_recip;           /* Q16 reciprocal of the low pass divisor:
                                 * one multiply per sample instead of a
                                 * division, which on a part without a
                                 * hardware divider is most of the mixer */
    nj_u4 gl, gr;               /* CC10 gains, Q15, 32768 = full */
    nj_u4 phase;                /* 32-bit phase accumulator */
    nj_u4 step;                 /* phase increment per sample */
    nj_u4 noise;                /* linear feedback shift register, for noise */
    nj_s4 amp;                  /* 0..32767 */
    nj_s4 lp;                   /* one-pole low pass state */
    nj_u4 decay_left;           /* samples of decay left (0 = held) */
    nj_u4 decay_span;           /* samples the decay was meant to take */
    nj_s4 amp0;                 /* the amplitude the decay started from */
    nj_s4 sustain;              /* the level the decay settles on */
    nj_u4 attack;               /* samples to reach full level */
    nj_u4 release;              /* samples to fall silent after the note off */
    nj_u4 start;                /* sample the note starts at */
    nj_u4 end;                  /* sample the note stops at (0 = never) */
} mid_voice;

/*
 * A block of eight programs shares a waveform, but not every program in the
 * block is the same instrument.  Program 45 is pizzicato strings and 46 a
 * harp, both plucked, while 48 - the string section - holds; 47 is a timpani,
 * which is a drum.  The corpus plays 48 more than any other program (1360
 * notes) and 45/46/47 often enough that telling them apart is audible.
 */
static void mid_program_timbre(nj_u4 prog, mid_timbre *t)
{
    switch (prog) {
    case 80u:                       /* Lead 1 (square): a true square lead */
        /*
         * General MIDI's first synth lead is the square-wave lead.  The
         * generic family row is a saw, which fits Lead 2 and the brighter
         * leads but made Rayman 3's title theme buzz and thin on the same
         * notes where Gervill plays a square lead.
         */
        t->wave = MID_W_SQUARE;
        break;
    case 45u:                       /* pizzicato strings: plucked */
        t->wave = MID_W_TRIANGLE; t->decay_ms = 250u; t->sustain = 0u;
        t->attack_ms = 1u; t->release_ms = 60u; t->vib = 0u;
        break;
    case 46u:                       /* harp: plucked, longer */
        t->wave = MID_W_TRIANGLE; t->decay_ms = 900u; t->sustain = 0u;
        t->attack_ms = 1u; t->release_ms = 120u; t->vib = 0u;
        break;
    case 47u:                       /* timpani: a drum with a pitch */
        t->wave = MID_W_DRUM; t->tone = 60u; t->decay_ms = 600u;
        t->sustain = 0u; t->attack_ms = 1u; t->release_ms = 150u;
        t->pitch_drop = 48u; t->pitch_ms = 150u; t->vib = 0u;
        break;
    case 4u: case 5u:               /* electric piano: soft and struck */
        t->wave = MID_W_TRIANGLE; t->decay_ms = 900u; t->sustain = 0u;
        t->attack_ms = 1u; t->vib = 10u;
        break;
    case 6u:                        /* harpsichord: plucked and bright */
        t->wave = MID_W_SQUARE; t->decay_ms = 500u; t->sustain = 0u;
        t->attack_ms = 1u; t->release_ms = 80u; t->vib = 0u;
        break;
    case 7u:                        /* clavinet */
        t->wave = MID_W_SQUARE; t->decay_ms = 300u; t->sustain = 0u;
        t->attack_ms = 1u; t->release_ms = 60u; t->vib = 0u;
        break;
    default:
        break;
    }
}

static nj_u4 mid_step_for(nj_u4 note)
{
    /*
     * step = f * 2^32 / rate, with f = 440 * 2^((note - 69) / 12).
     *
     * The twelfth root of two is not a rational number, so the fractional
     * part comes from a Q16 table of the twelve semitone ratios and the
     * octaves are a shift.  440 * 2^32 / 8000 is the A4 step, and every other
     * note is that times one of these, shifted.
     */
    static const nj_u4 ratio[12] = {
        65536u, 69433u, 73562u, 77936u, 82570u, 87480u,
        92682u, 98193u, 104032u, 110218u, 116772u, 123725u
    };
    int semis = (int)note - 69;
    int oct = semis / 12;
    int idx = semis % 12;
    nj_u4 step;

    if (idx < 0) {
        idx += 12;
        oct--;
    }
    step = (nj_u4)(((nj_u8)440u * 4294967296u) / (nj_u8)NJ_MIDI_RATE);
    step = (nj_u4)(((nj_u8)step * (nj_u8)ratio[idx]) >> 16);
    while (oct > 0) {
        step *= 2u;
        oct--;
    }
    while (oct < 0) {
        step /= 2u;
        oct++;
    }
    return step;
}

/*
 * The channel's bend as a Q16 multiplier: 8192 is no bend, and the range says
 * how many semitones full deflection means.  The curve is linear where the ear
 * wants exponential, which is off by under two percent at full deflection -
 * inaudible for a bend.
 */
static nj_u4 mid_bend_ratio(nj_u4 bend, nj_u4 range)
{
    nj_s4 off = (nj_s4)bend - (nj_s4)MID_BEND_CENTRE;
    nj_s4 delta;

    if (off == 0 || range == 0u) {
        return 65536u;
    }
    delta = off * (nj_s4)range * 4014 / 8192;
    if (delta <= -60000) {
        return 5536u;           /* a floor, so the step never reaches zero */
    }
    return (nj_u4)(65536 + delta);
}

/*
 * The step a voice is actually using: its note's step with the channel's
 * bend, plus the vibrato the LFO is asking for right now.  A triangle is
 * what a cheap synth had, and the ear cannot tell it from a sine at 5 Hz.
 */
static void mid_set_step(mid_voice *v)
{
    nj_u4 t = v->lfo >> 16;                 /* 0 .. 65535 */
    nj_s4 lfo = (t < 32768u) ? (nj_s4)t : (nj_s4)(65535u - t);
    /* The pitch envelope rides on top of the bend: a kick starts an octave
     * high and falls to its note, which is what makes it a kick. */
    nj_u4 base = (nj_u4)(((nj_u8)v->base_step * (nj_u8)v->pitch_mul) >> 16);

    lfo = lfo * 2 - 32768;                  /* -32768 .. 32766 */
    if (v->mod == 0u) {
        v->step = base;
        return;
    }
    v->step = (nj_u4)((nj_s4)base
                      + (nj_s4)(((nj_s8)base * (nj_s8)lfo
                                 * (nj_s8)v->mod) >> 31));
}

static void mid_apply_pitch(mid_voice *v, nj_u4 bend, nj_u4 range)
{
    v->base_step = (nj_u4)(((nj_u8)v->note_step
                            * (nj_u8)mid_bend_ratio(bend, range)) >> 16);
    mid_set_step(v);
}

/*
 * Events are collected track by track, and a format 1 file may interleave
 * them, so put them in tick order before playback walks them.
 */
static void mid_sort_notes(mid_song *s)
{
    nj_u4 i;
    for (i = 1u; i < s->nnotes; ++i) {
        nj_u4 lo = 0u, hi = i;
        mid_note key;
        if (s->notes[i - 1u].tick <= s->notes[i].tick) continue;
        key = s->notes[i];
        /* Insert after equal ticks. Shift the run with one memmove rather
         * than copying one event at a time for every interleaved track. */
        while (lo < hi) {
            nj_u4 m = lo + (hi - lo) / 2u;
            if (s->notes[m].tick <= key.tick) lo = m + 1u;
            else hi = m;
        }
        memmove(&s->notes[lo + 1u], &s->notes[lo], (nj_size)(i - lo) * sizeof(key));
        s->notes[lo] = key;
    }
}

static void mid_sort_ctls(mid_song *s)
{
    nj_u4 i;
    for (i = 1u; i < s->nctls; ++i) {
        nj_u4 lo = 0u, hi = i;
        mid_ctl key;
        if (s->ctls[i - 1u].tick <= s->ctls[i].tick) continue;
        key = s->ctls[i];
        /* Insert after equal ticks. Shift the run with one memmove rather
         * than copying one event at a time for every interleaved track. */
        while (lo < hi) {
            nj_u4 m = lo + (hi - lo) / 2u;
            if (s->ctls[m].tick <= key.tick) lo = m + 1u;
            else hi = m;
        }
        memmove(&s->ctls[lo + 1u], &s->ctls[lo], (nj_size)(i - lo) * sizeof(key));
        s->ctls[lo] = key;
    }
}

/*
 * CC10 is 0 at the left speaker, 64 in the middle and 127 at the right.  The
 * taper is linear, so a centred voice is louder than a hard-panned one - which
 * is what the phone synths did as well, and it keeps a file that pans one
 * instrument from going quiet.
 *
 * The gains come back in Q15 (32768 = full) rather than as 0..127, because
 * that is how the mixer uses them: a voice is multiplied by its gain once per
 * sample, and a division by 127 there costs more than the whole oscillator.
 * mid_q15() is the one place the conversion happens.
 */
static nj_u4 mid_q15(nj_u4 v)
{
    return (v * 32768u) / 127u;
}

static void mid_pan_gains(nj_u4 pan, nj_u4 *gl, nj_u4 *gr)
{
    if (pan > 127u) {
        pan = 127u;
    }
    if (pan <= 64u) {
        *gl = mid_q15(127u);
        *gr = mid_q15(pan * 2u);
    } else {
        *gl = mid_q15((127u - pan) * 2u);
        *gr = mid_q15(127u);
    }
}

/*
 * A song rendered in one go has to fit in memory as PCM: three minutes of MIDI
 * is eight megabytes at 22050 Hz (twice that at the 44.1 kHz hosted rate), and
 * the corpus holds files four times that long.  A stream renders on demand
 * instead - the caller pulls what the port wants, and the music costs only the
 * parser's event lists.
 */
#if NJ_MIDI_GM
/* Keep this state separate. If a small heap cannot fit it the compact
 * oscillator path remains available without another allocation. */
typedef struct {
    nj_gm_synth synth;
    nj_gm_sends sends[64];
    int32_t left[64];
    nj_u4 next, count;
} mid_gm;
#endif

typedef struct nj_midi_stream {
#if NJ_MIDI_GM
    mid_gm *gm;
#endif
    mid_song song;
    mid_voice voices[NJ_MIDI_VOICES];
    nj_u4 chans;
    nj_u4 frames;                 /* what the song needs, tail included */
    nj_u4 i;                      /* the frame the next pull starts at */
    const void *data;             /* the file, so a seek can re-open it */
    nj_u4 size;
    nj_u4 ev;
    nj_u4 cev;
    /*
     * Memoised sample positions.  The two `while` conditions in the render
     * loop used to translate the head event's tick into a sample position
     * for every sample, which called mid_sample_at() millions of times on a
     * long song.  That translation is a pure function of the tick, so one
     * entry per head is enough; a zeroed stream already maps tick 0 to
     * sample 0, which is correct, so nothing needs initialising.
     */
    nj_u4 ctl_tick;
    nj_u4 ctl_sample;
    nj_u4 note_tick;
    nj_u4 note_sample;
    /*
     * Notes a MIDlet sent while the song plays are appended to the end of the
     * note array and only merged into tick order just before the next pull
     * consumes them.  Inserting each one immediately moved every file note
     * still ahead of the renderer, which made a burst of shortMidiEvent()
     * calls cost time quadratic in the events left (see docs/PERFORMANCE.md).
     */
    nj_u4 nlive;
    nj_u4 bend_now[16];
    nj_u4 range_now[16];
    int   pedal_now[16];
    nj_u4 mod_now[16];
    nj_u4 rev_now[16];
    nj_u4 pan_now[16];
    nj_s4 *rev;
    nj_u4 rev_pa;
    nj_u4 rev_pb;
    nj_u4 rev_any;
    nj_u4 chorus_now[16];
    nj_s4 *chor;
    nj_u4 chor_pos;
    nj_u4 chor_phase;
    nj_u4 chor_any;
    /*
     * Where the renderer has got to, and the channel state in force there.
     * A note the file parsed carries the state that was in force at its own
     * tick, folded in at parse time; a note injected while the song plays
     * (MIDIControl.shortMidiEvent) has no such tick, so it is built from
     * these, which the controller events above keep up to date.
     */
    /*
     * Playback tempo/rate.  The tick->sample map is multiplied by
     * rate_num/rate_den (1/1 is the file's own tempo), base_milli is what
     * that tempo means in JSR 135's unit (milli-beats per minute), and the
     * song's end is kept so a tempo change can re-derive frames and the
     * current position without re-reading anything.
     */
    nj_u4 rate_num;
    nj_u4 rate_den;
    nj_u4 base_milli;
    nj_u4 tick_end;
    nj_u4 tail_frames;
    nj_u4 tick_now;
    nj_u4 vol_now[16];
    nj_u4 expr_now[16];
    nj_u4 prog_now[16];
    nj_u4 bank_now[16];
    /*
     * The allocator is held BY VALUE: the caller's nj_midi_mem is usually a
     * local in the branch that opened the stream, and a pointer to it dangles
     * the moment that branch returns - which showed up as a jump through a
     * garbage function pointer on close().
     */
    nj_midi_mem mem;
} nj_midi_stream;

/* Tick -> output sample, with the tempo/rate factor applied.  The tails are
 * in seconds of audio and are not scaled; everything the song itself plays is. */
static nj_u4 mid_sample_rate(const nj_midi_stream *s, nj_u4 tick)
{
    nj_u4 base;
    nj_u8 num;
    nj_u8 den;

    base = mid_sample_at(&s->song, tick);
    num = s->rate_num ? (nj_u8)s->rate_num : 1u;
    den = s->rate_den ? (nj_u8)s->rate_den : 1u;
    if (num == den) {
        return base;
    }
    return (nj_u4)((nj_u8)base * num / den);
}

/* The largest tick whose scaled sample is not past `frame`: the inverse of
 * mid_sample_rate(), used to keep the position when the tempo changes. */
static nj_u4 mid_tick_at(const nj_midi_stream *s, nj_u4 frame)
{
    nj_u4 lo = 0u;
    nj_u4 hi = s->tick_end;

    while (lo < hi) {
        nj_u4 mid = lo + (hi - lo + 1u) / 2u;

        if (mid_sample_rate(s, mid) <= frame) {
            lo = mid;
        } else {
            hi = mid - 1u;
        }
    }
    return lo;
}


/*
 * Release what a stream owns, but NOT the struct itself: a seek keeps the
 * caller's stream and moves a fresh state into it.
 */
static void mid_stream_clear(nj_midi_stream *s)
{
    if (s == NULL || s->mem.free == NULL) {
        return;
    }
#if NJ_MIDI_GM
    s->mem.free(s->mem.ud, s->gm);
    s->gm = NULL;
#endif
    s->mem.free(s->mem.ud, s->song.notes);
    s->mem.free(s->mem.ud, s->song.ctls);
    s->mem.free(s->mem.ud, s->rev);
    s->mem.free(s->mem.ud, s->chor);
    s->song.notes = NULL;
    s->song.ctls = NULL;
    s->rev = NULL;
    s->chor = NULL;
}

static void mid_stream_drop(nj_midi_stream *s)
{
    if (s == NULL) {
        return;
    }
    mid_stream_clear(s);
    if (s->mem.free != NULL) {
        s->mem.free(s->mem.ud, s);
    }
}

/*
 * Parse the file and set the stream up.  Returns 0 when there is nothing to
 * play; the caller drops the stream either way.
 */
static int mid_stream_init(nj_midi_stream *s, const void *data, nj_u4 size,
                           const nj_midi_mem *mem)
{
    if (mem == NULL || mem->alloc == NULL || mem->free == NULL) {
        return 0;
    }
    s->data = data;
    s->size = size;

    mid_rd r;
    nj_u4 ntrk = 0u;
    nj_u4 format = 0u;
    nj_u4 i;

    if (data == NULL || size < 14u) {
        return 0;
    }

    memset(&s->song, 0, sizeof(s->song));
    s->rate_num = 1u;
    s->rate_den = 1u;
    s->base_milli = 120000u;            /* JSR 135's unit for 120 bpm */
    for (i = 0u; i < 16u; i++) {
        s->song.volume[i] = 100u;
        s->song.expr[i] = 127u;
        s->song.bend[i] = MID_BEND_CENTRE;
        s->song.bend_range[i] = MID_BEND_DEFAULT_RANGE;
        s->song.pan[i] = 64u;
        s->mod_now[i] = 0u;
        s->rev_now[i] = 0u;
        s->pan_now[i] = 64u;
        s->song.rpn[i] = 0xFFFFu;          /* no registered parameter selected */
        s->bend_now[i] = MID_BEND_CENTRE;
        s->range_now[i] = MID_BEND_DEFAULT_RANGE;
        s->pedal_now[i] = 0;
    }
    r.p = (const nj_u1 *)data;
    r.n = size;
    r.i = 0u;

    {
        nj_u4 tag, hlen;
        if (!mid_u32(&r, &tag) || tag != 0x4D546864u /* "MThd" */) {
            return 0;
        }
        if (!mid_u32(&r, &hlen) || hlen < 6u) {
            return 0;
        }
        if (!mid_u16(&r, &format) || !mid_u16(&r, &ntrk)) {
            return 0;
        }
        {
            nj_u4 div;
            if (!mid_u16(&r, &div)) {
                return 0;
            }
            if (div & 0x8000u) {
                s->song.smpte = 1;         /* SMPTE: not converted, see below */
                s->song.division = 0u;
            } else {
                s->song.division = div;
            }
        }
        if (!mid_skip(&r, hlen - 6u)) {
            return 0;
        }
    }
    (void)format;
    (void)ntrk;

    /* Tracks follow, in any order; a file may also carry junk chunks. */
    while (r.i + 8u <= r.n) {
        nj_u4 tag, len;
        nj_u4 save = r.i;

        if (!mid_u32(&r, &tag) || !mid_u32(&r, &len)) {
            break;
        }
        if (tag == 0x4D546864u /* "MThd" */) {
            /*
             * A second sequence header: the buffer is two Standard MIDI Files
             * glued together (a jar entry taken with a wildcard, a download
             * that concatenated two songs).  Every other player renders the
             * first sequence and stops here - Android's synth reports the
             * first file's duration for such a buffer - and merging them is
             * worse than stopping: the second sequence's tempo event lands on
             * tick 0 of the first and would set the tempo of the whole song,
             * and its note-off ticks would stretch the length.
             */
            break;
        }
        if (tag == 0x4D54726Bu /* "MTrk" */) {
            if (len > r.n - r.i) {
                break;
            }
            mid_rd track = {r.p, r.i + len, r.i};
            mid_track(&s->song, mem, &track, len);
            r.i = save + 8u + len;
        } else {
            if (!mid_skip(&r, len)) {
                break;
            }
        }
    }

    if (s->song.nnotes == 0u || s->song.division == 0u) {
        /* mid_stream_drop owns both arrays even on a partial parse. */
        return 0;            /* nothing to play: let the caller stay silent */
    }

    /* Length: the last thing that happens, plus a short tail for the release.
     * Channel events count too: a pedal that comes up after the last note is
     * what stops that note, and a buffer that ended at the note-off would
     * leave it ringing to the end. */
    {
        nj_u4 last = s->song.end_tick;
        for (i = 0u; i < s->song.nnotes; i++) {
            if (s->song.notes[i].tick > last) {
                last = s->song.notes[i].tick;
            }
        }
        for (i = 0u; i < s->song.nctls; i++) {
            if (s->song.ctls[i].tick > last) {
                last = s->song.ctls[i].tick;
            }
        }
        nj_u4 tail = NJ_MIDI_RATE / 20u;
        nj_u4 rel = (nj_u4)s->song.max_release_ms * (NJ_MIDI_RATE / 1000u);
        if (rel > tail) {
            tail = rel;         /* a pad's 300 ms release must not be cut off */
        }
        s->tick_end = last;
        s->tail_frames = tail;
        s->frames = mid_sample_rate(s, last) + s->tail_frames;
    }
    /* What the file's own tempo means in milli-beats per minute: the first
     * Set Tempo event, or General MIDI's 120 bpm when it sets none. */
    if (s->song.division != 0u && s->song.ntempos > 0u &&
        s->song.tempos[0].us_per_qn > 0u) {
        nj_u8 us = (nj_u8)s->song.tempos[0].us_per_qn;
        s->base_milli = (nj_u4)((nj_u8)60000000u * 1000u / us);
        if (s->base_milli > 3000000u) {
            s->base_milli = 3000000u;   /* a 1 ms quarter note is not a tempo */
        }
        if (s->base_milli == 0u) {
            s->base_milli = 120000u;
        }
    }
    for (i = 0u; i < 16u; i++) {
        if (s->song.reverb[i] != 0u) {
            s->rev_any = 1u;
        }
    }
    if (s->rev_any != 0u) {
        s->tail_frames += NJ_MIDI_REV_TAIL;
        s->frames += NJ_MIDI_REV_TAIL;     /* the room needs time to empty */
    }
    if (s->rev_any != 0u) {
        s->rev = (nj_s4 *)mem->alloc(mem->ud, (nj_size)NJ_MIDI_REV_LEN * sizeof(nj_s4));
        if (s->rev != NULL) {
            memset(s->rev, 0, (nj_size)NJ_MIDI_REV_LEN * sizeof(nj_s4));
        }
    }
    for (i = 0u; i < 16u; i++) {
        if (s->song.chorus[i] != 0u) {
            s->chor_any = 1u;
        }
    }
    if (s->chor_any != 0u) {
        s->tail_frames += NJ_MIDI_CHORUS_TAIL;
        s->frames += NJ_MIDI_CHORUS_TAIL;  /* the delayed copy needs somewhere to go */
        s->chor = (nj_s4 *)mem->alloc(mem->ud, (nj_size)NJ_MIDI_CHORUS_LEN * sizeof(nj_s4));
        if (s->chor != NULL) {
            memset(s->chor, 0, (nj_size)NJ_MIDI_CHORUS_LEN * sizeof(nj_s4));
        }
    }
#if NJ_MIDI_GM
    s->gm = (mid_gm *)mem->alloc(mem->ud, sizeof(*s->gm));
    if (s->gm) {
        nj_gm_init(&s->gm->synth, NJ_MIDI_RATE);
        s->gm->next = s->gm->count = 0;
    }
#endif
    s->chans = s->song.pan_used ? 2u : 1u;
    mid_sort_notes(&s->song);
    mid_sort_ctls(&s->song);
    memset(s->voices, 0, sizeof(s->voices));

    /*
     * The state a note injected before the first event is built from: the
     * General MIDI defaults, exactly what a file that sets nothing gets.
     */
    {
        nj_u4 c;
        for (c = 0u; c < 16u; c++) {
            s->vol_now[c] = 100u;
            s->expr_now[c] = 127u;
            s->prog_now[c] = 0u;
            s->bank_now[c] = 0u;
        }
    }
    s->tick_now = 0u;

    /*
     * Play the events as they arrive: a voice is taken when its note starts
     * and given back when the note ends.
     *
     * Assigning a voice to every note BEFORE the mix - which is what this used
     * to do - leaves the output with only the notes that were still held when
     * that pass ended: the last twelve notes of the file, or, before s->voices
     * were ever given back, the first twelve.  Thirty seconds of MIDI came out
     * as half a second of sound plus silence, and once the notes were long
     * enough to hold every voice the whole s->song was silent - which is what the
     * SDL2 window played.
     */
    return 1;
}

nj_u4 nj_midi_stream_channels(const nj_midi_stream *s)
{
    return (s == NULL) ? 0u : s->chans;
}

nj_u4 nj_midi_stream_frames(const nj_midi_stream *s)
{
    return (s == NULL) ? 0u : s->frames;
}

/*
 * Tempo and rate, JSR 135's units: milli-beats per minute and milli-rate
 * (1000 = normal).  A MIDI file's own Set Tempo events decide the song's
 * nominal pace; these scale that pace without re-reading the file, so the
 * renderer's sample positions are multiplied by the factor.
 *
 * Changing either while the song plays keeps the position: the tick the next
 * pull would have started at is found from the OLD mapping and re-mapped with
 * the new one, so a title that slows the music down does not jump.
 */
#define NJ_MIDI_TEMPO_MIN     1000u      /* 1 bpm, the slowest anything asks for */
#define NJ_MIDI_TEMPO_MAX  3000000u
#define NJ_MIDI_RATE_MIN      100u       /* 0.1x: MIDI's own RateControl range */
#define NJ_MIDI_RATE_MAX     8000u

/* Install a new factor, re-map the position, and refresh what the pull loop
 * has memoised.  Returns 0 when the stream cannot be re-mapped. */
static int mid_apply_rate(nj_midi_stream *s, nj_u4 num, nj_u4 den)
{
    nj_u4 tick;

    if (s == NULL || num == 0u || den == 0u) {
        return 0;
    }
    tick = mid_tick_at(s, s->i);
    s->rate_num = num;
    s->rate_den = den;
    s->i = mid_sample_rate(s, tick);
    s->frames = mid_sample_rate(s, s->tick_end) + s->tail_frames;
#if NJ_MIDI_GM
    if (s->gm) s->gm->count = s->gm->next = 0;
#endif
    /* The memo pairs are (tick, sample) and the sample half is now wrong. */
    s->ctl_sample = mid_sample_rate(s, s->ctl_tick);
    s->note_sample = mid_sample_rate(s, s->note_tick);
    return 1;
}

nj_u4 nj_midi_stream_position(const nj_midi_stream *s)
{
    return (s == NULL) ? 0u : s->i;
}

nj_u4 nj_midi_stream_tempo(nj_midi_stream *s)
{
    if (s == NULL || s->rate_num == 0u) {
        return 0u;
    }
    return (nj_u4)(((nj_u8)s->base_milli * s->rate_den) / s->rate_num);
}

nj_u4 nj_midi_stream_base_tempo(nj_midi_stream *s)
{
    return (s == NULL) ? 0u : s->base_milli;
}

nj_u4 nj_midi_stream_set_tempo(nj_midi_stream *s, nj_u4 milli)
{
    if (s == NULL || milli == 0u) {
        return 0u;
    }
    if (milli < NJ_MIDI_TEMPO_MIN) {
        milli = NJ_MIDI_TEMPO_MIN;
    }
    if (milli > NJ_MIDI_TEMPO_MAX) {
        milli = NJ_MIDI_TEMPO_MAX;
    }
    if (!mid_apply_rate(s, s->base_milli, milli)) {
        return 0u;
    }
    return nj_midi_stream_tempo(s);
}

nj_u4 nj_midi_stream_rate(nj_midi_stream *s)
{
    /* The factor is a DURATION multiplier (rate_num/rate_den), so the rate is
     * its reciprocal: half speed is rate 500, twice speed rate 2000. */
    if (s == NULL || s->rate_num == 0u) {
        return 0u;
    }
    return (nj_u4)((1000u * (nj_u8)s->rate_den) / s->rate_num);
}

nj_u4 nj_midi_stream_set_rate(nj_midi_stream *s, nj_u4 millirate)
{
    if (s == NULL || millirate == 0u) {
        return 0u;
    }
    if (millirate < NJ_MIDI_RATE_MIN) {
        millirate = NJ_MIDI_RATE_MIN;
    }
    if (millirate > NJ_MIDI_RATE_MAX) {
        millirate = NJ_MIDI_RATE_MAX;
    }
    if (!mid_apply_rate(s, 1000u, millirate)) {
        return 0u;
    }
    return nj_midi_stream_rate(s);
}

/*
 * Scale what a channel already has sounding.  A controller event from the file
 * is not applied this way (its value is folded into each note when the note
 * starts, and every song that fades with CC7 would otherwise change); this is
 * for MIDIControl.setChannelVolume(), which is a live instruction.
 */
static void mid_rescale_chan(nj_midi_stream *s, nj_u4 ch, nj_u4 oldv, nj_u4 newv)
{
    nj_u4 v;

    if (oldv == 0u || oldv == newv) {
        return;
    }
    for (v = 0u; v < NJ_MIDI_VOICES; v++) {
        if (s->voices[v].active && s->voices[v].chan == ch) {
            s->voices[v].amp = (nj_s4)((nj_s8)s->voices[v].amp
                                       * (nj_s8)newv / (nj_s8)oldv);
            s->voices[v].amp0 = (nj_s4)((nj_s8)s->voices[v].amp0
                                        * (nj_s8)newv / (nj_s8)oldv);
            s->voices[v].sustain = (nj_s4)((nj_s8)s->voices[v].sustain
                                           * (nj_s8)newv / (nj_s8)oldv);
        }
    }
}

/* Reverse a run of notes in place, for the rotation below. */
static void mid_reverse_notes(mid_note *a, nj_u4 n)
{
    nj_u4 i = 0u;

    while (i + 1u < n) {
        mid_note t = a[i];
        a[i] = a[n - 1u];
        a[n - 1u] = t;
        i++;
        n--;
    }
}

/*
 * Merge the notes a MIDlet sent into tick order.  They sit at the end of the
 * array in the order they were sent, all carrying the tick the renderer had
 * reached when they arrived, so the run belongs right after every event at or
 * before that tick.  One note is rotated in with a single memmove; a normal
 * burst is lifted aside and the file notes are slid once; a very large burst
 * is rotated in place.  Either way the file notes move once per pull instead
 * of once per sent note.
 */
static void mid_settle_notes(nj_midi_stream *s)
{
    nj_u4 nnotes = s->song.nnotes;
    nj_u4 nfile = nnotes - s->nlive;
    nj_u4 at = s->ev;
    nj_u4 k = s->nlive;

    while (at < nfile && s->song.notes[at].tick <= s->tick_now) {
        at++;
    }
    s->nlive = 0u;
    if (at >= nfile) {
        return;                     /* already behind every file note */
    }
    if (k == 1u) {
        mid_note tmp = s->song.notes[nnotes - 1u];

        memmove(&s->song.notes[at + 1u], &s->song.notes[at],
                (nj_size)(nnotes - 1u - at) * sizeof(mid_note));
        s->song.notes[at] = tmp;
        return;
    }
    if (k <= 8u) {
        /*
         * A normal burst: lift the sent notes aside, slide the file notes
         * that are still ahead of them once, and drop the run in.  The stack
         * copy is bounded (8 x sizeof(mid_note)) and this moves every file
         * note once per pull whatever the burst size.
         */
        mid_note tmp[8];

        memcpy(tmp, &s->song.notes[nfile], (nj_size)k * sizeof(mid_note));
        memmove(&s->song.notes[at + k], &s->song.notes[at],
                (nj_size)(nfile - at) * sizeof(mid_note));
        memcpy(&s->song.notes[at], tmp, (nj_size)k * sizeof(mid_note));
        return;
    }
    /* A huge burst: rotate in place, which needs no temporary. */
    mid_reverse_notes(&s->song.notes[at], nnotes - at);
    mid_reverse_notes(&s->song.notes[at], k);
    mid_reverse_notes(&s->song.notes[at + k], nnotes - at - k);
}

#if NJ_MIDI_GM
static void mid_gm_control(nj_midi_stream *s, const mid_ctl *e)
{
    nj_gm_synth *g = &s->gm->synth;
    nj_u4 ch = e->chan, a = e->a, cc;
    switch (e->kind) {
    case MID_CTL_PROG:
        s->prog_now[ch] = a;
        nj_gm_event(g, 0xc0u | ch, a, 0);
        return;
    case MID_CTL_BANK: s->bank_now[ch] = a; return;
    case MID_CTL_BEND: nj_gm_event(g, 0xe0u | ch, a & 127u, a >> 7); return;
    case MID_CTL_RANGE:
        nj_gm_event(g, 0xb0u | ch, 101, 0);
        nj_gm_event(g, 0xb0u | ch, 100, 0);
        cc = 6;
        break;
    case MID_CTL_MODE: cc = a; a = 0; break;
    case MID_CTL_VOL: s->vol_now[ch] = a; cc = 7; break;
    case MID_CTL_EXPR: s->expr_now[ch] = a; cc = 11; break;
    case MID_CTL_MOD: cc = 1; break;
    case MID_CTL_PEDAL: cc = 64; break;
    case MID_CTL_PAN: cc = 10; break;
    case MID_CTL_REVERB: cc = 91; break;
    case MID_CTL_CHORUS: cc = 93; break;
    default: return;
    }
    nj_gm_event(g, 0xb0u | ch, cc, a);
}

/* Split at events and at fixed control boundaries, independently of the
 * caller's pull size. A seek and a series of one-frame pulls then produce
 * the same PCM as a single large pull. */
static void mid_gm_block(nj_midi_stream *s, nj_u4 frame)
{
    mid_gm *g = s->gm;
    nj_u4 n = 64u - (frame & 63u);
    if (n > s->frames - frame) n = s->frames - frame;
    for (;;) {
        const mid_note *note = s->ev < s->song.nnotes ? &s->song.notes[s->ev] : NULL;
        const mid_ctl *ctl = s->cev < s->song.nctls ? &s->song.ctls[s->cev] : NULL;
        int take;
        nj_u4 tick, at;
        if (!note && !ctl) break;
        take = ctl && (!note || ctl->tick < note->tick ||
                       (ctl->tick == note->tick && ctl->order < note->order));
        tick = take ? ctl->tick : note->tick;
        if (tick != s->note_tick) {
            s->note_tick = tick;
            s->note_sample = mid_sample_rate(s, tick);
        }
        at = s->note_sample;
        if (at > frame) {
            if (at - frame < n) n = at - frame;
            break;
        }
        s->tick_now = tick;
        if (take) {
            mid_gm_control(s, ctl);
            s->cev++;
        } else {
            nj_gm_event(&g->synth, (note->on ? 0x90u : 0x80u) | note->chan,
                        note->note, note->velocity);
            s->ev++;
        }
    }
    nj_gm_mix(&g->synth, g->left, g->sends, n);
    g->next = 0;
    g->count = n;
}
#endif

/*
 * Render up to `want` frames into `out` (interleaved when the song pans) and
 * return how many were written.  Zero means the song is over.
 */
nj_u4 nj_midi_stream_pull(nj_midi_stream *s, nj_u1 *out, nj_u4 want)
{
    nj_u4 i;
    nj_u4 n;
    nj_u4 v;

    if (s == NULL || out == NULL) {
        return 0u;
    }
    i = s->i;
    for (n = 0u; n < want && i < s->frames; n++, i++) {
        if ((i & 63u) == 0u) {
            for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                if (s->voices[v].active && s->voices[v].mod != 0u) {
                    s->voices[v].lfo += NJ_MIDI_VIBRATO_STEP;
                    mid_set_step(&s->voices[v]);
                }
            }
        }
        nj_s4 mixL = 0;
        nj_s4 mixR = 0;
        nj_s4 bus = 0;
        nj_s4 cbus = 0;
        nj_s4 scaledL;
        nj_s4 scaledR;

        /*
         * Anything a MIDlet sent since the last pull has to be in tick order
         * before the loops below walk the array - and with the tick the
         * sender saw, before channel events move s->tick_now.
         */
        if (s->nlive != 0u) {
            mid_settle_notes(s);
        }

#if NJ_MIDI_GM
        if (s->gm) {
            mid_gm *g = s->gm;
            if (g->next == g->count) mid_gm_block(s, i);
            mixL = g->left[g->next];
            mixR = g->sends[g->next].right;
            bus = g->sends[g->next].reverb;
            cbus = g->sends[g->next++].chorus;
            goto effects;
        }
#endif
        /*
         * Channel events first: a bend or a pedal that lands on the same
         * sample as a note-on has to be in force for that note.
         */
        while (s->cev < s->song.nctls) {
            nj_u4 ct = s->song.ctls[s->cev].tick;

            if (ct != s->ctl_tick) {
                s->ctl_tick = ct;
                s->ctl_sample = mid_sample_rate(s, ct);
            }
            if (s->ctl_sample > i) {
                break;
            }
            nj_u4 ch = s->song.ctls[s->cev].chan;
            nj_u4 kind = s->song.ctls[s->cev].kind;

            s->tick_now = s->song.ctls[s->cev].tick;
            if (kind == MID_CTL_BEND) {
                s->bend_now[ch] = s->song.ctls[s->cev].a;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch) {
                        mid_apply_pitch(&s->voices[v], s->bend_now[ch], s->range_now[ch]);
                    }
                }
            } else if (kind == MID_CTL_MOD) {
                s->mod_now[ch] = s->song.ctls[s->cev].a;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch) {
                        s->voices[v].mod = s->mod_now[ch] * NJ_MIDI_VIBRATO_MAX / 127u;
                        mid_set_step(&s->voices[v]);
                    }
                }
            } else if (kind == MID_CTL_PAN) {
                s->pan_now[ch] = s->song.ctls[s->cev].a;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch) {
                        mid_pan_gains(s->pan_now[ch], &s->voices[v].gl, &s->voices[v].gr);
                    }
                }
            } else if (kind == MID_CTL_REVERB) {
                s->rev_now[ch] = s->song.ctls[s->cev].a;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch) {
                        s->voices[v].rev = mid_q15(s->rev_now[ch]);
                    }
                }
            } else if (kind == MID_CTL_CHORUS) {
                s->chorus_now[ch] = s->song.ctls[s->cev].a;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch) {
                        s->voices[v].chor = mid_q15(s->chorus_now[ch]);
                    }
                }
            } else if (kind == MID_CTL_RANGE) {
                s->range_now[ch] = s->song.ctls[s->cev].a;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch) {
                        mid_apply_pitch(&s->voices[v], s->bend_now[ch], s->range_now[ch]);
                    }
                }
            } else if (kind == MID_CTL_VOL) {
                s->vol_now[ch] = s->song.ctls[s->cev].a;
            } else if (kind == MID_CTL_EXPR) {
                s->expr_now[ch] = s->song.ctls[s->cev].a;
            } else if (kind == MID_CTL_PROG) {
                s->prog_now[ch] = s->song.ctls[s->cev].a;
            } else if (kind == MID_CTL_BANK) {
                s->bank_now[ch] = s->song.ctls[s->cev].a;
            } else if (kind == MID_CTL_MODE) {
                for (v = 0u; v < NJ_MIDI_VOICES; ++v) {
                    if (!s->voices[v].active || s->voices[v].chan != ch) continue;
                    if (s->song.ctls[s->cev].a == 120u) s->voices[v].active = 0;
                    else if (s->pedal_now[ch]) s->voices[v].sustained = 1;
                    else s->voices[v].end = i + s->voices[v].release;
                }
            } else if (s->song.ctls[s->cev].a >= 64u) {
                s->pedal_now[ch] = 1;
            } else {
                /* The pedal came up: every note it was holding stops now. */
                s->pedal_now[ch] = 0;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].chan == ch
                        && s->voices[v].sustained) {
                        s->voices[v].sustained = 0;
                        /* The release runs INTO the end, so the note keeps
                         * sounding while it fades. */
                        s->voices[v].end = i + s->voices[v].release;
                    }
                }
            }
            s->cev++;
        }

        while (s->ev < s->song.nnotes) {
            nj_u4 nt = s->song.notes[s->ev].tick;

            if (nt != s->note_tick) {
                s->note_tick = nt;
                s->note_sample = mid_sample_rate(s, nt);
            }
            if (s->note_sample > i) {
                break;
            }
            s->tick_now = s->song.notes[s->ev].tick;
            if (s->song.notes[s->ev].on) {
                /* A voice whose note has ended is free again.  The short guard
                 * leaves room for the release tail, so a reused voice does not
                 * click. */
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].end != 0u
                        && s->voices[v].end + NJ_MIDI_RATE / 100u <= i) {
                        s->voices[v].active = 0;
                    }
                }
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (!s->voices[v].active) {
                        break;
                    }
                }
                if (v == NJ_MIDI_VOICES) {
                    /*
                     * All twelve s->voices are busy.  Dropping the note is what
                     * made a melody vanish under a chord and a drum tail: the
                     * theme of 仙剑奇侠传 is the top line of a dense file, and
                     * a player only hears drums and chords.  The quietest
                     * voice goes instead - a released note first, then the
                     * lowest level, which is almost always a tail.
                     */
                    nj_s4 quiet = 0;
                    nj_u4 pick = 0u;
                    int have = 0;

                    for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                        nj_s4 level = s->voices[v].amp;
                        if (s->voices[v].end != 0u) {
                            level /= 4;
                        }
                        if (!have || level < quiet) {
                            quiet = level;
                            pick = v;
                            have = 1;
                        }
                    }
                    v = pick;
                }
                s->voices[v].active = 1;
                s->voices[v].sustained = 0;
                s->voices[v].note = s->song.notes[s->ev].note;
                s->voices[v].chan = s->song.notes[s->ev].chan;
                s->voices[v].wave = s->song.notes[s->ev].wave;
                s->voices[v].tone = s->song.notes[s->ev].tone;
                /*
                 * Velocity is not only loudness.  A hard note opens the
                 * filter, the way a struck string or a blown reed gets
                 * brighter the harder it is played; velocity 100 keeps the
                 * divisor this voice used before the filter followed it.
                 */
                s->voices[v].filt_recip = 65536u / (nj_u4)(1u
                    + (127u - s->song.notes[s->ev].velocity) * 7u / 127u);
                s->voices[v].phase = 0u;
                s->voices[v].note_step = mid_step_for(s->song.notes[s->ev].note);
                s->voices[v].base_step = s->voices[v].note_step;
                s->voices[v].step = s->voices[v].base_step;
                /*
                 * The pitch envelope: a struck skin starts above its note and
                 * falls to it, so the first milliseconds are a hit rather
                 * than a note.  128 is an octave, and the fall is linear.
                 */
                s->voices[v].pitch_mul = 65536u;
                s->voices[v].pitch_dec = 0u;
                s->voices[v].pitch_left = 0u;
                if (s->song.notes[s->ev].pitch_drop != 0u
                    && s->song.notes[s->ev].pitch_ms != 0u) {
                    nj_u4 span = (nj_u4)s->song.notes[s->ev].pitch_ms
                        * (NJ_MIDI_RATE / 1000u);
                    if (span != 0u) {
                        nj_u4 hi = 65536u
                            + (nj_u4)s->song.notes[s->ev].pitch_drop * 512u;
                        s->voices[v].pitch_mul = hi;
                        s->voices[v].pitch_dec = (hi - 65536u) / span;
                        s->voices[v].pitch_left = span;
                    }
                }
                mid_apply_pitch(&s->voices[v], s->bend_now[s->song.notes[s->ev].chan],
                                s->range_now[s->song.notes[s->ev].chan]);
                s->voices[v].noise = 0x13579BDFu | 1u;
                /* ~24% of full scale at velocity 100, then the channel's own
                 * volume and expression. */
                /*
                 * One voice at full velocity and full volume peaks around
                 * 4800 - about a seventh of the range - so a twelve note
                 * chord reaches about 57000 and the soft knee below has real
                 * work to do.  The channel volume SCALES the note: dividing
                 * by 127 once instead of twice left a single note at 21000,
                 * so every chord saturated and the mix was a wall with no
                 * dynamics left in it.
                 */
                s->voices[v].amp = (nj_s4)(s->song.notes[s->ev].velocity) * 9600
                    * (nj_s4)(s->song.notes[s->ev].gain) / (127 * 127);
                s->voices[v].lp = 0;
                /*
                 * The decay is counted down in samples and the amplitude
                 * recomputed from the time left, not stepped by a fixed
                 * amount per sample.  A step of amp/span rounds to zero for
                 * a quiet note and to more than one for a loud one, so the
                 * same instrument decayed in a different time depending on
                 * how hard it was hit - a crash rang for 0.18 s at one
                 * volume and 0.48 s at another.
                 */
                s->voices[v].decay_left = 0u;
                s->voices[v].decay_span = 0u;
                s->voices[v].amp0 = s->voices[v].amp;
                if (s->song.notes[s->ev].decay_ms != 0u) {
                    nj_u4 span = (nj_u4)(s->song.notes[s->ev].decay_ms)
                        * (NJ_MIDI_RATE / 1000u);
                    if (span != 0u) {
                        s->voices[v].decay_left = span;
                        s->voices[v].decay_span = span;
                    }
                }
                s->voices[v].sustain = (nj_s4)(s->voices[v].amp
                    * (nj_s4)s->song.notes[s->ev].sustain / 127);
                s->voices[v].attack = (nj_u4)s->song.notes[s->ev].attack_ms
                    * (NJ_MIDI_RATE / 1000u);
                if (s->voices[v].attack == 0u) {
                    s->voices[v].attack = 1u;      /* no division by zero */
                }
                s->voices[v].release = (nj_u4)s->song.notes[s->ev].release_ms
                    * (NJ_MIDI_RATE / 1000u);
                if (s->voices[v].release == 0u) {
                    s->voices[v].release = NJ_MIDI_RATE / 125u;
                }
                s->voices[v].rev = mid_q15(s->rev_now[s->song.notes[s->ev].chan]);
                s->voices[v].chor =
                    mid_q15(s->chorus_now[s->song.notes[s->ev].chan]);
                mid_pan_gains(s->pan_now[s->song.notes[s->ev].chan], &s->voices[v].gl,
                              &s->voices[v].gr);
                s->voices[v].lfo = 0u;
                /*
                 * A string section or a reed breathes even when the file
                 * never sends CC1; a file that does send it wins.
                 */
                if (s->mod_now[s->song.notes[s->ev].chan] != 0u) {
                    s->voices[v].mod = s->mod_now[s->song.notes[s->ev].chan]
                        * NJ_MIDI_VIBRATO_MAX / 127u;
                } else {
                    s->voices[v].mod = (nj_u4)s->song.notes[s->ev].vib
                        * NJ_MIDI_VIBRATO_MAX / 127u;
                }
                mid_set_step(&s->voices[v]);
                s->voices[v].start = i;
                s->voices[v].end = 0u;
            } else {
                nj_u4 ch = s->song.notes[s->ev].chan;
                for (v = 0u; v < NJ_MIDI_VOICES; v++) {
                    if (s->voices[v].active && s->voices[v].note == s->song.notes[s->ev].note
                        && s->voices[v].chan == ch
                        && s->voices[v].end == 0u) {
                        if (s->pedal_now[ch]) {
                            s->voices[v].sustained = 1;    /* the pedal holds it */
                        } else {
                            /* The note stops sounding one release later: the
                             * ramp below fades it out over that time. */
                            s->voices[v].end = i + s->voices[v].release;
                        }
                        break;
                    }
                }
            }
            s->ev++;
        }


        for (v = 0u; v < NJ_MIDI_VOICES; v++) {
            nj_s4 amp = s->voices[v].amp;
            nj_u4 age;

            if (!s->voices[v].active) {
                continue;
            }
            if (i < s->voices[v].start) {
                continue;
            }
            if (s->voices[v].end != 0u && i >= s->voices[v].end) {
                continue;
            }
            if (s->voices[v].pitch_left != 0u) {
                s->voices[v].pitch_mul -= s->voices[v].pitch_dec;
                s->voices[v].pitch_left--;
                if (s->voices[v].pitch_left == 0u) {
                    s->voices[v].pitch_mul = 65536u;   /* it reached its note */
                }
                mid_set_step(&s->voices[v]);
            }
            if (s->voices[v].decay_left != 0u && s->voices[v].amp > s->voices[v].sustain) {
                /* A struck note loses amplitude as its decay runs out,
                 * whether or not the file ever sends a note off, but only
                 * down to the level its family sustains at. */
                s->voices[v].decay_left--;
                s->voices[v].amp = (nj_s4)((nj_u8)s->voices[v].amp0
                    * (nj_u8)s->voices[v].decay_left
                    / (nj_u8)s->voices[v].decay_span);
                if (s->voices[v].amp <= s->voices[v].sustain) {
                    s->voices[v].amp = s->voices[v].sustain;
                    if (s->voices[v].sustain <= 0) {
                        s->voices[v].active = 0;
                        continue;
                    }
                }
                amp = s->voices[v].amp;
            }
            age = i - s->voices[v].start;
            /*
             * The envelope each family asked for: an attack that is 2 ms on a
             * piano and 120 ms on a pad, and a release that is 15 ms on a
             * hi-hat and 300 ms on a pad.  The old fixed 4 ms/8 ms pair is
             * what made every instrument sound like the same buzzer.
             */
            if (age < s->voices[v].attack) {
                amp = amp * (nj_s4)age / (nj_s4)s->voices[v].attack;
            } else if (s->voices[v].end != 0u) {
                nj_u4 left = s->voices[v].end - i;
                if (left < s->voices[v].release) {
                    amp = amp * (nj_s4)left / (nj_s4)s->voices[v].release;
                }
            }
            s->voices[v].phase += s->voices[v].step;
            /*
             * Every waveform here is a shape of the same phase accumulator.
             * A square's harmonics fall off as 1/k, which is what makes it
             * buzz; a triangle's fall off as 1/k^2 and a saw's are brighter
             * than a square's but thinner, and noise has no pitch at all,
             * which is exactly what a hi-hat wants.
             *
             * The one-pole low pass costs one add and one shift, and it is
             * what keeps the harmonics above Nyquist from folding back into
             * the audible band as a metallic ring.
             */
            {
                nj_s4 raw;
                if (s->voices[v].wave == MID_W_TRIANGLE) {
                    nj_s4 t = (nj_s4)(s->voices[v].phase >> 16);
                    raw = (t < 32768) ? (t * 2 - 32768) : (98303 - t * 2);
                    raw = raw * 3 / 4;
                } else if (s->voices[v].wave == MID_W_SAW) {
                    raw = ((nj_s4)(s->voices[v].phase >> 16) - 32768) * 3 / 4;
                } else if (s->voices[v].wave == MID_W_NOISE
                           || s->voices[v].wave == MID_W_DRUM) {
                    nj_s4 hiss;
                    s->voices[v].noise = (s->voices[v].noise >> 1)
                        ^ ((0u - (s->voices[v].noise & 1u)) & 0x80200003u);
                    hiss = ((nj_s4)(s->voices[v].noise & 0xFFFFu) - 32768) / 2;
                    if (s->voices[v].wave == MID_W_DRUM) {
                        /*
                         * A drum head is a tone under a noise skin: the
                         * snare's 180 Hz body below the wires is what makes
                         * it a snare instead of a hiss.
                         */
                        nj_s4 body = (s->voices[v].phase < 0x80000000u) ? 32767 : -32767;
                        raw = (body * (nj_s4)s->voices[v].tone
                               + hiss * (nj_s4)(127u - (nj_u4)s->voices[v].tone)) / 127;
                    } else {
                        raw = hiss;
                    }
                } else {
                    raw = (s->voices[v].phase < 0x80000000u) ? amp : -amp;
                }
                if (s->voices[v].wave != MID_W_SQUARE) {
                    raw = raw * amp / 32768;    /* scale to this note's level */
                }
                s->voices[v].lp += ((raw - s->voices[v].lp)
                                    * (nj_s4)s->voices[v].filt_recip) >> 16;
                /*
                 * A mono file has both gains at full, so this is the same sum
                 * it always was; a file that pans puts each voice where it
                 * asked to be.  The gains are Q15, so the shift replaces the
                 * division by 127 the mixer used to do four times a sample.
                 */
                mixL += (s->voices[v].lp * (nj_s4)s->voices[v].gl) >> 15;
                mixR += (s->voices[v].lp * (nj_s4)s->voices[v].gr) >> 15;
                if (s->voices[v].rev != 0u) {
                    bus += (s->voices[v].lp * (nj_s4)s->voices[v].rev) >> 15;
                }
                if (s->voices[v].chor != 0u) {
                    cbus += (s->voices[v].lp * (nj_s4)s->voices[v].chor) >> 15;
                }
            }
        }

#if NJ_MIDI_GM
effects:
#endif
        /*
         * The chorus: a short delay whose length drifts, so the delayed copy
         * beats against the note that made it.  A channel with no CC93 never
         * reaches it.
         */
        if (s->chor != NULL) {
            nj_u4 depth = NJ_MIDI_CHORUS_LEN / 2u;
            nj_s4 tri;
            nj_u4 d;
            nj_u4 rp;
            nj_s4 wet;

            s->chor[s->chor_pos] = cbus / 2;
            s->chor_phase = (s->chor_phase + 1u) & 0xFFFFu;
            tri = (s->chor_phase < 32768u) ? (nj_s4)s->chor_phase
                                           : (nj_s4)(65535u - s->chor_phase);
            d = depth + (nj_u4)(tri * (nj_s4)depth / 32768);
            if (d >= NJ_MIDI_CHORUS_LEN) {
                d = NJ_MIDI_CHORUS_LEN - 1u;
            }
            rp = (s->chor_pos + NJ_MIDI_CHORUS_LEN - d) % NJ_MIDI_CHORUS_LEN;
            wet = s->chor[rp] / 3;      /* about a sixth of the dry level */
            mixL += wet;
            mixR += wet;
            s->chor_pos = (s->chor_pos + 1u) % NJ_MIDI_CHORUS_LEN;
        }

        /*
         * Two feedback combs on the send bus.  A channel with no send never
         * reaches them, so the default is the dry signal this always was.
         */
        if (s->rev != NULL) {
            nj_s4 ya = s->rev[s->rev_pa];
            nj_s4 yb = s->rev[NJ_MIDI_REV_A + s->rev_pb];

            s->rev[s->rev_pa] = bus + (nj_s4)(((nj_s8)ya * NJ_MIDI_REV_FB_A) >> 15);
            s->rev[NJ_MIDI_REV_A + s->rev_pb] = bus + (nj_s4)(((nj_s8)yb * NJ_MIDI_REV_FB_B) >> 15);
            if (++s->rev_pa >= NJ_MIDI_REV_A) {
                s->rev_pa = 0u;
            }
            if (++s->rev_pb >= NJ_MIDI_REV_B) {
                s->rev_pb = 0u;
            }
            {
                nj_s4 wet = (ya + yb) * 3 / 8;
                mixL += wet;        /* the room is in the middle */
                mixR += wet;
            }
        }

        /*
         * Twelve s->voices can sum past full scale, and a hard clamp on the sum
         * buzzes.  Above three quarters of the range the mix is compressed
         * four to one and only then clamped, which keeps a loud passage loud
         * without the crackle of clipping it.
         */
#if NJ_MIDI_GM
        if (s->gm) {
            scaledL = nj_gm_limit(&s->gm->synth, mixL);
            scaledR = nj_gm_limit(&s->gm->synth, mixR);
            goto write_pcm;
        }
#endif
        scaledL = mixL;
        scaledR = mixR;
        if (scaledL > 20000) {
            scaledL = 20000 + (scaledL - 20000) / 16;
        } else if (scaledL < -20000) {
            scaledL = -20000 + (scaledL + 20000) / 16;
        }
        if (scaledL > 32767) {
            scaledL = 32767;
        } else if (scaledL < -32768) {
            scaledL = -32768;
        }
        if (scaledR > 20000) {
            scaledR = 20000 + (scaledR - 20000) / 16;
        } else if (scaledR < -20000) {
            scaledR = -20000 + (scaledR + 20000) / 16;
        }
        if (scaledR > 32767) {
            scaledR = 32767;
        } else if (scaledR < -32768) {
            scaledR = -32768;
        }
#if NJ_MIDI_GM
write_pcm:
#endif
        if (s->chans == 2u) {
            out[n * 4u] = (nj_u1)(scaledL & 0xFF);
            out[n * 4u + 1u] = (nj_u1)((scaledL >> 8) & 0xFF);
            out[n * 4u + 2u] = (nj_u1)(scaledR & 0xFF);
            out[n * 4u + 3u] = (nj_u1)((scaledR >> 8) & 0xFF);
        } else {
            out[n * 2u] = (nj_u1)(scaledL & 0xFF);
            out[n * 2u + 1u] = (nj_u1)((scaledL >> 8) & 0xFF);
        }    }
    s->i = i;
    return n;
}

void nj_midi_stream_close(nj_midi_stream *s)
{
    mid_stream_drop(s);
}

/*
 * Jump to a frame.  A MIDI stream cannot be indexed - the synth state at frame
 * N is the product of every event before it - so a seek re-opens the song and
 * renders the frames it skips.  Rendering runs at a hundred times real time or
 * better, so seeking even a long file costs a few milliseconds; the
 * alternative is a Player that ignores setMediaTime() and carries on from
 * where it was, which is heard as the music jumping to another part of the
 * tune.
 */
nj_u4 nj_midi_stream_seek(nj_midi_stream *s, nj_u4 frame)
{
    nj_midi_stream *fresh;
    nj_u1 *tmp;
    nj_u4 chunk = NJ_MIDI_RATE / 4u;      /* a quarter of a second at a time */
    nj_u4 done = 0u;

    if (s == NULL) {
        return 0u;
    }
    if (frame >= s->frames) {
        s->i = s->frames;
        return s->frames;
    }
    fresh = nj_midi_stream_open(s->data, s->size, &s->mem);
    if (fresh == NULL) {
        return 0u;
    }
    /* The fresh stream's own frames are the file's unscaled length; render it
     * at the factor this stream is playing at, or a seek would jump tempo. */
    fresh->rate_num = s->rate_num;
    fresh->rate_den = s->rate_den;
    fresh->frames = mid_sample_rate(fresh, fresh->tick_end) + fresh->tail_frames;
    tmp = (nj_u1 *)s->mem.alloc(s->mem.ud, chunk * 4u);
    if (tmp == NULL) {
        nj_midi_stream_close(fresh);      /* frees the shell as well */
        return 0u;
    }
    while (done < frame) {
        nj_u4 want = frame - done;
        nj_u4 got;
        if (want > chunk) {
            want = chunk;
        }
        got = nj_midi_stream_pull(fresh, tmp, want);
        if (got == 0u) {
            break;
        }
        done += got;
    }
    s->mem.free(s->mem.ud, tmp);
    mid_stream_clear(s);                  /* the old song and voices */
    *s = *fresh;                          /* take over the fresh state */
    s->mem.free(s->mem.ud, fresh);        /* the shell, not its contents */
    return done;
}

/*
 * Rewind to the first frame.  Same rebuild as a seek to zero, but the result
 * is the operation's success rather than a frame position: a looping Player
 * that cannot restart has to be told apart from one that restarted instantly.
 */
int nj_midi_stream_restart(nj_midi_stream *s)
{
    nj_midi_stream *fresh;

    if (s == NULL) {
        return 0;
    }
    fresh = nj_midi_stream_open(s->data, s->size, &s->mem);
    if (fresh == NULL) {
        return 0;
    }
    fresh->rate_num = s->rate_num;
    fresh->rate_den = s->rate_den;
    fresh->frames = mid_sample_rate(fresh, fresh->tick_end) + fresh->tail_frames;
    mid_stream_clear(s);
    *s = *fresh;
    s->mem.free(s->mem.ud, fresh);
    return 1;
}

nj_midi_stream *nj_midi_stream_open(const void *data, nj_u4 size, const nj_midi_mem *mem)
{
    nj_midi_stream *s;

    if (mem == NULL || mem->alloc == NULL || mem->free == NULL) {
        return NULL;
    }
    if (data == NULL || size < 14u) {
        return NULL;
    }
    s = (nj_midi_stream *)mem->alloc(mem->ud, sizeof(*s));
    if (s == NULL) {
        return NULL;
    }
    memset(s, 0, sizeof(*s));
    s->mem = *mem;
    if (!mid_stream_init(s, data, size, mem)) {
        mid_stream_drop(s);
        return NULL;
    }
    return s;
}

nj_u1 *nj_midi_render_ex(const void *data, nj_u4 size, nj_u4 *frames_out,
                         nj_u4 *chans_out, const nj_midi_mem *mem)
{
    nj_midi_stream *s;
    nj_u1 *pcm;
    nj_u4 frames;
    nj_u4 chans;
    nj_u4 got = 0u;

    if (frames_out != NULL) {
        *frames_out = 0u;
    }
    s = nj_midi_stream_open(data, size, mem);
    if (s == NULL) {
        return NULL;
    }
    frames = s->frames;
    if (frames > NJ_MIDI_MAX_FRAMES) {
        frames = NJ_MIDI_MAX_FRAMES;
    }
    chans = s->chans;
    if (chans_out != NULL) {
        *chans_out = chans;
    }
    pcm = (nj_u1 *)mem->alloc(mem->ud, (nj_size)frames * (nj_size)chans * 2u);
    if (pcm == NULL) {
        nj_midi_stream_close(s);
        return NULL;
    }
    memset(pcm, 0, (nj_size)frames * (nj_size)chans * 2u);
    while (got < frames) {
        nj_u4 n = nj_midi_stream_pull(s, pcm + (nj_size)got * (nj_size)chans * 2u, frames - got);
        if (n == 0u) {
            break;
        }
        got += n;
    }
    nj_midi_stream_close(s);
    if (frames_out != NULL) {
        *frames_out = got;
    }
    return pcm;
}

nj_u1 *nj_midi_render(const void *data, nj_u4 size, nj_u4 *frames_out,
                      const nj_midi_mem *mem)
{
    return nj_midi_render_ex(data, size, frames_out, NULL, mem);
}

/* ------------------------------------------------------------------ */
/* Events sent while the song plays (MIDIControl)                      */
/* ------------------------------------------------------------------ */

/*
 * The renderer walks the note and controller lists with a cursor, so an event
 * that has to be heard NOW cannot simply be appended: everything behind the
 * cursor has already been played.  mid_add_ctl() appends, and this puts the
 * element it appended in front of the cursor.  The list is sorted by tick, so
 * that is the first position still in the future, which keeps a burst in the
 * order it was sent.  Controller events are rare enough to insert one by one;
 * notes are batched instead (see mid_settle_notes).
 */
static void mid_insert_ctl(nj_midi_stream *s, nj_u4 at)
{
    mid_ctl tmp;
    nj_u4 last = s->song.nctls - 1u;

    if (at >= last) {
        return;
    }
    tmp = s->song.ctls[last];
    memmove(&s->song.ctls[at + 1u], &s->song.ctls[at],
            (nj_size)(last - at) * sizeof(mid_ctl));
    s->song.ctls[at] = tmp;
}

static void mid_inject_ctl(nj_midi_stream *s, nj_u4 chan, nj_u4 kind, nj_u4 a)
{
    nj_u4 at;

    {
        nj_u4 before = s->song.nctls;

        if (!mid_add_ctl(&s->song, &s->mem, s->tick_now, chan, kind, a)) {
            return;
        }
        if (s->song.nctls == before) {
            return;             /* full: dropped */
        }
    }
    at = s->cev;
    while (at < s->song.nctls - 1u && s->song.ctls[at].tick <= s->tick_now) {
        at++;
    }
    mid_insert_ctl(s, at);
}

/*
 * A note sent by the MIDlet: built exactly like the file's own notes, from the
 * channel state in force at this moment (the renderer's, not the end of the
 * file's), and dropped when the note list is full - the same answer the parser
 * gives a file with more events than NJ_MIDI_MAX_EVENTS.
 */
static void mid_inject_note(nj_midi_stream *s, nj_u4 note, nj_u4 vel, int on,
                            nj_u4 chan)
{
    mid_timbre t = mid_timbres[0];      /* every field set */
    nj_u4 gain = 0u;

    if (on) {
        if (chan == MID_CHANNEL_DRUMS) {
            mid_drum(note, &t);
        } else {
            t = mid_timbres[(s->prog_now[chan] & 0x7Fu) / 8u];
            mid_program_timbre(s->prog_now[chan] & 0x7Fu, &t);
        }
        gain = (s->vol_now[chan] & 0x7Fu) * (s->expr_now[chan] & 0x7Fu) / 127u;
    }
    {
        nj_u4 before = s->song.nnotes;

        if (!mid_add_note(&s->song, &s->mem, s->tick_now, note, vel, on,
                          on ? &t : NULL, gain, chan)) {
            return;
        }
        if (s->song.nnotes == before) {
            return;             /* full: the note is dropped, not reordered */
        }
    }
    s->nlive++;                 /* merged in tick order before the next pull */
}

/*
 * One MIDI channel message, as MIDIControl.shortMidiEvent() takes it: the
 * status byte (0x90 | channel for a note on, and so on) and its two data
 * bytes.  Only the messages this renderer understands do anything; the rest
 * are ignored, the way the file parser ignores them.
 */
void nj_midi_stream_event(nj_midi_stream *s, int status, int d1, int d2)
{
    nj_u4 hi;
    nj_u4 chan;
    nj_u4 a;
    nj_u4 b;

    if (s == NULL || status < 0 || status > 255) {
        return;
    }
    hi = (nj_u4)status & 0xF0u;
    chan = (nj_u4)status & 0x0Fu;
    a = (nj_u4)d1 & 0x7Fu;
    b = (nj_u4)d2 & 0x7Fu;

    if (hi == 0x90u && b != 0u) {
        mid_inject_note(s, a, b, 1, chan);
    } else if (hi == 0x80u || hi == 0x90u) {
        mid_inject_note(s, a, 0u, 0, chan);
    } else if (hi == 0xC0u) {           /* program change */
        s->prog_now[chan] = a;
        mid_inject_ctl(s, chan, MID_CTL_PROG, a);
    } else if (hi == 0xE0u) {           /* pitch bend, 14 bits */
        mid_inject_ctl(s, chan, MID_CTL_BEND, (b << 7) | a);
    } else if (hi == 0xB0u) {           /* control change */
        if (a == 7u) {
            /*
             * Volume is the one controller a MIDlet sets expecting to hear the
             * difference immediately (MIDIControl.setChannelVolume), so the
             * notes the channel already has sounding are scaled here, at the
             * moment of the call, and the value then moves with the event.
             */
            mid_rescale_chan(s, chan, s->vol_now[chan], b);
            s->vol_now[chan] = b;
            mid_inject_ctl(s, chan, MID_CTL_VOL, b);
        } else if (a == 11u) {
            mid_rescale_chan(s, chan, s->expr_now[chan], b);
            s->expr_now[chan] = b;
            mid_inject_ctl(s, chan, MID_CTL_EXPR, b);
        } else if (a == 0u) {           /* bank select MSB */
            s->bank_now[chan] = b;
            mid_inject_ctl(s, chan, MID_CTL_BANK, b);
        } else if (a == 120u || a == 123u) {
            mid_inject_ctl(s, chan, MID_CTL_MODE, a);
        } else if (a == 64u) {
            mid_inject_ctl(s, chan, MID_CTL_PEDAL, b);
        } else if (a == 1u) {
            mid_inject_ctl(s, chan, MID_CTL_MOD, b);
        } else if (a == 91u) {
            mid_inject_ctl(s, chan, MID_CTL_REVERB, b);
        } else if (a == 93u) {
            mid_inject_ctl(s, chan, MID_CTL_CHORUS, b);
        } else if (a == 10u) {
            mid_inject_ctl(s, chan, MID_CTL_PAN, b);
        }
    }
}

/*
 * A whole Standard MIDI File's worth of bytes, as
 * MIDIControl.longMidiEvent() takes them: the same walk the file parser does,
 * with every channel message handed to nj_midi_stream_event().  The deltas are
 * read (the stream has to stay in step) and then ignored - these events land
 * where the song is now, which is the only place a live event can land.
 * Returns how many messages were applied.
 */
int nj_midi_stream_events(nj_midi_stream *s, const nj_u1 *data, nj_u4 len)
{
    mid_rd r;
    nj_u4 status = 0u;
    int n = 0;

    if (s == NULL || data == NULL || len == 0u) {
        return 0;
    }
    r.p = data;
    r.n = len;
    r.i = 0u;

    while (r.i < r.n) {
        nj_u4 delta;
        nj_u4 b;
        nj_u4 hi;

        if (!mid_vlq(&r, &delta)) {
            break;
        }
        (void)delta;
        if (!mid_u8(&r, &b)) {
            break;
        }
        if (b == 0xFFu) {               /* meta: length, then the bytes */
            nj_u4 type;
            nj_u4 mlen;
            if (!mid_u8(&r, &type) || !mid_vlq(&r, &mlen)
                || !mid_skip(&r, mlen)) {
                break;
            }
            status = 0u;
            continue;
        }
        if (b == 0xF0u || b == 0xF7u) { /* sysex: length, then the bytes */
            nj_u4 mlen;
            if (!mid_vlq(&r, &mlen) || !mid_skip(&r, mlen)) {
                break;
            }
            status = 0u;
            continue;
        }
        if (b & 0x80u) {
            status = b;                 /* a new status byte */
            if (!mid_u8(&r, &b)) {      /* and its first data byte */
                break;
            }
        } else if (status == 0u) {
            break;                      /* a data byte with nothing before it */
        }
        hi = status & 0xF0u;
        if (hi == 0xC0u || hi == 0xD0u) {
            if (hi == 0xC0u) {          /* program change: one data byte */
                nj_midi_stream_event(s, (int)status, (int)b, 0);
            }
            n++;
            continue;
        }
        {
            nj_u4 c;
            if (!mid_u8(&r, &c)) {
                break;
            }
            nj_midi_stream_event(s, (int)status, (int)b, (int)c);
            n++;
        }
    }
    return n;
}

/*
 * The channel state the renderer has reached: the bank select MSB, the program
 * and the volume in force right now.  Any pointer may be NULL.  Returns 0 for
 * a channel that does not exist.
 */
int nj_midi_stream_channel_state(const nj_midi_stream *s, int chan,
                                 int *bank, int *program, int *volume)
{
    if (s == NULL || chan < 0 || chan > 15) {
        return 0;
    }
    if (bank != NULL) {
        *bank = (int)s->bank_now[chan];
    }
    if (program != NULL) {
        *program = (int)s->prog_now[chan];
    }
    if (volume != NULL) {
        *volume = (int)s->vol_now[chan];
    }
    return 1;
}

#else  /* !NJ_ENABLE_MIDI */

/*
 * ISO C forbids an empty translation unit, and a build with the renderer
 * compiled out is exactly that.
 *
 * Nothing here defines the nj_midi_* API on purpose: the only caller
 * (src/midp/nj_lib_media.c) guards its calls with the same macro, so a build
 * with -DNJ_ENABLE_MIDI=0 has no unresolved symbol to link and no bytes of
 * this file in the image.
 */
typedef int nj_midi_disabled_;

#endif /* NJ_ENABLE_MIDI */
