/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_walkbehind_masks.c — scenery that hides sprites.
 *
 * Op 0x2E registers the shapes of scenery that stands in front of the
 * walkable floor. EntityRenderAll cuts an active shape out of every sprite
 * that carries EFLAG_CUT_BY_MASKS and has a smaller depth than the shape;
 * op 0x50 switches a shape on and off, op 0x51 changes its depth. None of
 * the shapes the shipped scripts address this way has a click payload.
 *
 * Every test draws over a backbuffer filled with BACKGROUND and reads
 * single pixels back.
 */

#include "test.h"
#include "wacki.h"
#include "test_engine_stubs.h"

#include <stdint.h>
#include <string.h>

extern Entity  *g_render_list_head;
extern Entity  *g_actor[2];
extern uint8_t *g_back_shadow;
extern Entity  *AllocEntity(uint16_t w, uint16_t h, uint16_t kind, uint16_t flags);
extern void     LinkEntityToList(Entity **head, Entity *e, int position);
extern void     EntityListClearAll(void);
extern void     EntityRenderAll(Entity *head);
extern void     RegisterEntityForUpdate(Entity *e, uint16_t kind, uint16_t id);
extern void     UnregisterEntityForUpdate(uint16_t kind, uint16_t id);
extern Entity  *SpawnActorEntity(uint16_t id, AnimAsset *atlas, uint16_t init_frame,
                                 int16_t init_x, int16_t init_y);
extern void     ScriptCallRegMaskList(uint16_t id, uint32_t click_ptr, int verb_table);
extern void     ScriptCallHideEnt(uint16_t id);
extern void     ScriptCallShowEnt(uint16_t id);
extern int      RunScriptInterpreter(uint16_t this_id, uint16_t that_id, uint8_t *bytecode);

enum {
    SIZE = 8,
    AT_X = 100, AT_Y = 100,
    MASK_ID    = 7,
    ASSET_KIND = 1,
    ANY_ID     = 0xFFFF,

    /* A mask starts with the depth of its bottom edge. */
    MASK_DEPTH = AT_Y + SIZE,
    FAR_DEPTH  = 20,
    NEAR_DEPTH = 50,

    BACKGROUND = 3, FAR_COLOR = 9, NEAR_COLOR = 5,

    /* Columns inside and outside the half-width shape (frame 0). */
    COVERED_X = AT_X + 1, OPEN_X = AT_X + 6, ROW_Y = AT_Y + 4,
};

static uint16_t s_sizes[2] = { SIZE, SIZE };
static uint16_t s_pos_x[2] = { AT_X, AT_X };
static uint16_t s_pos_y[2] = { AT_Y, AT_Y };

/* Frame 0 covers the left half, frame 1 everything. */
static uint8_t  s_bits_half[SIZE] = { 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0, 0xF0 };
static uint8_t  s_bits_full[SIZE] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static uint8_t *s_shapes[2] = { s_bits_half, s_bits_full };
static AnimAsset s_shape_asset;

static uint8_t   s_near_px[SIZE * SIZE], s_far_px[SIZE * SIZE];
static uint8_t  *s_near_frames[1] = { s_near_px }, *s_far_frames[1] = { s_far_px };
static AnimAsset s_near_asset, s_far_asset;

static void init_asset(AnimAsset *a, uint16_t kind, uint16_t frames, uint8_t **px)
{
    memset(a, 0, sizeof *a);
    a->kind        = kind;
    a->frame_count = frames;
    a->off_widths  = a->off_heights = s_sizes;
    a->off_drawX   = s_pos_x;
    a->off_drawY   = s_pos_y;
    a->pixel_ptrs  = px;
    a->max_w       = a->max_h = SIZE;
}

static void reset_scene(void)
{
    vm_stubs_reset();
    g_actor[0] = g_actor[1] = NULL;
    EntityListClearAll();
    UnregisterEntityForUpdate(ASSET_KIND, ANY_ID);

    memset(s_near_px, NEAR_COLOR, sizeof s_near_px);
    memset(s_far_px,  FAR_COLOR,  sizeof s_far_px);
    init_asset(&s_shape_asset, 0, 2, s_shapes);
    init_asset(&s_near_asset,  2, 1, s_near_frames);
    init_asset(&s_far_asset,   2, 1, s_far_frames);
}

static void register_masks(AnimAsset *a)
{
    RegisterEntityForUpdate((Entity *)a, ASSET_KIND, MASK_ID);
    ScriptCallRegMaskList(MASK_ID, /*click_ptr=*/0, /*verb_table=*/0);
}

static Entity *add_sprite(AnimAsset *a, uint16_t flags, int16_t depth)
{
    Entity *e = AllocEntity(SIZE, SIZE, 1, 0);
    EOFF(e, ENT_OFF_FLAGS1,     uint16_t) |= flags;
    EOFF(e, ENT_OFF_ATLAS_SLOT, uint32_t)  = ent_ptr_intern(a);
    EOFF(e, ENT_OFF_DRAWN_X,    int16_t)   = AT_X;
    EOFF(e, ENT_OFF_DRAWN_Y,    int16_t)   = AT_Y;
    EOFF(e, ENT_OFF_FOOT_Y,     int16_t)   = depth;
    LinkEntityToList(&g_render_list_head, e, 0);
    return e;
}

static int pixel_at(int x)
{
    if (!g_back_shadow) EntityRenderAll(g_render_list_head);  /* allocates it */
    memset(g_back_shadow, BACKGROUND, (size_t)g_screen_w * g_screen_h);
    EntityRenderAll(g_render_list_head);
    return g_back_shadow[ROW_Y * g_screen_w + x];
}

/* Run one op of the main script VM on frame `frame` of the mask asset. */
static void run_mask_op(uint8_t op, uint16_t frame, uint16_t arg)
{
    uint16_t prog[6] = { (uint16_t)(op | (2 << 8)), MASK_ID, frame, arg,
                         0x55 | (1 << 8), 0 };        /* END_FORCE */
    RunScriptInterpreter(0, 0, (uint8_t *)prog);
}

/* ---- drawing -------------------------------------------------------- */

TEST(mask_hides_sprite_that_stands_behind_it)
{
    reset_scene();
    register_masks(&s_shape_asset);
    run_mask_op(0x50, 1, 0);                  /* only the half shape */
    add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, NEAR_DEPTH);

    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND);
    ASSERT_EQ(pixel_at(OPEN_X),    NEAR_COLOR);
}

TEST(mask_shows_what_was_drawn_before_the_sprite)
{
    /* The hole shows the sprite behind, not the bare room background. */
    reset_scene();
    register_masks(&s_shape_asset);
    add_sprite(&s_far_asset,  0,                  FAR_DEPTH);
    add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, NEAR_DEPTH);

    ASSERT_EQ(pixel_at(COVERED_X), FAR_COLOR);
}

TEST(mask_does_not_hide_nearer_or_level_sprite)
{
    reset_scene();
    register_masks(&s_shape_asset);
    Entity *e = add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, MASK_DEPTH);
    ASSERT_EQ(pixel_at(COVERED_X), NEAR_COLOR);

    EOFF(e, ENT_OFF_FOOT_Y, int16_t) = MASK_DEPTH - 1;
    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND);
}

TEST(mask_ignores_sprite_without_the_flag)
{
    reset_scene();
    register_masks(&s_shape_asset);
    add_sprite(&s_near_asset, 0, NEAR_DEPTH);
    ASSERT_EQ(pixel_at(COVERED_X), NEAR_COLOR);
}

TEST(mask_hides_hero_even_after_hide_and_show)
{
    reset_scene();
    register_masks(&s_shape_asset);
    /* The hot-spot tables put the hero at anchor + (AT_X, AT_Y). */
    g_actor[0] = SpawnActorEntity(1, &s_near_asset, 0, 0, -1);
    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND);

    ScriptCallHideEnt(1);
    ScriptCallShowEnt(1);
    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND);

    g_actor[0] = NULL;
}

/* ---- ops 0x50 / 0x51 ------------------------------------------------ */

TEST(op50_switches_mask_without_verbs)
{
    reset_scene();
    register_masks(&s_shape_asset);
    add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, NEAR_DEPTH);
    ASSERT_EQ(pixel_at(OPEN_X), BACKGROUND);    /* frame 1 covers it */

    run_mask_op(0x50, 1, 0);
    ASSERT_EQ(pixel_at(OPEN_X),    NEAR_COLOR);
    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND); /* frame 0 untouched */

    run_mask_op(0x50, 1, 1);
    ASSERT_EQ(pixel_at(OPEN_X), BACKGROUND);
}

TEST(op51_moves_mask_in_depth)
{
    reset_scene();
    register_masks(&s_shape_asset);
    add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, NEAR_DEPTH);

    run_mask_op(0x51, 1, NEAR_DEPTH);
    ASSERT_EQ(pixel_at(OPEN_X), NEAR_COLOR);
    run_mask_op(0x51, 1, NEAR_DEPTH + 1);
    ASSERT_EQ(pixel_at(OPEN_X), BACKGROUND);
}

TEST(ops50_51_ignore_unknown_mask)
{
    reset_scene();
    register_masks(&s_shape_asset);
    add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, NEAR_DEPTH);
    run_mask_op(0x50, 2, 0);                    /* past the last frame */
    run_mask_op(0x51, 2, 0);
    ASSERT_EQ(pixel_at(OPEN_X), BACKGROUND);
}

/* ---- sprite registered as a mask ------------------------------------ */

TEST(mask_made_of_a_sprite_cuts_its_pixels_and_is_not_drawn)
{
    /* The doll on the stage 1 kiosk: 8bpp frame, colour 0 = hole. */
    reset_scene();
    for (int i = 0; i < SIZE * SIZE; ++i) s_far_px[i] = (i % SIZE < SIZE / 2) ? FAR_COLOR : 0;
    register_masks(&s_far_asset);
    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND);

    add_sprite(&s_near_asset, EFLAG_CUT_BY_MASKS, NEAR_DEPTH);
    ASSERT_EQ(pixel_at(COVERED_X), BACKGROUND);
    ASSERT_EQ(pixel_at(OPEN_X),    NEAR_COLOR);
    reset_scene();
}

TEST(crowded_room_draws_every_sprite)
{
    /* New entities go to the front of the list, so the first one added is
     * the last one found. It stands nearest and must cover the others. */
    enum { CROWD = 200 };
    reset_scene();
    add_sprite(&s_near_asset, 0, 200);
    for (int i = 0; i < CROWD; ++i) add_sprite(&s_far_asset, 0, 100);
    ASSERT_EQ(pixel_at(AT_X), NEAR_COLOR);
    reset_scene();
}

SUITE(walkbehind_masks)
{
    RUN_TEST(mask_hides_sprite_that_stands_behind_it);
    RUN_TEST(mask_shows_what_was_drawn_before_the_sprite);
    RUN_TEST(mask_does_not_hide_nearer_or_level_sprite);
    RUN_TEST(mask_ignores_sprite_without_the_flag);
    RUN_TEST(mask_hides_hero_even_after_hide_and_show);
    RUN_TEST(op50_switches_mask_without_verbs);
    RUN_TEST(op51_moves_mask_in_depth);
    RUN_TEST(ops50_51_ignore_unknown_mask);
    RUN_TEST(mask_made_of_a_sprite_cuts_its_pixels_and_is_not_drawn);
    RUN_TEST(crowded_room_draws_every_sprite);
}
