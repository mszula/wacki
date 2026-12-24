/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_menu.c — RunMenuScene input handling.
 *
 * Runs the real menu loop over tiny SceneDefs without any assets. The
 * loop calls TickMenuMusic exactly once per frame, right before it polls
 * the keyboard, so the stub below doubles as the "player": each test
 * installs a hook that presses keys / raises latches on a given frame.
 *
 * Not covered here (needs SDL events): the key-repeat filter in
 * platform_sdl.c::handle_keydown.
 *
 * Reference: src/menu/menu_loop.c.
 */

#include "test.h"
#include "wacki.h"

#include <stdint.h>
#include <string.h>

/* ---- engine symbols the menu code links against -------------------- */

uint8_t    g_rmb_clicked;
uint16_t   g_key_state;
uint8_t    g_pause_menu_request;
uint8_t    g_quicksave_request;
uint8_t    g_quickload_request;
AnimAsset *g_menu_asset_10;

void UpdateCursorState(void) {}
void PaintCursor(void)       {}
void paint_anim_button_at(AnimAsset *atlas, uint16_t frame,
                          int16_t dx, int16_t dy, int opaque)
{ (void)atlas; (void)frame; (void)dx; (void)dy; (void)opaque; }

int      HasPendingKey(void) { return (g_key_state & 0xFF) != 0; }
uint16_t WaitForKey(void)
{
    uint16_t k = g_key_state & 0xFF;
    g_key_state &= 0xFF00;
    return k;
}

/* The scripted player: called once per menu frame with the frame number. */
static void (*s_player)(int frame);
static int    s_frame;

void TickMenuMusic(void) { if (s_player) s_player(++s_frame); }

/* ---- helpers -------------------------------------------------------- */

#define KEY_ESC          0x1B
#define RC_ESC           4
#define RC_CLOSED        3
#define FRAME_PRESS      2     /* the player acts on this frame */
#define FRAME_CLOSE      4     /* ... and the scene closes on this one */

static int run_scene(SceneDef *scene, void (*player)(int))
{
    s_player = player;
    s_frame  = 0;
    int rc = RunMenuScene(1, scene);
    s_player = NULL;
    return rc;
}

static int close_on_frame(int trigger)
{
    (void)trigger;
    return s_frame >= FRAME_CLOSE ? RC_CLOSED : 0;
}

static void press_every_hotkey(int frame)
{
    if (frame != FRAME_PRESS) return;
    g_pause_menu_request = 1;       /* F12 / START / Android Back */
    g_quicksave_request  = 1;       /* F5 */
    g_quickload_request  = 1;       /* F9 */
    g_rmb_clicked        = 1;       /* Tab / pad B */
}

static void press_esc(int frame)
{
    if (frame == FRAME_PRESS) g_key_state = KEY_ESC;
}

/* ---- tests ----------------------------------------------------------- */

TEST(hotkeys_pressed_in_a_menu_die_with_it)
{
    /* Issue 18: they used to stay latched and fire on the first gameplay
     * frame — F12 reopened the quit window, F5 overwrote the quicksave. */
    SceneDef scene = { .on_click = close_on_frame };

    ASSERT_EQ(run_scene(&scene, press_every_hotkey), RC_CLOSED);
    ASSERT_EQ(g_pause_menu_request, 0);
    ASSERT_EQ(g_quicksave_request,  0);
    ASSERT_EQ(g_quickload_request,  0);
    ASSERT_EQ(g_rmb_clicked,        0);
}

TEST(esc_closes_the_menu_and_is_consumed)
{
    SceneDef scene = { 0 };

    ASSERT_EQ(run_scene(&scene, press_esc), RC_ESC);
    ASSERT_EQ(g_key_state & 0xFF, 0);
}

TEST(discard_pending_input_clears_clicks_and_keys)
{
    press_every_hotkey(FRAME_PRESS);
    g_lmb_clicked = 1;
    g_key_state   = 0x0100 | KEY_ESC;

    DiscardPendingInput();

    ASSERT_EQ(g_pause_menu_request, 0);
    ASSERT_EQ(g_lmb_clicked, 0);
    ASSERT_EQ(g_rmb_clicked, 0);
    ASSERT_EQ(g_key_state, 0x0100);     /* only the key byte is dropped */
}

SUITE(menu)
{
    RUN_TEST(hotkeys_pressed_in_a_menu_die_with_it);
    RUN_TEST(esc_closes_the_menu_and_is_consumed);
    RUN_TEST(discard_pending_input_clears_clicks_and_keys);
}
