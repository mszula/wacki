/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/scene/mask_list.c — REG_VERB_MASK click-mask registration.
 *
 * Implements the back-end of opcodes 0x2E and 0x2F (mask list / verb
 * list). For each frame of an asset registered as (kind=1, id), builds:
 *
 *   - a kind=3 mask entity (carries the per-frame shape + position; links
 *     into g_render_list_head, where the renderer looks for the masks that
 *     cut nearer scenery out of a sprite, unless it is a verb-only hotspot)
 *   - a kind=4 click payload (carries the verb_id from the script's
 *     click pool; links into g_click_list_head for hit-test)
 *
 * The mask hit-test flag at +0x14 selects the per-pixel test mode:
 *
 *   sprite asset, raw frames        → 0x8001 (8bpp pixel test)
 *   sprite asset, RLE frames        → 0x8004 (bbox-only)
 *   mask asset, has pixel data      → 0x8002 (1bpp packed test)
 *   mask asset without pixels       → 0x8004 (bbox-only)
 *
 * Ops 0x50 / 0x51 address one mask by asset id + frame: 0x50 switches it on
 * and off, 0x51 moves it in depth.
 *
 * The legacy VisibleMasks* stubs remain as no-ops for API stability;
 * walk-behind masks now live in g_render_list_head.
 */

#include "wacki.h"
#include "wacki/log.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern Entity *g_click_list_head;
extern Entity *g_render_list_head;
extern void   *xmalloc(uint32_t sz);
extern void    LinkEntityToList(Entity **head, Entity *e, int position);
extern void    RegisterEntityForUpdate(Entity *e, uint16_t kind, uint16_t id);
extern void   *FindUpdateRegistration(uint16_t kind, uint16_t id);
extern const void *xlat_binary_ptr(uint32_t addr);

/* Legacy compat no-ops — older code may still call these even though
 * walk-behind masks now live in the unified render list. */
void VisibleMasksReset(void)               { /* no-op kept for API stability */ }
int  VisibleMasksCount(void)               { return 0; }
int  VisibleMaskGet(int i, AnimAsset **a, uint16_t *f)
{
    (void)i;
    if (a) *a = NULL;
    if (f) *f = 0;
    return 0;
}
int  VisibleMaskGetEx(int i, AnimAsset **a, uint16_t *f,
                      uint16_t *id, const uint8_t **cp)
{
    (void)i;
    if (a) *a = NULL;  if (f) *f = 0;
    if (id) *id = 0;   if (cp) *cp = NULL;
    return 0;
}

/* ---- module constants --------------------------------------------- */

/* (kind, id) registrations used here. */
#define ASSET_KIND          1
#define MASK_KIND           3
#define CLICK_PAYLOAD_KIND  4

/* Flag values a new mask starts with (+0x14): switched on, shape by asset. */
#define HIT_FLAG_8BPP       (MASK_FLAG_ACTIVE | MASK_SHAPE_8BPP)
#define HIT_FLAG_1BPP       (MASK_FLAG_ACTIVE | MASK_SHAPE_1BPP)
#define HIT_FLAG_BBOX       (MASK_FLAG_ACTIVE | MASK_SHAPE_BBOX)

/* AnimAsset.kind of a sprite asset (.wyc), by frame storage. */
#define ATLAS_KIND_RAW      2
#define ATLAS_KIND_RLE      3

/* Link a freshly-built mask into the render-list head (so it hides the
 * sprites behind it). Verb-table builds (op 0x2F) call us with
 * `verb_table = 1` — those are hotspots only and must not hide anything,
 * so we skip the link. */
#define VERB_TABLE_HOTSPOT  1

/* ---- helpers ------------------------------------------------------- */

/* Pick the hit-test flag for a mask entity from the way the asset stores
 * its frames. A few masks in the game are sprites, not .msk shapes.
 *
 * NOTE: the original runs the 8bpp test on RLE frames too, that is on the
 * packed bytes and past their end. Hardly any of those bytes is zero, so
 * it amounts to the whole rectangle, which is what we test instead. */
static uint16_t pick_mask_hit_flag(const AnimAsset *a, const uint8_t *px)
{
    if (a->kind == ATLAS_KIND_RAW) return HIT_FLAG_8BPP;
    if (a->kind == ATLAS_KIND_RLE) return HIT_FLAG_BBOX;
    return px ? HIT_FLAG_1BPP : HIT_FLAG_BBOX;
}

/* Build the kind=3 mask Entity used by ClickHitTest (for the mask
 * pixel test) and by EntityRenderAll (to hide the sprites behind it). The
 * caller owns the returned pointer; NULL on alloc failure. */
static Entity *build_mask_entity(const AnimAsset *a, uint16_t frame,
                                 int16_t dx, int16_t dy,
                                 uint16_t w, uint16_t h, const uint8_t *px)
{
    Entity *mask = (Entity *)xmalloc(sizeof *mask);
    if (!mask) return NULL;
    memset(mask, 0, sizeof *mask);

    EOFF(mask, CLICK_OFF_KIND,           uint16_t) = CLICK_KIND_MASK;
    EOFF(mask, ENT_OFF_DRAWN_X,          int16_t)  = dx;
    EOFF(mask, ENT_OFF_DRAWN_Y,          int16_t)  = dy;
    EOFF(mask, ENT_OFF_WIDTH,            uint16_t) = w;
    EOFF(mask, ENT_OFF_HEIGHT,           uint16_t) = h;
    EOFF(mask, ENT_OFF_CLICK_FOOT_Y,     int16_t)  = (int16_t)(dy + h);
    EOFF(mask, ENT_OFF_PIXELS_SLOT,      uint16_t) = pick_mask_hit_flag(a, px);
    EOFF(mask, ENT_OFF_PIXEL_SLOT_ALT,   uint32_t) = px ? ent_ptr_intern((void *)px) : 0;
    EOFF(mask, ENT_OFF_ATLAS_SLOT,       uint32_t) = ent_ptr_intern((void *)a);
    EOFF(mask, ENT_OFF_FRAME,            uint16_t) = frame;

    return mask;
}

/* Build the kind=4 click payload that ClickHitTest walks. References
 * the mask via the owner-slot intern; verb id comes from the script's
 * click pool. */
static Entity *build_click_payload(Entity *mask, uint16_t verb_id)
{
    Entity *pld = (Entity *)xmalloc(sizeof *pld);
    if (!pld) return NULL;
    memset(pld, 0, sizeof *pld);

    EOFF(pld, CLICK_OFF_KIND,             uint16_t) = CLICK_KIND_MASK;
    EOFF(pld, CLICK_OFF_OWNER_SLOT,       uint32_t) = ent_ptr_intern(mask);
    EOFF(pld, CLICK_OFF_VERB_TABLE_SLOT,  uint32_t) = 0;
    EOFF(pld, CLICK_OFF_CACHED_VERB,      uint16_t) = verb_id;
    return pld;
}

/* ---- public entry point ------------------------------------------- *
 *
 * NOTE: we allocate full sizeof(Entity) for the click payload (~236 B
 * post-T10) even though the original used a ~20-byte buffer. Casting
 * a 20-byte buffer to Entity* and then accessing the trailing-zone
 * native-pointer fields (e->pixels etc.) would corrupt the heap on
 * 64-bit hosts. The memory overhead is trivial (~6 payloads/scene).
 *
 * Memory safety: the mask (kind=3, id) holds the pixel data; the
 * payload (kind=4, id) references the mask through an intern slot.
 * ScriptCallDestroyEnt iterates kinds 2-4 with matching id and frees
 * mask + payload atomically, so the payload's mask-ref never points
 * at freed memory.                                                   */
void ScriptCallRegMaskList(uint16_t id, uint32_t click_ptr, int verb_table)
{
    AnimAsset *a = (AnimAsset *)FindUpdateRegistration(ASSET_KIND, id);
    if (!a) {
        LOG_TRACE("script", "reg-mask-list id=%u click=0x%08x — no asset registered", id, click_ptr);
        return;
    }
    if (!a->off_widths || !a->off_heights || !a->off_drawX || !a->off_drawY) {
        return;
    }

    /* The verb-mask pool is raw PE data at an arbitrary (possibly odd) byte
     * offset — the same misaligned-u16 hazard as EOFF (see entity_offsets.h),
     * but it's a plain pointer deref, not an entity slot, so that fix doesn't
     * cover it. Read its u16s via memcpy so the R5900 can't trap on `lhu`. */
    const uint8_t  *pool       = (const uint8_t *)xlat_binary_ptr(click_ptr);
    uint16_t        pool_count = 0;
    if (pool) memcpy(&pool_count, pool, sizeof pool_count);
    uint16_t        pool_idx   = 0;
    int             spawned    = 0;

    for (uint16_t f = 0; f < a->frame_count; ++f) {
        uint16_t w  = a->off_widths [f];
        uint16_t h  = a->off_heights[f];
        if (w == 0 || h == 0) continue;

        int16_t  dx = (int16_t)a->off_drawX[f];
        int16_t  dy = (int16_t)a->off_drawY[f];
        uint8_t *px = a->pixel_ptrs ? a->pixel_ptrs[f] : NULL;

        Entity *mask = build_mask_entity(a, f, dx, dy, w, h, px);
        if (!mask) break;

        RegisterEntityForUpdate(mask, MASK_KIND, id);

        /* Op 0x2E mask list → link into render list so the renderer finds
         * the mask. Op 0x2F verb table entries are hotspots only. */
        if (verb_table != VERB_TABLE_HOTSPOT) {
            LinkEntityToList(&g_render_list_head, mask, 0);
        }

        if (pool && pool_count > 0) {
            uint16_t verb_id;
            memcpy(&verb_id, pool + (size_t)(pool_idx + 1) * 2, sizeof verb_id);
            Entity  *pld     = build_click_payload(mask, verb_id);
            if (pld) {
                LinkEntityToList(&g_click_list_head, pld, 0);
                RegisterEntityForUpdate(pld, CLICK_PAYLOAD_KIND, id);
                if (pool_idx < (uint16_t)(pool_count - 1)) ++pool_idx;
            }
        }
        ++spawned;
    }

    LOG_TRACE("script", "reg-mask-list id=%u asset=%s frames=%u spawned=%d "
            "click=0x%08X pool[count=%u] table=%s", id, a->name, a->frame_count, spawned, click_ptr, pool_count, verb_table ? "verb(hotspot)" : "mask(render)");
}

/* ---- ops 0x50 / 0x51 ----------------------------------------------- *
 *
 * Both name a mask by the asset it was built from and the frame. The mask
 * is looked up by its pixels in the render list, which holds every mask of
 * op 0x2E. The click list would not do: a mask registered without verbs
 * has no click payload, and all masks these ops address are of that kind. */
static Entity *find_frame_mask(uint16_t id, uint16_t frame)
{
    const AnimAsset *a = (const AnimAsset *)FindUpdateRegistration(ASSET_KIND, id);
    if (!a || !a->pixel_ptrs || frame >= a->frame_count) return NULL;

    int n = EntityListCount(/*click_list=*/0);
    for (int i = 0; i < n; ++i) {
        Entity *e = EntityListAt(/*click_list=*/0, i);
        if (!e || EOFF(e, CLICK_OFF_KIND, uint16_t) != CLICK_KIND_MASK) continue;
        if (ent_ptr_resolve(EOFF(e, ENT_OFF_PIXEL_SLOT_ALT, uint32_t)) ==
            a->pixel_ptrs[frame]) {
            return e;
        }
    }
    return NULL;
}

/* Op 0x50: switch a mask on or off. */
void ScriptCallMaskSetActive(uint16_t id, uint16_t frame, int active)
{
    Entity *mask = find_frame_mask(id, frame);
    if (mask) {
        if (active) EOFF(mask, ENT_OFF_PIXELS_SLOT, uint16_t) |= MASK_FLAG_ACTIVE;
        else        EOFF(mask, ENT_OFF_PIXELS_SLOT, uint16_t) &= (uint16_t)~MASK_FLAG_ACTIVE;
    }
    LOG_TRACE("script", "mask id=%u frame=%u %s%s", id, frame, active ? "on" : "off", mask ? "" : " (no such mask)");
}

/* Op 0x51: set the depth a mask hides sprites (and wins clicks) up to. */
void ScriptCallMaskSetDepth(uint16_t id, uint16_t frame, int16_t depth)
{
    Entity *mask = find_frame_mask(id, frame);
    if (mask) EOFF(mask, ENT_OFF_CLICK_FOOT_Y, int16_t) = depth;
    LOG_TRACE("script", "mask id=%u frame=%u depth=%d%s", id, frame, depth, mask ? "" : " (no such mask)");
}
