/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/counting_heap.c — the engine's heap (src/heap.c, compiled in here
 * instead of on its own) with a count of the blocks in use. A test takes
 * g_live_blocks before and after to see what a call leaves behind.
 */

#include <stdlib.h>

int g_live_blocks = 0;

static void *counted_malloc(size_t n)
{
    void *p = malloc(n);
    if (p) ++g_live_blocks;
    return p;
}

static void counted_free(void *p)
{
    if (p) --g_live_blocks;
    free(p);
}

#define malloc counted_malloc
#define free   counted_free
#include "../src/heap.c"
