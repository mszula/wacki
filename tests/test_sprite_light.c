/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_sprite_light.c — op 0x41 light on the heroes and on sprites
 * with EFLAG_LIT, seen through EntityRenderAll.
 *
 * The palette has one bright and one dark grey; light at half strength
 * turns the first into the second.
 */

#include "test.h"
#include "wacki.h"
#include "test_engine_stubs.h"

#include <stdint.h>
#include <string.h>

extern Entity  *g_render_list_head;
extern uint8_t *g_back_shadow;
extern Entity  *AllocEntity(uint16_t w, uint16_t h, uint16_t kind, uint16_t flags);
extern void     LinkEntityToList(Entity **head, Entity *e, int position);
extern void     EntityListClearAll(void);
extern void     EntityRenderAll(Entity *head);
extern Entity  *SpawnActorEntity(uint16_t id, AnimAsset *atlas, uint16_t init_frame,
                                 int16_t init_x, int16_t init_y);

enum {
    SIZE = 8, AT_X = 100, AT_Y = 100,
    BACKGROUND = 3,

    /* SAME_GREY has the colour of BRIGHT at a lower index: a sprite sent
     * through the colour tables without need would come out as SAME_GREY. */
    SAME_GREY = 4, BRIGHT = 5, DARK = 6,

    KIND_RAW = 2, KIND_RLE = 3,
    HALF_LIGHT = 0x404040, EVERYWHERE = 50000, SPOT_RADIUS = 10,
};

static uint16_t  s_size[1] = { SIZE };
static uint16_t  s_hot[1]  = { 0 };
static uint8_t   s_px[SIZE * SIZE];
static uint8_t  *s_frames[1];
static AnimAsset s_asset;

/* One packed frame: background value, two markers, then "repeat the value
 * 64 times" (marker, count - 1, value). */
static uint8_t s_packed[] = { 0, 0xFD, 0xFE, 0xFE, SIZE * SIZE - 1, BRIGHT };

static void reset_scene(uint16_t kind)
{
    static uint8_t pal[256 * 3];
    memset(pal, 0, sizeof pal);
    memset(pal + SAME_GREY * 3, 0xC0, 3);
    memset(pal + BRIGHT    * 3, 0xC0, 3);
    memset(pal + DARK      * 3, 0x60, 3);
    InstallPalette(pal, 0);

    vm_stubs_reset();
    EntityListClearAll();
    SoundQueueReset();
    g_save.settings.video_mode = 1;      /* light on, see menu/options.c */
    memset(s_px, BRIGHT, sizeof s_px);

    memset(&s_asset, 0, sizeof s_asset);
    s_asset.kind        = kind;
    s_asset.frame_count = 1;
    s_asset.off_widths  = s_asset.off_heights = s_size;
    s_asset.off_drawX   = s_asset.off_drawY   = s_hot;
    s_asset.max_w       = s_asset.max_h       = SIZE;
    s_frames[0]         = kind == KIND_RLE ? s_packed : s_px;
    s_asset.pixel_ptrs  = s_frames;
    s_asset.raw_buffer  = s_frames[0];
    s_asset.raw_size    = kind == KIND_RLE ? sizeof s_packed : sizeof s_px;
}

static Entity *add_sprite(uint16_t flags)
{
    Entity *e = AllocEntity(SIZE, SIZE, 1, 0);
    EOFF(e, ENT_OFF_FLAGS1,     uint16_t) |= flags;
    EOFF(e, ENT_OFF_ATLAS_SLOT, uint32_t)  = ent_ptr_intern(&s_asset);
    EOFF(e, ENT_OFF_DRAWN_X,    int16_t)   = AT_X;
    EOFF(e, ENT_OFF_DRAWN_Y,    int16_t)   = AT_Y;
    LinkEntityToList(&g_render_list_head, e, 0);
    return e;
}

static int drawn_pixel(void)
{
    if (!g_back_shadow) EntityRenderAll(g_render_list_head);  /* allocates it */
    memset(g_back_shadow, BACKGROUND, (size_t)g_screen_w * g_screen_h);
    EntityRenderAll(g_render_list_head);
    return g_back_shadow[(AT_Y + 1) * g_screen_w + AT_X + 1];
}

TEST(hero_takes_the_light_at_every_scale)
{
    reset_scene(KIND_RAW);
    Entity *hero = SpawnActorEntity(1, &s_asset, 0, AT_X, AT_Y);
    SoundQueueEnqueue(0, 0, HALF_LIGHT, EVERYWHERE);

    static const uint16_t scales[] = { 0, 50, 100, 150 };
    for (int i = 0; i < 4; ++i) {
        EOFF(hero, ENT_OFF_SCALE_PCT, uint16_t) = scales[i];
        ASSERT_EQ(drawn_pixel(), DARK);
    }
    ASSERT_EQ(s_px[0], BRIGHT);          /* the atlas itself is untouched */
    EntityListClearAll();
}

TEST(room_without_light_keeps_exact_colours)
{
    reset_scene(KIND_RAW);
    Entity *hero = SpawnActorEntity(1, &s_asset, 0, AT_X, AT_Y);
    ASSERT_EQ(drawn_pixel(), BRIGHT);
    EOFF(hero, ENT_OFF_SCALE_PCT, uint16_t) = 50;
    ASSERT_EQ(drawn_pixel(), BRIGHT);
    EntityListClearAll();
}

TEST(packed_lit_sprite_takes_the_light)
{
    reset_scene(KIND_RLE);
    SoundQueueEnqueue(0, 0, HALF_LIGHT, EVERYWHERE);
    Entity *e = add_sprite(EFLAG_LIT);
    ASSERT_EQ(drawn_pixel(), DARK);

    EOFF(e, ENT_OFF_FLAGS1, uint16_t) &= (uint16_t)~EFLAG_LIT;
    ASSERT_EQ(drawn_pixel(), BRIGHT);
    EntityListClearAll();
}

TEST(raw_sprite_without_alpha_plane_stays_unlit)
{
    reset_scene(KIND_RAW);
    SoundQueueEnqueue(0, 0, HALF_LIGHT, EVERYWHERE);
    add_sprite(EFLAG_LIT);
    ASSERT_EQ(drawn_pixel(), BRIGHT);
    EntityListClearAll();
}

/* Half light everywhere, and a spot of the same strength on the middle of
 * the sprite's bottom edge: together full light, but only there. */
TEST(light_is_taken_at_the_feet)
{
    reset_scene(KIND_RLE);
    SoundQueueEnqueue(0, 0, HALF_LIGHT, EVERYWHERE);
    SoundQueueEnqueue(AT_X + SIZE / 2, AT_Y + SIZE,
                      HALF_LIGHT, SPOT_RADIUS);
    Entity *e = add_sprite(EFLAG_LIT);
    ASSERT_EQ(drawn_pixel(), SAME_GREY);

    /* With an anchor the light is taken there, here far from the spot. */
    EOFF(e, ENT_OFF_STATE_FLAGS, uint16_t) |= ESTATE_FOOT_ANCHORED;
    EOFF(e, ENT_OFF_ANCHOR_X,    int16_t)   = AT_X + 200;
    EOFF(e, ENT_OFF_ANCHOR_Y,    int16_t)   = AT_Y;
    ASSERT_EQ(drawn_pixel(), DARK);
    EntityListClearAll();
}

SUITE(sprite_light)
{
    RUN_TEST(hero_takes_the_light_at_every_scale);
    RUN_TEST(room_without_light_keeps_exact_colours);
    RUN_TEST(packed_lit_sprite_takes_the_light);
    RUN_TEST(raw_sprite_without_alpha_plane_stays_unlit);
    RUN_TEST(light_is_taken_at_the_feet);
}
