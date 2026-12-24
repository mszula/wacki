/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_flic_stream.c — AVI container walk of the cutscene player.
 *
 * src/flic.c needs a file reader, an audio device, input and a clock. This
 * suite includes it under renamed hooks, so it plays clips from memory and
 * brings no symbols into the test binary that another suite may stub too.
 *
 * Every damaged clip here made the player loop forever, wait for over an
 * hour or carry on from a wrong offset.
 */

#define PlayFlicAviFile              stream_test_play
#define FlushFrameToPrimary          stream_test_flush
#define PlatformPumpEvents           stream_test_pump
#define PlatformShouldQuit           stream_test_quit
#define SDL_Delay                    stream_test_delay
#define SDL_GetTicks                 stream_test_ticks
#define g_no_pacing                  stream_test_no_pacing
#define g_lmb_clicked                stream_test_lmb
#define g_rmb_clicked                stream_test_rmb
#define g_key_state                  stream_test_keys
#define plat_flic_open               stream_test_open
#define plat_flic_read               stream_test_read
#define plat_flic_seek               stream_test_seek
#define plat_flic_tell               stream_test_tell
#define plat_flic_close              stream_test_close
#define plat_avi_audio_begin         stream_test_audio_begin
#define plat_avi_audio_push          stream_test_audio_push
#define plat_avi_audio_end           stream_test_audio_end
#define plat_avi_audio_is_open       stream_test_audio_is_open
#define plat_avi_audio_below_cushion stream_test_audio_below
#define plat_avi_audio_flush         stream_test_audio_flush
#define plat_avi_audio_needs_pump    stream_test_audio_needs_pump

#include "../src/flic.c"
#include "test.h"

/* ---- hooks --------------------------------------------------------------- */

static uint8_t  s_clip[1024];
static uint32_t s_clip_len;
static uint32_t s_clip_pos;
static int      s_frames_shown;
static uint32_t s_waited_ms;
static int      s_audio_rate;
static int      s_audio_bytes;

int      g_no_pacing;
uint8_t  g_lmb_clicked;
uint8_t  g_rmb_clicked;
uint16_t g_key_state;

void FlushFrameToPrimary(void) { ++s_frames_shown; }
void PlatformPumpEvents(void)  {}
int  PlatformShouldQuit(void)  { return 0; }
void SDL_Delay(uint32_t ms)    { s_waited_ms += ms; }
uint32_t SDL_GetTicks(void)    { return 0; }

int plat_flic_open(const char *path) { (void)path; s_clip_pos = 0; return 1; }
uint32_t plat_flic_read(void *dst, uint32_t n)
{
    uint32_t left = s_clip_pos < s_clip_len ? s_clip_len - s_clip_pos : 0;
    if (n > left) n = left;
    memcpy(dst, s_clip + s_clip_pos, n);
    s_clip_pos += n;
    return n;
}
void plat_flic_seek(int32_t off, int whence)
{
    s_clip_pos = (uint32_t)off + (whence == SEEK_CUR ? s_clip_pos :
                                  whence == SEEK_END ? s_clip_len : 0);
}
int32_t plat_flic_tell(void)  { return (int32_t)s_clip_pos; }
void    plat_flic_close(void) {}

void plat_avi_audio_begin(int rate, int ch, int bits) { (void)ch; (void)bits; s_audio_rate = rate; }
void plat_avi_audio_push(void *pcm, int len) { (void)pcm; s_audio_bytes += len; }
void plat_avi_audio_end(void) {}
int  plat_avi_audio_is_open(void) { return s_audio_rate != 0; }
int  plat_avi_audio_below_cushion(unsigned ms) { (void)ms; return 0; }
void plat_avi_audio_flush(void) {}
int  plat_avi_audio_needs_pump(void) { return 0; }

/* ---- clip builder -------------------------------------------------------- *
 *
 *   RIFF AVI
 *     LIST hdrl { avih, LIST strl { strh auds, strf } }
 *     LIST movi { 00dc, 01wb, 00dc }
 */

#define FRAME_US      50000u
#define AUDIO_RATE    22050u
#define AUDIO_BYTES   8u        /* one 01wb chunk */
#define VIDEO_BYTES   16u       /* one 00dc chunk: no FLIC magic, shows as is */

static uint32_t s_at_fps, s_at_strl, s_at_strh, s_at_movi, s_at_audio;

static void put_clip_u32(uint32_t at, uint32_t v) { memcpy(s_clip + at, &v, 4); }

static uint32_t add_chunk(const char *tag, uint32_t size)
{
    uint32_t at = s_clip_len;
    memcpy(s_clip + at, tag, 4);
    put_clip_u32(at + 4, size);
    s_clip_len += RIFF_CHUNK_HEADER_BYTES;
    return at;
}

static uint32_t open_list(const char *type)
{
    uint32_t at = add_chunk("LIST", 0);
    memcpy(s_clip + s_clip_len, type, 4);
    s_clip_len += 4;
    return at;
}

static void close_list(uint32_t at)
{
    put_clip_u32(at + 4, s_clip_len - at - RIFF_CHUNK_HEADER_BYTES);
}

static void build_clip(void)
{
    memset(s_clip, 0, sizeof s_clip);
    s_clip_len = 0;
    add_chunk("RIFF", 0);
    memcpy(s_clip + s_clip_len, "AVI ", 4);
    s_clip_len += 4;

    uint32_t hdrl = open_list("hdrl");
    uint32_t avih = add_chunk("avih", 56);
    s_at_fps = avih + AVIH_DATA_FPS_US_OFFSET;
    put_clip_u32(s_at_fps, FRAME_US);
    put_clip_u32(avih + AVIH_DATA_WIDTH_OFFSET,  640);
    put_clip_u32(avih + AVIH_DATA_HEIGHT_OFFSET, 480);
    s_clip_len += 56;

    s_at_strl = open_list("strl");
    s_at_strh = add_chunk("strh", 8);
    memcpy(s_clip + s_clip_len, "auds", 4);
    s_clip_len += 8;
    uint32_t strf = add_chunk("strf", 16);
    put_clip_u32(strf + RIFF_CHUNK_HEADER_BYTES + WFE_OFF_SAMPLES_PER_SEC, AUDIO_RATE);
    s_clip_len += 16;
    close_list(s_at_strl);
    close_list(hdrl);

    s_at_movi = open_list("movi");
    add_chunk("00dc", VIDEO_BYTES);
    s_clip_len += VIDEO_BYTES;
    s_at_audio = add_chunk("01wb", AUDIO_BYTES);
    s_clip_len += AUDIO_BYTES;
    add_chunk("00dc", VIDEO_BYTES);
    s_clip_len += VIDEO_BYTES;
    close_list(s_at_movi);
}

static int play_clip(void)
{
    uint8_t *saved = g_back_shadow;
    uint8_t *frame = (uint8_t *)calloc(1, 640 * 480);
    g_back_shadow  = frame;
    s_frames_shown = 0;
    s_waited_ms    = 0;
    s_audio_rate   = 0;
    s_audio_bytes  = 0;
    int played = PlayFlicAviFile("clip");
    g_back_shadow = saved;
    free(frame);
    return played;
}

/* ---- tests --------------------------------------------------------------- */

TEST(intact_clip_plays)
{
    build_clip();
    ASSERT_EQ(play_clip(), 1);
    ASSERT_EQ(s_frames_shown, 2);
    ASSERT_EQ(s_waited_ms, 2 * FRAME_US / 1000);
    ASSERT_EQ(s_audio_rate, AUDIO_RATE);
    ASSERT_EQ(s_audio_bytes, AUDIO_BYTES);
}

/* A size of -8 brings a 32-bit offset back to the chunk it came from. */
#define SIZE_THAT_WRAPS  0xFFFFFFF8u

TEST(wrapping_chunk_size_in_header_ends_the_walk)
{
    build_clip();
    memcpy(s_clip + s_at_strl, "JUNK", 4);
    put_clip_u32(s_at_strl + 4, SIZE_THAT_WRAPS);
    ASSERT_EQ(play_clip(), 0);
    ASSERT_EQ(s_frames_shown, 0);
}

TEST(wrapping_chunk_size_in_stream_list_ends_the_list)
{
    /* Only the audio format is lost, the clip still plays. */
    build_clip();
    put_clip_u32(s_at_strh + 4, SIZE_THAT_WRAPS);
    ASSERT_EQ(play_clip(), 1);
    ASSERT_EQ(s_audio_rate, 0);
    ASSERT_EQ(s_frames_shown, 2);
}

TEST(wrapping_chunk_size_in_movi_ends_the_clip)
{
    /* The pad byte wraps 8 + 0xFFFFFFFF + 1 to a harmless-looking 8, so the
     * walk went on inside the body of the damaged chunk. As audio it asked
     * for a 4 GB buffer first. */
    build_clip();
    memcpy(s_clip + s_at_audio, "JUNK", 4);
    put_clip_u32(s_at_audio + 4, 0xFFFFFFFFu);
    ASSERT_EQ(play_clip(), 1);
    ASSERT_EQ(s_frames_shown, 1);

    memcpy(s_clip + s_at_audio, "01wb", 4);
    ASSERT_EQ(play_clip(), 1);
    ASSERT_EQ(s_frames_shown, 1);
    ASSERT_EQ(s_audio_bytes, 0);
}

TEST(oversized_movi_list_is_cut_to_the_file)
{
    build_clip();
    put_clip_u32(s_at_movi + 4, 0xFFFFFFFFu);
    ASSERT_EQ(play_clip(), 1);
    ASSERT_EQ(s_frames_shown, 2);
}

TEST(absurd_frame_time_falls_back_to_the_default)
{
    build_clip();
    put_clip_u32(s_at_fps, 0xFFFFFFFFu);
    ASSERT_EQ(play_clip(), 1);
    ASSERT_EQ(s_waited_ms, 2 * DEFAULT_FRAME_US / 1000);
}

SUITE(flic_stream)
{
    RUN_TEST(intact_clip_plays);
    RUN_TEST(wrapping_chunk_size_in_header_ends_the_walk);
    RUN_TEST(wrapping_chunk_size_in_stream_list_ends_the_list);
    RUN_TEST(wrapping_chunk_size_in_movi_ends_the_clip);
    RUN_TEST(oversized_movi_list_is_cut_to_the_file);
    RUN_TEST(absurd_frame_time_falls_back_to_the_default);
}
