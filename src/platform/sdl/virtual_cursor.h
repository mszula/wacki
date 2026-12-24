/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/sdl/virtual_cursor.h — one cursor, two ways to move it.
 *
 * The keyboard, the d-pad and the analog stick move the engine's cursor in
 * steps; a mouse reports where the (hidden) OS pointer is. Neither side knows
 * about the other, so without care the cursor jumps whenever the player changes
 * hands. This module holds the arithmetic and the hand-over rule, without SDL,
 * so it can be unit-tested; platform_sdl.c feeds it events and warps the OS
 * pointer when told to. */
#ifndef WACKI_VIRTUAL_CURSOR_H
#define WACKI_VIRTUAL_CURSOR_H

#include <stdint.h>

typedef struct {
    int   hold_ticks;          /* how long the d-pad has been held */
    float rem_x, rem_y;        /* analog sub-pixel remainder */
    int   led;                 /* keys / pad moved the cursor since the mouse
                                * did: the OS pointer is somewhere else */
    int   seen;                /* os_x / os_y are known */
    int   os_x, os_y;          /* last reported OS pointer position */
} VirtualCursor;

/* One tick of keyboard / d-pad (dx, dy: direction) and stick (ax, ay: pixels)
 * input. Moves the cursor from where it is now, whoever put it there, and keeps
 * it inside w x h. */
void vcur_step(VirtualCursor *v, int dx, int dy, float ax, float ay,
               int w, int h, int16_t *cx, int16_t *cy);

/* The OS pointer moved to x, y. The cursor goes there too, unless keys / pad
 * had moved it: then it continues from its own place by the distance the
 * pointer moved, and the function returns 1. The caller should then put the OS
 * pointer at the cursor and call vcur_warped. */
int  vcur_mouse(VirtualCursor *v, int x, int y,
                int w, int h, int16_t *cx, int16_t *cy);

/* The OS pointer was put at the cursor position x, y. */
void vcur_warped(VirtualCursor *v, int x, int y);

#endif /* WACKI_VIRTUAL_CURSOR_H */
