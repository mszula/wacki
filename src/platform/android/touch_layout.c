/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/android/touch_layout.c — see touch_layout.h. */

#include "wacki.h"                 /* WACKI_SCREEN_* */
#include "touch_layout.h"

/* Control sizes as fractions of the side bar's width, so they grow with it
 * (wide phone → big bars, 16:9 → ~200 px). */
#define STICK_BAR_FRAC    0.42f
#define LMB_BAR_FRAC      0.40f
#define RMB_BAR_FRAC      0.26f
#define BTN_GAP_BAR_FRAC  0.12f    /* vertical gap LMB↔RMB */

/* Smallest button sizes, as fractions of the picture's height. The RMB comes to
 * about 7 mm across on a phone, the usual lower limit for a touch target. All
 * are below what a 16:9 screen gets from its bars. */
#define LMB_MIN_FRAC      0.075f
#define RMB_MIN_FRAC      0.050f
#define BTN_GAP_MIN_FRAC  0.020f

static int larger(float a, float b) { return (int)(a > b ? a : b); }

void touch_layout_compute(int win_w, int win_h, TouchLayout *out)
{
    /* Picture: fitted to the full height, centred; clamped to the width. */
    int gh = win_h;
    int gw = (int)((long)gh * WACKI_SCREEN_W / WACKI_SCREEN_H);
    if (gw > win_w) {
        gw = win_w;
        gh = (int)((long)gw * WACKI_SCREEN_H / WACKI_SCREEN_W);
    }
    out->game_w = gw;
    out->game_h = gh;
    out->game_x = (win_w - gw) / 2;
    out->game_y = (win_h - gh) / 2;

    int bar_l = out->game_x;
    int bar_r = win_w - (out->game_x + gw);

    out->stick.cx = bar_l / 2;
    out->stick.cy = win_h / 2;
    out->stick.r  = (int)(bar_l * STICK_BAR_FRAC);

    out->lmb.r = larger(bar_r * LMB_BAR_FRAC, gh * LMB_MIN_FRAC);
    out->rmb.r = larger(bar_r * RMB_BAR_FRAC, gh * RMB_MIN_FRAC);
    int gap    = larger(bar_r * BTN_GAP_BAR_FRAC, gh * BTN_GAP_MIN_FRAC);

    /* Middle of the bar, or against the window edge if the bar is narrower
     * than the button. */
    int cx = out->game_x + gw + bar_r / 2;
    if (cx > win_w - out->lmb.r) cx = win_w - out->lmb.r;

    /* LMB centred vertically (mirrors the stick on the left); RMB stacked just
     * above it with a gap, so the two never overlap. */
    out->lmb.cx = cx;
    out->lmb.cy = win_h / 2;
    out->rmb.cx = cx;
    out->rmb.cy = out->lmb.cy - out->lmb.r - out->rmb.r - gap;
}
