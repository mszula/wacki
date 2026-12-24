/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * audio.c — channel mixer + music/sfx/dialog dispatch.
 *
 * The mixer is platform-agnostic: it mixes N channels into one interleaved
 * S16 stream through a single pull callback (mixer_pull) and knows nothing
 * about the output device. Opening / closing / locking that device lives
 * behind the audio HAL (wacki/platform/audio.h) — SDL_OpenAudioDevice on
 * desktop/handheld, audsrv on PS2.
 *
 * The cutscene playback shim (PlaySceneCutsceneAvi + InitializeDirect
 * Sound) lives in src/audio/cutscene.c — it's the AVI/FLIC entry point
 * and has no direct dependency on the mixer below.
 *
 * What stays here:
 *   - The channel mixer core (mixer_pull) + per-channel WAV loader
 *   - Music API   (PlayMenuMusic / StopMenuMusic / TickMenuMusic)
 *   - SFX dispatch (Wacky.scr [sampl] parser + TriggerFrameSfx +
 *                   PlaySfx / PlaySfxLoopAndGetChannel / ...)
 *   - Dialog line (PlayDialogLine)
 *   - The per-flag gates (g_audio_music_enabled, _sfx_enabled, etc.)
 *
 * Standalone WAV files are read through the cygio shim (stdio / fileXio) on
 * every platform, so the loader carries no platform #ifdef. */

#include "wacki.h"
#include "wacki/log.h"
#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- *
 * Audio mixer (T6).
 *
 * One SDL audio device with a callback that mixes N channels into stereo
 * S16 22050 Hz output. Each channel owns a pre-converted PCM buffer
 * (SDL_BuildAudioCVT + SDL_ConvertAudio at load time) and a play
 * position. Channels can loop (music) or one-shot (SFX, dialog).
 *
 * Replaces the earlier hack of opening a separate SDL_AudioDevice per
 * SFX slot (4 devices) + a music device (5 total) — wasteful, prone
 * to format mismatch surprises. Mixer fixes both: single device,
 * uniform output spec, all streams normalized at load time.
 *
 * Public API preserved (PlaySfx, PlayMenuMusic, StopMenuMusic,
 * TickMenuMusic, TickSfx all keep their signatures + semantics).
 * New: PlayDialogLine — dedicated channel for per-line dialog audio.
 * ------------------------------------------------------------------------- */
/* MIX_CHANNEL_COUNT, MIX_CHAN_*, MixChannel and s_mix[] are declared in
 * audio/mixer_internal.h so src/audio/sfx.c can read the channel array for
 * its replay-guard check. */
#include "audio/mixer_internal.h"
#include "audio/music_stream.h"
#include "wacki/platform/audio.h"

/* MIX_OUT_* output-spec macros live in mixer_internal.h (shared with the
 * music-stream TU). */
#define MIX_GAIN_IDENTITY     128        /* per-channel gain: 128 = unity */

struct MixChannel s_mix[MIX_CHANNEL_COUNT];

/* Some embedded SDL2 backends (notably mmiyoo on Miyoo Mini Plus)
 * only support mono output. We always mix internally in stereo for
 * positional pan; if the backend ended up mono after the OpenAudio
 * call, the callback downmixes L+R into a single channel at the
 * very end. s_dev_chans tracks what we actually got. */
#define MIX_MAX_FRAMES_PER_CB   4096
static int      s_dev_chans = MIX_OUT_CHANS;
static int16_t  s_mix_tmp[MIX_MAX_FRAMES_PER_CB * MIX_OUT_CHANS];

/* The mixer's pull callback (registered with the audio HAL) — invoked on the
 * platform's audio thread (SDL's callback thread, or the PS2 audsrv feeder).
 * Mix all active channels into a stereo intermediate, then write to the
 * device buffer either as stereo (memcpy) or mono (L+R downmix) depending on
 * what the backend gave us. */
static void mixer_pull(void *stream, int len)
{
    /* len is in bytes. Convert to per-device-frame count given the
     * actual channel count we negotiated. */
    int dev_chans = s_dev_chans > 0 ? s_dev_chans : MIX_OUT_CHANS;
    int n_samples = len / 2;          /* S16 = 2 bytes per sample slot */
    int n_frames  = n_samples / dev_chans;
    if (n_frames > MIX_MAX_FRAMES_PER_CB) n_frames = MIX_MAX_FRAMES_PER_CB;

    /* Mix everything as stereo into the scratch buffer; positional pan
     * applies cleanly regardless of what the device wants. */
    int16_t *mix = s_mix_tmp;
    SDL_memset(mix, 0, (size_t)(n_frames * MIX_OUT_CHANS * 2));

    for (int c = 0; c < MIX_CHANNEL_COUNT; ++c) {
        struct MixChannel *ch = &s_mix[c];
        if (!ch->active || !ch->buf || ch->len == 0) continue;
        int16_t *src           = (int16_t *)ch->buf;
        Uint32   src_frame     = ch->pos / MIX_OUT_SAMPLE_BYTES;
        Uint32   src_frame_end = (ch->loop ? ch->loop_end : ch->len)
                                 / MIX_OUT_SAMPLE_BYTES;
        Uint32   loop_frame    = ch->loop_start / MIX_OUT_SAMPLE_BYTES;
        /* T36: per-channel gain. MIX_GAIN_IDENTITY = no attenuation;
         * anything else multiplies each sample. Cast to int so the
         * intermediate (src * gain) doesn't overflow at gain=255. */
        int      gain_l        = ch->gain_l;
        int      gain_r        = ch->gain_r;
        for (int f = 0; f < n_frames; ++f) {
            if (src_frame >= src_frame_end) {
                if (ch->loop) {
                    src_frame   = loop_frame;
                    ch->wrapped = 1;
                } else {
                    ch->active = 0;
                    break;
                }
            }
            int16_t sl = src[src_frame * 2 + 0];
            int16_t sr = src[src_frame * 2 + 1];
            ++src_frame;
            int ml = (int)mix[f * 2 + 0] + (sl * gain_l) / MIX_GAIN_IDENTITY;
            int mr = (int)mix[f * 2 + 1] + (sr * gain_r) / MIX_GAIN_IDENTITY;
            if (ml >  32767) ml =  32767;
            if (ml < -32768) ml = -32768;
            if (mr >  32767) mr =  32767;
            if (mr < -32768) mr = -32768;
            mix[f * 2 + 0] = (int16_t)ml;
            mix[f * 2 + 1] = (int16_t)mr;
        }
        ch->pos = src_frame * MIX_OUT_SAMPLE_BYTES;
    }

    /* Write to the device buffer in whatever channel layout we got. */
    int16_t *out = (int16_t *)stream;
    if (dev_chans == 1) {
        /* Downmix L+R → 1 channel. Average rather than sum so a
         * full-scale stereo pair doesn't clip on output. */
        for (int f = 0; f < n_frames; ++f) {
            int l = mix[f * 2 + 0];
            int r = mix[f * 2 + 1];
            out[f] = (int16_t)((l + r) / 2);
        }
    } else {
        /* Native stereo (or higher — first 2 channels carry the mix,
         * any extras stay silent from the memset above). */
        if (dev_chans == 2) {
            SDL_memcpy(out, mix, (size_t)(n_frames * 4));
        } else {
            for (int f = 0; f < n_frames; ++f) {
                out[f * dev_chans + 0] = mix[f * 2 + 0];
                out[f * dev_chans + 1] = mix[f * 2 + 1];
                for (int x = 2; x < dev_chans; ++x)
                    out[f * dev_chans + x] = 0;
            }
        }
    }
}

/* Ensure the audio output is up and pulling from the mixer. Idempotent. The
 * device specifics (SDL vs audsrv) live behind the audio HAL; the mixer just
 * registers mixer_pull and records the channel count it got (the backend may
 * hand back mono, which mixer_pull downmixes to). */
int mixer_ensure_open(void)
{
    /* Always call plat_audio_open — it's idempotent, and on PS2 the audsrv
     * feeder thread is brought up eagerly (so the output is already "open"),
     * yet this is what registers mixer_pull with it. Short-circuiting on
     * plat_audio_is_open() would leave the PS2 feeder with no pull → silence. */
    int chans = plat_audio_open(MIX_OUT_FREQ, MIX_OUT_CHANS, mixer_pull);
    if (chans <= 0) return 0;
    s_dev_chans = chans;
    return 1;
}

/* Release the mixer's hold on the audio output so a single-slot backend can
 * hand the hardware to an AVI playback. Marks all channels inactive + frees
 * their buffers (so lingering refs don't think playback continues), then asks
 * the audio HAL to release the device (plat_audio_close). The next
 * mixer_ensure_open re-opens lazily on the first play after the AVI returns.
 *
 * Needed on mmiyoo specifically: the backend wraps a single hardware audio-out
 * slot and refuses a second SDL_OpenAudioDevice with "Audio device already
 * open". Without this, replaying the intro or Credits cutscene from the menu
 * silently dropped audio because the mixer was holding the slot. (On PS2
 * plat_audio_close is a no-op — audsrv is shared with the cutscene audio.) */
void mixer_release(void)
{
    if (!plat_audio_is_open()) return;
    /* Silence + free every channel under the pull lock first (so the callback
     * never reads a half-freed buffer), then let the platform release its
     * hold on the device. */
    MIX_DEV_LOCK();
    for (int i = 0; i < MIX_CHANNEL_COUNT; ++i) {
        s_mix[i].active = 0;
        if (s_mix[i].buf) { SDL_free(s_mix[i].buf); s_mix[i].buf = NULL; }
        s_mix[i].len = 0;
        s_mix[i].pos = 0;
    }
    MIX_DEV_UNLOCK();
    plat_audio_close();
}

/* Load a WAV (from filesystem or DTA) and convert to output spec.
 * Returns 1 on success with out_buf/out_len owned by caller (must SDL_free
 * after audio callback no longer references it). */
int mixer_load_wav(const char *name, Uint8 **out_buf, Uint32 *out_len);

void mixer_assign(int idx, Uint8 *buf, Uint32 len, int loop,
                         const char *name)
{
    struct MixLoop whole = { 0, len };
    mixer_assign_region(idx, buf, len, loop ? &whole : NULL, 0, name);
}

/* Lock device, assign to channel `idx`, unlock, unpause. Frees previous
 * buf if any. */
void mixer_assign_region(int idx, Uint8 *buf, Uint32 len,
                         const struct MixLoop *loop, Uint32 pos,
                         const char *name)
{
    static uint32_t s_last_serial;

    if (idx < 0 || idx >= MIX_CHANNEL_COUNT) return;
    if (++s_last_serial == 0) ++s_last_serial;     /* 0 = "no sound" */
    MIX_DEV_LOCK();
    if (s_mix[idx].buf) SDL_free(s_mix[idx].buf);
    s_mix[idx].buf    = buf;
    s_mix[idx].len    = len;
    s_mix[idx].pos    = pos < len ? pos : 0;
    /* At least one whole frame, or the callback would never advance. */
    s_mix[idx].loop   = loop && loop->end <= len &&
                        loop->start + MIX_OUT_SAMPLE_BYTES <= loop->end;
    s_mix[idx].loop_start = s_mix[idx].loop ? loop->start : 0;
    s_mix[idx].loop_end   = s_mix[idx].loop ? loop->end   : 0;
    s_mix[idx].wrapped    = 0;
    s_mix[idx].active = (buf && len > 0) ? 1 : 0;
    /* Default to identity gain (no pan). Callers can override after
     * the channel is loaded. */
    s_mix[idx].gain_l = MIX_GAIN_IDENTITY;
    s_mix[idx].gain_r = MIX_GAIN_IDENTITY;
    extern uint32_t g_tick_counter;
    s_mix[idx].start_tick = g_tick_counter;
    s_mix[idx].serial     = s_last_serial;
    if (name) {
        size_t n = strlen(name);
        if (n >= sizeof s_mix[idx].name) n = sizeof s_mix[idx].name - 1;
        memcpy(s_mix[idx].name, name, n);
        s_mix[idx].name[n] = 0;
    } else {
        s_mix[idx].name[0] = 0;
    }
    MIX_DEV_UNLOCK();
}

void mixer_stop_channel(int idx)
{
    if (idx < 0 || idx >= MIX_CHANNEL_COUNT) return;
    MIX_DEV_LOCK();
    s_mix[idx].active = 0;
    if (s_mix[idx].buf) {
        SDL_free(s_mix[idx].buf);
        s_mix[idx].buf = NULL;
    }
    s_mix[idx].len = 0;
    s_mix[idx].pos = 0;
    s_mix[idx].name[0] = 0;
    MIX_DEV_UNLOCK();
}

/* ------------------------------------------------------------------------- *
 * Menu / background WAV music — backed by mixer channel MIX_CHAN_MUSIC.
 * ------------------------------------------------------------------------- */

/* A standalone WAV file's bytes always come through the cygio shim — stdio on
 * desktop/handheld, fileXio on PS2 (where libc fopen reaches no device) — read
 * whole into RAM and parsed from memory. Routing every platform through the
 * one shim is what lets this stay #ifdef-free; SDL_LoadWAV would internally do
 * the same RWFromFile + LoadWAV_RW on desktop anyway.
 *
 * The cap rejects a stray giant file before a doomed malloc: the ~25 MB menu
 * BGM streams via music_stream (it never reaches here), and every one-shot
 * SFX / dialog clip is well under 4 MiB (≈45 s at 22050/16/stereo), so 4 MiB
 * is safe on the PS2's 32 MB RAM yet never clips a real asset. */
#define STANDALONE_WAV_MAX_BYTES  (4 * 1024 * 1024)

/* Loop points of a WAV file in its own sample frames, `end` exclusive;
 * both 0 when the file does not loop. */
struct WavLoop {
    uint32_t start;
    uint32_t end;
};

#define RIFF_HEADER_BYTES    12      /* "RIFF" size "WAVE" */
#define RIFF_CHUNK_HDR_BYTES 8       /* id size */
#define SMPL_LOOP_START_OFF  0x2C    /* first loop entry inside `smpl` */
#define SMPL_LOOP_END_OFF    0x30
#define SMPL_MIN_BYTES       0x34    /* up to and including that entry's end */

static uint32_t wav_u32(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

/* Read the first loop of the `smpl` chunk of the RIFF file in `raw`. That
 * chunk alone decides whether the original loops a sound. Like it, ignore
 * the chunk's loop count, accept swapped points, and take start == end as
 * "no loop". A chunk that is too short for a loop entry, or cut off by the
 * end of the file, counts as absent. */
static void wav_read_loop(const uint8_t *raw, uint32_t size,
                          struct WavLoop *out)
{
    uint64_t p = RIFF_HEADER_BYTES;

    out->start = out->end = 0;
    while (p + RIFF_CHUNK_HDR_BYTES <= size) {
        const uint8_t *body = raw + p + RIFF_CHUNK_HDR_BYTES;
        uint32_t       sz   = wav_u32(raw + p + 4);
        if (memcmp(raw + p, "smpl", 4) == 0) {
            if (sz < SMPL_MIN_BYTES ||
                p + RIFF_CHUNK_HDR_BYTES + SMPL_MIN_BYTES > size) return;
            uint32_t a = wav_u32(body + SMPL_LOOP_START_OFF);
            uint32_t b = wav_u32(body + SMPL_LOOP_END_OFF);
            if (a == b) return;
            out->start = a < b ? a : b;
            out->end   = a < b ? b : a;
            /* The file names the last sample played, we want one past it. */
            if (out->end != UINT32_MAX) ++out->end;
            return;
        }
        p += RIFF_CHUNK_HDR_BYTES + (uint64_t)sz + (sz & 1);
    }
}

/* Convert loop points from `native_frames` source frames to the converted
 * buffer of `out_len` bytes. Points past the end of the data are clamped;
 * nothing left between them means no loop. */
static void wav_scale_loop(const struct WavLoop *in, uint32_t native_frames,
                           int native_freq, Uint32 out_len,
                           struct MixLoop *out)
{
    uint32_t out_frames = out_len / MIX_OUT_SAMPLE_BYTES;

    out->start = out->end = 0;
    if (in->end == 0 || in->start >= native_frames || native_freq <= 0) return;

    uint64_t start = (uint64_t)in->start * MIX_OUT_FREQ / (uint32_t)native_freq;
    uint64_t end   = (uint64_t)in->end   * MIX_OUT_FREQ / (uint32_t)native_freq;
    /* A loop to the end of the file must not drop the resampler's last
     * frames, which would click on every pass. */
    if (in->end >= native_frames || end > out_frames) end = out_frames;
    if (start >= end) return;
    out->start = (Uint32)(start * MIX_OUT_SAMPLE_BYTES);
    out->end   = (Uint32)(end   * MIX_OUT_SAMPLE_BYTES);
}

static int load_wav_file(const char *path, SDL_AudioSpec *spec,
                         Uint8 **buf, Uint32 *len, struct WavLoop *loop)
{
    CygFile *f = fopen_cyg(path, "rb");
    if (!f) return 0;
    fseek_cyg(f, 0, SEEK_END);
    int32_t sz = ftell_cyg(f);
    fseek_cyg(f, 0, SEEK_SET);
    if (sz <= 12 || sz > STANDALONE_WAV_MAX_BYTES) { fclose_cyg(f); return 0; }
    void *raw = SDL_malloc((size_t)sz);
    if (!raw) { fclose_cyg(f); return 0; }
    uint32_t got = fread_cyg(raw, 1, (uint32_t)sz, f);
    fclose_cyg(f);
    if (got != (uint32_t)sz) { SDL_free(raw); return 0; }
    SDL_RWops *rw = SDL_RWFromConstMem(raw, (int)sz);
    int ok = SDL_LoadWAV_RW(rw, 1, spec, buf, len) != NULL;
    if (ok) wav_read_loop(raw, (uint32_t)sz, loop);
    SDL_free(raw);
    return ok;
}

static int try_load_wav_at(const char *root, const char *name,
                           SDL_AudioSpec *out_spec, Uint8 **out_buf,
                           Uint32 *out_len, struct WavLoop *out_loop)
{
    char p[1024];
    if (root && *root) snprintf(p, sizeof p, "%s/%s", root, name);
    else               snprintf(p, sizeof p, "%s", name);
    if (load_wav_file(p, out_spec, out_buf, out_len, out_loop)) return 1;
    /* Retry with the basename upper-cased (DOS-conventional CD layout, or a
     * case-sensitive FS). Harmless extra probe on case-insensitive devices. */
    size_t l = strlen(p), i = l;
    while (i > 0 && p[i-1] != '/' && p[i-1] != '\\') --i;
    for (size_t j = i; j < l; ++j)
        if (p[j] >= 'a' && p[j] <= 'z') p[j] &= 0xDF;
    return load_wav_file(p, out_spec, out_buf, out_len, out_loop);
}

/* Try to load the WAV as an entry inside the currently mounted .dta
 * archive (wybuch.wav, items.wav, etc. live there — not on disk). */
static int try_load_wav_from_dta(const char *name, SDL_AudioSpec *out_spec,
                                 Uint8 **out_buf, Uint32 *out_len,
                                 struct WavLoop *out_loop)
{
    void    *raw = NULL;
    uint32_t sz  = 0;
    if (!LoadFileFromDta(name, &raw, &sz) || !raw || sz < 12) return 0;
    const uint8_t *p = (const uint8_t *)raw;
    if (!(p[0]=='R' && p[1]=='I' && p[2]=='F' && p[3]=='F' &&
          p[8]=='W' && p[9]=='A' && p[10]=='V' && p[11]=='E')) {
        xfree(raw);
        return 0;
    }
    SDL_RWops *rw = SDL_RWFromConstMem(raw, (int)sz);
    int ok = SDL_LoadWAV_RW(rw, 1, out_spec, out_buf, out_len) != NULL;
    if (ok) wav_read_loop(raw, sz, out_loop);
    xfree(raw);
    return ok;
}

/* mixer_load_wav — combined disk + DTA WAV load, then convert to mixer
 * output spec (S16 stereo 22050 Hz). Returns 1 + sets *out_buf (owned by
 * caller, free via SDL_free) + *out_len. */
int mixer_load_wav(const char *name, Uint8 **out_buf, Uint32 *out_len)
{
    struct MixLoop ignored;
    return mixer_load_wav_loop(name, out_buf, out_len, &ignored);
}

int mixer_load_wav_loop(const char *name, Uint8 **out_buf, Uint32 *out_len,
                        struct MixLoop *out_loop)
{
    SDL_AudioSpec native;
    Uint8 *native_buf = NULL;
    Uint32 native_len = 0;
    struct WavLoop loop = { 0, 0 };

    out_loop->start = out_loop->end = 0;

    /* Try the mounted DTA archive FIRST. Every WAV the game references
     * lives there — falling through the filesystem paths first means
     * each SFX play does 6 failed fopen() syscalls before reaching the
     * archive. On a slow SD card (Miyoo Mini Plus) that's 30+ ms of
     * dead time per play, plus a flood of "Couldn't open ..." prints
     * from SDL2's RWops layer. Filesystem fallback stays for dev
     * overrides — drop a custom WAV next to the binary or in ./data/
     * and it'll be picked up if the archive misses. */
    int ok = 0;
    if (!ok) ok = try_load_wav_from_dta(name, &native, &native_buf, &native_len, &loop);
    if (!ok) ok = try_load_wav_at(NULL,      name, &native, &native_buf, &native_len, &loop);
    if (!ok) ok = try_load_wav_at(g_data_root, name, &native, &native_buf, &native_len, &loop);
    if (!ok) ok = try_load_wav_at("./data",  name, &native, &native_buf, &native_len, &loop);
    if (!ok) {
        *out_buf = NULL; *out_len = 0;
        return 0;
    }

    uint32_t native_frame_bytes =
        (uint32_t)SDL_AUDIO_BITSIZE(native.format) / 8 * native.channels;
    uint32_t native_frames =
        native_frame_bytes ? native_len / native_frame_bytes : 0;

    /* Already in target format? Just transfer ownership. */
    if (native.freq == MIX_OUT_FREQ &&
        native.format == MIX_OUT_FORMAT &&
        native.channels == MIX_OUT_CHANS) {
        /* Take a freshly malloc'd copy so caller can SDL_free it
         * (WAV buffer must use SDL_FreeWAV; can't mix allocators). */
        Uint8 *copy = (Uint8 *)SDL_malloc(native_len);
        if (!copy) {
            SDL_FreeWAV(native_buf);
            *out_buf = NULL; *out_len = 0;
            return 0;
        }
        SDL_memcpy(copy, native_buf, native_len);
        SDL_FreeWAV(native_buf);
        *out_buf = copy;
        *out_len = native_len;
        wav_scale_loop(&loop, native_frames, native.freq, native_len, out_loop);
        return 1;
    }

    /* Build CVT and convert in-place via SDL_ConvertAudio. */
    SDL_AudioCVT cvt;
    if (SDL_BuildAudioCVT(&cvt, native.format, native.channels, native.freq,
                          MIX_OUT_FORMAT, MIX_OUT_CHANS, MIX_OUT_FREQ) < 0) {
        LOG_TRACE("mixer", "SDL_BuildAudioCVT failed for %s: %s", name, SDL_GetError());
        SDL_FreeWAV(native_buf);
        return 0;
    }
    /* CVT needs a buffer sized native_len * cvt.len_mult. Allocate
     * fresh via SDL_malloc (so SDL_free can release it), copy native
     * into it. */
    Uint32 buf_size = native_len * (cvt.len_mult ? cvt.len_mult : 1);
    Uint8 *buf = (Uint8 *)SDL_malloc(buf_size);
    if (!buf) {
        SDL_FreeWAV(native_buf);
        return 0;
    }
    SDL_memcpy(buf, native_buf, native_len);
    SDL_FreeWAV(native_buf);
    cvt.buf = buf;
    cvt.len = (int)native_len;
    if (SDL_ConvertAudio(&cvt) != 0) {
        LOG_TRACE("mixer", "SDL_ConvertAudio failed for %s: %s", name, SDL_GetError());
        SDL_free(buf);
        return 0;
    }
    *out_buf = buf;
    *out_len = (Uint32)cvt.len_cvt;
    wav_scale_loop(&loop, native_frames, native.freq, *out_len, out_loop);
    return 1;
}

/* Options-menu toggles — wired by Solund handler in game.c. Defaults to
 * enabled. When music is toggled off mid-play, we stop the channel and
 * remember the last track so the toggle-back-on path can resume it. */
/* T103 fix — flag mapping inferred from LoadSaveStateOrInitialize:
 *   speech_y_offset    → g_audio_sfx_enabled
 *   speech_text_attr   → g_audio_music_enabled
 *   speech_color_index → g_audio_sound_enabled (legacy master mute)
 *   fade_target        → g_audio_voice_enabled
 *
 * g_audio_sound_enabled is a hold-over master mute (the field was once
 * mis-mapped to "sfx" via fade_progress, which actually drives
 * dialogues_on). Kept so existing call sites continue to compile. */
int      g_audio_music_enabled = 1;       /* speech_text_attr mirror */
int      g_audio_sfx_enabled   = 1;       /* speech_y_offset mirror — sfx */
int      g_audio_voice_enabled = 1;       /* fade_target mirror — dialog audio */
int      g_audio_sound_enabled = 1;       /* speech_color_index mirror (legacy global) */
static char  s_last_music_name[64] = "";
static int   s_last_music_loop    = 0;

/* Current room's layered BG tracks (mirror of g_scene_bg_tracks, capped at
 * the layer-channel count), remembered so a music/sound re-enable can resume
 * them. Mutually exclusive with the menu track above: whichever started last
 * is what a re-enable resumes (the other's name is cleared on switch). */
static char  s_room_tracks[MIX_CHAN_ROOMMUS_COUNT][KOMNATA_BG_MUSIC_NAME_MAX];
static int   s_room_track_count = 0;

void StopMenuMusic(void)
{
    /* Tear down any active stream first (so the producer won't touch the
     * ring), then stop the channel — which frees the ring it owns. */
    music_stream_stop();
    if (plat_audio_is_open()) mixer_stop_channel(MIX_CHAN_MUSIC);
}

void PlayMenuMusic(const char *dta_name, int loop)
{
    if (!dta_name) {
        StopMenuMusic();
        s_last_music_name[0] = 0;
        s_last_music_loop = 0;
        return;
    }
    /* Menu BGM and room ambience are mutually exclusive — taking the menu
     * track stops any layered room music and switches resume-mode to "menu". */
    StopRoomMusic();
    s_room_track_count = 0;

    /* Remember the last requested track so AudioSetMusicEnabled(1)
     * can resume play after a mute-toggle. */
    snprintf(s_last_music_name, sizeof s_last_music_name, "%s", dta_name);
    s_last_music_loop = loop ? 1 : 0;

    if (!g_audio_music_enabled || !g_audio_sound_enabled) {
        StopMenuMusic();
        return;
    }
    if (!mixer_ensure_open()) return;
    StopMenuMusic();

    /* Large standalone BGM (e.g. the ~25 MB menu music) → stream a looping
     * ring instead of loading the whole file into RAM. Small archived clips
     * fall through to the whole-file load below. */
    if (music_stream_try_open(dta_name, loop)) return;

    Uint8 *buf = NULL; Uint32 len = 0;
    if (!mixer_load_wav(dta_name, &buf, &len)) {
        /* Visible by default (WARN): a referenced BG/menu track that can't
         * be found leaves the channel silent — surface it so a room with
         * no music is diagnosable instead of failing quietly. */
        LOG_WARN("music", "%s not found/undecodable — channel stays silent", dta_name);
        return;
    }
    mixer_assign(MIX_CHAN_MUSIC, buf, len, loop ? 1 : 0, dta_name);
    LOG_TRACE("music", "%s playing: %u bytes (loop=%d) on ch %d",
              dta_name, len, loop ? 1 : 0, MIX_CHAN_MUSIC);
}

/* Silence the room-music layer block. Keeps s_room_tracks so a later
 * music/sound re-enable can resume the same layers. */
void StopRoomMusic(void)
{
    if (!plat_audio_is_open()) return;
    for (int i = 0; i < MIX_CHAN_ROOMMUS_COUNT; ++i)
        mixer_stop_channel(MIX_CHAN_ROOMMUS_START + i);
}

/* (Re)assign the remembered room tracks onto the layer channels, each looped.
 * Caller must have vetted the enable gates + opened the device. */
static void room_music_start_layers(void)
{
    for (int i = 0; i < s_room_track_count; ++i) {
        Uint8 *buf = NULL; Uint32 len = 0;
        if (!mixer_load_wav(s_room_tracks[i], &buf, &len)) {
            LOG_WARN("music", "room layer '%s' not found/undecodable", s_room_tracks[i]);
            continue;
        }
        mixer_assign(MIX_CHAN_ROOMMUS_START + i, buf, len, 1, s_room_tracks[i]);
        LOG_TRACE("music", "room layer %d/%d: '%s' (%u bytes, looped on ch%d)",
                  i + 1, s_room_track_count, s_room_tracks[i], len,
                  MIX_CHAN_ROOMMUS_START + i);
    }
}

void PlayRoomMusic(char tracks[][KOMNATA_BG_MUSIC_NAME_MAX], int count)
{
    /* Menu BGM and room ambience are mutually exclusive. */
    StopMenuMusic();
    s_last_music_name[0] = 0;
    StopRoomMusic();

    /* Remember up to the layer-channel count; surface any overflow. */
    if (count < 0) count = 0;
    int keep = count < MIX_CHAN_ROOMMUS_COUNT ? count : MIX_CHAN_ROOMMUS_COUNT;
    for (int i = 0; i < keep; ++i)
        snprintf(s_room_tracks[i], sizeof s_room_tracks[i], "%s", tracks[i]);
    s_room_track_count = keep;
    if (count > keep)
        LOG_WARN("music", "room has %d BG tracks but only %d layer channels — %d dropped",
                 count, MIX_CHAN_ROOMMUS_COUNT, count - keep);

    if (keep == 0) return;
    if (!g_audio_music_enabled || !g_audio_sound_enabled) return;
    if (!mixer_ensure_open()) return;
    room_music_start_layers();
}

/* Resume whatever music mode is current after a mute-toggle re-enables
 * output: the layered room ambience if a room set it, otherwise the last
 * menu track. Gated by both the music and global-sound enables. */
static void resume_current_music(void)
{
    if (!g_audio_music_enabled || !g_audio_sound_enabled) return;
    if (s_room_track_count > 0) {
        if (mixer_ensure_open()) room_music_start_layers();
    } else if (s_last_music_name[0]) {
        PlayMenuMusic(s_last_music_name, s_last_music_loop);
    }
}

/* Toggle hook — called by the Solund options handler when the user clicks
 * the music on/off button. Muting stops every music channel (menu + room
 * layers); un-muting resumes whichever mode is current. */
void AudioSetMusicEnabled(int on)
{
    int was = g_audio_music_enabled;
    g_audio_music_enabled = on ? 1 : 0;
    if (was && !on) {
        StopMenuMusic();
        StopRoomMusic();
    } else if (!was && on) {
        resume_current_music();
    }
}

void AudioSetSfxEnabled(int on)
{
    g_audio_sfx_enabled = on ? 1 : 0;
}

/* T103 — voice toggle. Gates PlayDialogLine via g_audio_voice_enabled
 * check at the head. If toggled off mid-line, stops the dialog channel
 * immediately so the user-facing effect is instant. */
void AudioSetVoiceEnabled(int on)
{
    int was = g_audio_voice_enabled;
    g_audio_voice_enabled = on ? 1 : 0;
    if (was && !on && plat_audio_is_open()) mixer_stop_channel(MIX_CHAN_DIALOG);
}

/* Global sound mute — kills both music + SFX while clear,
 * resumes music (menu or room layers) when set back on. */
void AudioSetSoundEnabled(int on)
{
    int was = g_audio_sound_enabled;
    g_audio_sound_enabled = on ? 1 : 0;
    if (was && !on) {
        StopMenuMusic();
        StopRoomMusic();
    } else if (!was && on) {
        resume_current_music();
    }
}

void TickMenuMusic(void)
{
    /* Drive the streaming menu BGM. No-op unless a large BGM is currently
     * streaming — whole-loaded music loops natively in the mixer callback.
     * Called once per frame by the menu loop. */
    music_stream_refill();
}


/* PlayDialogLine — T6: dedicated dialog speech channel.
 * Uses MIX_CHAN_DIALOG (reserved). Returns the byte length of the
 * loaded audio (so caller can compute approximate duration) or 0 on
 * failure. */
uint32_t PlayDialogLine(const char *wav_name)
{
    if (!wav_name) return 0;
    /* T103 — voice gate: if the user disabled voice in Solund, drop
     * the sample silently. Caller still proceeds with text /
     * animation. */
    if (!g_audio_voice_enabled || !g_audio_sound_enabled) return 0;
    if (!mixer_ensure_open()) return 0;
    Uint8 *buf = NULL; Uint32 len = 0;
    if (!mixer_load_wav(wav_name, &buf, &len)) {
        LOG_TRACE("dialog", "cannot load '%s'", wav_name);
        return 0;
    }
    mixer_assign(MIX_CHAN_DIALOG, buf, len, 0, wav_name);
    LOG_TRACE("dialog", "play '%s' on mixer ch %d (%u bytes)", wav_name, MIX_CHAN_DIALOG, len);
    return len;
}

/* StopDialogLine — used to cancel mid-line (e.g. user click-to-skip). The
 * "is the mixer up?" gate is plat_audio_is_open() — the audio HAL knows
 * whether output is live on every platform (the old s_mix_dev check read 0 on
 * PS2's audsrv path, which is why these gates silently no-op'd there). */
void StopDialogLine(void)
{
    if (!plat_audio_is_open()) return;
    mixer_stop_channel(MIX_CHAN_DIALOG);
}

/* IsDialogLinePlaying — for lip-sync polling; the mouth animates while the
 * dialog channel is active. */
int IsDialogLinePlaying(void)
{
    return plat_audio_is_open() && s_mix[MIX_CHAN_DIALOG].active;
}

/* TickSfx — collect drained channels. Callback already sets active=0
 * when channel finishes; just free its buf here. Avoids touching shared
 * state during audio callback. */
void TickSfx(void)
{
    if (!plat_audio_is_open()) return;
    for (int i = MIX_CHAN_SFX_START; i < MIX_CHANNEL_COUNT; ++i) {
        MIX_DEV_LOCK();
        if (!s_mix[i].active && s_mix[i].buf) {
            SDL_free(s_mix[i].buf);
            s_mix[i].buf = NULL;
            s_mix[i].len = 0;
        }
        MIX_DEV_UNLOCK();
    }
}
