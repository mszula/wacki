/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_walker.c — how an entity steps along a straight walk.
 *
 * Runs the production walk opcode (0x15) of the per-entity VM through
 * EntityWalkerTick and pins its pixel-exact path.
 *
 * The walk uses 16.16 fixed-point accumulators (+0x44 X, +0x48 Y on the
 * Entity) and per-step increments (+0x4C dx, +0x50 dy). One step does:
 * accumulator += increment; new screen pos = high 16 bits. An axis stops
 * when its high 16 bits reach the integer target (+0x54 tx, +0x56 ty).
 *
 * Critical "Fjej overshoot bug" reference:
 *   under -fstrict-aliasing the compiler reordered int32 += / int16 ==
 *   reads on the SAME memory, causing 1-px overshoots. The port uses
 *   -fno-strict-aliasing + per-iteration local copies; these tests verify
 *   pixel-perfect convergence, which would expose any regression.
 */

#include "test.h"
#include "wacki.h"

#include <stdint.h>
#include <string.h>

extern Entity  *g_render_list_head;
extern uint16_t g_frame_delta_ticks;
extern void     EntityWalkerTick(Entity *head);
extern void     LinkEntityToList(Entity **head, Entity *e, int position);

/* ---- one entity whose script is a single walk instruction --------------- */

#define PVM_WALK_TO      0x15              /* operands: x, y, steps per tick */
#define PVM_STOP_RESET   0x1F
#define STATE_WALKING    0x01              /* +0x3A bit 0 */

static uint16_t  s_w[1] = { 1 }, s_h[1] = { 1 }, s_d[1] = { 0 };
static uint8_t   s_pixel[1];
static uint8_t  *s_pixels[1] = { s_pixel };
static AnimAsset s_sheet = {
    .frame_count = 1,
    .off_widths  = s_w, .off_heights = s_h,
    .off_drawX   = s_d, .off_drawY   = s_d,
    .pixel_ptrs  = s_pixels,
};
static uint16_t  s_script[6];              /* the VM reads one word ahead */
static uint8_t   s_entity[256];

static void start_walk(int x, int y, int tx, int ty, uint16_t steps)
{
    s_script[0] = PVM_WALK_TO | (4u << 8);
    s_script[1] = (uint16_t)tx;
    s_script[2] = (uint16_t)ty;
    s_script[3] = steps;
    s_script[4] = PVM_STOP_RESET | (1u << 8);

    memset(s_entity, 0, sizeof s_entity);
    EOFF(s_entity, ENT_OFF_ANCHOR_X, int16_t) = (int16_t)x;
    EOFF(s_entity, ENT_OFF_ANCHOR_Y, int16_t) = (int16_t)y;
    EOFF(s_entity, ENT_OFF_ATLAS_SLOT,    uint32_t) = ent_ptr_intern(&s_sheet);
    EOFF(s_entity, ENT_OFF_BYTECODE_SLOT, uint32_t) = ent_ptr_intern(s_script);

    g_frame_delta_ticks = 1;
    EntityListClearAll();
    LinkEntityToList(&g_render_list_head, (Entity *)s_entity, 0);
}

static int pos_x(void) { return EOFF(s_entity, ENT_OFF_ANCHOR_X, int16_t); }
static int pos_y(void) { return EOFF(s_entity, ENT_OFF_ANCHOR_Y, int16_t); }

/* Run `n` ticks; returns 1 when the last one ended the walk. */
static int walk(int n)
{
    while (n-- > 0) EntityWalkerTick(NULL);
    return !(EOFF(s_entity, ENT_OFF_STATE_FLAGS, uint16_t) & STATE_WALKING);
}

/* Ticks until the walk ends, or -1 when it does not within `limit`. */
static int walk_to_end(int limit)
{
    for (int t = 1; t <= limit; ++t)
        if (walk(1)) return t;
    return -1;
}

/* ---- tests -------------------------------------------------------------- */

/* The walk ends one tick after the last pixel: a step clears an axis when
 * it STARTS on the target, not when it lands there. */
static void check_walk(int x, int y, int tx, int ty, int distance)
{
    start_walk(x, y, tx, ty, 1);
    int ticks = walk_to_end(distance + 2);
    int end_x = pos_x(), end_y = pos_y();
    EntityListClearAll();
    ASSERT_EQ(ticks, distance + 1);
    ASSERT_EQ(end_x, tx);
    ASSERT_EQ(end_y, ty);
}

TEST(x_axis_reaches_target)       { check_walk(100, 200, 150, 200,  50); }
TEST(y_axis_reaches_target)       { check_walk( 50,  80,  50, 130,  50); }
TEST(diagonal_reaches_target)     { check_walk(  0,   0,  40,  30,  40); }
TEST(no_distance_ends_at_once)    { check_walk(320, 240, 320, 240,   0); }
TEST(one_pixel_reaches_target)    { check_walk(  0,   0,   1,   0,   1); }
/* An actor entering from beyond the left edge. */
TEST(negative_start_reaches_target) { check_walk(-10, 50, 50, 50,   60); }

/* Increments that do not divide evenly: the slow axis may lag behind, but
 * it must still get there and stop there. */
static void check_uneven_walk(int x, int y, int tx, int ty)
{
    start_walk(x, y, tx, ty, 1);
    int ticks = walk_to_end(2000);
    int end_x = pos_x(), end_y = pos_y();
    EntityListClearAll();
    ASSERT_TRUE(ticks > 0);
    ASSERT_EQ(end_x, tx);
    ASSERT_EQ(end_y, ty);
}

TEST(flat_diagonal_reaches_target)    { check_uneven_walk(0, 0, 100, 5); }
TEST(reverse_diagonal_reaches_target) { check_uneven_walk(100, 100, 30, 60); }
TEST(long_walk_reaches_target)        { check_uneven_walk(40, 380, 590, 420); }

TEST(steps_per_tick_set_the_speed)
{
    start_walk(0, 0, 100, 0, 4);
    walk(10);
    ASSERT_EQ(pos_x(), 40);
    start_walk(0, 0, 100, 0, 1);
    walk(10);
    ASSERT_EQ(pos_x(), 10);
    EntityListClearAll();
}

/* Large steps that jump over the target must stop on it. */
TEST(large_steps_do_not_overshoot)
{
    start_walk(0, 0, 7, 0, 5);
    walk(20);
    ASSERT_EQ(pos_x(), 7);
    ASSERT_EQ(pos_y(), 0);
    EntityListClearAll();
}

/* The path is laid out once, on the first tick. Laying it out again from
 * the rounded position on every tick would bend the walk. */
TEST(path_is_planned_once)
{
    start_walk(0, 0, 100, 30, 1);
    walk(50);
    ASSERT_EQ(pos_x(), 50);
    int32_t slope = (30 * 0x10000) / 100;
    ASSERT_EQ(EOFF(s_entity, ENT_OFF_WALKER_Y, int32_t), 50 * slope);
    ASSERT_EQ(EOFF(s_entity, ENT_OFF_WALKER_DY_REM, int32_t), slope);
    EntityListClearAll();
}

SUITE(walker)
{
    RUN_TEST(x_axis_reaches_target);
    RUN_TEST(y_axis_reaches_target);
    RUN_TEST(diagonal_reaches_target);
    RUN_TEST(no_distance_ends_at_once);
    RUN_TEST(one_pixel_reaches_target);
    RUN_TEST(negative_start_reaches_target);
    RUN_TEST(flat_diagonal_reaches_target);
    RUN_TEST(reverse_diagonal_reaches_target);
    RUN_TEST(long_walk_reaches_target);
    RUN_TEST(steps_per_tick_set_the_speed);
    RUN_TEST(large_steps_do_not_overshoot);
    RUN_TEST(path_is_planned_once);
}
