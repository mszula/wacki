/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/fake_audio.c — SDL audio functions and the audio HAL for the tests.
 * See fake_audio.h.
 */

#include "test.h"
#include "wacki.h"
#include "wacki/platform/audio.h"
#include "wacki/platform/system.h"
#include "fake_audio.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* ---- SDL: memory --------------------------------------------------- */

void *SDL_malloc(size_t n)                             { return malloc(n); }
void  SDL_free(void *p)                                { free(p); }
void *SDL_memcpy(void *d, const void *s, size_t n)     { return memcpy(d, s, n); }
void *SDL_memset(void *d, int c, size_t n)             { return memset(d, c, n); }

/* ---- SDL: WAV reading ---------------------------------------------- */

struct SDL_RWops { const uint8_t *mem; int size; };

SDL_RWops *SDL_RWFromConstMem(const void *mem, int size)
{
    SDL_RWops *rw = malloc(sizeof *rw);
    rw->mem  = mem;
    rw->size = size;
    return rw;
}

static uint32_t rd32(const uint8_t *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24);
}

SDL_AudioSpec *SDL_LoadWAV_RW(SDL_RWops *src, int freesrc, SDL_AudioSpec *spec,
                              Uint8 **audio_buf, Uint32 *audio_len)
{
    const uint8_t *m = src->mem;
    int            n = src->size, ok = 0;
    for (int p = 12; p + 8 <= n; ) {
        uint32_t sz = rd32(m + p + 4);
        if (!memcmp(m + p, "fmt ", 4)) {
            spec->channels = m[p + 10];
            spec->freq     = (int)rd32(m + p + 12);
            spec->format   = m[p + 22] == 8 ? AUDIO_U8 : AUDIO_S16SYS;
        } else if (!memcmp(m + p, "data", 4)) {
            *audio_buf = malloc(sz ? sz : 1);
            memcpy(*audio_buf, m + p + 8, sz);
            *audio_len = sz;
            ok = 1;
        }
        if (sz > (uint32_t)(n - p - 8)) break;
        p += 8 + (int)sz + (int)(sz & 1);
    }
    if (freesrc) free(src);
    return ok ? spec : NULL;
}

void SDL_FreeWAV(Uint8 *audio_buf)                     { free(audio_buf); }

/* ---- SDL: conversion to S16 stereo --------------------------------- */

int SDL_BuildAudioCVT(SDL_AudioCVT *cvt,
                      SDL_AudioFormat src_format, Uint8 src_channels, int src_rate,
                      SDL_AudioFormat dst_format, Uint8 dst_channels, int dst_rate)
{
    memset(cvt, 0, sizeof *cvt);
    cvt->src_format   = src_format;   cvt->dst_format   = dst_format;
    cvt->src_channels = src_channels; cvt->dst_channels = dst_channels;
    cvt->src_rate     = src_rate;     cvt->dst_rate     = dst_rate;
    cvt->len_mult     = 4 * (dst_rate / src_rate + 1);
    return 1;
}

int SDL_ConvertAudio(SDL_AudioCVT *cvt)
{
    if (cvt->src_format != AUDIO_S16SYS || cvt->src_channels != 1 ||
        cvt->dst_channels != 2) return -1;
    int      n_in  = cvt->len / 2;
    int      n_out = (int)((int64_t)n_in * cvt->dst_rate / cvt->src_rate);
    int16_t *in    = malloc((size_t)cvt->len + 1);
    int16_t *out   = (int16_t *)cvt->buf;
    memcpy(in, cvt->buf, (size_t)cvt->len);
    for (int i = 0; i < n_out; ++i)
        out[i * 2] = out[i * 2 + 1] =
            in[(int64_t)i * cvt->src_rate / cvt->dst_rate];
    free(in);
    cvt->len_cvt = n_out * 4;
    return 0;
}

/* ---- audio HAL ------------------------------------------------------ */

static int                s_enabled, s_open;
static plat_audio_pull_fn s_pull;

void fake_audio_enable(int on)
{
    s_enabled = on;
    if (!on) s_open = 0;
}

int plat_audio_open(int freq, int channels, plat_audio_pull_fn pull)
{
    (void)freq;
    if (!s_enabled) return 0;
    s_open = 1;
    s_pull = pull;
    return channels;
}

void plat_audio_close(void)                            { s_open = 0; }
int  plat_audio_is_open(void)                          { return s_open; }
void plat_audio_lock(void)                             { }
void plat_audio_unlock(void)                           { }
void plat_dcache_flush(void *p, unsigned int n)        { (void)p; (void)n; }

void fake_audio_pull(int16_t *out, int frames)
{
    int16_t chunk[256 * 2];
    while (frames > 0) {
        int n = frames < 256 ? frames : 256;
        s_pull(chunk, n * 4);
        if (out) { memcpy(out, chunk, (size_t)n * 4); out += n * 2; }
        frames -= n;
    }
}

/* ---- WAV files on disk ---------------------------------------------- */

extern char g_data_root[260];

#define FAKE_WAV_MAX 32
static char s_dir[200];
static char s_files[FAKE_WAV_MAX][256];
static int  s_file_count;

void fake_wav_dir_enter(void)
{
    snprintf(s_dir, sizeof s_dir, "/tmp/wacki-test-wav-%d", (int)getpid());
    test_mkdir(s_dir);
    snprintf(g_data_root, sizeof g_data_root, "%s", s_dir);
    s_file_count = 0;
}

void fake_wav_dir_leave(void)
{
    for (int i = 0; i < s_file_count; ++i) remove(s_files[i]);
    rmdir(s_dir);
    g_data_root[0] = 0;
    s_file_count = 0;
}

static void put32(FILE *f, uint32_t v)
{
    for (int i = 0; i < 4; ++i) fputc((int)(v >> (8 * i)) & 0xFF, f);
}

static void put16(FILE *f, uint32_t v)
{
    fputc((int)v & 0xFF, f);
    fputc((int)(v >> 8) & 0xFF, f);
}

#define SMPL_HEADER_BYTES   36
#define SMPL_ONE_LOOP_BYTES 60

void fake_wav_write(const struct FakeWav *w)
{
    if (s_file_count >= FAKE_WAV_MAX) return;
    char *path = s_files[s_file_count];
    snprintf(path, sizeof s_files[0], "%s/%s", s_dir, w->name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    ++s_file_count;

    fwrite("RIFF", 1, 4, f); put32(f, 0); fwrite("WAVEfmt ", 1, 8, f);
    put32(f, 16); put16(f, 1); put16(f, 1);
    put32(f, (uint32_t)w->rate); put32(f, (uint32_t)w->rate * 2);
    put16(f, 2); put16(f, 16);
    fwrite("data", 1, 4, f); put32(f, (uint32_t)w->frames * 2);
    for (int i = 0; i < w->frames; ++i) put16(f, (uint16_t)(w->base + (w->flat ? 0 : i)));

    if (w->has_smpl) {
        uint8_t  body[SMPL_ONE_LOOP_BYTES] = {0};
        uint32_t loop[2] = { w->loop_start, w->loop_end };
        body[28] = 1;                          /* number of loops */
        for (int i = 0; i < 8; ++i)
            body[SMPL_HEADER_BYTES + 8 + i] = (uint8_t)(loop[i / 4] >> (8 * (i % 4)));
        int n = w->smpl_bytes ? w->smpl_bytes : SMPL_ONE_LOOP_BYTES;
        fwrite("smpl", 1, 4, f);
        put32(f, w->smpl_claimed ? w->smpl_claimed : (uint32_t)n);
        fwrite(body, 1, (size_t)n, f);
    }
    fclose(f);
}
