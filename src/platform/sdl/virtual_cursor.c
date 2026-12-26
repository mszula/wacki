/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/sdl/virtual_cursor.c — see virtual_cursor.h. */

#include "virtual_cursor.h"

/* The acceleration curve mirrors what OnionOS apps do — slow at first so
 * single-pixel hit targets stay reachable, then ramps up. */
#define VCUR_BASE_PIXELS_PER_TICK   1
#define VCUR_MAX_PIXELS_PER_TICK    8
#define VCUR_ACCEL_TICKS            10    /* ticks to reach max speed */

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void vcur_step(VirtualCursor *v, int dx, int dy, float ax, float ay,
               int w, int h, int16_t *cx, int16_t *cy)
{
    if (dx == 0 && dy == 0 && ax == 0.0f && ay == 0.0f) {
        v->hold_ticks = 0;
        v->rem_x = v->rem_y = 0.0f;
        return;
    }

    int x = *cx, y = *cy;

    /* Discrete d-pad / arrow keys: ±1 per axis with the accel ramp. The ramp
     * advances ONLY while the d-pad is held, once per tick, and restarts on
     * release so the next tap is precise again. */
    if (dx != 0 || dy != 0) {
        int speed = VCUR_BASE_PIXELS_PER_TICK +
            (v->hold_ticks * (VCUR_MAX_PIXELS_PER_TICK - VCUR_BASE_PIXELS_PER_TICK))
            / VCUR_ACCEL_TICKS;
        if (speed > VCUR_MAX_PIXELS_PER_TICK) speed = VCUR_MAX_PIXELS_PER_TICK;
        x += clamp(dx, -1, 1) * speed;
        y += clamp(dy, -1, 1) * speed;
        ++v->hold_ticks;
    } else {
        v->hold_ticks = 0;
    }

    /* Analog stick: proportional, carrying the sub-pixel remainder so a
     * gentle push still creeps the cursor for fine aiming. */
    v->rem_x += ax;
    v->rem_y += ay;
    int mvx = (int)v->rem_x; v->rem_x -= (float)mvx; x += mvx;
    int mvy = (int)v->rem_y; v->rem_y -= (float)mvy; y += mvy;

    *cx = (int16_t)clamp(x, 0, w - 1);
    *cy = (int16_t)clamp(y, 0, h - 1);
    v->led = 1;
}

int vcur_mouse(VirtualCursor *v, int x, int y,
               int w, int h, int16_t *cx, int16_t *cy)
{
    /* Own difference instead of the event's xrel / yrel: those include the
     * jump of our own warp, and the cursor must not repeat it. */
    int dx = v->seen ? x - v->os_x : 0;
    int dy = v->seen ? y - v->os_y : 0;
    v->os_x = x;
    v->os_y = y;
    v->seen = 1;

    if (!v->led) {
        *cx = (int16_t)x;
        *cy = (int16_t)y;
        return 0;
    }
    *cx = (int16_t)clamp(*cx + dx, 0, w - 1);
    *cy = (int16_t)clamp(*cy + dy, 0, h - 1);
    return 1;
}

void vcur_warped(VirtualCursor *v, int x, int y)
{
    v->os_x = x;
    v->os_y = y;
    v->seen = 1;
    v->led  = 0;
}
