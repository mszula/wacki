/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_mixer.c — frame-triggered SFX and music on the real mixer.
 *
 * The real audio.c / audio/sfx.c run here on top of tests/fake_audio.c. A
 * test writes a WAV whose sample frame i holds `base + i`, fires a [sampl]
 * trigger, and then pulls PCM the way the audio thread does. The pulled
 * values say which sound is playing and from which position.
 */

#include "test.h"
#include "wacki.h"
#include "fake_audio.h"
#include "../src/audio/mixer_internal.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern void ParseSamplTagsForKomnata(const uint8_t *start, const uint8_t *end);
extern void ResetDynamicSfxTable(void);
extern void ResetFrameSfxState(void);
extern void TriggerFrameSfx(const char *asset_name, int frame);
extern void StopAllSfxForAsset(const char *asset_name);

/* ---- helpers --------------------------------------------------------- */

static void room_open(const char *script)
{
    fake_audio_enable(1);
    fake_wav_dir_enter();
    mixer_ensure_open();
    ResetFrameSfxState();
    ResetDynamicSfxTable();
    ParseSamplTagsForKomnata((const uint8_t *)script,
                             (const uint8_t *)script + strlen(script));
}

static void room_close(void)
{
    StopMenuMusic();
    StopRoomMusic();
    ResetFrameSfxState();
    for (int i = 0; i < MIX_CHANNEL_COUNT; ++i) mixer_stop_channel(i);
    fake_wav_dir_leave();
    fake_audio_enable(0);
}

static void wav(const char *name, int frames, int base)
{
    struct FakeWav w = { .name = name, .rate = MIX_OUT_FREQ,
                         .frames = frames, .base = (int16_t)base };
    fake_wav_write(&w);
}

/* Next output sample (left channel). */
static int next_sample(void)
{
    int16_t lr[2];
    fake_audio_pull(lr, 1);
    return lr[0];
}

static int active_sfx_channels(void)
{
    int n = 0;
    for (int i = MIX_CHAN_SFX_START; i < MIX_CHANNEL_COUNT; ++i)
        n += s_mix[i].active ? 1 : 0;
    return n;
}

/* Fire a trigger the way the entity VM does: with a name that lives in the
 * asset, which is gone (overwritten and freed) right after the call. */
static void trigger_and_free_asset(const char *asset, int frame)
{
    size_t n    = strlen(asset) + 1;
    char  *name = malloc(n);
    memcpy(name, asset, n);
    TriggerFrameSfx(name, frame);
    memset(name, 'x', n - 1);
    free(name);
}

/* ---- one-shots and music --------------------------------------------- */

TEST(one_shot_plays_to_its_end_and_stops)
{
    room_open("[animacja] prop.wyc\n[sampl] one.wav (3,)\n");
    wav("one.wav", 100, 1000);

    TriggerFrameSfx("prop.wyc", 2);
    ASSERT_EQ(active_sfx_channels(), 0);
    TriggerFrameSfx("prop.wyc", 3);
    ASSERT_EQ(next_sample(), 1000);
    fake_audio_pull(NULL, 98);
    ASSERT_EQ(next_sample(), 1099);
    ASSERT_EQ(next_sample(), 0);
    ASSERT_EQ(active_sfx_channels(), 0);
    room_close();
}

TEST(room_music_layers_wrap_to_the_start_of_the_file)
{
    char tracks[2][KOMNATA_BG_MUSIC_NAME_MAX] = { "a.wav", "b.wav" };
    room_open("");
    wav("a.wav", 100, 1000);
    wav("b.wav", 70,  5000);

    PlayRoomMusic(tracks, 2);
    ASSERT_EQ(next_sample(), 6000);
    fake_audio_pull(NULL, 69);
    ASSERT_EQ(next_sample(), 1070 + 5000);    /* b wrapped, a still running */
    fake_audio_pull(NULL, 29);
    ASSERT_EQ(next_sample(), 1000 + 5030);    /* a wrapped too */
    StopRoomMusic();
    ASSERT_EQ(next_sample(), 0);
    room_close();
}

TEST(menu_music_loops_only_when_asked)
{
    room_open("");
    wav("menu.wav", 100, 1000);

    PlayMenuMusic("menu.wav", 1);
    fake_audio_pull(NULL, 100);
    ASSERT_EQ(next_sample(), 1000);
    PlayMenuMusic("menu.wav", 0);
    ASSERT_EQ(next_sample(), 1000);
    fake_audio_pull(NULL, 99);
    ASSERT_EQ(next_sample(), 0);
    room_close();
}

/* ---- the asset name must not be needed after the trigger -------------- */

TEST(asset_stop_works_after_the_asset_was_freed)
{
    room_open("[animacja] prop.wyc\n[sampl] one.wav (3,)\n");
    wav("one.wav", 100, 1000);

    trigger_and_free_asset("prop.wyc", 3);
    ASSERT_EQ(active_sfx_channels(), 1);
    StopAllSfxForAsset("prop.wyc");
    ASSERT_EQ(active_sfx_channels(), 0);
    room_close();
}

/* ---- a reused channel belongs to its new sound ------------------------ */

TEST(stop_frame_spares_the_sound_that_took_the_channel)
{
    static const char *const fill[] = { "f0.wav", "f1.wav", "f2.wav",
                                        "f3.wav", "f4.wav", "f5.wav" };
    room_open("[animacja] prop.wyc\n[sampl] one.wav (3,9)\n");
    wav("one.wav", 1000, 0);
    g_tick_counter = 1;
    TriggerFrameSfx("prop.wyc", 3);
    /* Six more sounds for the six SFX channels: the last one takes over the
     * channel of the oldest, one.wav. */
    for (int i = 0; i < 6; ++i) {
        wav(fill[i], 1000, 0);
        ++g_tick_counter;
        PlaySfx(fill[i]);
    }
    ASSERT_STREQ(s_mix[MIX_CHAN_SFX_START].name, "f5.wav");

    TriggerFrameSfx("prop.wyc", 9);
    ASSERT_EQ(active_sfx_channels(), 6);
    room_close();
}

TEST(asset_stop_spares_the_same_wav_played_by_another_asset)
{
    room_open("[animacja] a.wyc\n[sampl] step.wav (1,)\n"
              "[animacja] b.wyc\n[sampl] step.wav (1,)\n");
    wav("step.wav", 100, 1000);
    TriggerFrameSfx("a.wyc", 1);
    fake_audio_pull(NULL, 101);
    TriggerFrameSfx("b.wyc", 1);              /* same name, same channel */
    ASSERT_EQ(active_sfx_channels(), 1);
    StopAllSfxForAsset("a.wyc");
    ASSERT_EQ(active_sfx_channels(), 1);
    StopAllSfxForAsset("b.wyc");
    ASSERT_EQ(active_sfx_channels(), 0);
    room_close();
}

/* ---- every [sampl] line plays and stops on its own -------------------- */

/* A WAV whose `smpl` chunk loops the whole file. */
static void loop_wav(const char *name, int frames, int base)
{
    struct FakeWav w = { .name = name, .rate = MIX_OUT_FREQ,
                         .frames = frames, .base = (int16_t)base,
                         .has_smpl = 1, .loop_end = (uint32_t)frames - 1 };
    fake_wav_write(&w);
}

TEST(two_lines_with_the_same_start_frame_both_play)
{
    room_open("[animacja] samolot.wyc\n"
              "[sampl] engine.wav (0,)\n"
              "[sampl] prop.wav (0,)\n");
    wav("engine.wav", 100, 1000);
    wav("prop.wav",   100, 5000);
    TriggerFrameSfx("samolot.wyc", 0);
    ASSERT_EQ(next_sample(), 6000);
    room_close();
}

TEST(stop_only_frame_ends_the_loop_of_its_own_line)
{
    /* Ebek: steps on one line, headphone music with a stop frame on the
     * other. The music loops until the frame comes, the step rings on. */
    room_open("[animacja] ebek.wyc\n"
              "[sampl] step.wav (47,)\n"
              "[sampl] music.wav (95,) (,1) (,48)\n");
    wav("step.wav", 1000, 5000);
    loop_wav("music.wav", 100, 1000);

    TriggerFrameSfx("ebek.wyc", 95);
    fake_audio_pull(NULL, 250);
    ASSERT_EQ(next_sample(), 1050);
    TriggerFrameSfx("ebek.wyc", 47);
    ASSERT_EQ(next_sample(), 1051 + 5000);
    TriggerFrameSfx("ebek.wyc", 48);
    ASSERT_EQ(next_sample(), 5001);
    room_close();
}

TEST(one_shot_starts_over_when_triggered_again)
{
    room_open("[animacja] ebek.wyc\n[sampl] step.wav (6,) (30,)\n");
    wav("step.wav", 100, 1000);
    TriggerFrameSfx("ebek.wyc", 6);
    fake_audio_pull(NULL, 60);
    TriggerFrameSfx("ebek.wyc", 30);
    ASSERT_EQ(next_sample(), 1000);
    ASSERT_EQ(active_sfx_channels(), 1);
    room_close();
}

TEST(pool_plays_one_wav_at_a_time)
{
    room_open("[animacja] ebek.wyc\n[sampl] m1.wav m2.wav m3.wav (95,) (,1)\n");
    loop_wav("m1.wav", 100, 1000);
    loop_wav("m2.wav", 100, 2000);
    loop_wav("m3.wav", 100, 3000);
    for (int i = 0; i < 20; ++i) {
        TriggerFrameSfx("ebek.wyc", 95);
        ASSERT_EQ(active_sfx_channels(), 1);
    }
    TriggerFrameSfx("ebek.wyc", 1);
    ASSERT_EQ(active_sfx_channels(), 0);
    room_close();
}

TEST(second_block_of_the_same_asset_is_ignored)
{
    room_open("[animacja] pije.wyc\n[sampl] a.wav (20,32)\n"
              "[animacja] other.wyc\n[sampl] b.wav (1,)\n"
              "[animacja] pije.wyc\n[sampl] a.wav (20,32)\n");
    wav("a.wav", 100, 1000);
    TriggerFrameSfx("pije.wyc", 20);
    ASSERT_EQ(next_sample(), 1000);
    room_close();
}

SUITE(mixer)
{
    RUN_TEST(one_shot_plays_to_its_end_and_stops);
    RUN_TEST(room_music_layers_wrap_to_the_start_of_the_file);
    RUN_TEST(menu_music_loops_only_when_asked);
    RUN_TEST(asset_stop_works_after_the_asset_was_freed);
    RUN_TEST(stop_frame_spares_the_sound_that_took_the_channel);
    RUN_TEST(asset_stop_spares_the_same_wav_played_by_another_asset);
    RUN_TEST(two_lines_with_the_same_start_frame_both_play);
    RUN_TEST(stop_only_frame_ends_the_loop_of_its_own_line);
    RUN_TEST(one_shot_starts_over_when_triggered_again);
    RUN_TEST(pool_plays_one_wav_at_a_time);
    RUN_TEST(second_block_of_the_same_asset_is_ignored);
}
