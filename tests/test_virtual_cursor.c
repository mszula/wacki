/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_virtual_cursor.c — the hand-over between mouse and keys / pad
 * (src/platform/sdl/virtual_cursor.c). */

#include "test.h"
#include "../src/platform/sdl/virtual_cursor.h"

#include <string.h>

#define W 640
#define H 480

static VirtualCursor v;
static int16_t x, y;

static void start(void) { memset(&v, 0, sizeof v); x = 320; y = 240; }
static void key(int dx, int dy) { vcur_step(&v, dx, dy, 0, 0, W, H, &x, &y); }
static int  mouse(int mx, int my) { return vcur_mouse(&v, mx, my, W, H, &x, &y); }

TEST(vcur_keys_continue_from_the_mouse_position)
{
    start();
    key(1, 0);                      /* keys were used before the mouse... */
    key(0, 0);
    v.led = 0;
    mouse(100, 50);                 /* ...which then moved the cursor away */
    ASSERT_EQ(x, 100); ASSERT_EQ(y, 50);
    key(1, 0);
    ASSERT_EQ(x, 101); ASSERT_EQ(y, 50);
}

TEST(vcur_mouse_continues_from_the_key_position)
{
    start();
    ASSERT_EQ(mouse(100, 50), 0);
    for (int i = 0; i < 40; ++i) key(1, 1);
    int16_t kx = x, ky = y;
    ASSERT_TRUE(kx > 200);
    ASSERT_EQ(mouse(103, 48), 1);   /* 3 px right, 2 px up */
    ASSERT_EQ(x, kx + 3); ASSERT_EQ(y, ky - 2);

    /* The caller warps; the report of the warp itself must not move it. */
    vcur_warped(&v, x, y);
    ASSERT_EQ(mouse(x, y), 0);
    ASSERT_EQ(x, kx + 3); ASSERT_EQ(y, ky - 2);
    ASSERT_EQ(mouse(10, 20), 0);    /* plain mouse again: absolute */
    ASSERT_EQ(x, 10); ASSERT_EQ(y, 20);
}

TEST(vcur_warp_report_is_harmless_while_a_key_is_held)
{
    start();
    mouse(100, 50);
    for (int i = 0; i < 40; ++i) key(1, 0);
    mouse(101, 50);
    int16_t warp_x = x, warp_y = y;
    vcur_warped(&v, warp_x, warp_y);
    key(1, 0);                      /* still held, before the report arrives */
    int16_t kx = x;
    mouse(warp_x, warp_y);
    ASSERT_EQ(x, kx); ASSERT_EQ(y, warp_y);
}

TEST(vcur_first_mouse_event_after_keys_does_not_jump)
{
    start();
    key(0, 1);
    int16_t ky = y;
    ASSERT_EQ(mouse(5, 5), 1);      /* pointer position not known before */
    ASSERT_EQ(x, 320); ASSERT_EQ(y, ky);
}

TEST(vcur_stays_on_screen)
{
    start();
    for (int i = 0; i < 200; ++i) key(1, -1);
    ASSERT_EQ(x, W - 1); ASSERT_EQ(y, 0);
    mouse(0, 0);
    mouse(-50, 700);
    ASSERT_EQ(x, W - 1 - 50); ASSERT_EQ(y, H - 1);
}

TEST(vcur_key_ramp_and_stick_remainder)
{
    start();
    key(1, 0);
    ASSERT_EQ(x, 321);              /* a tap is one pixel */
    for (int i = 0; i < 20; ++i) key(1, 0);
    int16_t before = x;
    key(1, 0);
    ASSERT_EQ(x - before, 8);       /* full speed */
    key(0, 0);
    key(1, 0);
    ASSERT_EQ(x - before, 9);       /* released: slow again */

    start();
    for (int i = 0; i < 4; ++i) vcur_step(&v, 0, 0, 0.25f, 0, W, H, &x, &y);
    ASSERT_EQ(x, 321);
}

SUITE(virtual_cursor)
{
    RUN_TEST(vcur_keys_continue_from_the_mouse_position);
    RUN_TEST(vcur_mouse_continues_from_the_key_position);
    RUN_TEST(vcur_warp_report_is_harmless_while_a_key_is_held);
    RUN_TEST(vcur_first_mouse_event_after_keys_does_not_jump);
    RUN_TEST(vcur_stays_on_screen);
    RUN_TEST(vcur_key_ramp_and_stick_remainder);
}
