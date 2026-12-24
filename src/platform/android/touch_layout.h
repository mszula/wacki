/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/android/touch_layout.h — where the picture and the on-screen
 * controls go in a window of a given size. Pure geometry in window pixels, no
 * SDL, so the unit tests can check it for any screen shape. */
#ifndef WACKI_TOUCH_LAYOUT_H
#define WACKI_TOUCH_LAYOUT_H

typedef struct { int cx, cy, r; } TouchCircle;     /* r == 0: not there */

typedef struct {
    int         game_x, game_y, game_w, game_h;    /* centred 4:3 picture */
    TouchCircle stick;                             /* left: moves the cursor */
    TouchCircle lmb;                               /* right: walk / use */
    TouchCircle rmb;                               /* above it: switch actor */
} TouchLayout;

/* The buttons live in the bar right of the picture. When the bar is too narrow
 * for a usable size (4:3 tablets, unfolded phones) they keep a minimum size,
 * move to the right edge and overlay the picture, always above the inventory
 * panel. The stick has no minimum: without a left bar the cursor is moved by
 * dragging on the picture. */
void touch_layout_compute(int win_w, int win_h, TouchLayout *out);

#endif /* WACKI_TOUCH_LAYOUT_H */
