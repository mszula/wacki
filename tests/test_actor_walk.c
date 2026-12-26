/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_actor_walk.c — the production actor walker (src/actor/walker.c):
 * binding a walk, following a waypoint path, and the script flags that
 * forbid both.
 *
 * The floor is a wall at x = WALL_X with a gap below WALL_BOTTOM_Y, so a
 * walk from one side to the other needs the waypoint graph.
 */

#include "test.h"
#include "wacki.h"
#include "test_engine_stubs.h"

#include <stdint.h>
#include <string.h>

extern Entity     *g_actor[2];
extern const char *g_actor_walk_anim[2][6];
extern uint32_t    g_script_vars[0x200];
extern int16_t     g_persp_profile[];
extern int         g_persp_band_count;
extern int         g_actor_scale_frozen[2];
extern int       (*g_stub_is_walkable)(int sx, int sy);

extern int  RunScriptInterpreter(uint16_t this_id, uint16_t that_id, uint8_t *bytecode);
extern int  BindActorWalker(int actor_idx, int target_x, int target_y);
extern void PerActorWaypointAdvanceTick(void);
extern void ActorWaypointsSceneInit(int actor_idx);

#define EBEK               0
#define FJEJ               1
#define ACTORS_ACTIVE_FLAG 0x02            /* g_komnata_flags bit 1 */
#define ACTOR_FLAGS_VAR(i) (1 + (i))
#define FROZEN_BIT         0x8000u
#define HOLD_BIT           0x4000u

#define WALL_X         200
#define WALL_BOTTOM_Y  306
#define START_X        100
#define START_Y        250
#define TARGET_X       300
#define TARGET_Y       250

/* Scene bands start at slot 4 (0..3 are the partner perimeter). */
#define FIRST_SCENE_BAND  4
#define BAND_LEFT_X       190
#define BAND_RIGHT_X      210
#define BAND_Y            310

static Entity s_ebek;                      /* only in the tests with both */
static Entity s_fjej;

/* A walk script: one filler instruction, then op 0x15 WALK_TO with an x/y
 * operand pair that the bind patches in place. */
static uint16_t s_walk_script[8];
static uint16_t s_ebek_walk_script[8];
static uint16_t s_action_script[4];

static int floor_with_wall(int sx, int sy)
{
    return sx != WALL_X || sy > WALL_BOTTOM_Y;
}

static void setup_walk(void)
{
    static const uint16_t kWalk[8] = { 0x0209, 1, 0x0415, 0, 0, 0, 0x0221, 0 };
    memcpy(s_walk_script, kWalk, sizeof kWalk);
    s_action_script[0] = 0x0221;

    memset(g_script_vars, 0, sizeof g_script_vars);
    memset(&s_fjej, 0, sizeof s_fjej);
    EOFF(&s_fjej, ENT_OFF_ANCHOR_X, int16_t) = START_X;
    EOFF(&s_fjej, ENT_OFF_ANCHOR_Y, int16_t) = START_Y;
    EOFF(&s_fjej, ENT_OFF_BYTECODE_SLOT, uint32_t) =
        ent_ptr_intern(s_action_script);

    g_actor[0]    = NULL;
    g_actor[FJEJ] = &s_fjej;
    for (int dir = 0; dir < 6; ++dir)
        g_actor_walk_anim[FJEJ][dir] = (const char *)s_walk_script;

    g_stub_is_walkable = floor_with_wall;
    memset(g_persp_profile, 0, sizeof(int16_t) * 2 * FIRST_SCENE_BAND);
    g_persp_profile[FIRST_SCENE_BAND * 2 + 0] = BAND_LEFT_X;
    g_persp_profile[FIRST_SCENE_BAND * 2 + 1] = BAND_Y;
    g_persp_profile[FIRST_SCENE_BAND * 2 + 2] = BAND_RIGHT_X;
    g_persp_profile[FIRST_SCENE_BAND * 2 + 3] = BAND_Y;
    g_persp_band_count = FIRST_SCENE_BAND + 2;
    ActorWaypointsSceneInit(FJEJ);
}

static void teardown_walk(void)
{
    g_stub_is_walkable  = NULL;
    g_persp_band_count  = 0;
    g_actor[EBEK]       = NULL;
    g_actor[FJEJ]       = NULL;
    g_actor_scale_frozen[FJEJ] = 0;
    memset(g_script_vars, 0, sizeof g_script_vars);
    for (int dir = 0; dir < 6; ++dir) {
        g_actor_walk_anim[EBEK][dir] = NULL;
        g_actor_walk_anim[FJEJ][dir] = NULL;
    }
    ActorWaypointsSceneInit(FJEJ);
}

static void *bound_script(void)
{
    return ent_ptr_resolve(EOFF(&s_fjej, ENT_OFF_BYTECODE_SLOT, uint32_t));
}

static int walk_target_x(void)
{
    return EOFF(&s_fjej, ENT_OFF_WALKER_TGT_X, int16_t);
}

/* Put the actor on its current target, as if the leg had been walked. */
static void finish_leg(void)
{
    EOFF(&s_fjej, ENT_OFF_ANCHOR_X, int16_t) =
        EOFF(&s_fjej, ENT_OFF_WALKER_TGT_X, int16_t);
    EOFF(&s_fjej, ENT_OFF_ANCHOR_Y, int16_t) =
        EOFF(&s_fjej, ENT_OFF_WALKER_TGT_Y, int16_t);
    EOFF(&s_fjej, ENT_OFF_WALKER_DX_REM, uint32_t) = 0;
    EOFF(&s_fjej, ENT_OFF_WALKER_DY_REM, uint32_t) = 0;
}

TEST(walk_around_wall_follows_waypoints)
{
    setup_walk();
    ASSERT_EQ(BindActorWalker(FJEJ, TARGET_X, TARGET_Y), 1);
    ASSERT_TRUE(bound_script() == s_walk_script);
    ASSERT_EQ(walk_target_x(), BAND_LEFT_X);

    finish_leg();
    PerActorWaypointAdvanceTick();
    ASSERT_EQ(walk_target_x(), BAND_RIGHT_X);

    finish_leg();
    PerActorWaypointAdvanceTick();
    ASSERT_EQ(walk_target_x(), TARGET_X);
    teardown_walk();
}

/* The girl in the sandbox (issue 14): the entity script that amuses her is
 * also what clears the flag, so a walk must not replace it. */
static void check_walk_refused(uint32_t flag)
{
    setup_walk();
    g_script_vars[ACTOR_FLAGS_VAR(FJEJ)] = flag;
    g_actor_scale_frozen[FJEJ] = 1;

    ASSERT_EQ(BindActorWalker(FJEJ, TARGET_X, TARGET_Y), 0);
    ASSERT_TRUE(bound_script() == s_action_script);
    ASSERT_EQ(EOFF(&s_fjej, ENT_OFF_WALKER_DX_REM, uint32_t), 0u);
    ASSERT_EQ(g_actor_scale_frozen[FJEJ], 1);
    teardown_walk();
}

TEST(frozen_actor_keeps_its_script) { check_walk_refused(FROZEN_BIT); }
TEST(held_actor_keeps_its_script)   { check_walk_refused(HOLD_BIT); }

TEST(partner_flag_does_not_block_walk)
{
    setup_walk();
    g_script_vars[ACTOR_FLAGS_VAR(0)] = FROZEN_BIT | HOLD_BIT;
    ASSERT_EQ(BindActorWalker(FJEJ, TARGET_X, TARGET_Y), 1);
    teardown_walk();
}

/* A path that was still open when a script froze the actor must not start
 * its next leg; it goes on once the flag is cleared. */
static void check_path_waits(uint32_t flag)
{
    setup_walk();
    BindActorWalker(FJEJ, TARGET_X, TARGET_Y);
    finish_leg();
    EOFF(&s_fjej, ENT_OFF_BYTECODE_SLOT, uint32_t) =
        ent_ptr_intern(s_action_script);
    g_script_vars[ACTOR_FLAGS_VAR(FJEJ)] = flag;

    PerActorWaypointAdvanceTick();
    PerActorWaypointAdvanceTick();
    ASSERT_TRUE(bound_script() == s_action_script);

    g_script_vars[ACTOR_FLAGS_VAR(FJEJ)] = 0;
    PerActorWaypointAdvanceTick();
    ASSERT_TRUE(bound_script() == s_walk_script);
    ASSERT_EQ(walk_target_x(), BAND_RIGHT_X);
    teardown_walk();
}

TEST(frozen_actor_path_waits) { check_path_waits(FROZEN_BIT); }
TEST(held_actor_path_waits)   { check_path_waits(HOLD_BIT); }

/* ---- a script that takes the actor over ends his walk ------------------- */

static void check_op_drops_path(uint8_t op, uint8_t len)
{
    setup_walk();
    BindActorWalker(FJEJ, TARGET_X, TARGET_Y);
    finish_leg();

    /* Operands: actor id 2, no script; then END. */
    uint16_t prog[8] = { 0 };
    prog[0] = (uint16_t)(op | (len << 8));
    prog[1] = 2;
    prog[len * 2] = 0x55 | (1u << 8);
    test_inject_entity_for_verb(&s_fjej, 2);
    RunScriptInterpreter(0, 0, (uint8_t *)prog);
    EntityListClearAll();

    PerActorWaypointAdvanceTick();
    int walks_on = bound_script() == s_walk_script && walk_target_x() == BAND_RIGHT_X;
    teardown_walk();
    ASSERT_FALSE(walks_on);
}

TEST(new_script_ends_waypoint_walk)   { check_op_drops_path(0x0E, 2); }
TEST(actor_reset_ends_waypoint_walk)  { check_op_drops_path(0x33, 1); }

/* ---- clicks during a scripted walk -------------------------------------- */

extern void ActorWalkToBlocking(int idx, int16_t tx, int16_t ty);
extern void ActorWalkBothBlocking(int16_t tx, int16_t ty, int mode);
extern void   (*g_stub_frame_hook)(void);

#define VAR_INTERRUPTED  4
#define VAR_UNTOUCHED    7u
#define WAIT_FOR_EITHER  0
#define WAIT_FOR_BOTH    1
/* The walk-together start keeps the second actor back for 50 ticks, 17 frames
 * at this rate; both events come later than that. */
#define TICKS_PER_FRAME  3
#define HEAD_START_FRAMES 17
#define CLICK_FRAME      25
#define ARRIVAL_FRAME    40

static int s_walk_frame;
static int s_click_frame;

static void walk_with_click(void)
{
    ++s_walk_frame;
    if (s_walk_frame == s_click_frame) g_lmb_clicked = 1;
    if (s_walk_frame == ARRIVAL_FRAME) finish_leg();
}

/* Fjej stands ready to walk straight to the target. The player clicks on the
 * way, or not, with click_frame 0. */
static void setup_blocking_walk(int click_frame)
{
    extern uint16_t g_frame_delta_ticks;
    setup_walk();
    g_stub_is_walkable  = NULL;
    g_frame_delta_ticks = TICKS_PER_FRAME;
    g_script_vars[VAR_INTERRUPTED] = VAR_UNTOUCHED;
    g_lmb_clicked     = 0;
    s_walk_frame      = 0;
    s_click_frame     = click_frame;
}

/* Returns the frame the script went on. */
static int run_blocking_walk(uint8_t op, int mode)
{
    g_stub_frame_hook = walk_with_click;
    if (op == 0x11) ActorWalkToBlocking(FJEJ, TARGET_X, TARGET_Y);
    else            ActorWalkBothBlocking(TARGET_X, TARGET_Y, mode);

    g_stub_frame_hook = NULL;
    return s_walk_frame;
}

static int frames_walked(uint8_t op, int mode, int click_frame)
{
    setup_blocking_walk(click_frame);
    return run_blocking_walk(op, mode);
}

/* Franc has to stand by the sandbox before he amuses the girl: a second
 * click on the way used to start the animation wherever he was (issue 14). */
TEST(click_does_not_cut_a_single_walk)
{
    ASSERT_EQ(frames_walked(0x11, 0, CLICK_FRAME), ARRIVAL_FRAME);
    ASSERT_EQ(g_script_vars[VAR_INTERRUPTED], VAR_UNTOUCHED);
    ASSERT_EQ(g_lmb_clicked, 0);
    teardown_walk();
}

TEST(click_does_not_cut_a_walk_for_both)
{
    ASSERT_EQ(frames_walked(0x12, WAIT_FOR_BOTH, CLICK_FRAME), ARRIVAL_FRAME);
    ASSERT_EQ(g_script_vars[VAR_INTERRUPTED], VAR_UNTOUCHED);
    teardown_walk();
}

TEST(click_cuts_a_walk_to_the_exit)
{
    ASSERT_EQ(frames_walked(0x12, WAIT_FOR_EITHER, CLICK_FRAME), CLICK_FRAME);
    ASSERT_EQ(g_script_vars[VAR_INTERRUPTED], 1u);
    ASSERT_EQ(g_lmb_clicked, 0);
    teardown_walk();
}

TEST(walk_to_the_exit_reports_arrival)
{
    ASSERT_EQ(frames_walked(0x12, WAIT_FOR_EITHER, 0), ARRIVAL_FRAME);
    ASSERT_EQ(g_script_vars[VAR_INTERRUPTED], 0u);
    teardown_walk();
}

/* A click in the frame of the arrival comes too late to cut the walk. Told it
 * did, the exit script skips the room change. */
TEST(click_on_arrival_does_not_cut_a_walk_to_the_exit)
{
    ASSERT_EQ(frames_walked(0x12, WAIT_FOR_EITHER, ARRIVAL_FRAME), ARRIVAL_FRAME);
    ASSERT_EQ(g_script_vars[VAR_INTERRUPTED], 0u);
    ASSERT_EQ(g_lmb_clicked, 0);
    teardown_walk();
}

/* Ebek sits in the car, frozen, and the player sends Fjej to the exit. As in
 * the original, the wait does not hold for a frozen actor: he counts as
 * arrived in the first frame after the head start. The zero written then also
 * clears his frozen bit, and no script of the next room does that for him. */
TEST(frozen_actor_ends_a_walk_to_the_exit)
{
    setup_blocking_walk(0);
    memcpy(s_ebek_walk_script, s_walk_script, sizeof s_ebek_walk_script);
    memset(&s_ebek, 0, sizeof s_ebek);
    EOFF(&s_ebek, ENT_OFF_ANCHOR_X, int16_t) = START_X;
    EOFF(&s_ebek, ENT_OFF_ANCHOR_Y, int16_t) = START_Y;
    EOFF(&s_ebek, ENT_OFF_BYTECODE_SLOT, uint32_t) =
        ent_ptr_intern(s_action_script);
    g_actor[EBEK] = &s_ebek;
    for (int dir = 0; dir < 6; ++dir)
        g_actor_walk_anim[EBEK][dir] = (const char *)s_ebek_walk_script;
    g_script_vars[ACTOR_FLAGS_VAR(EBEK)] = FROZEN_BIT;

    ASSERT_EQ(run_blocking_walk(0x12, WAIT_FOR_EITHER), HEAD_START_FRAMES + 1);
    ASSERT_EQ(g_script_vars[ACTOR_FLAGS_VAR(EBEK)], 0u);
    ASSERT_EQ(g_script_vars[VAR_INTERRUPTED], 0u);
    ASSERT_TRUE(ent_ptr_resolve(EOFF(&s_ebek, ENT_OFF_BYTECODE_SLOT, uint32_t))
                == s_action_script);
    teardown_walk();
}

/* An actor waiting left of the screen walks in; a click up there is cut
 * back to the last spot he can stand on. Both lines cross negative
 * coordinates. */
static int floor_from_minus_50(int sx, int sy) { return sx >= -50 && sy >= -20; }

TEST(walk_through_negative_coordinates)
{
    setup_walk();
    g_stub_is_walkable = floor_from_minus_50;
    g_persp_band_count = 0;
    ActorWaypointsSceneInit(FJEJ);

    EOFF(&s_fjej, ENT_OFF_ANCHOR_X, int16_t) = -40;
    EOFF(&s_fjej, ENT_OFF_ANCHOR_Y, int16_t) = -10;
    ASSERT_EQ(BindActorWalker(FJEJ, TARGET_X, TARGET_Y), 1);
    ASSERT_EQ(walk_target_x(), TARGET_X);

    EOFF(&s_fjej, ENT_OFF_ANCHOR_X, int16_t) = 100;
    EOFF(&s_fjej, ENT_OFF_ANCHOR_Y, int16_t) = 0;
    ASSERT_EQ(BindActorWalker(FJEJ, -90, 0), 1);
    ASSERT_EQ(walk_target_x(), -50);
    teardown_walk();
}

/* ---- perspective scale -------------------------------------------------- */

/* Set the room's ramp and return the actor's scale at that height. */
static int scale_at(int actor_y, int base, int min, int step)
{
    g_cursor_speed     = (uint16_t)base;
    g_perspective_min  = (uint16_t)min;
    g_perspective_step = (uint16_t)step;
    EOFF(&s_fjej, ENT_OFF_ANCHOR_Y, int16_t) = (int16_t)actor_y;
    UpdateActorMovement(0, 0);
    return EOFF(&s_fjej, ENT_OFF_SCALE_PCT, int16_t);
}

TEST(scale_follows_height)
{
    uint16_t flags = g_komnata_flags;
    setup_walk();
    g_komnata_flags = ACTORS_ACTIVE_FLAG;

    ASSERT_EQ(scale_at(400, 120, 4, 7), 120);
    ASSERT_EQ(scale_at(330, 120, 4, 7), 80);
    ASSERT_EQ(scale_at(100, 120, 4, 7), 0);        /* past the horizon */
    ASSERT_EQ(scale_at(600, 120, 4, 7), 160);

    /* Hidden, or held by a climb: the scale stays. */
    s_fjej.flags1 |= EFLAGS1_HIDDEN;
    ASSERT_EQ(scale_at(330, 120, 4, 7), 160);
    s_fjej.flags1 &= (uint16_t)~EFLAGS1_HIDDEN;
    g_actor_scale_frozen[FJEJ] = 1;
    ASSERT_EQ(scale_at(330, 120, 4, 7), 160);

    g_komnata_flags = flags;
    teardown_walk();
}

/* Kram.pic and ten more rooms set their own ramp. The actor the player is
 * not driving must follow it too. */
TEST(partner_scale_follows_room_ramp)
{
    uint16_t flags = g_komnata_flags;
    setup_walk();
    g_komnata_flags = ACTORS_ACTIVE_FLAG;
    g_active_actor  = 0;                            /* Ebek; Fjej is partner */
    ASSERT_EQ(scale_at(330, 120, 2, 7), 100);
    ASSERT_EQ(scale_at(260, 120, 2, 7), 80);

    scale_at(400, 120, 4, 7);                       /* back to the defaults */
    g_komnata_flags = flags;
    teardown_walk();
}

SUITE(actor_walk)
{
    RUN_TEST(walk_around_wall_follows_waypoints);
    RUN_TEST(frozen_actor_keeps_its_script);
    RUN_TEST(held_actor_keeps_its_script);
    RUN_TEST(partner_flag_does_not_block_walk);
    RUN_TEST(frozen_actor_path_waits);
    RUN_TEST(held_actor_path_waits);
    RUN_TEST(new_script_ends_waypoint_walk);
    RUN_TEST(actor_reset_ends_waypoint_walk);
    RUN_TEST(click_does_not_cut_a_single_walk);
    RUN_TEST(click_does_not_cut_a_walk_for_both);
    RUN_TEST(click_cuts_a_walk_to_the_exit);
    RUN_TEST(walk_to_the_exit_reports_arrival);
    RUN_TEST(click_on_arrival_does_not_cut_a_walk_to_the_exit);
    RUN_TEST(frozen_actor_ends_a_walk_to_the_exit);
    RUN_TEST(walk_through_negative_coordinates);
    RUN_TEST(scale_follows_height);
    RUN_TEST(partner_scale_follows_room_ramp);
}
