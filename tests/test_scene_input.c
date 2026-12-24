/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_scene_input.c — when HandleSceneInput may act on a click.
 *
 * Scripts and room loads pump frame ticks, and every tick calls
 * HandleSceneInput. Player input must wait until they are done.
 */

#include "test.h"
#include "wacki.h"
#include "test_engine_stubs.h"

#include <stdint.h>
#include <string.h>

extern void HandleSceneInput(void);
extern int  RunScriptInterpreter(uint16_t this_id, uint16_t that_id,
                                 uint8_t *bytecode);
extern void test_set_click_list(Entity **list, int n);

extern const DemoScene *g_current_scene;
extern int      g_scene_loading;
extern uint16_t g_stub_dispatch_verb[];
extern int      g_stub_dispatch_count;
extern void   (*g_stub_dispatch_hook)(uint16_t obj_id, uint16_t verb_id);
extern void   (*g_stub_frame_hook)(void);

#define THING_VERB      0x55
#define THING_X         100
#define THING_Y         100
#define THING_SIZE      40
#define CLICK_KIND_RECT 2
#define BBOX_HIT_FLAG   0x8004

static uint8_t   s_thing[256];
static uint8_t   s_thing_click[256];
static DemoScene s_scene;

/* A room with one clickable thing and the mouse button pressed on it. */
static void setup_click(void)
{
    vm_stubs_reset();
    memset(s_thing, 0, sizeof s_thing);
    memset(s_thing_click, 0, sizeof s_thing_click);
    *(int16_t  *)(s_thing + 0x0A) = THING_X;
    *(int16_t  *)(s_thing + 0x0C) = THING_Y;
    *(uint16_t *)(s_thing + 0x0E) = THING_SIZE;
    *(uint16_t *)(s_thing + 0x10) = THING_SIZE;
    *(uint16_t *)(s_thing + 0x14) = BBOX_HIT_FLAG;
    *(uint16_t *)(s_thing_click + 0x08) = CLICK_KIND_RECT;
    *(uint32_t *)(s_thing_click + 0x0A) = ent_ptr_intern(s_thing);
    *(uint16_t *)(s_thing_click + 0x12) = THING_VERB;
    Entity *list[1] = { (Entity *)s_thing_click };
    test_set_click_list(list, 1);

    g_current_scene = &s_scene;
    g_mouse_x = THING_X + THING_SIZE / 2;
    g_mouse_y = THING_Y + THING_SIZE / 2;
    g_lmb_clicked = 1;
    g_rmb_clicked = 0;
    g_stub_dispatch_count = 0;
}

static void teardown_click(void)
{
    g_current_scene      = NULL;
    g_scene_loading      = 0;
    g_lmb_clicked        = 0;
    g_rmb_clicked        = 0;
    g_mouse_x = g_mouse_y = 0;
    g_active_actor       = 0;
    g_stub_dispatch_hook = NULL;
    g_stub_frame_hook    = NULL;
    test_set_click_list(NULL, 0);
}

TEST(click_on_thing_dispatches_once)
{
    setup_click();
    HandleSceneInput();
    ASSERT_EQ(g_stub_dispatch_count, 1);
    ASSERT_EQ(g_stub_dispatch_verb[0], THING_VERB);
    HandleSceneInput();
    ASSERT_EQ(g_stub_dispatch_count, 1);
    teardown_click();
}

/* The script here is NOT started by HandleSceneInput: it stands for a
 * queued click or a room's enter script. */
TEST(input_waits_for_running_script)
{
    static uint16_t two_ticks[] = { 0x0113, 0, 0x0113, 0, 0x0156, 0 };

    setup_click();
    g_rmb_clicked     = 1;
    g_stub_frame_hook = HandleSceneInput;
    RunScriptInterpreter(0, 0, (uint8_t *)two_ticks);
    ASSERT_EQ(g_stub_process_frame_calls, 2);
    ASSERT_EQ(g_stub_dispatch_count, 0);
    ASSERT_EQ(g_active_actor, 0);
    ASSERT_EQ(g_lmb_clicked, 1);           /* left for the script to read */

    HandleSceneInput();                    /* script over */
    ASSERT_EQ(g_stub_dispatch_count, 1);
    ASSERT_EQ(g_active_actor, 1);
    teardown_click();
}

TEST(input_waits_for_room_load)
{
    setup_click();
    g_scene_loading = 1;
    HandleSceneInput();
    ASSERT_EQ(g_stub_dispatch_count, 0);
    teardown_click();
}

static void click_again(uint16_t obj, uint16_t verb)
{
    (void)obj; (void)verb;
    g_lmb_clicked = 1;
}

TEST(click_during_click_script_is_dropped)
{
    setup_click();
    g_stub_dispatch_hook = click_again;
    HandleSceneInput();
    HandleSceneInput();
    ASSERT_EQ(g_stub_dispatch_count, 1);
    teardown_click();
}

SUITE(scene_input)
{
    RUN_TEST(click_on_thing_dispatches_once);
    RUN_TEST(input_waits_for_running_script);
    RUN_TEST(input_waits_for_room_load);
    RUN_TEST(click_during_click_script_is_dropped);
}
