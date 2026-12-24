/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_assets.c — ANIM / MASK / FILD header parsing.
 *
 * src/assets.c LoadAssetFromDtaBase parses the three shared-format
 * assets (3-byte magic + count + offset tables). It uses LoadFileFromDta
 * to fetch the bytes (already tested in test_archive.c) so this file
 * focuses on the parse + bbox + kind/flag_22 logic.
 *
 * Strategy: build a DTA fixture containing a hand-crafted ANIM (or
 * MASK / FILD) asset, mount it, call LoadAssetFromDtaBase, verify
 * frame_count, off_widths/heights/drawX/drawY arrays, max_w/max_h,
 * kind, flag_22, raw_buffer, raw_size, name.
 *
 * Reference: src/assets.c.
 */

#include "test.h"
#include "test_engine_stubs.h"
#include "wacki.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int   RunScriptInterpreter(uint16_t this_id, uint16_t that_id, uint8_t *bytecode);
extern void *FindUpdateRegistration(uint16_t kind, uint16_t id);
extern void  UnregisterEntityForUpdate(uint16_t kind, uint16_t id);

/* ---- DTA fixture builder (mirrors test_archive.c) ----------------------- */

static void write_pkv2_literal(uint8_t *out, const uint8_t *payload, uint32_t unp)
{
    Pkv2Header h;
    h.magic = PKV2_MAGIC;
    h.compressed_size = 12 + unp;
    h.unpacked_size   = unp;
    memcpy(out, &h, 12);
    memcpy(out + 12, payload, unp);
}

/* Build a DTA archive containing one file "ASSET.WYC" of `payload_len`
 * bytes. The compressed file is at offset 4 in the .dta.
 *
 * NOTE: PKv2 literal mode requires payload_len >= 20 AND the last byte
 * of the payload (compressed stream end) == 0. Caller must ensure
 * payload[payload_len - 1] == 0. */
static size_t build_dta_with_asset(uint8_t *out, const char *name,
                                    const uint8_t *payload,
                                    uint32_t payload_len)
{
    /* Payload must already satisfy literal-mode constraints. */
    uint32_t base = DTA_MAGIC_BASE;
    memcpy(out + 0, &base, 4);

    write_pkv2_literal(out + 4, payload, payload_len);
    uint32_t after_file = 4 + 12 + payload_len;

    uint32_t spis = DTA_MAGIC_SPIS;
    memcpy(out + after_file, &spis, 4);

    uint8_t dir[32];
    memset(dir, 0, sizeof dir);
    size_t namelen = strlen(name);
    if (namelen > DTA_NAME_LEN) namelen = DTA_NAME_LEN;
    memcpy(dir, name, namelen);
    /* Upper-case (LoadFileFromDta uppercases the key, dir already uppercase). */
    uint32_t off = 4;
    memcpy(dir + 12, &off, 4);

    write_pkv2_literal(out + after_file + 4, dir, 32);
    uint32_t after_spis = after_file + 4 + 12 + 32;

    uint32_t spis_size = 12 + 32;
    memcpy(out + after_spis, &spis_size, 4);

    return after_spis + 4;
}

static int write_file_bytes(const char *path, const void *buf, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    size_t w = fwrite(buf, 1, n, f);
    fclose(f);
    return w == n;
}

static const char kTmpDta[] = "/tmp/wacki-test-assets.dta";

/* ---- ANIM fixture builder ---------------------------------------------- *
 * ANIM layout (per docs/asset-format.md + src/assets.c):
 *   +0  DWORD magic 'ANIM' (or MASK / FILD)
 *   +4  WORD  frame_count
 *   +6  WORD  off_widths      (relative to file start)
 *   +8  WORD  off_heights
 *   +10 WORD  off_drawX
 *   +12 WORD  off_drawY
 *   +14 WORD  off_pixel_table
 *   +16 WORD  flag_22 (alpha-plane / 8bpp click select bits)
 *   ...     (gap)
 *   +0x12  width_tab[frame_count] (uint16 each)
 *   widths × heights × drawX × drawY arrays (each 2 × frame_count bytes)
 *   pixel-offset table (4 × frame_count bytes)
 *   pixel data
 *
 * For test fixtures we use 3 frames. */
static uint32_t build_anim_asset(uint8_t *out, uint32_t magic,
                                  uint16_t flag_22,
                                  uint16_t w0, uint16_t w1, uint16_t w2,
                                  uint16_t h0, uint16_t h1, uint16_t h2)
{
    /* Layout offsets within the asset. */
    uint16_t off_widths  = 0x14;     /* immediately after 0x14-byte header (4 magic + 4*2 offsets + 2 + 2) */
    uint16_t off_heights = off_widths  + 3 * 2;   /* 0x14 + 6 = 0x1A */
    uint16_t off_drawX   = off_heights + 3 * 2;   /* 0x20 */
    uint16_t off_drawY   = off_drawX   + 3 * 2;   /* 0x26 */
    uint16_t off_pixel_tab = off_drawY + 3 * 2;   /* 0x2C */
    uint16_t pixels_start  = off_pixel_tab + 3 * 4; /* 0x38 */

    /* Header */
    memcpy(out + 0, &magic, 4);
    uint16_t fc = 3;
    memcpy(out + 4,  &fc,            2);
    memcpy(out + 6,  &off_widths,    2);
    memcpy(out + 8,  &off_heights,   2);
    memcpy(out + 10, &off_drawX,     2);
    memcpy(out + 12, &off_drawY,     2);
    memcpy(out + 14, &off_pixel_tab, 2);
    memcpy(out + 16, &flag_22,       2);
    /* Bytes 0x12-0x13: padding */
    out[0x12] = 0; out[0x13] = 0;

    /* Width / height / drawX / drawY arrays */
    uint16_t ws[3] = { w0, w1, w2 };
    uint16_t hs[3] = { h0, h1, h2 };
    uint16_t dx[3] = { 0, 1, 2 };
    uint16_t dy[3] = { 10, 11, 12 };
    memcpy(out + off_widths,  ws, sizeof ws);
    memcpy(out + off_heights, hs, sizeof hs);
    memcpy(out + off_drawX,   dx, sizeof dx);
    memcpy(out + off_drawY,   dy, sizeof dy);

    /* Pixel-offset table — point each frame's pixel block past `pixels_start`. */
    uint32_t p0 = pixels_start;
    uint32_t p1 = pixels_start + 4;
    uint32_t p2 = pixels_start + 8;
    memcpy(out + off_pixel_tab + 0, &p0, 4);
    memcpy(out + off_pixel_tab + 4, &p1, 4);
    memcpy(out + off_pixel_tab + 8, &p2, 4);

    /* Fake pixel data — 4 bytes per frame, distinct fill. The loader
     * checks that a frame fits, so callers pick sizes of ≤ 4 bytes. */
    for (int i = 0; i < 4; ++i) out[pixels_start + 0 + i] = 0xA0;
    for (int i = 0; i < 4; ++i) out[pixels_start + 4 + i] = 0xB1;
    for (int i = 0; i < 4; ++i) out[pixels_start + 8 + i] = 0xC2;

    /* Total asset size. Make it 32-byte aligned for the PKv2 padding floor. */
    return pixels_start + 12;
}

/* ---- tests -------------------------------------------------------------- */

TEST(anim_header_parsed_correctly)
{
    /* Build an ANIM asset with frame_count=3, flag_22=0 (kind=2). */
    uint8_t asset[96];
    memset(asset, 0, sizeof asset);
    uint32_t asset_len = build_anim_asset(asset, ASSET_MAGIC_ANIM,
                                            /*flag_22=*/0,
                                            /*w0=*/1, /*w1=*/4, /*w2=*/2,
                                            /*h0=*/3, /*h1=*/1, /*h2=*/2);

    /* Pad to >= 20 bytes literal mode minimum and ensure last byte is 0
     * (the trailing pixel bytes are 0xC2; pad after with zeros). */
    uint8_t payload[128];
    memset(payload, 0, sizeof payload);
    memcpy(payload, asset, asset_len);
    uint32_t pl_len = asset_len < 20 ? 20 : asset_len;
    /* Need last byte = 0 → ensure we end on a zero byte. */
    payload[pl_len - 1] = 0;

    uint8_t blob[256];
    memset(blob, 0, sizeof blob);
    size_t n = build_dta_with_asset(blob, "ASSET.WYC", payload, pl_len);
    ASSERT_TRUE(write_file_bytes(kTmpDta, blob, n));

    ASSERT_EQ(OpenDtaArchiveFile(kTmpDta), 1);
    AnimAsset *a = LoadAssetFromDtaBase("ASSET.WYC");
    ASSERT_NOT_NULL(a);

    ASSERT_EQ(a->frame_count, 3);
    ASSERT_EQ(a->off_widths[0], 1);
    ASSERT_EQ(a->off_widths[1], 4);
    ASSERT_EQ(a->off_widths[2], 2);
    ASSERT_EQ(a->off_heights[0], 3);
    ASSERT_EQ(a->off_heights[1], 1);
    ASSERT_EQ(a->off_heights[2], 2);
    ASSERT_EQ(a->off_drawX[0], 0);
    ASSERT_EQ(a->off_drawX[1], 1);
    ASSERT_EQ(a->off_drawX[2], 2);
    ASSERT_EQ(a->off_drawY[0], 10);

    /* max_w / max_h = max across all frames. */
    ASSERT_EQ(a->max_w, 4);
    ASSERT_EQ(a->max_h, 3);

    /* flag_22 == 0 → kind == 2 (raw frames, NOT RLE). */
    ASSERT_EQ(a->kind, 2);
    ASSERT_EQ(a->flag_22, 0);

    /* Name was stored. */
    ASSERT_STREQ(a->name, "ASSET.WYC");

    /* Pixel pointers point at distinct fill bytes. */
    ASSERT_EQ(a->pixel_ptrs[0][0], 0xA0);
    ASSERT_EQ(a->pixel_ptrs[1][0], 0xB1);
    ASSERT_EQ(a->pixel_ptrs[2][0], 0xC2);

    FreeAsset(a);
    remove(kTmpDta);
}

TEST(anim_with_rich_flag_becomes_kind_3)
{
    /* flag_22 != 0 → kind=3 (RLE-compressed frames). */
    uint8_t asset[96];
    memset(asset, 0, sizeof asset);
    uint32_t asset_len = build_anim_asset(asset, ASSET_MAGIC_ANIM,
                                            /*flag_22=*/0x0001,
                                            8, 8, 8,
                                            8, 8, 8);
    uint8_t payload[128] = { 0 };
    memcpy(payload, asset, asset_len);
    uint32_t pl_len = asset_len < 20 ? 20 : asset_len;
    payload[pl_len - 1] = 0;

    uint8_t blob[256];
    memset(blob, 0, sizeof blob);
    size_t n = build_dta_with_asset(blob, "RICH.WYC", payload, pl_len);
    write_file_bytes(kTmpDta, blob, n);

    ASSERT_EQ(OpenDtaArchiveFile(kTmpDta), 1);
    AnimAsset *a = LoadAssetFromDtaBase("RICH.WYC");
    ASSERT_NOT_NULL(a);
    ASSERT_EQ(a->kind, 3);
    ASSERT_EQ(a->flag_22, 0x0001);

    FreeAsset(a);
    remove(kTmpDta);
}

TEST(mask_asset_has_kind_zero)
{
    /* MASK asset → kind=0, flag_22=0 (port collapses non-ANIM). */
    uint8_t asset[96];
    memset(asset, 0, sizeof asset);
    uint32_t asset_len = build_anim_asset(asset, ASSET_MAGIC_MASK,
                                            /*flag_22=*/0,
                                            5, 5, 5,
                                            4, 4, 4);
    uint8_t payload[128] = { 0 };
    memcpy(payload, asset, asset_len);
    uint32_t pl_len = asset_len < 20 ? 20 : asset_len;
    payload[pl_len - 1] = 0;

    uint8_t blob[256];
    memset(blob, 0, sizeof blob);
    size_t n = build_dta_with_asset(blob, "MASK.MSK", payload, pl_len);
    write_file_bytes(kTmpDta, blob, n);

    ASSERT_EQ(OpenDtaArchiveFile(kTmpDta), 1);
    AnimAsset *a = LoadAssetFromDtaBase("MASK.MSK");
    ASSERT_NOT_NULL(a);
    ASSERT_EQ(a->kind, 0);
    ASSERT_EQ(a->flag_22, 0);

    FreeAsset(a);
    remove(kTmpDta);
}

TEST(bad_magic_returns_null)
{
    /* Asset with valid PKv2 wrap but no recognised magic → LoadAssetFromDtaBase NULL. */
    uint8_t payload[32] = { 0 };
    /* magic = 'FAKE' (not ANIM/MASK/FILD) */
    payload[0] = 'F'; payload[1] = 'A'; payload[2] = 'K'; payload[3] = 'E';
    payload[31] = 0;

    uint8_t blob[256];
    memset(blob, 0, sizeof blob);
    size_t n = build_dta_with_asset(blob, "BAD.WYC", payload, 32);
    write_file_bytes(kTmpDta, blob, n);

    ASSERT_EQ(OpenDtaArchiveFile(kTmpDta), 1);
    AnimAsset *a = LoadAssetFromDtaBase("BAD.WYC");
    ASSERT_NULL(a);

    remove(kTmpDta);
}

TEST(missing_asset_returns_null)
{
    /* DTA mounted but the requested asset isn't in it. */
    uint8_t payload[32] = { 0 };
    payload[0] = 'A'; payload[1] = 'N'; payload[2] = 'I'; payload[3] = 'M';
    payload[31] = 0;

    uint8_t blob[256];
    memset(blob, 0, sizeof blob);
    size_t n = build_dta_with_asset(blob, "EXISTS.WYC", payload, 32);
    write_file_bytes(kTmpDta, blob, n);

    ASSERT_EQ(OpenDtaArchiveFile(kTmpDta), 1);
    AnimAsset *a = LoadAssetFromDtaBase("NOSUCH.WYC");
    ASSERT_NULL(a);

    remove(kTmpDta);
}

/* Load PAL.PAL with `size` of its bytes in the archive; all are `fill`. */
static int load_palette_of(uint32_t size, uint8_t fill, uint8_t *rgb)
{
    uint8_t payload[PALETTE_RGB_BYTES + 2];
    uint8_t blob[sizeof payload + 128] = { 0 };
    memset(payload, fill, sizeof payload);
    payload[sizeof payload - 1] = 0;             /* literal mode */
    size_t n = build_dta_with_asset(blob, "PAL.PAL", payload, sizeof payload);
    memcpy(blob + 4 + 8, &size, sizeof size);    /* the entry's unpacked size */
    write_file_bytes(kTmpDta, blob, n);

    int ok = OpenDtaArchiveFile(kTmpDta) ? LoadPaletteFromDta("PAL.PAL", rgb) : -1;
    remove(kTmpDta);
    return ok;
}

TEST(palette_needs_all_its_colours)
{
    uint8_t rgb[PALETTE_RGB_BYTES] = { 0 };

    ASSERT_EQ(load_palette_of(PALETTE_RGB_BYTES, 7, rgb), 1);
    ASSERT_EQ(rgb[0], 7);
    ASSERT_EQ(rgb[PALETTE_RGB_BYTES - 1], 7);

    /* One byte short: refused, and the colours in use stay. */
    ASSERT_EQ(load_palette_of(PALETTE_RGB_BYTES - 1, 9, rgb), 0);
    ASSERT_EQ(rgb[0], 7);
    ASSERT_EQ(LoadPaletteFromDta("NOSUCH.PAL", rgb), 0);
    ASSERT_EQ(rgb[0], 7);
}

/* The loaded file is copied, so nobody is left to free it. */
TEST(palette_file_is_freed)
{
    uint8_t rgb[PALETTE_RGB_BYTES];
    ASSERT_EQ(load_palette_of(PALETTE_RGB_BYTES, 7, rgb), 1);     /* fills the cache */
    int before = g_live_blocks;
    ASSERT_EQ(LoadPaletteFromDta("PAL.PAL", rgb), 1);
    ASSERT_EQ(g_live_blocks, before);
}

/* ---- damaged headers ----------------------------------------------------- *
 *
 * Start from a valid three-frame asset, overwrite one header or table field
 * and expect the loader to refuse the lot. All of these used to load, and
 * the first use of the asset read outside the buffer. */

#define FIX_OFF_FRAME_COUNT  4
#define FIX_OFF_WIDTH_TAB    6
#define FIX_OFF_PIX_TAB      14
#define FIX_OFF_FILD_BODY    16
#define FIX_WIDTHS           0x14
#define FIX_PIXEL_OFFSETS    0x2C
#define FIX_ASSET_BYTES      0x44

extern int g_persp_band_count;

/* Returns 1 when the patched asset loads. `patch_len` 0 = leave intact. */
static int patched_asset_loads(uint32_t magic, uint16_t flag_or_body,
                               uint32_t patch_off, uint32_t patch, size_t patch_len)
{
    uint8_t payload[FIX_ASSET_BYTES + 1] = { 0 };
    uint8_t blob[256] = { 0 };
    build_anim_asset(payload, magic, flag_or_body, 1, 4, 2, 3, 1, 2);
    memcpy(payload + patch_off, &patch, patch_len);
    size_t n = build_dta_with_asset(blob, "PATCHED.WYC", payload, sizeof payload);
    if (!write_file_bytes(kTmpDta, blob, n)) return -1;
    if (!OpenDtaArchiveFile(kTmpDta)) return -1;
    AnimAsset *a = LoadAssetFromDtaBase("PATCHED.WYC");
    int loaded = a != NULL;
    FreeAsset(a);
    remove(kTmpDta);
    return loaded;
}

TEST(intact_fixture_loads)
{
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, 0, 0, 0), 1);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 1, 0, 0, 0), 1);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_MASK, 0, 0, 0, 0), 1);
}

TEST(frame_count_past_the_tables_is_rejected)
{
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_OFF_FRAME_COUNT, 0xFFFF, 2), 0);
}

TEST(zero_frame_count_is_rejected)
{
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_OFF_FRAME_COUNT, 0, 2), 0);
}

TEST(table_offset_past_the_end_is_rejected)
{
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_OFF_WIDTH_TAB, 0xFFF0, 2), 0);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_OFF_PIX_TAB,   0xFFF0, 2), 0);
}

TEST(odd_table_offset_is_rejected)
{
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_OFF_WIDTH_TAB, FIX_WIDTHS + 1, 2), 0);
}

TEST(frame_offset_past_the_end_is_rejected)
{
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_PIXEL_OFFSETS, 0x7FFFFFF0, 4), 0);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 1, FIX_PIXEL_OFFSETS, 0x7FFFFFF0, 4), 0);
}

TEST(frame_larger_than_the_data_is_rejected)
{
    /* Raw frame 0 is 1x3; make it 640 wide. As 1bpp that is 80 bytes a row,
     * still more than the file has. An RLE frame may legitimately unpack to
     * more than its stream, but not to more pixels than an int holds. */
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 0, FIX_WIDTHS, 640, 2), 0);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_MASK, 0, FIX_WIDTHS, 640, 2), 0);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_ANIM, 1, FIX_WIDTHS, 640, 2), 1);
}

TEST(fild_band_table_past_the_end_is_rejected)
{
    /* The band count sits in the pixel area; 0x7FFF bands do not fit, a
     * negative count is nonsense, and so is a body outside the file. */
    int bands_before = g_persp_band_count;
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_FILD, 0x40, 0x40, 0x7FFF, 2), 0);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_FILD, 0x40, 0x40, 0xFFFF, 2), 0);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_FILD, 0, FIX_OFF_FILD_BODY, 0xFFF0, 2), 0);
    ASSERT_EQ(g_persp_band_count, bands_before);
    ASSERT_EQ(patched_asset_loads(ASSET_MAGIC_FILD, 0x40, 0x40, 0, 2), 1);
}

/* Op 0x2D files the asset under the id in the script, also when that id is
 * 0x28, which most other ops read as "this". */
TEST(script_load_keeps_id_0x28)
{
    enum { THIS_ID = 0x94, PROP_ID = 0x28, KIND_ASSET = 1 };
    uint8_t asset[96] = { 0 };
    uint32_t asset_len = build_anim_asset(asset, ASSET_MAGIC_ANIM, 0,
                                          1, 4, 2, 3, 1, 2);
    asset[asset_len - 1] = 0;
    uint8_t blob[256] = { 0 };
    size_t n = build_dta_with_asset(blob, "ASSET.WYC", asset, asset_len);
    ASSERT_TRUE(write_file_bytes(kTmpDta, blob, n));
    ASSERT_EQ(OpenDtaArchiveFile(kTmpDta), 1);

    /* Header, id, the file name in place, then END. */
    uint16_t prog[10] = { 0x2D | (4u << 8), PROP_ID };
    memcpy(&prog[2], "ASSET.WYC", sizeof "ASSET.WYC");
    prog[8] = 0x55 | (1u << 8);
    UnregisterEntityForUpdate(KIND_ASSET, 0xFFFF);
    RunScriptInterpreter(THIS_ID, 0, (uint8_t *)prog);

    AnimAsset *a        = FindUpdateRegistration(KIND_ASSET, PROP_ID);
    void      *misfiled = FindUpdateRegistration(KIND_ASSET, THIS_ID);
    UnregisterEntityForUpdate(KIND_ASSET, 0xFFFF);
    remove(kTmpDta);
    ASSERT_NOT_NULL(a);
    ASSERT_NULL(misfiled);
    FreeAsset(a);
}

SUITE(assets)
{
    RUN_TEST(anim_header_parsed_correctly);
    RUN_TEST(anim_with_rich_flag_becomes_kind_3);
    RUN_TEST(mask_asset_has_kind_zero);
    RUN_TEST(bad_magic_returns_null);
    RUN_TEST(missing_asset_returns_null);
    RUN_TEST(palette_needs_all_its_colours);
    RUN_TEST(palette_file_is_freed);
    RUN_TEST(intact_fixture_loads);
    RUN_TEST(frame_count_past_the_tables_is_rejected);
    RUN_TEST(zero_frame_count_is_rejected);
    RUN_TEST(table_offset_past_the_end_is_rejected);
    RUN_TEST(odd_table_offset_is_rejected);
    RUN_TEST(frame_offset_past_the_end_is_rejected);
    RUN_TEST(frame_larger_than_the_data_is_rejected);
    RUN_TEST(fild_band_table_past_the_end_is_rejected);
    RUN_TEST(script_load_keeps_id_0x28);
}
