/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/actor/render.c — entity z-sorted render walk + walk-behind mask.
 *
 * Once per frame, after the per-entity VM has updated every entity's
 * position/frame, EntityRenderAll:
 *
 * 1. Collects all entities into a working pointer array
 * 2. Sorts them by foot_y (lower foot = drawn first = behind)
 * 3. Walks back-to-front blitting each into the back buffer
 *
 * Special cases the walk handles inline:
 *
 * - One-shot BG blit (flags 0x40 | 0x20): paints opaquely and clears
 * bit 0x20 so subsequent frames skip. Used for room-background
 * sprites in komnaty whose .pic is a 1×1 palette stub.
 *
 * - Walk-behind masks (op 0x2E) sit in the same list but are never drawn
 * and take no part in the sort: they only cut their shape out of the
 * sprites behind them (see "walk-behind masks" below).
 *
 * - Perspective-scaled sprites (+0x58 ≠ 0/100): blit at scaled size,
 * and recompute drawn position from anchor + scaled atlas hot-spot
 * so the foot stays put across scale changes.
 *
 * - Lit sprites (flag 0x10) take the colour of the room's light sources
 * before they are drawn (see "positional light" below).
 */

#include "wacki.h"
#include "internal.h"

#include <SDL.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- entity primary-flag bits at +0x08 ----------------------------- */

/* ---- entity state-flag bits at +0x3A ------------------------------- */

/* ---- field offsets used here ---------------------------------------- */

/* ---- z-sort settings ------------------------------------------------ */
/* Same as the entity list's own cap (ENT_LIST_CAP in list.c): whatever is
 * in the list gets drawn. */
#define MAX_RENDER_ENTITIES   256

/* AnimAsset.kind: a .msk / .fld is a 1bpp shape with nothing to draw, the
 * frames of an RLE sprite are packed. */
#define ATLAS_KIND_SHAPE        0
#define ATLAS_KIND_RLE          3

/* ---- viewport off-screen guard (generous on every edge so mid-
 * flight off-screen sprites still render their tail). The left/top
 * pads were absent originally — that asymmetry caused near-edge
 * actors to flicker, because each animation frame's tight bbox has
 * slightly different width/draw-offset and the boundary kept
 * crossing the unpadded `dx+fw <= 0` test. Matching the right/bottom
 * margins absorbs the per-frame bbox swing (~30 px worst-case). */
#define VIEWPORT_LEFT_PAD      200
#define VIEWPORT_TOP_PAD       200
#define VIEWPORT_RIGHT_PAD     200
#define VIEWPORT_BOTTOM_PAD    200

/* ---- depth-sort comparator ----------------------------------------- *
 *
 * Sorts entities by their cached foot_y at +0x26 (= drawn_y + height),
 * computed by the per-entity VM post-exec block. Lower foot = farther
 * from camera = drawn first.
 *
 * Fallback to the anchor Y at +0x24 when +0x26 hasn't been set yet
 * (freshly-spawned entities before their first VM tick, or entities
 * carrying the "no foot bake" flag). Without the fallback, fresh
 * sprites would all sort to position 0 and overdraw incorrectly. */
static int cmp_entity_y(const void *a, const void *b)
{
    Entity *ea = *(Entity *const *)a;
    Entity *eb = *(Entity *const *)b;

    int ay = (int)EOFF(ea, ENT_OFF_FOOT_Y, int16_t);
    int by = (int)EOFF(eb, ENT_OFF_FOOT_Y, int16_t);
    if (ay == 0) ay = (int)EOFF(ea, ENT_OFF_ANCHOR_Y, int16_t);
    if (by == 0) by = (int)EOFF(eb, ENT_OFF_ANCHOR_Y, int16_t);
    return ay - by;
}

/* ---- one-shot BG sprite (flag 0x40 | 0x20) -------------------------- *
 *
 * Fires once after a flag-0x60 entity (or a per-entity fade bake) reaches
 * a frame: paints the current frame to the backbuffer and clears the
 * pending bit so it doesn't repaint. The pixels are also handed to
 * SaveSceneBgAtlas, which accumulates them into the persistent bake layer
 * so the per-frame BG repaint re-applies them — that's how a stub .pic's
 * real background, the airlock door, and the card-reader props all stay
 * painted after their source entity is destroyed. */
static void paint_oneshot_bg(Entity *e, uint16_t flags, AnimAsset *atlas)
{
    enum { ATLAS_KIND_RAW = 2 };     /* AnimAsset.kind: plain 8bpp frames */

    if (!atlas || !atlas->frame_count || !atlas->pixel_ptrs) return;
    /* The pixels are copied as they are. A mask gets here when the picture
     * failed to load and the spawn found the mask under the same id. */
    if (atlas->kind != ATLAS_KIND_RAW) return;

    uint16_t f = EOFF(e, ENT_OFF_FRAME, uint16_t);
    if (f >= atlas->frame_count) f = 0;

    uint8_t *px = atlas->pixel_ptrs[f];
    if (!px) return;

    uint16_t fw = atlas->off_widths [f];
    uint16_t fh = atlas->off_heights[f];
    int16_t  bx = (int16_t)EOFF(e, ENT_OFF_DRAWN_X, int16_t);
    int16_t  by = (int16_t)EOFF(e, ENT_OFF_DRAWN_Y, int16_t);

    PaintImageToBackbuffer(bx, by, fw, fh, px);
    EOFF(e, 8, uint16_t) = (uint16_t)(flags & ~(uint16_t)EFLAG_ONESHOT_BG_PEND);
    /* No mid-frame FlushFrameToPrimary here — it used to present a
     * half-built frame the moment a one-shot-BG entity painted itself,
     * which broke frame atomicity. Z-sorted entities drawn AFTER this
     * one (typically the foreground actors) were missing in the
     * intermediate present, then reappeared on the outer flush at the
     * end of the render pass. Visible result: actors and overlapping
     * animated assets flickered every time a background asset
     * advanced its animation frame. The outer FlushFrameToPrimary at
     * the end of paint_frame already presents the complete buffer. */

    /* Accumulate into the persistent bake layer so the overlay survives
     * the per-frame .pic repaint. Unconditional, matching the original's
     * un-gated BG-page accumulation: the layer holds every bake (stub-pic
     * background, narrow scene props like the airlock door), so there's no
     * single slot to protect and no size gate to drop small props. */
    SaveSceneBgAtlas(bx, by, fw, fh, px);
}

/* ---- walk-behind masks --------------------------------------------- *
 *
 * A mask is a piece of scenery that is painted into the room background
 * but stands nearer than some of the sprites. It has a depth (+0x12), an
 * on/off flag and a shape. A sprite with EFLAG_CUT_BY_MASKS loses the
 * pixels that lie under an active mask with a larger depth than its own,
 * so whatever was drawn before it shows through there: the background, or
 * a sprite that stands even farther away.
 *
 * NOTE: the original cuts the pixels out of the entity's own bitmap once
 * per tick and draws the result. The port draws atlas frames directly, so
 * it draws the whole sprite and then puts the covered pixels back. */

typedef struct ScreenRect { int x0, y0, x1, y1; } ScreenRect;   /* x1/y1 excluded */

/* Backbuffer as it was before the current sprite, screen-sized; only the
 * sprite's own rectangle is valid. */
static uint8_t *s_behind;
static int      s_behind_size;

static ScreenRect rect_intersect(ScreenRect a, ScreenRect b)
{
    if (b.x0 > a.x0) a.x0 = b.x0;
    if (b.y0 > a.y0) a.y0 = b.y0;
    if (b.x1 < a.x1) a.x1 = b.x1;
    if (b.y1 < a.y1) a.y1 = b.y1;
    return a;
}

static int rect_is_empty(ScreenRect r) { return r.x0 >= r.x1 || r.y0 >= r.y1; }

static ScreenRect entity_rect(int x, int y, int w, int h)
{
    ScreenRect r = { x, y, x + w, y + h };
    return r;
}

/* The part of `area` the mask can hide from a sprite at `depth`; empty if
 * the mask is switched off or stands farther away. */
static ScreenRect mask_reach(const Entity *mask, int16_t depth, ScreenRect area)
{
    ScreenRect none = { 0, 0, 0, 0 };
    if (!(EOFF(mask, ENT_OFF_PIXELS_SLOT, uint16_t) & MASK_FLAG_ACTIVE)) return none;
    if (EOFF(mask, ENT_OFF_CLICK_FOOT_Y, int16_t) <= depth)              return none;
    return rect_intersect(area, entity_rect(EOFF(mask, ENT_OFF_DRAWN_X, int16_t),
                                            EOFF(mask, ENT_OFF_DRAWN_Y, int16_t),
                                            EOFF(mask, ENT_OFF_WIDTH,   uint16_t),
                                            EOFF(mask, ENT_OFF_HEIGHT,  uint16_t)));
}

/* Remember what is on screen under a sprite about to be drawn. Returns 0
 * when no mask reaches the sprite, so there will be nothing to put back. */
static int save_behind_sprite(Entity *const *masks, int n_masks,
                              int16_t depth, ScreenRect area)
{
    int reached = 0;
    for (int i = 0; i < n_masks && !reached; ++i)
        reached = !rect_is_empty(mask_reach(masks[i], depth, area));
    if (!reached || !g_back_shadow) return 0;

    int need = (int)g_screen_w * g_screen_h;
    if (need > s_behind_size) {
        free(s_behind);
        s_behind      = (uint8_t *)malloc((size_t)need);
        s_behind_size = s_behind ? need : 0;
        if (!s_behind) return 0;
    }
    for (int y = area.y0; y < area.y1; ++y) {
        size_t at = (size_t)y * g_screen_w + area.x0;
        memcpy(s_behind + at, g_back_shadow + at, (size_t)(area.x1 - area.x0));
    }
    return 1;
}

/* Put back the saved pixels wherever `mask` covers them. */
static void uncover_behind_mask(const Entity *mask, ScreenRect r)
{
    const uint8_t *shape = (const uint8_t *)ent_ptr_resolve(
        EOFF(mask, ENT_OFF_PIXEL_SLOT_ALT, uint32_t));
    int kind = EOFF(mask, ENT_OFF_PIXELS_SLOT, uint16_t) & (uint16_t)~MASK_FLAG_ACTIVE;
    int mx   = EOFF(mask, ENT_OFF_DRAWN_X, int16_t);
    int my   = EOFF(mask, ENT_OFF_DRAWN_Y, int16_t);
    int mw   = EOFF(mask, ENT_OFF_WIDTH,   uint16_t);
    if (!shape && kind != MASK_SHAPE_BBOX) return;

    for (int y = r.y0; y < r.y1; ++y) {
        uint8_t       *dst = g_back_shadow + (size_t)y * g_screen_w;
        const uint8_t *src = s_behind      + (size_t)y * g_screen_w;

        if (kind == MASK_SHAPE_1BPP) {
            const uint8_t *bits = shape + (size_t)(y - my) * ((mw + 7) / 8);
            for (int x = r.x0; x < r.x1; ++x) {
                int c = x - mx;
                if (bits[c >> 3] & (0x80u >> (c & 7))) dst[x] = src[x];
            }
        } else if (kind == MASK_SHAPE_8BPP) {
            const uint8_t *px = shape + (size_t)(y - my) * mw;
            for (int x = r.x0; x < r.x1; ++x)
                if (px[x - mx]) dst[x] = src[x];
        } else if (kind == MASK_SHAPE_BBOX) {
            memcpy(dst + r.x0, src + r.x0, (size_t)(r.x1 - r.x0));
        }
    }
}

static void cut_sprite_by_masks(Entity *const *masks, int n_masks,
                                int16_t depth, ScreenRect area)
{
    for (int i = 0; i < n_masks; ++i) {
        ScreenRect r = mask_reach(masks[i], depth, area);
        if (!rect_is_empty(r)) uncover_behind_mask(masks[i], r);
    }
}

/* ---- positional light ---------------------------------------------- *
 *
 * Two rooms are dark with one bright spot: op 0x41 places light sources
 * there, and every sprite with EFLAG_LIT is recoloured with their blend at
 * the point where it stands. The "Grafika" option switches this off.
 *
 * NOTE: the original runs its heroes through the same colour tables in
 * every room, light sources or not, and averages the pixels when it scales
 * them. The port draws them with their exact colours and nearest-pixel
 * scaling, so it leaves a room without light sources alone. */

/* Only a sprite with pixels of its own can be recoloured: one unpacked from
 * RLE, or one with an alpha plane. Raw frames belong to the atlas. */
static int is_lit(const AnimAsset *atlas, uint16_t flags)
{
    if (!(flags & EFLAG_LIT) || !AlphaTintSourceCount()) return 0;
    if (atlas->kind != ATLAS_KIND_RLE && !(flags & EFLAG_ALPHA_PLANE)) return 0;
    return GraphicsAlphaFxEnabled();
}

/* Recolour the current frame in place. The light is taken at the feet: the
 * anchor, or the middle of the bottom edge for a sprite without one. */
static void light_sprite(const Entity *e, uint8_t *px, int x, int y, int w, int h)
{
    if (EOFF(e, ENT_OFF_STATE_FLAGS, uint16_t) & ESTATE_FOOT_ANCHORED) {
        x = EOFF(e, ENT_OFF_ANCHOR_X, int16_t);
        y = EOFF(e, ENT_OFF_ANCHOR_Y, int16_t);
    } else {
        x += w / 2;
        y += h;
    }
    SetAlphaTint(AlphaTintForListener((int16_t)x, (int16_t)y));
    TintPixels(px, w * h);
}

/* ---- main render walk ---------------------------------------------- */

void EntityRenderAll(Entity *head)
{
    (void)head;

    /* Collect → sort. A room holds up to about 40 entities on entry. */
    Entity *list [MAX_RENDER_ENTITIES];
    Entity *masks[MAX_RENDER_ENTITIES];
    int n = 0, n_masks = 0;
    int total = EntityListCount(/*click_list=*/0);
    for (int i = 0; i < total && n + n_masks < MAX_RENDER_ENTITIES; ++i) {
        Entity *e = EntityListAt(/*click_list=*/0, i);
        if (!e) continue;
        if (EOFF(e, CLICK_OFF_KIND, uint16_t) == CLICK_KIND_MASK) masks[n_masks++] = e;
        else                                                      list [n++]       = e;
    }
    if (n > 1) qsort(list, n, sizeof(Entity *), cmp_entity_y);

    for (int i = 0; i < n; ++i) {
        Entity  *e     = list[i];
        uint16_t flags = EOFF(e, 8, uint16_t);

        if (flags & EFLAG_HIDDEN) continue;

        if (flags & EFLAG_FADE_OR_BG) {
            /* Sub-branch: with EFLAG_ONESHOT_BG_PEND we still owe a
 * one-time backbuffer paint; otherwise this entity is in a
 * "stay invisible" state (genuine fade-out or post-paint
 * idle) and we skip render entirely. */
            if (flags & EFLAG_ONESHOT_BG_PEND) {
                AnimAsset *atlas = (AnimAsset *)ent_ptr_resolve(
                    EOFF(e, ENT_OFF_ATLAS_SLOT, uint32_t));
                paint_oneshot_bg(e, flags, atlas);
            }
            continue;
        }
        if (flags & EFLAG_PENDING_FREE) continue;

        AnimAsset *atlas = (AnimAsset *)ent_ptr_resolve(
            EOFF(e, ENT_OFF_ATLAS_SLOT, uint32_t));

        /* kind=1 entities (speech balloons from main-VM SHOW_TEXT)
 * have no atlas — pixels live directly on the Entity. Speech
 * balloons are dead code in the shipped game (audio-only
 * dialogue), but the branch is here in case future scripts
 * activate it. */
        if (!atlas) {
            if (!e->pixels || !e->width || !e->height) continue;
            int16_t bx = (int16_t)EOFF(e, ENT_OFF_DRAWN_X, int16_t);
            int16_t by = (int16_t)EOFF(e, ENT_OFF_DRAWN_Y, int16_t);
            BlitSpriteToBackbuffer((uint16_t)bx, (uint16_t)by,
                                   0, 0, e->width, e->height,
                                   e->width, e->height,
                                   e->pixels, 0);
            continue;
        }

        if (atlas->frame_count == 0) continue;
        if (atlas->kind == ATLAS_KIND_SHAPE) continue;
        uint16_t f = EOFF(e, ENT_OFF_FRAME, uint16_t);
        if (f >= atlas->frame_count) f = 0;

        uint8_t *px = atlas->pixel_ptrs ? atlas->pixel_ptrs[f] : NULL;
        if (!px) continue;

        uint16_t fw = atlas->off_widths [f];
        uint16_t fh = atlas->off_heights[f];

        /* Drawn position: per-entity VM has written this for sprites
 * with a script. Static scene props (drut, barstoi, pies) often
 * don't have a script and leave +0x0A/+0x0C at zero — fall back
 * to the atlas hot-spot which IS their scene position. */
        int16_t dx = (int16_t)EOFF(e, ENT_OFF_DRAWN_X, int16_t);
        int16_t dy = (int16_t)EOFF(e, ENT_OFF_DRAWN_Y, int16_t);
        if (dx == 0 && dy == 0 && atlas->off_drawX && atlas->off_drawY) {
            dx = (int16_t)atlas->off_drawX[f];
            dy = (int16_t)atlas->off_drawY[f];
        }

        /* Off-screen cull — symmetric pad on every edge absorbs the
         * per-frame bbox swing of animated atlases (~30 px worst). */
        if ((int)dx + (int)fw + VIEWPORT_LEFT_PAD <= 0 ||
            (int)dy + (int)fh + VIEWPORT_TOP_PAD  <= 0 ||
            dx >= (int)g_screen_w + VIEWPORT_RIGHT_PAD ||
            dy >= (int)g_screen_h + VIEWPORT_BOTTOM_PAD)
        {
            continue;
        }

        uint16_t scale = EOFF(e, ENT_OFF_SCALE_PCT, uint16_t);

        /* Packed frames are unpacked into a scratch buffer, and lit ones
         * recoloured there. */
        int lit = is_lit(atlas, flags);
        if (atlas->kind == ATLAS_KIND_RLE || lit) {
            int need = (int)fw * (int)fh;
            static uint8_t *s_scratch    = NULL;
            static int      s_scratch_sz = 0;
            if (need > s_scratch_sz) {
                free(s_scratch);
                s_scratch    = (uint8_t *)malloc((size_t)need);
                s_scratch_sz = s_scratch ? need : 0;
            }
            if (!s_scratch) continue;
            if (atlas->kind == ATLAS_KIND_RLE)
                DepackRleFrame(px, AnimFrameRleSrcLen(atlas, px), s_scratch, need);
            else
                memcpy(s_scratch, px, (size_t)need);
            if (lit) light_sprite(e, s_scratch, dx, dy, fw, fh);
            px = s_scratch;
        }

        /* ---- the regular sprite blit -------------------------------- */
        int scaled = scale && scale != SCALE_PCT_NATIVE;
        int blit_w = fw, blit_h = fh;

        if (scaled) {
            /* Perspective-scaled. Recompute drawn from anchor +
 * scaled atlas hot-spot for foot-anchored entities, so the
 * foot stays put even when the scale changes between the
 * VM-tick anchor-set and this render. */
            blit_w = (uint16_t)((fw * scale) / 100);
            blit_h = (uint16_t)((fh * scale) / 100);
            if (blit_w == 0) blit_w = 1;
            if (blit_h == 0) blit_h = 1;

            int has_foot_anchor =
                (EOFF(e, ENT_OFF_STATE_FLAGS, uint16_t) & ESTATE_FOOT_ANCHORED) &&
                atlas->off_drawX && atlas->off_drawY &&
                f < atlas->frame_count;
            if (has_foot_anchor) {
                int16_t ax = EOFF(e, ENT_OFF_ANCHOR_X, int16_t);
                int16_t ay = EOFF(e, ENT_OFF_ANCHOR_Y, int16_t);
                int16_t hx = (int16_t)atlas->off_drawX[f];
                int16_t hy = (int16_t)atlas->off_drawY[f];
                dx = (int16_t)(ax + ((int32_t)hx * scale) / 100);
                dy = (int16_t)(ay + ((int32_t)hy * scale) / 100);
            }
        } else if (flags & EFLAG_DOUBLED) {
            blit_w = fw * 2;
            blit_h = fh * 2;
        }

        ScreenRect screen = { 0, 0, g_screen_w, g_screen_h };
        ScreenRect area   = rect_intersect(entity_rect(dx, dy, blit_w, blit_h), screen);
        int16_t    depth  = EOFF(e, ENT_OFF_FOOT_Y, int16_t);
        int        is_cut = (flags & EFLAG_CUT_BY_MASKS) && !rect_is_empty(area) &&
                            save_behind_sprite(masks, n_masks, depth, area);

        if (scaled) {
            BlitSpriteScaledColorKeyFlip(dx, dy, fw, fh,
                                         (uint16_t)blit_w, (uint16_t)blit_h, px,
                                         (flags & EFLAG_DOUBLED) ? 1 : 0);
        } else if (flags & EFLAG_DOUBLED) {
            /* 2× pixel-doubled sprite — e.g. the komora3 atom-bomb
             * explosion (atombum.wyc): a 320×200 atlas spawned with
             * EFLAG_DOUBLED so it fills the 640×400 play area on a fatal
             * mistake. The original (FUN_004012e0) expands the frame to
             * 2× via FUN_004023c0 (a 2×2 pixel block per source pixel) and
             * blits at the doubled dimensions; nearest-neighbour 2× is the
             * same operation. The per-entity VM already folds the doubled
             * hot-spot into the drawn position (the ENT_PFLAG_DOUBLED
             * branch in vm.c), so dx/dy are correct — only the size was
             * missing, which left the explosion at native 320×200 in the
             * top-left corner. */
            BlitSpriteScaledColorKeyFlip(dx, dy, fw, fh,
                                         (uint16_t)blit_w, (uint16_t)blit_h, px, 0);
        } else {
            BlitSpriteToBackbuffer((uint16_t)dx, (uint16_t)dy, 0, 0,
                                   fw, fh, fw, fh, px, 0);
        }

        if (is_cut) cut_sprite_by_masks(masks, n_masks, depth, area);
    }
}
