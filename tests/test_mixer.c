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
#include "test_engine_stubs.h"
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
extern int  PlaySfxAndGetChannel(const char *wav_name);
extern void ScriptCallDestroyEnt(uint16_t id, int also_unreg_asset);
extern void EntityWalkerTick(Entity *head);
extern void EntityListClearAll(void);
extern void LinkEntityToList(Entity **head, Entity *e, int position);
extern uint32_t ent_ptr_intern(void *p);
extern Entity *g_render_list_head;

#define SFX_CHANNELS (MIX_CHANNEL_COUNT - MIX_CHAN_SFX_START)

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

/* A WAV whose `smpl` chunk repeats frames [start, end], both inclusive. */
static void region_wav(const char *name, int frames, int base,
                       uint32_t start, uint32_t end)
{
    struct FakeWav w = { .name = name, .rate = MIX_OUT_FREQ,
                         .frames = frames, .base = (int16_t)base,
                         .has_smpl = 1, .loop_start = start, .loop_end = end };
    fake_wav_write(&w);
}

/* A WAV whose `smpl` chunk loops the whole file. */
static void loop_wav(const char *name, int frames, int base)
{
    region_wav(name, frames, base, 0, (uint32_t)frames - 1);
}

/* Next output frame. */
static void next_frame(int *l, int *r)
{
    int16_t lr[2];
    fake_audio_pull(lr, 1);
    *l = lr[0];
    *r = lr[1];
}

/* Next output sample, from the louder side: a sound at the edge of the
 * screen is silent on the other one. */
static int next_sample(void)
{
    int l, r;
    next_frame(&l, &r);
    return abs(l) > abs(r) ? l : r;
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
    char name[16];
    room_open("[animacja] prop.wyc\n[sampl] one.wav (3,9)\n");
    wav("one.wav", 1000, 0);
    g_tick_counter = 1;
    TriggerFrameSfx("prop.wyc", 3);
    /* One more sound than there are channels left: the last one takes over
     * the channel of the oldest, one.wav. */
    for (int i = 0; i < SFX_CHANNELS; ++i) {
        snprintf(name, sizeof name, "f%d.wav", i);
        wav(name, 1000, 0);
        ++g_tick_counter;
        PlaySfx(name);
    }
    ASSERT_STREQ(s_mix[MIX_CHAN_SFX_START].name, name);

    TriggerFrameSfx("prop.wyc", 9);
    ASSERT_EQ(active_sfx_channels(), SFX_CHANNELS);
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

/* ---- the WAV file decides whether a sound loops ----------------------- */

TEST(looping_wav_without_a_stop_frame_plays_until_the_asset_goes)
{
    room_open("[animacja] punkcik.wyc\n[sampl] gas.wav (0,)\n");
    loop_wav("gas.wav", 100, 1000);
    TriggerFrameSfx("punkcik.wyc", 0);
    fake_audio_pull(NULL, 100 * 50);
    ASSERT_EQ(next_sample(), 1000);
    StopAllSfxForAsset("other.wyc");
    ASSERT_EQ(next_sample(), 1001);
    StopAllSfxForAsset("punkcik.wyc");
    ASSERT_EQ(next_sample(), 0);
    room_close();
}

TEST(looping_wav_stops_on_room_change)
{
    room_open("[animacja] punkcik.wyc\n[sampl] gas.wav (0,)\n");
    loop_wav("gas.wav", 100, 1000);
    TriggerFrameSfx("punkcik.wyc", 0);
    fake_audio_pull(NULL, 500);
    ASSERT_EQ(active_sfx_channels(), 1);
    ResetFrameSfxState();
    ASSERT_EQ(active_sfx_channels(), 0);
    /* Reading the next room's script alone must do it too. */
    TriggerFrameSfx("punkcik.wyc", 0);
    ASSERT_EQ(active_sfx_channels(), 1);
    ResetDynamicSfxTable();
    ASSERT_EQ(active_sfx_channels(), 0);
    room_close();
}

TEST(looping_wav_stops_on_its_stop_frame)
{
    room_open("[animacja] fire.wyc\n[sampl] fire.wav (16,19) (20,23)\n");
    loop_wav("fire.wav", 100, 1000);
    TriggerFrameSfx("fire.wyc", 16);
    fake_audio_pull(NULL, 1000);
    TriggerFrameSfx("fire.wyc", 18);
    ASSERT_EQ(active_sfx_channels(), 1);
    TriggerFrameSfx("fire.wyc", 19);
    ASSERT_EQ(active_sfx_channels(), 0);
    room_close();
}

TEST(running_loop_is_not_restarted_by_its_start_frame)
{
    room_open("[animacja] punkcik.wyc\n[sampl] gas.wav (0,)\n");
    loop_wav("gas.wav", 100, 1000);
    TriggerFrameSfx("punkcik.wyc", 0);
    fake_audio_pull(NULL, 30);
    TriggerFrameSfx("punkcik.wyc", 0);
    ASSERT_EQ(next_sample(), 1030);
    room_close();
}

TEST(stop_frame_does_not_make_a_plain_wav_loop)
{
    room_open("[animacja] pije.wyc\n[sampl] drink.wav (20,32)\n");
    wav("drink.wav", 100, 1000);
    TriggerFrameSfx("pije.wyc", 20);
    fake_audio_pull(NULL, 100);
    ASSERT_EQ(next_sample(), 0);
    ASSERT_EQ(active_sfx_channels(), 0);
    /* The stop frame still cuts it short. */
    TriggerFrameSfx("pije.wyc", 20);
    ASSERT_EQ(next_sample(), 1000);
    TriggerFrameSfx("pije.wyc", 32);
    ASSERT_EQ(next_sample(), 0);
    room_close();
}

TEST(partial_loop_plays_the_intro_once)
{
    room_open("[animacja] film.wyc\n[sampl] proj.wav (0,15)\n");
    region_wav("proj.wav", 100, 1000, 40, 59);
    TriggerFrameSfx("film.wyc", 0);
    ASSERT_EQ(next_sample(), 1000);
    fake_audio_pull(NULL, 58);
    ASSERT_EQ(next_sample(), 1059);
    ASSERT_EQ(next_sample(), 1040);        /* 60..99 are never heard */
    fake_audio_pull(NULL, 18);
    ASSERT_EQ(next_sample(), 1059);
    ASSERT_EQ(next_sample(), 1040);
    TriggerFrameSfx("film.wyc", 15);
    ASSERT_EQ(next_sample(), 0);

    /* The next start skips the intro, until the asset is loaded anew. */
    TriggerFrameSfx("film.wyc", 0);
    ASSERT_EQ(next_sample(), 1040);
    StopAllSfxForAsset("film.wyc");
    TriggerFrameSfx("film.wyc", 0);
    ASSERT_EQ(next_sample(), 1000);
    room_close();
}

TEST(loop_points_follow_the_sample_rate)
{
    struct FakeWav w = { .name = "fast.wav", .rate = 2 * MIX_OUT_FREQ,
                         .frames = 200, .base = 1000, .has_smpl = 1,
                         .loop_start = 80, .loop_end = 159 };
    room_open("[animacja] a.wyc\n[sampl] fast.wav (0,)\n");
    fake_wav_write(&w);
    TriggerFrameSfx("a.wyc", 0);
    fake_audio_pull(NULL, 79);
    ASSERT_EQ(next_sample(), 1158);        /* output frame 79 = source 158 */
    ASSERT_EQ(next_sample(), 1080);        /* output frame 40 = source 80  */
    room_close();
}

/* Samples heard from 100 frames of a WAV with the given `smpl` chunk after
 * 100, i.e. 0 for "it does not loop" and the loop start otherwise. */
static int sample_after_end(struct FakeWav w)
{
    w.name = "odd.wav";  w.rate = MIX_OUT_FREQ;
    w.frames = 100;      w.base = 1000;  w.has_smpl = 1;
    fake_wav_write(&w);
    ResetFrameSfxState();
    TriggerFrameSfx("a.wyc", 0);
    fake_audio_pull(NULL, 100);
    return next_sample();
}

TEST(odd_smpl_chunks_are_safe)
{
    room_open("[animacja] a.wyc\n[sampl] odd.wav (0,)\n");
    ASSERT_EQ(sample_after_end((struct FakeWav){ .loop_end = 99 }), 1000);
    /* header only, and a loop entry cut off by the end of the file */
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_end = 99, .smpl_bytes = 36 }), 0);
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_end = 99, .smpl_bytes = 50, .smpl_claimed = 60 }), 0);
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_end = 99, .smpl_bytes = 4, .smpl_claimed = 0xFFFFFFFFu }), 0);
    /* empty region */
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_start = 50, .loop_end = 50 }), 0);
    /* swapped points */
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_start = 99, .loop_end = 40 }), 1040);
    /* points past the data */
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_start = 40, .loop_end = 0xFFFFFFFFu }), 1040);
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_start = 100, .loop_end = 200 }), 0);
    /* a one-frame loop */
    ASSERT_EQ(sample_after_end((struct FakeWav){
        .loop_start = 99, .loop_end = 100 }), 1099);
    room_close();
}

TEST(loops_are_never_pushed_out_by_other_sounds)
{
    char script[1024] = "", name[16];
    for (int i = 0; i < SFX_CHANNELS; ++i)
        snprintf(script + strlen(script), sizeof script - strlen(script),
                 "[animacja] a%d.wyc\n[sampl] l%d.wav (0,)\n", i, i);
    room_open(script);
    for (int i = 0; i < SFX_CHANNELS; ++i) {
        snprintf(name, sizeof name, "l%d.wav", i);
        loop_wav(name, 50, 0);
    }
    wav("step.wav", 100, 0);

    /* Leave one channel for everything else. */
    for (int i = 0; i < SFX_CHANNELS - 1; ++i) {
        snprintf(name, sizeof name, "a%d.wyc", i);
        TriggerFrameSfx(name, 0);
    }
    for (int i = 0; i < 4; ++i) { ++g_tick_counter; PlaySfx("step.wav"); }
    fake_audio_pull(NULL, 200);
    ASSERT_EQ(active_sfx_channels(), SFX_CHANNELS - 1);
    /* With all channels looping a one-shot is dropped. */
    snprintf(name, sizeof name, "a%d.wyc", SFX_CHANNELS - 1);
    TriggerFrameSfx(name, 0);
    ASSERT_EQ(PlaySfxAndGetChannel("step.wav"), -1);
    ASSERT_EQ(active_sfx_channels(), SFX_CHANNELS);
    room_close();
}

TEST(music_ignores_the_loop_points_of_the_file)
{
    char tracks[1][KOMNATA_BG_MUSIC_NAME_MAX] = { "a.wav" };
    room_open("");
    region_wav("a.wav", 100, 1000, 40, 59);
    PlayRoomMusic(tracks, 1);
    fake_audio_pull(NULL, 99);
    ASSERT_EQ(next_sample(), 1099);
    ASSERT_EQ(next_sample(), 1000);
    PlayMenuMusic("a.wav", 0);
    fake_audio_pull(NULL, 100);
    ASSERT_EQ(next_sample(), 0);
    room_close();
}

/* ---- a sound ends with its asset -------------------------------------- */

TEST(script_that_frees_an_asset_stops_its_sound)
{
    static AnimAsset old_asset = { .name = "radio.wyc" };
    static AnimAsset new_asset = { .name = "drzwi.wyc" };
    room_open("[animacja] radio.wyc\n[sampl] music.wav (95,1)\n"
              "[animacja] drzwi.wyc\n[sampl] creak.wav (0,)\n");
    loop_wav("music.wav", 100, 1000);
    loop_wav("creak.wav", 100, 5000);
    EntityListClearAll();                  /* other suites leave things */
    RegisterEntityForUpdate((Entity *)test_asset_copy(&old_asset), 1, 77);
    RegisterEntityForUpdate((Entity *)test_asset_copy(&new_asset), 1, 77);

    /* No entity has id 77: an actor plays the animation. Only the older of
     * the two assets goes. */
    TriggerFrameSfx("radio.wyc", 95);
    TriggerFrameSfx("drzwi.wyc", 0);
    ASSERT_EQ(next_sample(), 6000);
    ScriptCallDestroyEnt(77, 1);
    ASSERT_EQ(next_sample(), 5001);
    ScriptCallDestroyEnt(77, 1);
    ASSERT_EQ(next_sample(), 0);
    room_close();
}

/* ---- an asset is heard only while it is on the screen ----------------- */

/* One prop on the render list whose script picks a frame and ends the tick.
 * The room has [sampl] lines for it: plane.wyc, 40 px wide. */
static uint16_t s_plane_w[3] = { 40, 40, 40 }, s_plane_h[3] = { 20, 20, 20 };
static int16_t  s_plane_dx[3], s_plane_dy[3];
static uint8_t  s_plane_px[1], *s_plane_px_ptrs[3] = {
    s_plane_px, s_plane_px, s_plane_px };
static AnimAsset s_plane = {
    .frame_count = 3, .off_widths = s_plane_w, .off_heights = s_plane_h,
    .off_drawX = (uint16_t *)s_plane_dx, .off_drawY = (uint16_t *)s_plane_dy,
    .pixel_ptrs = s_plane_px_ptrs, .name = "plane.wyc" };
static uint8_t s_plane_ent[256];

#define PVM_SET_FRAME 0x06
#define PVM_STOP_RESET 0x1F

/* Run one tick of the prop at anchor `x`, showing `frame`. */
static void plane_tick(int x, int frame)
{
    static uint8_t code[8];
    code[0] = PVM_SET_FRAME;  code[1] = 2;
    code[2] = (uint8_t)frame; code[3] = 0;
    code[4] = PVM_STOP_RESET; code[5] = 1;
    memset(s_plane_ent, 0, sizeof s_plane_ent);
    EOFF(s_plane_ent, ENT_OFF_ATLAS_SLOT, uint32_t)    = ent_ptr_intern(&s_plane);
    EOFF(s_plane_ent, ENT_OFF_BYTECODE_SLOT, uint32_t) = ent_ptr_intern(code);
    EOFF(s_plane_ent, ENT_OFF_ANCHOR_X, int16_t)       = (int16_t)x;
    EntityListClearAll();
    LinkEntityToList(&g_render_list_head, (Entity *)s_plane_ent, 0);
    EntityWalkerTick(NULL);
    EntityListClearAll();
}

TEST(loop_is_silent_while_its_asset_is_off_screen)
{
    room_open("[animacja] plane.wyc\n[sampl] engine.wav (0,)\n");
    loop_wav("engine.wav", 100, 1000);
    plane_tick(100, 0);
    ASSERT_EQ(next_sample(), 1000);
    plane_tick(WACKI_SCREEN_W, 1);          /* still touching the edge */
    ASSERT_EQ(next_sample(), 1001);
    plane_tick(WACKI_SCREEN_W + 1, 1);
    ASSERT_EQ(next_sample(), 0);
    plane_tick(WACKI_SCREEN_W + 1, 0);      /* a start frame out there */
    ASSERT_EQ(next_sample(), 0);
    plane_tick(-41, 1);
    ASSERT_EQ(next_sample(), 0);
    plane_tick(-40, 1);                     /* back: the loop resumes */
    ASSERT_EQ(next_sample(), 1000);
    room_close();
}

TEST(one_shot_is_cut_off_screen_and_does_not_resume)
{
    room_open("[animacja] plane.wyc\n[sampl] honk.wav (0,)\n");
    wav("honk.wav", 100, 1000);
    plane_tick(100, 0);
    ASSERT_EQ(next_sample(), 1000);
    plane_tick(-41, 1);
    ASSERT_EQ(next_sample(), 0);
    plane_tick(100, 1);
    ASSERT_EQ(next_sample(), 0);
    plane_tick(100, 0);
    ASSERT_EQ(next_sample(), 1000);
    room_close();
}

TEST(stop_frame_off_screen_ends_the_loop_for_good)
{
    room_open("[animacja] plane.wyc\n[sampl] engine.wav (0,2)\n");
    loop_wav("engine.wav", 100, 1000);
    plane_tick(100, 0);
    plane_tick(-41, 2);
    plane_tick(100, 1);
    ASSERT_EQ(active_sfx_channels(), 0);
    /* A freed asset starts audible again. */
    plane_tick(-41, 0);
    StopAllSfxForAsset("plane.wyc");
    TriggerFrameSfx("plane.wyc", 0);
    ASSERT_EQ(next_sample(), 1000);
    room_close();
}

/* ---- where a sound comes from ---------------------------------------- */

#define PLANE_WIDTH      40
#define CENTRE_X         (WACKI_SCREEN_W / 2 - PLANE_WIDTH / 2)
#define LOUD             10000

static WackiSettings default_settings(void)
{
    return (WackiSettings){ .video_mode = 1, .fades_on = 1, .all_sound_on = 1,
                            .stereo_on = 1, .full_rate_on = 1,
                            .dialogues_on = 1, .format = WACKI_SETTINGS_FORMAT };
}

static void apply_defaults(void)
{
    WackiSettings s = default_settings();
    AudioApplySettings(&s);
}

/* A constant tone on one looping line of the plane. */
static void plane_tone_open(void)
{
    static const char script[] = "[animacja] plane.wyc\n[sampl] tone.wav (0,)\n";
    struct FakeWav tone = { .name = "tone.wav", .rate = MIX_OUT_FREQ,
                            .frames = 100, .base = LOUD, .flat = 1,
                            .has_smpl = 1, .loop_end = 99 };
    room_open(script);
    fake_wav_write(&tone);
}

TEST(sound_in_the_middle_plays_on_both_sides)
{
    int l, r;
    plane_tone_open();
    plane_tick(CENTRE_X, 0);
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD);
    ASSERT_EQ(r, LOUD);
    room_close();
}

/* The original's default: the speaker opposite to the source is the loud
 * one. The far side loses 0.078 dB per pan step, 128 steps to the edge. */
TEST(sound_follows_its_source_between_the_speakers)
{
    int l, r;
    plane_tone_open();
    plane_tick(CENTRE_X - WACKI_SCREEN_W / 4, 0);       /* pan -64: -5 dB */
    next_frame(&l, &r);
    ASSERT_EQ(r, LOUD);
    ASSERT_EQ(l, LOUD * 72 / 128);
    plane_tick(CENTRE_X + WACKI_SCREEN_W / 4, 1);       /* it moves on */
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD);
    ASSERT_EQ(r, LOUD * 72 / 128);
    plane_tick(WACKI_SCREEN_W - PLANE_WIDTH / 2, 1);    /* at the very edge */
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD);
    ASSERT_EQ(r, 0);
    room_close();
}

TEST(swapped_speakers_turn_the_picture_round)
{
    int l, r;
    WackiSettings s = default_settings();
    plane_tone_open();
    plane_tick(CENTRE_X - WACKI_SCREEN_W / 4, 0);
    s.speakers_swapped = 1;
    AudioApplySettings(&s);                 /* also for what is playing */
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD);
    ASSERT_EQ(r, LOUD * 72 / 128);
    TriggerFrameSfx("plane.wyc", 0);
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD);
    apply_defaults();
    room_close();
}

TEST(line_started_later_plays_from_where_its_asset_is)
{
    int l, r;
    plane_tone_open();
    plane_tick(CENTRE_X - WACKI_SCREEN_W / 4, 1);       /* silent so far */
    TriggerFrameSfx("plane.wyc", 0);
    next_frame(&l, &r);
    ASSERT_EQ(r, LOUD);
    ASSERT_EQ(l, LOUD * 72 / 128);
    room_close();
}

TEST(music_and_speech_stay_in_the_middle)
{
    int l, r;
    char track[1][KOMNATA_BG_MUSIC_NAME_MAX] = { "tone.wav" };
    WackiSettings s = default_settings();
    plane_tone_open();
    s.speakers_swapped = 1;
    AudioApplySettings(&s);
    PlayRoomMusic(track, 1);
    PlayDialogLine("tone.wav");
    next_frame(&l, &r);
    ASSERT_EQ(l, 2 * LOUD);
    ASSERT_EQ(r, 2 * LOUD);
    apply_defaults();
    room_close();
}

/* ---- the Solund options ----------------------------------------------- */

TEST(sound_off_silences_everything_and_sound_on_brings_it_back)
{
    char track[1][KOMNATA_BG_MUSIC_NAME_MAX] = { "music.wav" };
    WackiSettings s = default_settings();
    room_open("[animacja] prop.wyc\n[sampl] engine.wav (0,)\n");
    loop_wav("engine.wav", 100, 1000);
    wav("music.wav", 1000, 5000);
    wav("line.wav",  4,    100);
    PlayRoomMusic(track, 1);
    TriggerFrameSfx("prop.wyc", 0);
    ASSERT_EQ(next_sample(), 6000);

    s.all_sound_on = 0;
    AudioApplySettings(&s);
    ASSERT_EQ(next_sample(), 0);

    /* A line of speech is silent too, but still takes its time. */
    ASSERT_TRUE(PlayDialogLine("line.wav") > 0);
    ASSERT_EQ(next_sample(), 0);
    ASSERT_EQ(IsDialogLinePlaying(), 1);
    fake_audio_pull(NULL, 4);
    ASSERT_EQ(IsDialogLinePlaying(), 0);

    s.all_sound_on = 1;
    AudioApplySettings(&s);
    ASSERT_EQ(next_sample(), 5007 + 1007);
    room_close();
}

TEST(mono_puts_the_average_on_both_sides)
{
    int l, r;
    WackiSettings s = default_settings();
    plane_tone_open();
    plane_tick(WACKI_SCREEN_W - PLANE_WIDTH / 2, 0);    /* one side silent */
    s.stereo_on = 0;
    AudioApplySettings(&s);
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD / 2);
    ASSERT_EQ(r, LOUD / 2);
    s.stereo_on = 1;
    AudioApplySettings(&s);
    next_frame(&l, &r);
    ASSERT_EQ(l, LOUD);
    ASSERT_EQ(r, 0);
    apply_defaults();
    room_close();
}

/* Loudest output sample over `frames` frames, once the filter has settled. */
static int peak(int frames)
{
    int max = 0;
    fake_audio_pull(NULL, 4);
    for (int i = 0; i < frames; ++i) {
        int v = abs(next_sample());
        if (v > max) max = v;
    }
    return max;
}

/* Play `period` samples +LOUD, then `period` samples -LOUD, over and over. */
static void play_square_wave(int period)
{
    int    n   = 2 * period;
    Uint8 *buf = SDL_malloc((size_t)n * MIX_OUT_SAMPLE_BYTES);
    for (int i = 0; i < n * MIX_OUT_CHANS; ++i)
        ((int16_t *)buf)[i] = i < period * MIX_OUT_CHANS ? LOUD : -LOUD;
    mixer_assign(MIX_CHAN_MUSIC, buf, (Uint32)n * MIX_OUT_SAMPLE_BYTES, 1, "wave");
}

TEST(low_rate_loses_the_high_notes_only)
{
    WackiSettings s = default_settings();
    room_open("");
    play_square_wave(1);                    /* 11 kHz, above what 11 kHz carries */
    ASSERT_EQ(peak(50), LOUD);

    s.full_rate_on = 0;
    AudioApplySettings(&s);
    ASSERT_EQ(peak(50), 0);
    play_square_wave(50);                   /* 220 Hz */
    ASSERT_EQ(peak(200), LOUD);

    s.full_rate_on = 1;
    AudioApplySettings(&s);
    play_square_wave(1);
    ASSERT_EQ(peak(50), LOUD);
    room_close();
}

/* The audio thread asks for any number of frames, odd ones too. */
TEST(low_rate_does_not_depend_on_how_the_output_is_pulled)
{
    enum { FRAMES = 60 };
    int16_t whole[FRAMES * 2], parts[FRAMES * 2];
    WackiSettings s = default_settings();
    room_open("");
    s.full_rate_on = 0;
    for (int pass = 0; pass < 2; ++pass) {
        apply_defaults();
        AudioApplySettings(&s);
        play_square_wave(7);
        if (pass == 0) fake_audio_pull(whole, FRAMES);
        else for (int f = 0; f < FRAMES; f += 5) fake_audio_pull(&parts[f * 2], 5);
    }
    ASSERT_EQ(memcmp(whole, parts, sizeof whole), 0);
    apply_defaults();
    room_close();
}

SUITE(mixer)
{
    apply_defaults();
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
    RUN_TEST(looping_wav_without_a_stop_frame_plays_until_the_asset_goes);
    RUN_TEST(looping_wav_stops_on_room_change);
    RUN_TEST(looping_wav_stops_on_its_stop_frame);
    RUN_TEST(running_loop_is_not_restarted_by_its_start_frame);
    RUN_TEST(stop_frame_does_not_make_a_plain_wav_loop);
    RUN_TEST(partial_loop_plays_the_intro_once);
    RUN_TEST(loop_points_follow_the_sample_rate);
    RUN_TEST(odd_smpl_chunks_are_safe);
    RUN_TEST(loops_are_never_pushed_out_by_other_sounds);
    RUN_TEST(music_ignores_the_loop_points_of_the_file);
    RUN_TEST(script_that_frees_an_asset_stops_its_sound);
    RUN_TEST(loop_is_silent_while_its_asset_is_off_screen);
    RUN_TEST(one_shot_is_cut_off_screen_and_does_not_resume);
    RUN_TEST(stop_frame_off_screen_ends_the_loop_for_good);
    RUN_TEST(sound_in_the_middle_plays_on_both_sides);
    RUN_TEST(sound_follows_its_source_between_the_speakers);
    RUN_TEST(swapped_speakers_turn_the_picture_round);
    RUN_TEST(line_started_later_plays_from_where_its_asset_is);
    RUN_TEST(music_and_speech_stay_in_the_middle);
    RUN_TEST(sound_off_silences_everything_and_sound_on_brings_it_back);
    RUN_TEST(mono_puts_the_average_on_both_sides);
    RUN_TEST(low_rate_loses_the_high_notes_only);
    RUN_TEST(low_rate_does_not_depend_on_how_the_output_is_pulled);
}
