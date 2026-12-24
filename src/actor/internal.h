/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/actor/internal.h — symbols shared between actor sub-modules.
 *
 * The actor subsystem is split across several .c files (intern.c,
 * registration.c, list.c, walker.c, vm.c, render.c). Symbols that
 * cross those boundaries live here; nothing outside src/actor/ should
 * include this — public actor API is in include/wacki.h.
 */

#ifndef WACKI_ACTOR_INTERNAL_H
#define WACKI_ACTOR_INTERNAL_H

#include "wacki.h"

#include <stdint.h>

/* EOFF / EOFF8 and the ENT_OFF_* constants now live in
 * include/entity_offsets.h (auto-included via wacki.h). */

/* ---- registration table -------------------------------------------- *
 *
 * Per-frame entity dispatch table: 500 slots of (Entity*, kind, id).
 * Look-up is LIFO so re-registrations shadow older ones — needed for
 * scene transitions where a new scene's assets register over old ones
 * without an explicit unregister step.
 *
 * The list-management code (list.c) reads this table directly when
 * filtering "what to preserve across scene transitions" — actor click
 * payloads (kind=4, id=1 or 2) are protected through scene boundaries
 * by matching their owner against g_actor[0]/[1]. */
struct UpdateRegEntry {
    Entity   *e;
    uint16_t  kind;
    uint16_t  id;
};

/* UpdateRegEntry.kind. An asset is not an entity: its `e` is an AnimAsset. */
#define REG_KIND_ASSET    1
#define REG_KIND_SPRITE   2
#define REG_KIND_MASK     3
#define REG_KIND_CLICK    4
#define REG_KIND_RETIRED  5     /* asset taken off its id, see RetireAsset */

#define ACTOR_UPDATE_TABLE_SIZE 500

extern struct UpdateRegEntry g_update_table[ACTOR_UPDATE_TABLE_SIZE];
extern int                   g_update_table_count;

/* EntityListClearAll that hands over everything it takes off the lists and
 * out of the table. `drop` gets each pointer once, however many times it was
 * registered or linked, and may free it. NULL = just forget them. */
typedef void (*EntityDropFn)(Entity *e, uint16_t kind);
void EntityListClearWith(EntityDropFn drop);

#endif /* WACKI_ACTOR_INTERNAL_H */
