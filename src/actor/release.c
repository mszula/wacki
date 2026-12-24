/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/actor/release.c — when a room's entities and assets are freed.
 *
 * A room owns everything its scripts load and spawn: assets (op 0x2D and
 * the .fld of op 0x2C), sprites, masks, click payloads, the speech balloon.
 * All of it goes when the next room loads (ReleaseRoom), and an asset can go
 * earlier by op 0x31 (RetireAsset). What outlives a room is owned elsewhere:
 * the two heroes with their click payloads and walk sheets, the panel, the
 * item, cursor and portrait sheets.
 *
 * NOTE: the original frees an asset at op 0x31 even if a sprite still shows
 * it, and keeps plain pointers to entities in scripts that wait for them and
 * in open dialogues. Both read freed memory from then on, which happened to
 * work in 1998. The port keeps such an asset until nothing shows it any more
 * and holds entities through WeakRefs.
 */

#include "wacki.h"
#include "internal.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern Entity        *g_actor[2];
extern AnimAsset     *g_ebek_atlas;
extern AnimAsset     *g_fjej_atlas;
extern const uint8_t *g_walk_fld_pixels;

extern void StopAllSfxForAsset(const char *asset_name);
extern int  UnregisterEntityByPtr(Entity *e);

/* ---- weak references ---------------------------------------------- */

static WeakRef *s_weak_refs = NULL;

void WeakRefSet(WeakRef *ref, void *target)
{
    ref->target = target;
    ref->next   = s_weak_refs;
    s_weak_refs = ref;
}

void WeakRefDrop(WeakRef *ref)
{
    for (WeakRef **link = &s_weak_refs; *link; link = &(*link)->next) {
        if (*link != ref) continue;
        *link = ref->next;
        break;
    }
    ref->target = NULL;
    ref->next   = NULL;
}

void WeakRefsExpire(const void *target)
{
    for (WeakRef *ref = s_weak_refs; ref; ref = ref->next) {
        if (ref->target == target) ref->target = NULL;
    }
}

static int has_weak_ref(const void *target)
{
    for (const WeakRef *ref = s_weak_refs; ref; ref = ref->next) {
        if (ref->target == target) return 1;
    }
    return 0;
}

/* ---- the heroes' own sheets --------------------------------------- */

AnimAsset *HeroWalkSheet(const Entity *e)
{
    if (!e) return NULL;
    if (e == g_actor[0]) return g_ebek_atlas;
    if (e == g_actor[1]) return g_fjej_atlas;
    return NULL;
}

/* ---- one asset ----------------------------------------------------- */

/* Free an asset no entity shows, and whatever else still points into it. */
static void free_asset(AnimAsset *a)
{
    WeakRefsExpire(a);
    ForgetSavedAtlas(a);
    if (g_walk_fld_pixels &&
        (uintptr_t)g_walk_fld_pixels - (uintptr_t)a->raw_buffer < a->raw_size) {
        g_walk_fld_pixels = NULL;
    }
    FreeAsset(a);
}

/* Is another asset loaded from the same file? Sounds are kept by file name,
 * so they must go on while one copy is left. */
static int has_twin(const AnimAsset *a)
{
    for (int i = 0; i < g_update_table_count; ++i) {
        const struct UpdateRegEntry *reg = &g_update_table[i];
        if (reg->kind != REG_KIND_ASSET && reg->kind != REG_KIND_RETIRED) continue;
        const AnimAsset *other = (const AnimAsset *)reg->e;
        if (other != a && strcmp(other->name, a->name) == 0) return 1;
    }
    return 0;
}

void ReleaseAsset(AnimAsset *a)
{
    if (!a) return;
    if (!has_twin(a)) StopAllSfxForAsset(a->name);
    free_asset(a);
}

static int shows_asset(const Entity *e, const AnimAsset *a)
{
    return e && ent_ptr_resolve(EOFF(e, ENT_OFF_ATLAS_SLOT, uint32_t)) == a;
}

static int is_asset_in_use(const AnimAsset *a)
{
    for (int i = 0; i < g_update_table_count; ++i) {
        const struct UpdateRegEntry *reg = &g_update_table[i];
        if (reg->kind == REG_KIND_RETIRED) continue;
        if (reg->kind == REG_KIND_ASSET ? (const void *)reg->e == a
                                        : shows_asset(reg->e, a)) return 1;
    }
    /* Sprites that found no room in the table above are still drawn. */
    for (int i = 0; i < EntityListCount(/*click_list=*/0); ++i) {
        if (shows_asset(EntityListAt(/*click_list=*/0, i), a)) return 1;
    }
    return IsAtlasSaved(a) || has_weak_ref(a);
}

void RetireAsset(AnimAsset *a)
{
    if (!a) return;
    /* An asset that had two ids comes here twice. */
    for (int i = 0; i < g_update_table_count; ++i) {
        if (g_update_table[i].kind == REG_KIND_RETIRED &&
            g_update_table[i].e == (Entity *)a) return;
    }
    RegisterEntityForUpdate((Entity *)a, REG_KIND_RETIRED, 0);
}

void SweepRetiredAssets(void)
{
    for (int i = g_update_table_count - 1; i >= 0; --i) {
        if (g_update_table[i].kind != REG_KIND_RETIRED) continue;
        AnimAsset *a = (AnimAsset *)g_update_table[i].e;
        if (is_asset_in_use(a)) continue;
        UnregisterEntityByPtr((Entity *)a);
        ReleaseAsset(a);
    }
}

/* ---- the whole room ------------------------------------------------- */

static void free_room_thing(Entity *e, uint16_t kind)
{
    if (kind == REG_KIND_ASSET || kind == REG_KIND_RETIRED) {
        free_asset((AnimAsset *)e);
    } else {
        FreeEntity(e);
    }
}

void ReleaseRoom(void)
{
    ForgetSavedEntityState();
    EntityListClearWith(free_room_thing);

    /* The heroes go to the next room in their own clothes: a sheet they
     * borrowed for a gesture has just been freed. */
    for (int i = 0; i < 2; ++i) {
        if (!g_actor[i]) continue;
        EOFF(g_actor[i], ENT_OFF_ATLAS_SLOT, uint32_t) =
            ent_ptr_intern(HeroWalkSheet(g_actor[i]));
    }
}
