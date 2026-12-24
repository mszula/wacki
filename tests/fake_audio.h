/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/fake_audio.h — a sound card for the tests.
 *
 * The real mixer is linked into the test binary; this is the device behind
 * it. The device starts closed (so suites that don't care about sound stay
 * silent, as before). A test opens it, stores WAV files for the mixer to
 * load, and then plays the part of the audio thread by pulling PCM.
 */
#ifndef WACKI_FAKE_AUDIO_H
#define WACKI_FAKE_AUDIO_H

#include <stdint.h>

/* 1 = mixer_ensure_open succeeds, 0 = there is no audio device. */
void fake_audio_enable(int on);

/* Run the mixer callback for `frames` output frames (S16 stereo, 22050 Hz).
 * `out` may be NULL when only the passage of time matters. */
void fake_audio_pull(int16_t *out, int frames);

/* One WAV file for fake_wav_write. Sample frame i carries the value
 * `base + i`, so a pulled sample tells which source frame it came from. */
struct FakeWav {
    const char *name;
    int         rate;             /* Hz */
    int         frames;           /* mono, 16-bit */
    int16_t     base;
    int         flat;             /* every frame carries just `base` */
    int         has_smpl;         /* append a `smpl` chunk with one loop */
    uint32_t    loop_start;
    uint32_t    loop_end;         /* inclusive, as in the file format */
    int         smpl_bytes;       /* chunk payload to write; 0 = complete */
    uint32_t    smpl_claimed;     /* size field override; 0 = truthful */
};

/* Directory setup for WAV files: enter creates a temp directory and points
 * the engine's data root at it; leave deletes what fake_wav_write made. */
void fake_wav_dir_enter(void);
void fake_wav_dir_leave(void);
void fake_wav_write(const struct FakeWav *w);

#endif
