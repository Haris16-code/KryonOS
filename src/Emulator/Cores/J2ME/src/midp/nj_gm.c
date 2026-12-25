/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 lucinhu and nano_j2me contributors */
/* Shared oscillator bank, envelopes and voice allocator for the portable
 * MMAPI stream and embedded push-audio ports. */
#if defined(NJ_MIDI_GM) && NJ_MIDI_GM
#include "nj_gm.h"
#include <math.h>
#include <string.h>

enum { VOICES = 128, CONTROL = 64 };
typedef nj_gm_channel channel;
typedef nj_gm_voice voice;
typedef nj_gm_synth player;
extern const int16_t nj_gm_sine[256];

static void update_channel(channel *c)
{
    float gain = (float)c->volume * c->expression / (127.f * 127.f);
    /* Constant-power pan collapsed to mono, preserving the centre level. */
    float pan = ((int)c->pan - 64) * (.78539816f / 64.f);
    c->gain = gain * gain * cosf(pan);
    c->balance = (int32_t)(tanf(pan) * 16384.f);
    c->pitch = exp2f(c->bend * c->range / (8192.f * 12.f));
}

static voice *acquire(player *p)
{
    voice *best = NULL;
    float quiet = 1e9f;
    for (unsigned i = 0; i < p->span; ++i) {
        voice *v = &p->voices[i];
        if (!v->layer) return v;
        float cost = (v->released ? 0.f : 2.f) + v->envelope * v->gain;
        if (cost < quiet) { best = v; quiet = cost; }
    }
    if (p->span < VOICES) return &p->voices[p->span++];
    ++p->stats.stolen;
    return best;
}

static void start(player *p, unsigned ch, unsigned key, unsigned velocity)
{
    channel *c = &p->channels[ch];
    unsigned rate_hz = p->rate;
    unsigned drum = key >= NJ_GM_DRUM_MIN && key <= NJ_GM_DRUM_MAX ? key : 37u;
    unsigned preset = ch == 9 ? 128u + drum - NJ_GM_DRUM_MIN : c->preset;
    const nj_gm_patch *patch = &nj_gm_patches[preset];
    /* A damper pedal holds released keys. Re-striking one damps its old
     * resonance without cutting overlapping notes that remain held. */
    if (c->sustain) {
        for (unsigned i = 0; i < p->span; ++i) {
            voice *v = &p->voices[i];
            if (ch != 9 && v->layer && v->ch == ch && v->key == key && !v->held)
                v->released = 1;
        }
    }
    ++p->stats.notes;
    for (unsigned j = 0; j < patch->count; ++j) {
        const nj_gm_layer *l = &patch->layers[j];
        const nj_gm_wave *w = &nj_gm_waves[l->wave];
        if (l->choke) {
            for (unsigned i = 0; i < p->span; ++i) {
                voice *v = &p->voices[i];
                if (v->layer && v->ch == ch && v->layer->choke == l->choke) {
                    v->released = 1;
                    v->release = 12;
                }
            }
        }
        voice *v = acquire(p);
        *v = (voice){ .layer = l, .ch = ch, .key = key, .id = p->stats.notes, .held = 1 };
        int cents = l->fixed_pitch ? 0 : (int)key * 100 - w->root_cents + l->tuning;
        float ratio = exp2f(cents / 1200.f);
        unsigned shift = 0;
        while (!l->fixed_pitch && shift + 1 < NJ_GM_LEVELS && ratio * c->pitch > (float)(2u << shift))
            ++shift;
        v->pcm = nj_gm_pcm + w->offset[shift];
        v->step = (uint32_t)(ratio * (65536u >> shift) * (22050.f / rate_hz) + .5f);
        v->end = (uint32_t)(l->loop ? w->end : w->frames) << (16u - shift);
        v->loop = l->loop ? (uint32_t)w->end << (16u - shift) : 0;
        /* Separate bowed players must not all start at the same phase:
         * octave chords can otherwise cancel partials. Use a reproducible
         * phase sequence, so seeking and restarting remain sample-exact. */
        if (preset >= 40 && preset <= 44)
            v->phase = ((v->id - 1u) * 2654435761u) % v->end;
        float touch = velocity / 127.f;
        v->gain = touch * touch * (l->gain / 16384.f) * .56f;
        v->attack = 1000.f / (rate_hz * l->attack_ms);
        v->decay = l->decay_ms * (rate_hz / 1000.f);
        v->release = l->release_ms * (rate_hz / 6500.f);
        if (v->release < 32) v->release = 32;
        if (v->release > rate_hz / 9.f) v->release = rate_hz / 9.f;
        float cutoff = l->cutoff_hz;
        if (!l->fixed_pitch) {
            /* A gentle strike excites fewer upper partials. Leave the
             * strongest quarter of the velocity range fully open. */
            float colour = 2.25f * touch * touch * touch;
            if (colour < 1.f) cutoff *= colour;
            float fundamental = 440.f * exp2f(((int)key - 69) / 12.f);
            if (cutoff < fundamental * .45f) cutoff = fundamental * .45f;
            /* Compensate attenuation at the fundamental. Otherwise a soft
             * upper octave can disappear under the lower chord tones. */
            if (colour < 1.f) {
                float q = fundamental / cutoff;
                v->gain *= sqrtf(1.f + q*q);
            }
        }
        v->filter = (int32_t)(32767.f * (1.f - expf(-6.2831853f * cutoff / rate_hz)));
    }
}

static void stop_note(player *p, unsigned ch, unsigned key)
{
    if (ch == 9) return; /* One-shot drums end naturally or in a choke group. */
    /* Repeated keys can overlap. Release all layers of the oldest held
     * note, leaving a subsequent reattack and its envelope intact. */
    uint32_t id = UINT32_MAX;
    for (unsigned i = 0; i < p->span; ++i) {
        voice *v = &p->voices[i];
        if (v->layer && v->held && v->ch == ch && v->key == key && v->id < id) id = v->id;
    }
    if (id == UINT32_MAX) return;
    for (unsigned i = 0; i < p->span; ++i) {
        voice *v = &p->voices[i];
        if (v->layer && v->id == id) {
            v->held = 0;
            if (!p->channels[ch].sustain) v->released = 1;
        }
    }
}

static void control(player *p, unsigned ch, unsigned cc, unsigned value)
{
    channel *c = &p->channels[ch];
    ++p->stats.controllers;
    switch (cc) {
    case 1: c->modulation = value; return;
    case 7: c->volume = value; break;
    case 10: c->pan = value; break;
    case 11: c->expression = value; break;
    case 91: c->reverb = value; return;
    case 93: c->chorus = value; return;
    case 100: c->rpn_lsb = value; return;
    case 101: c->rpn_msb = value; return;
    case 6:
        if (c->rpn_msb || c->rpn_lsb) return;
        c->range = value > 24 ? 24 : value;
        break;
    case 64: case 120: case 121: case 123:
        if (cc == 64) c->sustain = value >= 64;
        if (cc == 121) {
            c->sustain = c->modulation = c->bend = 0;
            c->reverb = c->chorus = 0;
            c->pan = 64;
            c->volume = 100;
            c->expression = c->rpn_lsb = c->rpn_msb = 127;
        }
        for (unsigned i = 0; i < p->span; ++i) {
            voice *v = &p->voices[i];
            if (!v->layer || v->ch != ch) continue;
            if (cc == 120) v->layer = NULL;
            if (cc == 123) v->held = 0;
            if (!v->held && !c->sustain) v->released = 1;
        }
        break;
    default: return;
    }
    update_channel(c);
}

static void mix_voice(voice *v, const channel *c, int32_t *mix, unsigned frames, unsigned rate_hz)
{
    const nj_gm_layer *l = v->layer;
    uint32_t phase = v->phase;
    int32_t previous = v->previous, gain = v->last_gain;
    const int16_t *pcm = v->pcm;
    for (unsigned pos = 0; pos < frames;) {
        unsigned n = frames - pos > CONTROL ? CONTROL : frames - pos;
        if (v->released) {
            v->envelope *= v->release / (v->release + n);
            if (v->envelope < .0015f) { v->layer = NULL; return; }
        } else if (v->age * v->attack < 1.f) {
            v->envelope += v->attack * n;
            if (v->envelope > 1.f) v->envelope = 1.f;
        } else {
            float sustain = l->sustain / 16384.f;
            v->envelope += (sustain - v->envelope) * n / (v->decay + n);
            if (!l->sustain && v->envelope < .0015f) { v->layer = NULL; return; }
        }
        int32_t target = (int32_t)(v->envelope * v->gain * c->gain * (1 << 22));
        int32_t slope = (target - gain) / (int)n;
        float rate = v->step * c->pitch;
        unsigned vibrato = c->modulation / 2;
        if (l->vibrato && v->age > rate_hz / 4) {
            unsigned fade = v->age - rate_hz / 4;
            vibrato += fade >= rate_hz / 4 ? l->vibrato : l->vibrato * fade / (rate_hz / 4);
        }
        if (vibrato) {
            /* 5.4 cycles/sec in a wrapping Q32 turn. The high byte
             * addresses the sine table. Modulation wheel acts immediately. */
            unsigned index = (v->age * (rate_hz == 44100 ? 525914u : 1051829u)) >> 24;
            rate *= 1.f + nj_gm_sine[index] * (float)vibrato * (0.00057762f / 32768.f);
        }
        uint32_t step = (uint32_t)(rate + .5f);
        /* One-shot percussion normally runs at the board sample rate.
         * It already has a baked-in envelope and needs no interpolation. */
        if (!v->loop && step == 65536u && !(phase & 65535u)) {
            unsigned count = (v->end - phase) >> 16;
            if (count > n) count = n;
            const int16_t *src = pcm + (phase >> 16);
            for (unsigned k = 0; k < count; ++k) {
                previous += ((src[k] - previous) * v->filter) >> 15;
                gain += slope;
                mix[pos + k] += (previous * (gain >> 8)) >> 14;
            }
            phase += count << 16;
            if (phase >= v->end) { v->layer = NULL; return; }
        } else {
            /* Looped tables are powers of two at every octave. Limit an
             * unlooped drum once per block, keeping the sample loop free
             * of bounds and wrap branches even on fast pitch sweeps. */
            unsigned count = n;
            uint32_t mask = v->loop - 1u;
            if (!v->loop && step && (v->end - phase) <= n * step)
                count = 1u + (v->end - phase - 1u) / step;
            for (unsigned k = 0; k < count; ++k) {
                unsigned index = phase >> 16;
                int32_t y = pcm[index];
                y += ((pcm[index + 1] - y) * (int32_t)((phase >> 2) & 16383u)) >> 14;
                previous += ((y - previous) * v->filter) >> 15;
                gain += slope;
                mix[pos + k] += (previous * (gain >> 8)) >> 14;
                phase = (phase + step) & mask;
            }
            if (phase >= v->end) { v->layer = NULL; return; }
        }
        gain = target;
        v->age += n;
        pos += n;
    }
    v->phase = phase;
    v->previous = previous;
    v->last_gain = gain;
}

void nj_gm_mix(player *p, int32_t *left, nj_gm_sends *sends, unsigned n)
{
    unsigned active = 0;
    memset(left, 0, n * sizeof(*left));
    if (sends) memset(sends, 0, n * sizeof(*sends));
    for (unsigned i = 0; i < p->span; ++i) {
        voice *v = &p->voices[i];
        if (!v->layer) continue;
        ++active;
        const channel *c = &p->channels[v->ch];
        if (!sends) {
            mix_voice(v, c, left, n, p->rate);
        } else {
            int32_t mono[256];
            memset(mono, 0, n * sizeof(*mono));
            mix_voice(v, c, mono, n, p->rate);
            for (unsigned k = 0; k < n; ++k) {
                int32_t y = mono[k];
                int32_t pan = y * c->balance >> 14;
                left[k] += y - pan;
                sends[k].right += y + pan;
                sends[k].reverb += y * c->reverb / 127;
                sends[k].chorus += y * c->chorus / 127;
            }
        }
    }
    while (p->span && !p->voices[p->span - 1].layer) --p->span;
    if (active > p->stats.peak) p->stats.peak = active;
}

int16_t nj_gm_limit(player *p, int32_t v)
{
    uint32_t a = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    if (a > p->stats.peak_mix) p->stats.peak_mix = a;
    if (a > 23000u) {
        ++p->stats.limited;
        a = 32000u - 81000000u / (a - 14000u);
    }
    return (int16_t)(v < 0 ? -(int)a : (int)a);
}

void nj_gm_event(player *p, unsigned status, unsigned a, unsigned b)
{
    unsigned ch = status & 15;
    channel *c = &p->channels[ch];
    a &= 127;
    b &= 127;
    switch (status & 0xf0) {
    case 0x80: stop_note(p, ch, a); break;
    case 0x90:
        if (b) start(p, ch, a, b);
        else stop_note(p, ch, a);
        break;
    case 0xb0: control(p, ch, a, b); break;
    case 0xc0: c->preset = a; break;
    case 0xe0:
        c->bend = (int)a + 128 * (int)b - 8192;
        update_channel(c);
        break;
    }
}

void nj_gm_init(player *p, unsigned rate)
{
    memset(p, 0, sizeof(*p));
    p->rate = rate;
    for (unsigned i = 0; i < 16; ++i) {
        channel *c = &p->channels[i];
        *c = (channel){ .volume = 100, .expression = 127, .pan = 64,
                        .range = 2, .rpn_msb = 127, .rpn_lsb = 127 };
        update_channel(c);
    }
}

#else
/* Some ports compile every midp source, without a generated bank. */
typedef int nj_gm_disabled_;
#endif
