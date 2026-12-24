/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/scene/hit_test.c — scene click resolver + verb_id reverse lookup.
 *
 * Two public helpers:
 *
 *   - ClickHitTest(mx, my, *out_verb): walk the click list, run a
 *     per-kind hit-test (visible pixel of a sprite; 8bpp, 1bpp packed or
 *     bbox-only for a mask) against the mouse, pick the winning verb_id
 *     by foot_y depth or short-circuit to a kind=2 first-match. Returns 1
 *     on hit + verb in `*out_verb`; out_verb defaults to NEUTRAL_VERB on
 *     miss.
 *
 *   - FindEntityByVerbId(target_verb): reverse lookup — given a verb id,
 *     find the OWNER entity (the sprite or mask whose click payload
 *     carries that verb). Used by opcodes 0x15/0x26/0x28 etc.
 *
 * Both walk g_click_list_head via EntityListAt/Count. Sprite payloads
 * (kind=1) carry a verb table indexed by current frame; mask payloads
 * (kind=2) pre-bake the verb at registration time. The part of a sprite
 * hidden behind nearer scenery takes no clicks; those masks are in the
 * render list.
 */

#include "wacki.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern Entity *g_click_list_head;
extern int     EntityListCount(int click_list);
extern Entity *EntityListAt   (int click_list, int idx);

/* ---- module constants --------------------------------------------- */

#define NEUTRAL_VERB                  0x26

/* Iterator selectors for EntityListAt/Count. */
#define RENDER_LIST_INDEX             0
#define CLICK_LIST_INDEX              1

/* 1bpp mask: MSB packing (each byte stores 8 pixels left-to-right). */
#define BPP1_HIGH_BIT                 0x80
#define BPP1_BITS_PER_BYTE            8
#define BPP1_BIT_INDEX_MASK           0x07

/* AnimAsset.kind of atlases whose frames are stored RLE-packed. */
#define ATLAS_KIND_RLE                3

/* Unpacked RLE frames kept around. At most three clickable RLE sprites
 * overlap at any pixel in any room, so a resting mouse unpacks nothing
 * until one of them changes frame. */
#define UNPACKED_SLOTS                4

/* Entity flag at +0x08: the whole drawn rectangle is clickable, not just
 * the visible pixels. The original supports it but no script sets it. */
#define EFLAG_HIT_BBOX                0x1000

/* ---- helpers ------------------------------------------------------- */

/* Where the renderer puts a sprite's current frame on screen. */
typedef struct SpritePlacement {
    const AnimAsset *atlas;
    uint16_t         frame;
    uint16_t         src_w, src_h;    /* frame size in the atlas */
    int              x, y;            /* top-left corner on screen */
    int              drawn_w, drawn_h;
    int              mirrored;
} SpritePlacement;

/* Work out the drawn rectangle of `owner`. Returns 0 when it has no frame
 * to draw.
 *
 * Mirrors the placement in EntityRenderAll (actor/render.c) — position
 * fallback, perspective scale, 2x doubling, mirroring — and has to stay in
 * step with it: the click must land on the pixels the player sees.
 * NOTE: the original scales the frame into the entity's own bitmap and
 * keeps the scaled size at +0x0E/+0x10; the port scales while drawing and
 * leaves the native size there, so those fields can't be used here. */
static int place_sprite(Entity *owner, SpritePlacement *out)
{
    const AnimAsset *atlas = (const AnimAsset *)ent_ptr_resolve(
        EOFF(owner, ENT_OFF_ATLAS_SLOT, uint32_t));
    if (!atlas || !atlas->frame_count) return 0;
    if (!atlas->pixel_ptrs || !atlas->off_widths || !atlas->off_heights) return 0;

    uint16_t f = EOFF(owner, ENT_OFF_FRAME, uint16_t);
    if (f >= atlas->frame_count) f = 0;

    uint16_t fw      = atlas->off_widths [f];
    uint16_t fh      = atlas->off_heights[f];
    uint16_t flags   = EOFF(owner, ENT_OFF_FLAGS1,    uint16_t);
    uint16_t scale   = EOFF(owner, ENT_OFF_SCALE_PCT, uint16_t);
    int      has_hot = atlas->off_drawX && atlas->off_drawY;

    out->atlas    = atlas;
    out->frame    = f;
    out->src_w    = fw;
    out->src_h    = fh;
    out->x        = EOFF(owner, ENT_OFF_DRAWN_X, int16_t);
    out->y        = EOFF(owner, ENT_OFF_DRAWN_Y, int16_t);
    out->drawn_w  = fw;
    out->drawn_h  = fh;
    out->mirrored = 0;

    if (out->x == 0 && out->y == 0 && has_hot) {
        out->x = (int16_t)atlas->off_drawX[f];
        out->y = (int16_t)atlas->off_drawY[f];
    }

    if (scale && scale != SCALE_PCT_NATIVE) {
        out->drawn_w  = fw * scale / SCALE_PCT_NATIVE;
        out->drawn_h  = fh * scale / SCALE_PCT_NATIVE;
        if (out->drawn_w == 0) out->drawn_w = 1;
        if (out->drawn_h == 0) out->drawn_h = 1;
        out->mirrored = (flags & EFLAG_DOUBLED) != 0;

        /* Foot-anchored: the foot stays put, the hot-spot scales. */
        if (has_hot && (EOFF(owner, ENT_OFF_STATE_FLAGS, uint16_t) & ESTATE_FOOT_ANCHORED)) {
            out->x = EOFF(owner, ENT_OFF_ANCHOR_X, int16_t)
                   + (int16_t)atlas->off_drawX[f] * scale / SCALE_PCT_NATIVE;
            out->y = EOFF(owner, ENT_OFF_ANCHOR_Y, int16_t)
                   + (int16_t)atlas->off_drawY[f] * scale / SCALE_PCT_NATIVE;
        }
    } else if (flags & EFLAG_DOUBLED) {
        out->drawn_w = fw * 2;
        out->drawn_h = fh * 2;
    }
    return 1;
}

/* An RLE frame unpacked for the pixel test. size 0 = slot unused. */
typedef struct UnpackedFrame {
    char     atlas_name[sizeof ((AnimAsset *)0)->name];
    uint16_t frame;
    int      size;
    int      capacity;
    uint8_t *pixels;
} UnpackedFrame;

/* Return the frame's pixels, unpacking them only if they are not among the
 * last few used: the test runs twice per tick (hover, then input) and an
 * idle sprite holds a frame for many ticks.
 *
 * Slots are keyed by atlas file name + frame, not by address. A room change
 * frees its atlases and the next room may get the same addresses back, but
 * a name always stands for the same pixels, so a slot may outlive its atlas
 * and needs no invalidation. */
static const uint8_t *unpack_frame(const AnimAsset *atlas, uint16_t frame,
                                   const uint8_t *packed, int size)
{
    static UnpackedFrame s_slots[UNPACKED_SLOTS];
    static int           s_next_slot;

    for (int i = 0; i < UNPACKED_SLOTS; ++i) {
        const UnpackedFrame *u = &s_slots[i];
        if (u->size == size && u->frame == frame && u->atlas_name[0] &&
            strcmp(u->atlas_name, atlas->name) == 0) {
            return u->pixels;
        }
    }

    UnpackedFrame *u = &s_slots[s_next_slot];
    s_next_slot = (s_next_slot + 1) % UNPACKED_SLOTS;

    u->size = 0;
    if (size > u->capacity) {
        free(u->pixels);
        u->pixels   = (uint8_t *)malloc((size_t)size);
        u->capacity = u->pixels ? size : 0;
        if (!u->pixels) return NULL;
    }
    /* A truncated stream leaves the tail unwritten: keep it transparent. */
    memset(u->pixels, 0, (size_t)size);
    DepackRleFrame(packed, AnimFrameRleSrcLen(atlas, packed), u->pixels, size);

    memcpy(u->atlas_name, atlas->name, sizeof u->atlas_name);
    u->frame = frame;
    u->size  = size;
    return u->pixels;
}

/* Pixel test for a kind=2 mask click descriptor. The mask flag at
 * owner+0x14 selects the test mode; ACTIVE bit (or ALWAYS_HIT override)
 * must be set or the mask doesn't fire at all. */
static int pixel_hit_mask(Entity *owner, int16_t mouse_x, int16_t mouse_y)
{
    int16_t  ox = EOFF(owner, ENT_OFF_DRAWN_X, int16_t);
    int16_t  oy = EOFF(owner, ENT_OFF_DRAWN_Y, int16_t);
    uint16_t ow = EOFF(owner, ENT_OFF_WIDTH,   uint16_t);
    uint16_t oh = EOFF(owner, ENT_OFF_HEIGHT,  uint16_t);
    if (mouse_x < ox || mouse_x >= ox + (int)ow ||
        mouse_y < oy || mouse_y >= oy + (int)oh) return 0;

    uint16_t mask_flag  = EOFF(owner, ENT_OFF_PIXELS_SLOT, uint16_t);
    int      always_hit = (mask_flag & MASK_FLAG_ALWAYS_HIT) != 0;

    /* HIDE'd masks (ACTIVE cleared) don't fire unless ALWAYS_HIT
     * forces them through. */
    if (!always_hit && (mask_flag & MASK_FLAG_ACTIVE) == 0) return 0;
    if (always_hit) return 1;

    const uint8_t *px =
        (const uint8_t *)ent_ptr_resolve(EOFF(owner, ENT_OFF_PIXEL_SLOT_ALT, uint32_t));
    int lx = mouse_x - ox;
    int ly = mouse_y - oy;

    switch (mask_flag ^ MASK_FLAG_ACTIVE) {
    case MASK_SHAPE_8BPP:
        return px && px[ly * (int)ow + lx] != 0;

    case MASK_SHAPE_1BPP: {
        if (!px) return 0;
        int     stride = (ow + 7) / BPP1_BITS_PER_BYTE;
        uint8_t byte   = px[ly * stride + lx / BPP1_BITS_PER_BYTE];
        return (byte & (BPP1_HIGH_BIT >> (lx & BPP1_BIT_INDEX_MASK))) != 0;
    }

    case MASK_SHAPE_BBOX:
        return 1;

    case MASK_SHAPE_TERMINATE:
    default:
        /* TERMINATE explicitly says "this mask never hits" — original
         * also cleared a global continue flag, but our sequential
         * walk handles that naturally by simply skipping the entry. */
        return 0;
    }
}

/* Is this point of the sprite hidden by scenery in front of it? Same rule
 * as in EntityRenderAll: an active mask with a larger depth than the
 * sprite's cuts its shape out of the sprite. */
static int hidden_by_mask(const Entity *sprite, int16_t x, int16_t y)
{
    if (!(EOFF(sprite, ENT_OFF_FLAGS1, uint16_t) & EFLAG_CUT_BY_MASKS)) return 0;
    int16_t depth = EOFF(sprite, ENT_OFF_FOOT_Y, int16_t);

    int n = EntityListCount(RENDER_LIST_INDEX);
    for (int i = 0; i < n; ++i) {
        Entity *mask = EntityListAt(RENDER_LIST_INDEX, i);
        if (!mask || EOFF(mask, CLICK_OFF_KIND, uint16_t) != CLICK_KIND_MASK) continue;
        if (EOFF(mask, ENT_OFF_CLICK_FOOT_Y, int16_t) > depth && pixel_hit_mask(mask, x, y))
            return 1;
    }
    return 0;
}

/* Pixel test for a kind=1 click descriptor: is the sprite's visible pixel
 * under the mouse? Also returns the current frame so the verb-table lookup
 * can use it. */
static int pixel_hit_sprite(Entity *owner, int16_t mouse_x, int16_t mouse_y,
                            uint16_t *out_frame)
{
    SpritePlacement p;
    *out_frame = 0;
    if (!place_sprite(owner, &p)) return 0;
    *out_frame = p.frame;

    int lx = mouse_x - p.x;
    int ly = mouse_y - p.y;
    if (lx < 0 || lx >= p.drawn_w || ly < 0 || ly >= p.drawn_h) return 0;
    if (EOFF(owner, ENT_OFF_FLAGS1, uint16_t) & EFLAG_HIT_BBOX) return 1;

    /* Drawn → atlas pixel. The scaled blit samples column i of a drawn row
     * at floor(i * src / drawn); 1:1 and 2x are the same formula. */
    int sx = lx * p.src_w / p.drawn_w;
    int sy = ly * p.src_h / p.drawn_h;
    if (p.mirrored) sx = p.src_w - 1 - sx;
    int index = sy * p.src_w + sx;

    const uint8_t *px = p.atlas->pixel_ptrs[p.frame];
    if (!px) return 0;
    if (p.atlas->kind == ATLAS_KIND_RLE) {
        px = unpack_frame(p.atlas, p.frame, px, p.src_w * p.src_h);
        if (!px) return 0;
    } else if (index >= AnimFrameRleSrcLen(p.atlas, px)) {
        return 0;
    }
    return px[index] != 0 && !hidden_by_mask(owner, mouse_x, mouse_y);
}

/* Resolve the verb id for a click descriptor that just matched the
 * pixel test. kind=1 uses the verb table indexed by current frame;
 * kind=2 carries the verb pre-baked at +0x12.
 *
 * Mutates the descriptor's cache slot at +0x12 so subsequent
 * FindEntityByVerbId calls can use the cached value. */
static uint16_t resolve_hit_verb(Entity *desc, uint16_t kind, uint16_t cur_frame)
{
    uint8_t        *cb = (uint8_t *)desc;
    uint16_t        verb = EOFF(desc, CLICK_OFF_CACHED_VERB, uint16_t);
    const uint16_t *vt = (const uint16_t *)ent_ptr_resolve(
        EOFF(desc, CLICK_OFF_VERB_TABLE_SLOT, uint32_t));

    if (vt && kind == CLICK_KIND_SPRITE) {
        uint16_t count = vt[0];
        if (count) {
            uint16_t idx = (cur_frame < count) ? cur_frame
                                               : (uint16_t)(count - 1);
            verb = vt[idx + 1];
            *(uint16_t *)(cb + CLICK_OFF_CACHED_VERB) = verb;
        }
    }
    return verb;
}

/* ---- FindEntityByVerbId ------------------------------------------- *
 *
 * Reverse lookup: walk the click list and return the OWNER entity
 * whose payload would resolve to `target_verb` at the current frame.
 * Only kind=1 (sprite) payloads return an owner — kind=2 mask payloads
 * match against the verb but return NULL since the "owner" is a mask
 * desc rather than something callers like op 0x28 SET_ENTITY_XY can
 * use. */
Entity *FindEntityByVerbId(uint16_t target_verb)
{
    int nclk = EntityListCount(CLICK_LIST_INDEX);
    for (int i = 0; i < nclk; ++i) {
        Entity *c = EntityListAt(CLICK_LIST_INDEX, i);
        if (!c) continue;

        uint8_t  *cb         = (uint8_t *)c;
        uint16_t  click_kind = EOFF(c, CLICK_OFF_KIND, uint16_t);
        const uint16_t *vt   = (const uint16_t *)ent_ptr_resolve(
            EOFF(c, CLICK_OFF_VERB_TABLE_SLOT, uint32_t));

        uint16_t verb;
        if (!vt) {
            verb = EOFF(c, CLICK_OFF_CACHED_VERB, uint16_t);  /* kind=2 cached path */
        } else {
            uint16_t count = vt[0];
            uint16_t idx   = 0;
            if (click_kind == CLICK_KIND_SPRITE) {
                Entity *owner = (Entity *)ent_ptr_resolve(
                    EOFF(c, CLICK_OFF_OWNER_SLOT, uint32_t));
                if (owner) {
                    uint16_t frame = EOFF(owner, ENT_OFF_FRAME, uint16_t);
                    if (count && frame >= count) {
                        verb = vt[count];           /* last entry */
                        goto matched;
                    }
                    idx = frame;
                }
            }
            verb = count ? vt[idx + 1] : 0;
        }
    matched:
        if (verb == target_verb) {
            /* Only sprite payloads return an owner. */
            if (click_kind == CLICK_KIND_SPRITE) {
                return (Entity *)ent_ptr_resolve(
                    EOFF(c, CLICK_OFF_OWNER_SLOT, uint32_t));
            }
            return NULL;
        }
        (void)cb;
    }
    return NULL;
}

/* Depth used to rank overlapping hits: larger = closer to the camera.
 *
 * Sprites and masks keep it in different fields. The per-entity VM bakes
 * a sprite's depth into its z-sort key; +0x12 stays 0 on sprites. Masks
 * carry theirs at +0x12, where a script can also override it. */
static int16_t hit_depth(Entity *owner, uint16_t kind)
{
    return (kind == CLICK_KIND_SPRITE)
           ? EOFF(owner, ENT_OFF_FOOT_Y,       int16_t)
           : EOFF(owner, ENT_OFF_CLICK_FOOT_Y, int16_t);
}

/* ---- ClickHitTest -------------------------------------------------- *
 *
 * The mouse → verb_id pipeline:
 *   1. Walk the click list
 *   2. For each desc, run kind-specific pixel test against (mx, my)
 *   3. Resolve the hit verb (kind=1 frame-indexed, kind=2 cached)
 *   4. Pick winner by foot_y depth, kind=2 short-circuits
 *
 * Returns 1 on hit (verb stored in *out_verb); 0 on miss (out_verb is
 * still written to NEUTRAL_VERB so callers don't see stale values). */
int ClickHitTest(int16_t mouse_x, int16_t mouse_y, uint16_t *out_verb)
{
    uint16_t hit_verb   = 0;
    int16_t  hit_foot_y = 0;
    int      any_hit    = 0;

    int nclk = EntityListCount(CLICK_LIST_INDEX);
    for (int i = 0; i < nclk; ++i) {
        Entity *c = EntityListAt(CLICK_LIST_INDEX, i);
        if (!c) continue;

        uint16_t kind = EOFF(c, CLICK_OFF_KIND, uint16_t);
        if (kind != CLICK_KIND_SPRITE && kind != CLICK_KIND_MASK) continue;

        Entity *owner = (Entity *)ent_ptr_resolve(
            EOFF(c, CLICK_OFF_OWNER_SLOT, uint32_t));
        if (!owner) continue;

        /* Kind-specific bbox + pixel test. */
        uint16_t cur_frame = 0;
        int      hit = (kind == CLICK_KIND_SPRITE)
                       ? pixel_hit_sprite(owner, mouse_x, mouse_y, &cur_frame)
                       : pixel_hit_mask  (owner, mouse_x, mouse_y);
        if (!hit) continue;

        /* Resolve the verb and pick depth winner. */
        uint16_t verb   = resolve_hit_verb(c, kind, cur_frame);
        int16_t  foot_y = hit_depth(owner, kind);
        any_hit = 1;

        if (hit_verb == 0) {
            hit_verb   = verb;
            hit_foot_y = foot_y;
            if (kind == CLICK_KIND_MASK) {
                /* kind=2 first hit short-circuits everything else. */
                *out_verb = (verb == 0) ? NEUTRAL_VERB : verb;
                return any_hit;
            }
        } else if (foot_y > hit_foot_y) {
            hit_verb   = verb;
            hit_foot_y = foot_y;
            if (kind == CLICK_KIND_MASK) {
                *out_verb = verb;
                return any_hit;
            }
        }
    }

    *out_verb = hit_verb ? hit_verb : NEUTRAL_VERB;
    return any_hit;
}
