/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/audio/mixer_internal.h — private API shared between audio TUs.
 *
 * NOT a public engine header — only audio modules (mixer, music, sfx,
 * dialog playback) include this. The struct + the s_mix[] channel array are
 * defined in src/audio.c (mixer kernel); the SFX dispatcher in
 * src/audio/sfx.c reads them for its replay-guard checks and uses the
 * helpers below to assign / stop mixer channels. The audio device itself
 * lives behind the audio HAL (wacki/platform/audio.h).
 *
 * If you ever build the legacy Win32 path, this header is replaced by
 * the equivalent DSound-internal definitions. */

#ifndef WACKI_AUDIO_MIXER_INTERNAL_H
#define WACKI_AUDIO_MIXER_INTERNAL_H

#include <SDL.h>
#include <stdint.h>
#include "wacki/platform/audio.h"   /* plat_audio_lock/unlock */

/* ---- channel layout ----------------------------------------------- */

#define MIX_CHANNEL_COUNT       16
#define MIX_CHAN_MUSIC          0   /* reserved: menu/title looped BGM */
#define MIX_CHAN_DIALOG         1   /* reserved: dialog speech */
/* Room background music is LAYERED: the original plays ALL of a komnata's
 * room-level [sampl] tracks simultaneously, each looped (FUN_00401100 fires
 * every node FUN_00401070 chained). Reserve a small block of looping
 * channels for them, ahead of the SFX pool so the SFX range stays symbolic. */
#define MIX_CHAN_ROOMMUS_START  2   /* room BG layers [2..6) */
#define MIX_CHAN_ROOMMUS_COUNT  4
/* SFX takes the rest, [6..MIX_CHANNEL_COUNT) = 10. The original has 128
 * buffers and never runs out. Looping props hold a channel for as long as
 * they are in the room (the robot hall has pipes, sparks, a gas jet and a
 * worm at once), and the one-shots still need some on top of that. */
#define MIX_CHAN_SFX_START      6

/* Channel-layout invariants (compile-time; portable negative-array trick so
 * it holds under -std=gnu99 too). The reserved blocks must stay ordered and
 * disjoint — music, then dialog, then the room-music layer block, then the
 * SFX pool — and the SFX pool must keep its 10 slots. A future renumbering
 * that overlaps the room-music block with SFX/dialog (the mistake this layout
 * is prone to) fails the build instead of silently stealing channels. */
typedef char mix_chanlayout_ordered_disjoint[
    (MIX_CHAN_MUSIC == 0 && MIX_CHAN_DIALOG == 1 &&
     MIX_CHAN_ROOMMUS_START == MIX_CHAN_DIALOG + 1 &&
     MIX_CHAN_SFX_START == MIX_CHAN_ROOMMUS_START + MIX_CHAN_ROOMMUS_COUNT &&
     MIX_CHAN_SFX_START < MIX_CHANNEL_COUNT) ? 1 : -1];
typedef char mix_chanlayout_sfx_pool_size[
    (MIX_CHANNEL_COUNT - MIX_CHAN_SFX_START == 10) ? 1 : -1];

/* ---- output spec (fixed; every source is converted to this) ------- */

#define MIX_OUT_FREQ          22050
#define MIX_OUT_CHANS         2          /* stereo for max compatibility */
#define MIX_OUT_FORMAT        AUDIO_S16SYS
#define MIX_OUT_SAMPLE_BYTES  (2 * MIX_OUT_CHANS)   /* S16 stereo = 4 bytes */

/* ---- per-channel state ------------------------------------------- */

/* Loop region of a converted buffer, in bytes: playback runs from the start
 * of the buffer to `end`, then repeats [start,end). start > 0 is an intro
 * that is heard once. */
struct MixLoop {
    Uint32 start;
    Uint32 end;            /* 0 = no loop */
};

struct MixChannel {
    Uint8   *buf;          /* converted to output spec, in BYTES */
    Uint32   len;          /* total bytes */
    Uint32   pos;          /* current play position (bytes) */
    int      loop;         /* 1 = repeat [loop_start,loop_end); 0 = one-shot */
    Uint32   loop_start;   /* bytes, see MixLoop */
    Uint32   loop_end;
    int      wrapped;      /* set once a loop has jumped back */
    int      active;       /* 1 = currently playing */
    uint32_t start_tick;   /* for SFX age-based stealing */
    uint32_t serial;       /* unique per mixer_assign, never 0. Channels are
                            * reused, so whoever remembers a channel must
                            * remember the serial too and check it before
                            * touching the channel again. */
    /* T36 — per-channel stereo gain. 0..255 each, 128 = unity. */
    uint8_t  gain_l;
    uint8_t  gain_r;
    char     name[64];     /* debug name */
};

/* Shared mixer-channel array (defined in audio.c). */
extern struct MixChannel  s_mix[MIX_CHANNEL_COUNT];

/* Channel-array mutex — serialises mutation against the platform's pull
 * callback. The audio HAL backs it (SDL's audio-device lock on desktop /
 * handheld, the audsrv-thread semaphore on PS2). */
#define MIX_DEV_LOCK()   plat_audio_lock()
#define MIX_DEV_UNLOCK() plat_audio_unlock()

/* ---- mixer kernel API (defined in audio.c) ----------------------- */

/* Open the SDL audio device on demand. Returns 1 on success / already
 * open, 0 if SDL refused to initialize the device. */
int  mixer_ensure_open(void);

/* Load a WAV by name (root search list + .DTA archive fallback), convert
 * to the mixer's output format, and write the converted PCM to *out_buf
 * with byte length *out_len. Caller owns the returned buffer via
 * SDL_free. Returns 1 on success, 0 on failure. */
int  mixer_load_wav(const char *name, Uint8 **out_buf, Uint32 *out_len);

/* Same, and also report the loop the file itself asks for (its `smpl`
 * chunk), converted to the output format. out_loop->end is 0 for a file
 * without one. */
int  mixer_load_wav_loop(const char *name, Uint8 **out_buf, Uint32 *out_len,
                         struct MixLoop *out_loop);

/* Assign a pre-converted PCM buffer to mixer channel `idx`. The mixer
 * takes ownership of `buf` (SDL_free's it when the channel is reused).
 * loop = 1 makes the channel repeat the whole buffer instead of going
 * inactive on drain. */
void mixer_assign(int idx, Uint8 *buf, Uint32 len, int loop,
                  const char *name);

/* Same with an explicit loop region (NULL or an empty one = one-shot) and
 * start position, both in bytes. */
void mixer_assign_region(int idx, Uint8 *buf, Uint32 len,
                         const struct MixLoop *loop, Uint32 pos,
                         const char *name);

/* Stop and tear down channel `idx`. Frees the converted buffer and
 * marks the channel inactive. */
void mixer_stop_channel(int idx);

/* ---- SFX dispatcher (defined in sfx.c) --------------------------- */

/* The "swapped speakers" option. Also moves the sounds already playing. */
void sfx_set_speakers_swapped(int swapped);

#endif /* WACKI_AUDIO_MIXER_INTERNAL_H */
