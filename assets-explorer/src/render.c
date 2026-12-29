/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * assets-explorer/src/render.c — asset → RGBA (see render.h).
 *
 * Paletted assets are 8bpp; we map each index through a viewer-held 256-colour
 * palette. .pal triplets are stored R,G,B (the engine's present path proves it:
 * video_sdl.c maps e[0]→R,e[1]→G,e[2]→B; docs §7's "BGR" was wrong). ANIM frames
 * come from the engine's real loaders —
 * kind 3 (RLE) is decoded with the engine's DepackRleFrame, kind 2 is already
 * flat 8bpp. */

#include "render.h"

#include "wacki/types.h"   /* AnimAsset */
#include "wacki/api.h"     /* DepackRleFrame */

#include <stdlib.h>
#include <string.h>

#define PAL_BYTES        768
#define PIC_OFF_PALETTE  8     /* 256 RGB triplets, right after the size */
#define PIC_HEADER_BYTES 0x308
#define ANIM_KIND_RAW    2     /* flat 8bpp frames */
#define ANIM_KIND_RICH   3     /* RLE-compressed frames */
#define MAX_DIM          8192  /* sanity ceiling on any single image axis */

/* The other format under .pal: a ready RGB12 -> palette index table for the
 * light on sprites (docs/asset-format.md §7). */
#define LUT_MAGIC        0x444u
#define LUT_HEADER_BYTES 8
#define LUT_ENTRIES      4096  /* 4 bits per channel */
#define LUT_TILE         16    /* R across, G down; one tile per B */
#define LUT_TILES_ACROSS 4
#define LUT_SIDE         (LUT_TILE * LUT_TILES_ACROSS)

static uint8_t s_pal[PAL_BYTES];
static int     s_has_pal = 0;

void viewer_set_palette(const uint8_t *pal768)
{
    if (pal768) {
        memcpy(s_pal, pal768, PAL_BYTES);
        s_has_pal = 1;
    } else {
        for (int i = 0; i < 256; ++i)
            s_pal[i * 3] = s_pal[i * 3 + 1] = s_pal[i * 3 + 2] = (uint8_t)i;
        s_has_pal = 0;
    }
}

int viewer_has_palette(void) { return s_has_pal; }

/* One paletted index → RGBA. .pal triplets are R,G,B — verified against the
 * engine's own present path (video_sdl.c: e[0]→R, e[1]→G, e[2]→B). The docs'
 * "BGR" claim (§7) was wrong, same as the PIC header (§6). */
static void put_indexed(const uint8_t *pal, uint8_t idx, int transparent_idx0,
                        uint8_t *out)
{
    if (transparent_idx0 && idx == 0) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    out[0] = pal[idx * 3 + 0];   /* R */
    out[1] = pal[idx * 3 + 1];   /* G */
    out[2] = pal[idx * 3 + 2];   /* B */
    out[3] = 255;
}

static int alloc_img(ViewImage *out, int w, int h)
{
    if (w <= 0 || h <= 0 || w > MAX_DIM || h > MAX_DIM) return 0;
    out->rgba = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
    if (!out->rgba) return 0;
    out->w = w;
    out->h = h;
    return 1;
}

static void blit_indexed(const uint8_t *pal, const uint8_t *px, int w, int h,
                         int transparent_idx0, ViewImage *out)
{
    size_t n = (size_t)w * (size_t)h;
    for (size_t i = 0; i < n; ++i)
        put_indexed(pal, px[i], transparent_idx0, out->rgba + i * 4);
}

int view_render_anim_frame(struct AnimAsset *a, int f, ViewImage *out)
{
    if (!a || !a->pixel_ptrs || f < 0 || f >= a->frame_count) return 0;
    /* Only the two pixel kinds; a 1bpp mask atlas (kind 0) isn't a sprite. */
    if (a->kind != ANIM_KIND_RAW && a->kind != ANIM_KIND_RICH) return 0;

    int w = a->off_widths[f];
    int h = a->off_heights[f];
    if (!alloc_img(out, w, h)) return 0;

    const uint8_t *src = a->pixel_ptrs[f];
    if (a->kind == ANIM_KIND_RICH) {
        uint8_t *tmp = (uint8_t *)malloc((size_t)w * (size_t)h);
        if (!tmp) { free(out->rgba); out->rgba = NULL; return 0; }
        DepackRleFrame(src, AnimFrameRleSrcLen(a, src), tmp, w * h);
        blit_indexed(s_pal, tmp, w, h, 1, out);
        free(tmp);
    } else {
        blit_indexed(s_pal, src, w, h, 1, out);
    }
    return 1;
}

/* ---- frames on a shared canvas ------------------------------------------- *
 *
 * Every frame is cropped to its own content and carries the screen position the
 * game draws it at. Shown one by one they jump and change size, so preview, GIF
 * and sprite-sheet lay them out on one canvas that covers all of them. */

typedef struct { int x, y, w, h; } ViewBox;

/* 1x1 frames are blanks ("nothing to show now"), often parked in a corner of
 * the screen. They must not stretch the canvas. */
static int frame_is_blank(const struct AnimAsset *a, int f)
{
    return a->off_widths[f] <= 1 && a->off_heights[f] <= 1;
}

static ViewBox anim_canvas(const struct AnimAsset *a, int placed)
{
    ViewBox corner = { 0, 0, a->max_w, a->max_h };
    if (!placed || !a->off_drawX || !a->off_drawY) return corner;

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, seen = 0;
    for (int f = 0; f < a->frame_count; ++f) {
        if (frame_is_blank(a, f)) continue;
        int x = (int16_t)a->off_drawX[f], r = x + a->off_widths[f];
        int y = (int16_t)a->off_drawY[f], b = y + a->off_heights[f];
        if (!seen || x < x0) x0 = x;
        if (!seen || y < y0) y0 = y;
        if (!seen || r > x1) x1 = r;
        if (!seen || b > y1) y1 = b;
        seen = 1;
    }
    /* Only blanks, or offsets no screen could hold: a damaged table. */
    if (!seen || x1 - x0 > MAX_DIM || y1 - y0 > MAX_DIM) return corner;
    return (ViewBox){ x0, y0, x1 - x0, y1 - y0 };
}

/* Copy `src` into `dst` at (dx, dy), clipped to the cell (cx, cy, cw, ch). */
static void copy_clipped(const ViewImage *src, ViewImage *dst, int dx, int dy,
                         ViewBox cell)
{
    int x0 = dx > cell.x ? dx : cell.x;
    int x1 = dx + src->w < cell.x + cell.w ? dx + src->w : cell.x + cell.w;
    if (x0 >= x1) return;
    for (int y = 0; y < src->h; ++y) {
        int ty = dy + y;
        if (ty < cell.y || ty >= cell.y + cell.h) continue;
        memcpy(dst->rgba + ((size_t)ty * dst->w + x0) * 4,
               src->rgba + ((size_t)y * src->w + (x0 - dx)) * 4,
               (size_t)(x1 - x0) * 4);
    }
}

/* Draw frame `f` into the cell of `out` whose corner is (cx, cy). */
static void draw_frame_in_cell(struct AnimAsset *a, int f, ViewBox canvas, int placed,
                               ViewImage *out, int cx, int cy)
{
    ViewImage img = {0};
    if (!view_render_anim_frame(a, f, &img)) return;
    int dx = cx, dy = cy;
    if (placed && a->off_drawX && a->off_drawY) {
        /* A blank frame may lie outside the canvas; clipping drops it. */
        dx += (int16_t)a->off_drawX[f] - canvas.x;
        dy += (int16_t)a->off_drawY[f] - canvas.y;
    }
    copy_clipped(&img, out, dx, dy, (ViewBox){ cx, cy, canvas.w, canvas.h });
    view_image_free(&img);
}

int view_render_anim_placed(struct AnimAsset *a, int f, int placed, ViewImage *out)
{
    if (!a || !a->pixel_ptrs || f < 0 || f >= a->frame_count) return 0;
    if (a->kind != ANIM_KIND_RAW && a->kind != ANIM_KIND_RICH) return 0;

    ViewBox canvas = anim_canvas(a, placed);
    if (!alloc_img(out, canvas.w, canvas.h)) return 0;
    memset(out->rgba, 0, (size_t)canvas.w * canvas.h * 4);
    draw_frame_in_cell(a, f, canvas, placed, out, 0, 0);
    return 1;
}

/* Square-ish grid of `n` cells, narrowed until it fits the image ceiling. */
static int sheet_columns(int n, int cell_w)
{
    int cols = 1;
    while (cols * cols < n) ++cols;
    while (cols > 1 && cols * cell_w > MAX_DIM) --cols;
    return cols;
}

int view_render_anim_sheet(struct AnimAsset *a, int placed, ViewImage *out)
{
    if (!a || a->frame_count == 0) return 0;
    if (a->kind != ANIM_KIND_RAW && a->kind != ANIM_KIND_RICH) return 0;
    ViewBox canvas = anim_canvas(a, placed);
    if (canvas.w <= 0 || canvas.h <= 0) return 0;

    int n    = a->frame_count;
    int cols = sheet_columns(n, canvas.w);
    int rows = (n + cols - 1) / cols;
    if (!alloc_img(out, cols * canvas.w, rows * canvas.h)) return 0;
    memset(out->rgba, 0, (size_t)out->w * out->h * 4);      /* transparent grid */

    for (int i = 0; i < n; ++i)
        draw_frame_in_cell(a, i, canvas, placed, out,
                           (i % cols) * canvas.w, (i / cols) * canvas.h);
    return 1;
}

int view_render_mask(struct AnimAsset *a, int f, ViewImage *out)
{
    if (!a || !a->pixel_ptrs || f < 0 || f >= a->frame_count) return 0;
    int w = a->off_widths[f], h = a->off_heights[f];
    if (w <= 0 || h <= 0) return 0;
    if (!alloc_img(out, w, h)) return 0;

    /* 1 bit per pixel, the top bit on the left. Frames need not lie in file
     * order, so the only limit is the end of the buffer. */
    const uint8_t *px = a->pixel_ptrs[f];
    long avail  = (long)((const uint8_t *)a->raw_buffer + a->raw_size - px);
    int  stride = (w + 7) / 8;

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            long at  = (long)y * stride + x / 8;
            int  set = at < avail && (px[at] & (0x80 >> (x & 7))) != 0;
            uint8_t *o = out->rgba + ((size_t)y * w + x) * 4;
            if (set) { o[0] = 120; o[1] = 220; o[2] = 140; o[3] = 255; }  /* region */
            else     { o[0] = 24;  o[1] = 24;  o[2] = 30;  o[3] = 255; }  /* backdrop */
        }
    }
    return 1;
}

int view_render_mask_sheet(struct AnimAsset *a, ViewImage *out)
{
    if (!a || a->frame_count == 0 || a->max_w <= 0 || a->max_h <= 0) return 0;
    int n    = a->frame_count;
    int cols = sheet_columns(n, a->max_w);
    int rows = (n + cols - 1) / cols;
    if (!alloc_img(out, cols * a->max_w, rows * a->max_h)) return 0;
    memset(out->rgba, 0, (size_t)out->w * out->h * 4);

    for (int i = 0; i < n; ++i) {
        ViewImage img = {0};
        if (!view_render_mask(a, i, &img)) continue;
        ViewBox cell = { (i % cols) * a->max_w, (i / cols) * a->max_h,
                         a->max_w, a->max_h };
        copy_clipped(&img, out, cell.x, cell.y, cell);
        view_image_free(&img);
    }
    return 1;
}

/* The palette a .pic is shown in: its own entries over the active ones. Black
 * entries are placeholders and keep the active colour, exactly as the engine's
 * MergePalette does (src/anim/paint_primitives.c). */
static void merge_pic_palette(const uint8_t *embedded, uint8_t *out)
{
    memcpy(out, s_pal, PAL_BYTES);
    for (int i = 0; i < PAL_BYTES; i += 3)
        if (embedded[i] | embedded[i + 1] | embedded[i + 2])
            memcpy(out + i, embedded + i, 3);
}

int view_render_pic(const void *blob, uint32_t sz, ViewImage *out)
{
    if (!blob || sz < PIC_HEADER_BYTES + 1) return 0;
    const uint8_t *b = (const uint8_t *)blob;
    /* Leading 4 bytes are the "RAWB" magic; width is u16 @4, height u16 @6
     * (the engine's paint_rawb_pic reads it the same way). Pixels are flat
     * 8bpp at 0x308. NOTE: docs/asset-format.md §6 wrongly listed w@0/h@2. */
    int w = b[4] | (b[5] << 8);
    int h = b[6] | (b[7] << 8);
    if ((uint64_t)PIC_HEADER_BYTES + (uint64_t)w * (uint64_t)h > sz) return 0;
    if (!alloc_img(out, w, h)) return 0;
    uint8_t pal[PAL_BYTES];
    merge_pic_palette(b + PIC_OFF_PALETTE, pal);
    blit_indexed(pal, b + PIC_HEADER_BYTES, w, h, 0, out);   /* opaque background */
    return 1;
}

int view_pal_is_lut(const void *blob, uint32_t sz)
{
    if (!blob || sz < LUT_HEADER_BYTES + LUT_ENTRIES) return 0;
    const uint8_t *b = (const uint8_t *)blob;
    return (b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24) == LUT_MAGIC;
}

/* The table as colours: which entry of the active palette stands in for each
 * of the 4096 RGB12 colours. */
static int render_lut(const uint8_t *table, ViewImage *out)
{
    if (!alloc_img(out, LUT_SIDE, LUT_SIDE)) return 0;
    for (int i = 0; i < LUT_ENTRIES; ++i) {
        int r = i & 15, g = (i >> 4) & 15, b = i >> 8;
        int x = (b % LUT_TILES_ACROSS) * LUT_TILE + r;
        int y = (b / LUT_TILES_ACROSS) * LUT_TILE + g;
        put_indexed(s_pal, table[i], 0, out->rgba + (y * LUT_SIDE + x) * 4);
    }
    return 1;
}

int view_render_pal(const void *blob, uint32_t sz, int cell, ViewImage *out)
{
    if (!blob || sz < PAL_BYTES) return 0;
    if (cell < 2) cell = 18;
    const uint8_t *p = (const uint8_t *)blob;
    if (view_pal_is_lut(blob, sz)) return render_lut(p + LUT_HEADER_BYTES, out);
    int w = 16 * cell, h = 16 * cell;
    if (!alloc_img(out, w, h)) return 0;

    for (int cy = 0; cy < 16; ++cy) {
        for (int cx = 0; cx < 16; ++cx) {
            int idx = cy * 16 + cx;
            uint8_t r = p[idx * 3 + 0], g = p[idx * 3 + 1], bl = p[idx * 3 + 2];
            for (int y = 0; y < cell; ++y) {
                for (int x = 0; x < cell; ++x) {
                    uint8_t *o = out->rgba + ((size_t)(cy * cell + y) * w
                                             + (cx * cell + x)) * 4;
                    if (x == 0 || y == 0) {        /* 1px grid line */
                        o[0] = o[1] = o[2] = 40; o[3] = 255;
                    } else {
                        o[0] = r; o[1] = g; o[2] = bl; o[3] = 255;
                    }
                }
            }
        }
    }
    return 1;
}

void view_image_free(ViewImage *img)
{
    if (img && img->rgba) { free(img->rgba); img->rgba = NULL; }
}
