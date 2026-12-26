/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_touch_layout.c — Android picture + control geometry
 * (src/platform/android/touch_layout.c) across screen shapes. */

#include "test.h"
#include "../src/platform/android/touch_layout.h"

#define PANEL_TOP_Y     400        /* inventory panel, in 640x480 pixels */
#define SCREEN_H        480
#define MIN_LMB_PERMIL  70         /* smallest usable radius, 1/1000 of height */
#define MIN_RMB_PERMIL  45

static const int kSizes[][2] = {
    { 1024,  768 }, { 2048, 1536 }, { 640, 480 },   /* 4:3 */
    { 2208, 1840 }, { 1800, 1800 },                 /* unfolded phones */
    { 1280,  800 }, { 2560, 1600 },                 /* 16:10 tablets */
    { 1920, 1080 }, { 1280,  720 },                 /* 16:9 */
    { 2400, 1080 }, { 3120, 1440 },                 /* tall phones */
};
#define SIZE_COUNT ((int)(sizeof kSizes / sizeof kSizes[0]))

/* Every shape must leave both buttons big enough, on screen, apart from each
 * other and clear of the inventory panel. */
static int buttons_ok(int w, int h)
{
    TouchLayout t;
    touch_layout_compute(w, h, &t);
    int panel_top = t.game_y + t.game_h * PANEL_TOP_Y / SCREEN_H;
    const TouchCircle *b[2] = { &t.lmb, &t.rmb };

    if (t.lmb.r * 1000 < t.game_h * MIN_LMB_PERMIL) return 0;
    if (t.rmb.r * 1000 < t.game_h * MIN_RMB_PERMIL) return 0;
    for (int i = 0; i < 2; ++i) {
        if (b[i]->cx - b[i]->r < 0 || b[i]->cx + b[i]->r > w) return 0;
        if (b[i]->cy - b[i]->r < 0 || b[i]->cy + b[i]->r > panel_top) return 0;
    }
    return t.rmb.cy + t.rmb.r < t.lmb.cy - t.lmb.r;
}

TEST(touch_layout_buttons_usable_on_every_shape)
{
    for (int i = 0; i < SIZE_COUNT; ++i)
        ASSERT_TRUE(buttons_ok(kSizes[i][0], kSizes[i][1]));
}

TEST(touch_layout_4_3_overlays_the_picture_at_the_right_edge)
{
    TouchLayout t;
    touch_layout_compute(1024, 768, &t);
    ASSERT_EQ(t.game_x, 0);
    ASSERT_EQ(t.game_w, 1024);
    ASSERT_EQ(t.lmb.cx + t.lmb.r, 1024);
    ASSERT_EQ(t.stick.r, 0);              /* no left bar, no stick */
}

TEST(touch_layout_wide_screens_keep_controls_in_the_bars)
{
    TouchLayout t;
    touch_layout_compute(1920, 1080, &t);
    /* The numbers the overlay used before it had minimum sizes. */
    ASSERT_EQ(t.game_x, 240);   ASSERT_EQ(t.game_w, 1440);
    ASSERT_EQ(t.stick.cx, 120); ASSERT_EQ(t.stick.cy, 540); ASSERT_EQ(t.stick.r, 100);
    ASSERT_EQ(t.lmb.cx, 1800);  ASSERT_EQ(t.lmb.cy, 540);   ASSERT_EQ(t.lmb.r, 96);
    ASSERT_EQ(t.rmb.cx, 1800);  ASSERT_EQ(t.rmb.cy, 354);   ASSERT_EQ(t.rmb.r, 62);
    touch_layout_compute(2400, 1080, &t);
    ASSERT_TRUE(t.lmb.cx - t.lmb.r >= t.game_x + t.game_w);
    ASSERT_TRUE(t.stick.cx + t.stick.r <= t.game_x);
}

SUITE(touch_layout)
{
    RUN_TEST(touch_layout_buttons_usable_on_every_shape);
    RUN_TEST(touch_layout_4_3_overlays_the_picture_at_the_right_edge);
    RUN_TEST(touch_layout_wide_screens_keep_controls_in_the_bars);
}
