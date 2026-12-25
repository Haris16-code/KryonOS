/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 lucinhu and nano_j2me contributors */
#pragma once
#include <stdint.h>
#include <stddef.h>

/* Generated wave tables live in mapped flash. All offsets are in samples.
 * Each level is one octave coarser than the preceding one. */
enum { NJ_GM_LEVELS = 6, NJ_GM_DRUM_MIN = 27, NJ_GM_DRUM_MAX = 87,
       NJ_GM_PATCHES = 128 + NJ_GM_DRUM_MAX - NJ_GM_DRUM_MIN + 1 };
typedef struct {
    uint32_t offset[NJ_GM_LEVELS];
    uint16_t frames, end;
    int16_t root_cents;
} nj_gm_wave;

typedef struct {
    uint8_t wave, loop, fixed_pitch, choke;
    uint16_t attack_ms, decay_ms, release_ms, sustain;
    uint16_t gain, cutoff_hz;
    int16_t tuning;
    uint8_t vibrato;
} nj_gm_layer;

typedef struct {
    uint8_t count;
    nj_gm_layer layers[3];
} nj_gm_patch;

extern const int16_t nj_gm_pcm[];
extern const nj_gm_wave nj_gm_waves[];
extern const nj_gm_patch nj_gm_patches[NJ_GM_PATCHES];

typedef struct {
    uint32_t notes, stolen, peak, peak_mix, limited, controllers;
} nj_gm_stats;

typedef struct {
    uint8_t preset, volume, expression, pan, modulation, sustain;
    uint8_t rpn_msb, rpn_lsb, range;
    int bend;
    float gain, pitch;
    uint8_t reverb, chorus;
    int32_t balance;
} nj_gm_channel;

typedef struct {
    const nj_gm_layer *layer;
    const int16_t *pcm;
    uint32_t phase, step, end, loop, age, id;
    float gain, envelope, attack, decay, release;
    int32_t previous, filter, last_gain;
    uint8_t ch, key, held, released;
} nj_gm_voice;

typedef struct {
    nj_gm_channel channels[16];
    nj_gm_voice voices[128];
    unsigned span, rate;
    nj_gm_stats stats;
} nj_gm_synth;

typedef struct {
    int32_t right, reverb, chorus;
} nj_gm_sends;

/* Private synthesis API. Rate is either 22050 or 44100. The caller supplies
 * the storage, so reset, MIDI events and rendering never allocate memory. */
void nj_gm_init(nj_gm_synth *s, unsigned rate);
void nj_gm_event(nj_gm_synth *s, unsigned status, unsigned a, unsigned b);
/* Render 1..256 frames. Request stereo and effect buses with a non-null sends. */
void nj_gm_mix(nj_gm_synth *s, int32_t *left, nj_gm_sends *sends, unsigned frames);
int16_t nj_gm_limit(nj_gm_synth *s, int32_t sample);
