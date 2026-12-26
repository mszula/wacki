/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_viewer_vflic.c — AVI demuxer of the asset viewer.
 *
 * assets-explorer/src/vflic.c walks the same container as src/flic.c but
 * indexes the whole file at once. It is not an engine source, so the suite
 * includes it; its only engine dependency, the frame decoder, is linked in.
 *
 * Run `make test-asan` too: the audio case is a heap overflow that a plain
 * build may survive.
 */

#include "../assets-explorer/src/vflic.c"
#include "test.h"

static const char kTmpAvi[] = "/tmp/wacki-test-vflic.avi";

#define CLIP_AUDIO_BYTES  65500u     /* just under AUDIO_START_BYTES */
#define CLIP_VIDEO_BYTES  16384u     /* more than the audio buffer has left */

static uint8_t *s_avi;
static uint32_t s_avi_len;
static uint32_t s_at_strl, s_at_audio, s_at_last;

static void put32(uint32_t at, uint32_t v)
{
    for (int i = 0; i < 4; ++i) s_avi[at + i] = (uint8_t)(v >> (8 * i));
}

static uint32_t add_chunk(const char *tag, uint32_t size)
{
    uint32_t at = s_avi_len;
    memcpy(s_avi + at, tag, 4);
    put32(at + 4, size);
    s_avi_len += CHUNK_HEADER_BYTES + size;
    return at;
}

/* LIST hdrl { avih, LIST strl {} }, LIST movi { 01wb, 00dc, 00dc }. A LIST is
 * added empty (its 4-byte type) and gets its size once its body is there. */
static void build_avi(void)
{
    s_avi     = (uint8_t *)calloc(1, 256 + CLIP_AUDIO_BYTES + 2 * CLIP_VIDEO_BYTES);
    s_avi_len = 0;
    add_chunk("RIFF", 4);
    memcpy(s_avi + 8, "AVI ", 4);

    uint32_t hdrl = add_chunk("LIST", 4);
    memcpy(s_avi + hdrl + CHUNK_HEADER_BYTES, "hdrl", 4);
    uint32_t avih = add_chunk("avih", 56);
    put32(avih + CHUNK_HEADER_BYTES + AVIH_FPS_US, 100000);
    put32(avih + CHUNK_HEADER_BYTES + AVIH_WIDTH,  640);
    put32(avih + CHUNK_HEADER_BYTES + AVIH_HEIGHT, 480);
    s_at_strl = add_chunk("LIST", 4);
    memcpy(s_avi + s_at_strl + CHUNK_HEADER_BYTES, "strl", 4);
    put32(hdrl + 4, s_avi_len - hdrl - CHUNK_HEADER_BYTES);

    uint32_t movi = add_chunk("LIST", 4);
    memcpy(s_avi + movi + CHUNK_HEADER_BYTES, "movi", 4);
    s_at_audio = add_chunk("01wb", CLIP_AUDIO_BYTES);
    add_chunk("00dc", CLIP_VIDEO_BYTES);
    s_at_last = add_chunk("00dc", CLIP_VIDEO_BYTES);
    put32(movi + 4, s_avi_len - movi - CHUNK_HEADER_BYTES);
}

/* Write the clip out, free it and open it with the viewer's demuxer. */
static VFlic *open_avi(void)
{
    FILE *f = fopen(kTmpAvi, "wb");
    if (f) { fwrite(s_avi, 1, s_avi_len, f); fclose(f); }
    free(s_avi);
    VFlic *vf = vflic_open(kTmpAvi);
    remove(kTmpAvi);
    return vf;
}

TEST(viewer_opens_intact_clip)
{
    build_avi();
    VFlic *vf = open_avi();
    ASSERT_NOT_NULL(vf);
    ASSERT_EQ(vflic_frame_count(vf), 2);
    ASSERT_EQ(vflic_audio_len(vf), CLIP_AUDIO_BYTES);
    vflic_close(vf);
}

TEST(viewer_rejects_audio_chunk_that_wraps_the_length)
{
    /* 65500 + size wraps to 1000: the old check saw room in the 64 KB buffer
     * and read the rest of the file past its end. */
    build_avi();
    put32(s_at_last, 0x62773130u);                          /* "01wb" */
    put32(s_at_last + 4, 0u - CLIP_AUDIO_BYTES + 1000u);
    VFlic *vf = open_avi();
    ASSERT_NOT_NULL(vf);
    ASSERT_EQ(vflic_frame_count(vf), 1);
    ASSERT_EQ(vflic_audio_len(vf), CLIP_AUDIO_BYTES);
    ASSERT_TRUE(vf->audio_len <= vf->audio_cap);
    vflic_close(vf);
}

TEST(viewer_stops_at_audio_chunk_larger_than_the_file)
{
    /* The buffer size was doubled until it reached 3 GB, which 32 bits
     * cannot do: it wrapped to 0 and stayed there. */
    build_avi();
    put32(s_at_audio + 4, 0xC0000000u);
    ASSERT_NULL(open_avi());                                /* no frame left */
}

TEST(viewer_stops_at_frame_past_the_end)
{
    build_avi();
    put32(s_at_last + 4, 0xFFFFFFF8u);
    VFlic *vf = open_avi();
    ASSERT_NOT_NULL(vf);
    ASSERT_EQ(vflic_frame_count(vf), 1);
    vflic_close(vf);
}

TEST(viewer_survives_wrapping_size_in_header)
{
    build_avi();
    put32(s_at_strl + 4, 0xFFFFFFF8u);
    VFlic *vf = open_avi();
    ASSERT_NOT_NULL(vf);
    ASSERT_EQ(vflic_frame_count(vf), 2);
    vflic_close(vf);
}

SUITE(viewer_vflic)
{
    RUN_TEST(viewer_opens_intact_clip);
    RUN_TEST(viewer_rejects_audio_chunk_that_wraps_the_length);
    RUN_TEST(viewer_stops_at_audio_chunk_larger_than_the_file);
    RUN_TEST(viewer_stops_at_frame_past_the_end);
    RUN_TEST(viewer_survives_wrapping_size_in_header);
}
