/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_viewer_assets.c — pictures and catalog of the asset explorer.
 *
 * assets-explorer/src/render.c promises to show an asset the way the game
 * draws it, and catalog.c opens the game's data files. Neither is an engine
 * source, so the suite includes them; the loaders they use are linked in.
 */

#include "../assets-explorer/src/render.c"
#include "../assets-explorer/src/catalog.c"
#include "test.h"

static const char kTmpWav[] = "/tmp/WACKI-TEST-LONG.DTA";

#define MAX_FRAMES  80
#define RAW_BYTES   4096

/* An ANIM of flat 8bpp frames; frame f is filled with palette index f + 1. */
static AnimAsset s_anim;
static uint16_t  s_w[MAX_FRAMES], s_h[MAX_FRAMES], s_x[MAX_FRAMES], s_y[MAX_FRAMES];
static uint8_t  *s_px[MAX_FRAMES];
static uint8_t   s_raw[RAW_BYTES];
static uint32_t  s_raw_used;

static void anim_begin(void)
{
    memset(&s_anim, 0, sizeof s_anim);
    s_anim.off_widths  = s_w;
    s_anim.off_heights = s_h;
    s_anim.off_drawX   = s_x;
    s_anim.off_drawY   = s_y;
    s_anim.pixel_ptrs  = s_px;
    s_anim.raw_buffer  = s_raw;
    s_anim.raw_size    = sizeof s_raw;
    s_anim.kind        = ANIM_KIND_RAW;
    s_raw_used = 0;
}

static void add_frame(int x, int y, int w, int h)
{
    int f = s_anim.frame_count++;
    s_x[f] = (uint16_t)x; s_y[f] = (uint16_t)y;
    s_w[f] = (uint16_t)w; s_h[f] = (uint16_t)h;
    s_px[f] = s_raw + s_raw_used;
    memset(s_px[f], f + 1, (size_t)w * h);
    s_raw_used += (uint32_t)(w * h);
    if (w > s_anim.max_w) s_anim.max_w = (uint16_t)w;
    if (h > s_anim.max_h) s_anim.max_h = (uint16_t)h;
}

/* Under the gray ramp the red channel is the palette index; -1 = transparent. */
static int index_at(const ViewImage *img, int x, int y)
{
    const uint8_t *p = img->rgba + ((size_t)y * img->w + x) * 4;
    return p[3] ? p[0] : -1;
}

/* ---- backgrounds and palettes ------------------------------------------- */

TEST(pic_goes_over_the_active_palette_except_black)
{
    uint8_t active[PAL_BYTES], pic[PIC_HEADER_BYTES + 2] = "RAWB";
    memset(active, 50, sizeof active);
    pic[4] = 2; pic[6] = 1;                              /* 2 x 1 */
    uint8_t *own = pic + PIC_OFF_PALETTE;
    own[7 * 3] = 200;                                    /* index 7: (200, 0, 0) */
    pic[PIC_HEADER_BYTES + 0] = 7;
    pic[PIC_HEADER_BYTES + 1] = 8;                       /* black in the .pic */

    viewer_set_palette(active);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_pic(pic, sizeof pic, &img));
    static const uint8_t want[8] = { 200, 0, 0, 255,  50, 50, 50, 255 };
    ASSERT_MEMEQ(img.rgba, want, sizeof want);
    view_image_free(&img);
}

TEST(light_table_is_not_a_palette)
{
    static uint8_t lut[LUT_HEADER_BYTES + LUT_ENTRIES];
    memset(lut, 0, sizeof lut);
    lut[0] = 0x44; lut[1] = 0x04;
    lut[LUT_HEADER_BYTES + (3 + (2 << 4) + (5 << 8))] = 99;     /* r 3, g 2, b 5 */

    ASSERT_TRUE(view_pal_is_lut(lut, sizeof lut));
    ASSERT_FALSE(view_pal_is_lut(lut, PAL_BYTES));   /* a palette may start so too */

    viewer_set_palette(NULL);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_pal(lut, sizeof lut, 20, &img));
    ASSERT_EQ(img.w, LUT_SIDE);
    ASSERT_EQ(img.h, LUT_SIDE);
    ASSERT_EQ(index_at(&img, 1 * LUT_TILE + 3, 1 * LUT_TILE + 2), 99);
    view_image_free(&img);
}

/* ---- animation frames --------------------------------------------------- */

TEST(frames_share_one_canvas)
{
    anim_begin();
    add_frame(100, 50, 4, 4);
    add_frame(106, 48, 2, 3);
    viewer_set_palette(NULL);

    ViewImage a = {0}, b = {0};
    ASSERT_TRUE(view_render_anim_placed(&s_anim, 0, 1, &a));
    ASSERT_TRUE(view_render_anim_placed(&s_anim, 1, 1, &b));
    ASSERT_EQ(a.w, 8); ASSERT_EQ(a.h, 6);                /* x 100..108, y 48..54 */
    ASSERT_EQ(b.w, 8); ASSERT_EQ(b.h, 6);
    ASSERT_EQ(index_at(&a, 0, 2), 1);
    ASSERT_EQ(index_at(&a, 0, 1), -1);
    ASSERT_EQ(index_at(&b, 6, 0), 2);
    ASSERT_EQ(index_at(&b, 5, 0), -1);
    view_image_free(&a);
    view_image_free(&b);
}

TEST(blank_frame_does_not_stretch_the_canvas)
{
    anim_begin();
    add_frame(639, 479, 1, 1);
    add_frame(10, 10, 5, 5);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_anim_placed(&s_anim, 0, 1, &img));
    ASSERT_EQ(img.w, 5);
    ASSERT_EQ(img.h, 5);
    ASSERT_EQ(index_at(&img, 0, 0), -1);                 /* outside: dropped */
    view_image_free(&img);
}

TEST(icon_set_ignores_the_offsets)
{
    anim_begin();
    add_frame(134, 133, 4, 4);
    add_frame(500, 93, 4, 4);
    viewer_set_palette(NULL);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_anim_placed(&s_anim, 1, 0, &img));
    ASSERT_EQ(img.w, 4);
    ASSERT_EQ(img.h, 4);
    ASSERT_EQ(index_at(&img, 0, 0), 2);
    view_image_free(&img);
}

TEST(absurd_offsets_do_not_blow_the_canvas_up)
{
    anim_begin();
    add_frame(-32768, 0, 4, 4);
    add_frame(32767, 0, 4, 4);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_anim_placed(&s_anim, 0, 1, &img));
    ASSERT_EQ(img.w, 4);
    ASSERT_EQ(img.h, 4);
    view_image_free(&img);
}

TEST(sheet_puts_every_frame_at_its_place_in_the_cell)
{
    anim_begin();
    add_frame(0, 0, 2, 2);
    add_frame(3, 1, 2, 2);                               /* canvas 5 x 3 */
    add_frame(1, 1, 2, 2);
    viewer_set_palette(NULL);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_anim_sheet(&s_anim, 1, &img));
    ASSERT_EQ(img.w, 10);                                /* 2 x 2 cells */
    ASSERT_EQ(img.h, 6);
    ASSERT_EQ(index_at(&img, 0, 0), 1);
    ASSERT_EQ(index_at(&img, 5 + 3, 1), 2);
    ASSERT_EQ(index_at(&img, 1, 3 + 1), 3);
    view_image_free(&img);
}

TEST(wide_sheet_folds_to_fit_the_limit)
{
    anim_begin();
    for (int f = 0; f < 64; ++f) add_frame(f == 1 ? 2000 : 0, 0, 2, 2);
    ViewImage img = {0};
    ASSERT_TRUE(view_render_anim_sheet(&s_anim, 1, &img));
    ASSERT_EQ(img.w, 4 * 2002);                          /* not 8 columns */
    ASSERT_EQ(img.h, 16 * 2);
    view_image_free(&img);
}

TEST(mask_sheet_holds_all_frames)
{
    anim_begin();
    add_frame(0, 0, 8, 8);
    add_frame(300, 200, 8, 8);
    s_anim.kind = 0;
    s_anim.raw_size = s_raw_used;
    ViewImage img = {0};
    ASSERT_TRUE(view_render_mask_sheet(&s_anim, &img));
    ASSERT_EQ(img.w, 16);
    ASSERT_EQ(img.h, 8);
    ASSERT_TRUE(index_at(&img, 0, 0) >= 0);
    ASSERT_TRUE(index_at(&img, 8, 0) >= 0);
    view_image_free(&img);
}

TEST(mask_frames_may_lie_in_any_order)
{
    anim_begin();
    add_frame(0, 0, 16, 2);
    add_frame(0, 0, 16, 2);
    memset(s_raw, 0, sizeof s_raw);
    s_px[0] = s_raw + 4;                                 /* 4 bytes a frame */
    s_px[1] = s_raw;
    s_px[0][3] = 0x01;                                   /* bottom right pixel */
    s_px[1][0] = 0x80;                                   /* top left pixel */
    s_anim.kind = 0;
    s_anim.raw_size = 8;

    ViewImage a = {0}, b = {0};
    ASSERT_TRUE(view_render_mask(&s_anim, 0, &a));
    ASSERT_TRUE(view_render_mask(&s_anim, 1, &b));
    int off = index_at(&a, 0, 0), on = index_at(&a, 15, 1);
    ASSERT_NE(on, off);
    ASSERT_EQ(index_at(&b, 0, 0), on);
    ASSERT_EQ(index_at(&b, 15, 1), off);
    view_image_free(&a);
    view_image_free(&b);
}

/* ---- catalog ------------------------------------------------------------ */

TEST(bare_wav_opens_as_one_sound)
{
    static const char wav[] = "RIFF\x08\0\0\0WAVEdata";
    FILE *fp = fopen(kTmpWav, "wb");
    ASSERT_NOT_NULL(fp);
    fwrite(wav, 1, sizeof wav, fp);
    fclose(fp);

    int opened = catalog_open(kTmpWav);
    void *buf = NULL;
    uint32_t sz = 0, comp = 0, unp = 0;
    int loaded = opened && catalog_load(0, &buf, &sz);
    int sized  = opened && catalog_entry_sizes(0, &comp, &unp);
    remove(kTmpWav);

    ASSERT_TRUE(opened);
    ASSERT_EQ(catalog_count(), 1);
    ASSERT_STREQ(catalog_entry(0)->name, "WACKI-TE.WAV");
    ASSERT_EQ(catalog_entry(0)->type, AT_WAV);
    ASSERT_TRUE(loaded);
    ASSERT_EQ(sz, sizeof wav);
    ASSERT_MEMEQ(buf, wav, sizeof wav);
    ASSERT_TRUE(sized);
    ASSERT_EQ(unp, sizeof wav);
    catalog_free(buf);
    catalog_close();
    ASSERT_EQ(catalog_count(), 0);
}

SUITE(viewer_assets)
{
    RUN_TEST(pic_goes_over_the_active_palette_except_black);
    RUN_TEST(light_table_is_not_a_palette);
    RUN_TEST(frames_share_one_canvas);
    RUN_TEST(blank_frame_does_not_stretch_the_canvas);
    RUN_TEST(icon_set_ignores_the_offsets);
    RUN_TEST(absurd_offsets_do_not_blow_the_canvas_up);
    RUN_TEST(sheet_puts_every_frame_at_its_place_in_the_cell);
    RUN_TEST(wide_sheet_folds_to_fit_the_limit);
    RUN_TEST(mask_sheet_holds_all_frames);
    RUN_TEST(mask_frames_may_lie_in_any_order);
    RUN_TEST(bare_wav_opens_as_one_sound);
}
