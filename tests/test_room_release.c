/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_room_release.c — a room's assets and entities are freed.
 *
 * Loads rooms of a synthetic stage through LoadKomnata, with real assets
 * out of a tiny archive, and counts the heap blocks left behind. Also what
 * must survive (the heroes, an asset somebody still shows) and the scripts
 * that hold an entity while another script destroys it.
 */

#include "test.h"
#include "wacki.h"
#include "test_engine_stubs.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint32_t   g_stage_va;
extern void      *g_scripts_obj;
extern AnimAsset *g_ebek_atlas;
extern AnimAsset *g_fjej_atlas;
extern Entity    *g_speech_balloon;
extern Entity    *g_render_list_head;
extern const uint8_t *g_walk_fld_pixels;
extern void     (*g_stub_frame_hook)(void);

extern int     PeLoaderInitFromMemory(const uint8_t *file, size_t fsz,
                                      const char *label);
extern void    PeLoaderFree(void);
extern Entity *SpawnActorEntity(uint16_t id, AnimAsset *atlas, uint16_t frame,
                                int16_t x, int16_t y);
extern void   *FindUpdateRegistration(uint16_t kind, uint16_t id);
extern Entity *FindEntityByVerbId(uint16_t verb);
extern void    ScriptCallLoadAsset(const char *name, uint16_t id);
extern void    ScriptCallDestroyEnt(uint16_t id, int also_unreg_asset);
extern void    ScriptCallAttachProp(uint16_t actor, uint16_t prop, int keep);

#define KIND_ASSET    1
#define KIND_SPRITE   2

#define EBEK_ID       1
#define FJEJ_ID       2
#define PROP_ID       5
#define MASK_ID       6
#define PROP_VERB     0x77

#define OP_WAIT_IDLE    0x15
#define OP_WAIT_FRAME   0x26
#define OP_SET_WALK_FLD 0x2C
#define OP_LOAD         0x2D
#define OP_MASK_LIST    0x2E
#define OP_HOTSPOTS     0x2F
#define OP_SPAWN        0x30
#define OP_SAVE_ATLAS   0x37
#define OP_RESTORE_ATLAS 0x3A
#define OP_WAIT_SPRITE_FRAME 0x3D
#define OP_END_SCRIPT   0x56

/* ---- synthetic PE: a stage with a full room and an empty one ---------- */

#define IMAGE_BASE  0x00400000u
#define SEC_VA_REL  0x00001000u
#define SEC_RPTR    0x140u
#define SEC_SIZE    0x200u

#define STAGE_VA    0x00401000u            /* +0 = room table */
#define ROOMS_VA    0x00401010u
#define ROOM_VA     0x00401050u            /* room name */
#define SHEET_VA    0x00401060u
#define FLD_VA      0x00401070u
#define POOL_VA     0x00401080u            /* click verbs: count, verbs */
#define FULL_VA     0x00401090u            /* enter script of room 1 */
#define EMPTY_VA    0x00401150u            /* enter script of room 2 */

#define ROOM_FULL   1
#define ROOM_EMPTY  2
#define NO_ROOM     9

static uint8_t s_pe[SEC_RPTR + SEC_SIZE];

static void put(size_t off, uint32_t v, size_t n) { memcpy(s_pe + off, &v, n); }

static size_t va_off(uint32_t va)
{
    return SEC_RPTR + (va - IMAGE_BASE - SEC_VA_REL);
}

static uint32_t emit(uint32_t va, uint8_t op, uint16_t a0, int argc,
                     const uint32_t *args)
{
    put(va_off(va), op | ((uint32_t)(argc + 1) << 8) | ((uint32_t)a0 << 16), 4);
    for (int i = 0; i < argc; ++i) put(va_off(va) + 4 + 4 * (size_t)i, args[i], 4);
    return va + 4 * (uint32_t)(argc + 1);
}

static void put_room(int idx, uint32_t script_va)
{
    size_t off = va_off(ROOMS_VA) + 14 * (size_t)idx;
    put(off, ROOM_VA, 4);
    put(off + 4, 0x0007, 2);
    put(off + 6, script_va, 4);
}

static void build_pe(void)
{
    memset(s_pe, 0, sizeof s_pe);
    memcpy(s_pe, "MZ", 2);
    put(0x3C, 0x80, 4);
    memcpy(s_pe + 0x80, "PE", 2);
    put(0x84, 0x014C, 2);
    put(0x86, 1, 2);                       /* one section */
    put(0x94, 0x60, 2);                    /* optional header size */
    put(0x96, 0x0103, 2);
    put(0x98, 0x010B, 2);
    put(0xB4, IMAGE_BASE, 4);
    memcpy(s_pe + 0xF8, ".data", 5);
    put(0x100, SEC_SIZE, 4);
    put(0x104, SEC_VA_REL, 4);
    put(0x108, SEC_SIZE, 4);
    put(0x10C, SEC_RPTR, 4);

    put(va_off(STAGE_VA), ROOMS_VA, 4);
    put_room(0, FULL_VA);
    put_room(1, EMPTY_VA);
    strcpy((char *)s_pe + va_off(ROOM_VA),  "room.pic");
    strcpy((char *)s_pe + va_off(SHEET_VA), "SHEET.WYC");
    strcpy((char *)s_pe + va_off(FLD_VA),   "ROOM.FLD");
    put(va_off(POOL_VA),     1, 2);
    put(va_off(POOL_VA) + 2, PROP_VERB, 2);

    const uint32_t spawn[3] = { POOL_VA, EMPTY_VA, 0x0100 };   /* 0x100: with pixels */
    uint32_t va = FULL_VA;
    va = emit(va, OP_SET_WALK_FLD, 0, 1, (const uint32_t[]){ FLD_VA });
    va = emit(va, OP_LOAD, PROP_ID, 1, (const uint32_t[]){ SHEET_VA });
    va = emit(va, OP_LOAD, PROP_ID, 1, (const uint32_t[]){ SHEET_VA });  /* same id */
    va = emit(va, OP_SPAWN, PROP_ID, 3, spawn);
    va = emit(va, OP_LOAD, MASK_ID, 1, (const uint32_t[]){ FLD_VA });
    va = emit(va, OP_MASK_LIST, MASK_ID, 1, (const uint32_t[]){ POOL_VA });
    va = emit(va, OP_HOTSPOTS,  MASK_ID, 1, (const uint32_t[]){ POOL_VA });
    emit(va, OP_END_SCRIPT, 0, 0, NULL);
    emit(EMPTY_VA, OP_END_SCRIPT, 0, 0, NULL);
}

/* ---- archive ------------------------------------------------------------- */

static const char kTmpDta[] = "/tmp/wacki-test-room-release.dta";

#define PICTURE_SIZE  0x40
#define DIR_ENTRY     16

static uint32_t put_pkv2(uint8_t *out, const uint8_t *payload, uint32_t n)
{
    Pkv2Header h = { PKV2_MAGIC, 12 + n, n };
    memcpy(out, &h, 12);
    memcpy(out + 12, payload, n);
    return 12 + n;
}

/* One 2x2 frame: header, four 1-entry tables, pixel table, pixels. */
static uint32_t put_picture(uint8_t *out, uint32_t magic)
{
    uint8_t  pic[PICTURE_SIZE] = { 0 };
    uint32_t pixels = 0x20;
    uint16_t head[6] = { 1, 0x14, 0x16, 0x18, 0x1A, 0x1C };
    uint16_t two = 2;
    memcpy(pic, &magic, 4);
    memcpy(pic + 4, head, sizeof head);
    memcpy(pic + 0x14, &two, 2);
    memcpy(pic + 0x16, &two, 2);
    memcpy(pic + 0x1C, &pixels, 4);
    return put_pkv2(out, pic, sizeof pic);
}

static int write_archive(void)
{
    uint8_t  blob[512] = { 0 }, dir[3 * DIR_ENTRY] = { 0 };
    uint32_t base = DTA_MAGIC_BASE, spis = DTA_MAGIC_SPIS, n = 4;
    memcpy(blob, &base, 4);

    memcpy(dir, "SHEET.WYC", 9);
    memcpy(dir + 12, &n, 4);
    n += put_picture(blob + n, ASSET_MAGIC_ANIM);
    memcpy(dir + DIR_ENTRY, "ROOM.FLD", 8);
    memcpy(dir + DIR_ENTRY + 12, &n, 4);
    n += put_picture(blob + n, ASSET_MAGIC_MASK);

    memcpy(blob + n, &spis, 4);
    n += 4;
    uint32_t dir_size = put_pkv2(blob + n, dir, sizeof dir);
    n += dir_size;
    memcpy(blob + n, &dir_size, 4);
    n += 4;

    FILE *f = fopen(kTmpDta, "wb");
    if (!f) return 0;
    size_t w = fwrite(blob, 1, n, f);
    fclose(f);
    return w == n;
}

/* ---- fixture --------------------------------------------------------------- */

static uint16_t  s_two[1] = { 2 }, s_zero[1] = { 0 };
static uint8_t   s_px[4], *s_px_ptrs[1] = { s_px };
static AnimAsset s_ebek_sheet = {
    .frame_count = 1, .max_w = 2, .max_h = 2,
    .off_widths = s_two, .off_heights = s_two,
    .off_drawX = s_zero, .off_drawY = s_zero,
    .pixel_ptrs = s_px_ptrs, .name = "ebek.wyc" };
static AnimAsset s_fjej_sheet;

static int setup(void)
{
    build_pe();
    PeLoaderFree();
    PeLoaderInitFromMemory(s_pe, sizeof s_pe, "room-release-test");
    if (!write_archive() || !OpenDtaArchiveFile(kTmpDta)) return 0;

    g_actor[0]    = g_actor[1] = NULL;
    vm_stubs_reset();                      /* forgets what other suites left */
    g_scripts_obj = NULL;
    g_stage_va    = STAGE_VA;
    s_fjej_sheet  = s_ebek_sheet;
    g_ebek_atlas  = &s_ebek_sheet;
    g_fjej_atlas  = &s_fjej_sheet;
    LoadKomnata(ROOM_FULL);                /* fill the archive's own cache */
    LoadKomnata(ROOM_EMPTY);
    return 1;
}

static void teardown(void)
{
    g_stub_frame_hook = NULL;
    g_actor[0] = g_actor[1] = NULL;
    ReleaseRoom();                         /* the heroes too */
    ent_ptr_reset();
    g_ebek_atlas = g_fjej_atlas = NULL;
    g_stage_va   = 0;
    PeLoaderFree();
    remove(kTmpDta);
}

static AnimAsset *shown_by(const Entity *e)
{
    return (AnimAsset *)ent_ptr_resolve(EOFF(e, ENT_OFF_ATLAS_SLOT, uint32_t));
}

static void run_op(uint8_t op, uint16_t a0, uint16_t a1)
{
    uint32_t prog[3] = { op | (2u << 8) | ((uint32_t)a0 << 16), a1,
                         OP_END_SCRIPT | (1u << 8) };
    RunScriptInterpreter(0, 0, (uint8_t *)prog);
}

/* ---- the room ------------------------------------------------------------- */

TEST(leaving_a_room_frees_it)
{
    ASSERT_TRUE(setup());
    int empty = g_live_blocks;

    LoadKomnata(ROOM_FULL);
    int full = g_live_blocks;
    ASSERT_TRUE(full > empty);
    ASSERT_NOT_NULL(g_walk_fld_pixels);

    for (int visit = 0; visit < 5; ++visit) LoadKomnata(ROOM_FULL);
    ASSERT_EQ(g_live_blocks, full);

    /* A sentence still on the screen goes with the room. */
    g_speech_balloon = AllocEntity(4, 4, 1, 1);
    LinkEntityToList(&g_render_list_head, g_speech_balloon, 0);

    LoadKomnata(ROOM_EMPTY);
    ASSERT_EQ(g_live_blocks, empty);
    ASSERT_NULL(g_speech_balloon);
    ASSERT_NULL(g_walk_fld_pixels);
    teardown();
}

/* No such room: the current one stays, with everything in it. */
TEST(a_failed_load_frees_nothing)
{
    ASSERT_TRUE(setup());
    LoadKomnata(ROOM_FULL);
    int full = g_live_blocks;
    ASSERT_NULL(LoadKomnata(NO_ROOM));
    ASSERT_EQ(g_live_blocks, full);
    ASSERT_NOT_NULL(FindUpdateRegistration(KIND_SPRITE, PROP_ID));
    teardown();
}

TEST(an_asset_with_two_ids_is_freed_once)
{
    ASSERT_TRUE(setup());
    int empty = g_live_blocks;

    ScriptCallLoadAsset("SHEET.WYC", PROP_ID);
    Entity *asset = (Entity *)FindUpdateRegistration(KIND_ASSET, PROP_ID);
    RegisterEntityForUpdate(asset, KIND_ASSET, PROP_ID + 1);
    ReleaseRoom();
    ASSERT_EQ(g_live_blocks, empty);

    /* The same through op 0x31: it goes with its last id. */
    ScriptCallLoadAsset("SHEET.WYC", PROP_ID);
    asset = (Entity *)FindUpdateRegistration(KIND_ASSET, PROP_ID);
    RegisterEntityForUpdate(asset, KIND_ASSET, PROP_ID + 1);
    ScriptCallDestroyEnt(PROP_ID, 1);
    ASSERT_TRUE(g_live_blocks > empty);
    ScriptCallDestroyEnt(PROP_ID + 1, 1);
    ASSERT_EQ(g_live_blocks, empty);
    teardown();
}

TEST(heroes_leave_in_their_own_sheets)
{
    ASSERT_TRUE(setup());
    int nobody = g_live_blocks;
    g_actor[0] = SpawnActorEntity(EBEK_ID, g_ebek_atlas, 0, 100, 200);
    g_actor[1] = SpawnActorEntity(FJEJ_ID, g_fjej_atlas, 0, 140, 200);
    int heroes = g_live_blocks;

    LoadKomnata(ROOM_FULL);
    ScriptCallAttachProp(EBEK_ID, PROP_ID, 0);
    ASSERT_TRUE(shown_by(g_actor[0]) != g_ebek_atlas);

    LoadKomnata(ROOM_EMPTY);
    ASSERT_EQ(g_live_blocks, heroes);
    ASSERT_TRUE(shown_by(g_actor[0]) == g_ebek_atlas);
    ASSERT_TRUE(shown_by(g_actor[1]) == g_fjej_atlas);
    ASSERT_TRUE(FindEntityByVerbId(EBEK_ID) == g_actor[0]);
    ASSERT_TRUE(FindEntityByVerbId(FJEJ_ID) == g_actor[1]);

    /* The last stage has no heroes; the next room load frees these. */
    UnlinkEntity(g_actor[0]);
    UnlinkEntity(g_actor[1]);
    g_actor[0] = g_actor[1] = NULL;
    LoadKomnata(ROOM_EMPTY);
    ASSERT_EQ(g_live_blocks, nobody);
    teardown();
}

/* ---- one asset, op 0x31 ---------------------------------------------------- */

TEST(destroyed_asset_waits_for_who_shows_it)
{
    ASSERT_TRUE(setup());
    g_actor[0] = SpawnActorEntity(EBEK_ID, g_ebek_atlas, 0, 100, 200);
    int empty = g_live_blocks;

    ScriptCallLoadAsset("SHEET.WYC", PROP_ID);
    AnimAsset *sheet = (AnimAsset *)FindUpdateRegistration(KIND_ASSET, PROP_ID);
    ScriptCallAttachProp(EBEK_ID, PROP_ID, 0);
    ScriptCallDestroyEnt(PROP_ID, 1);
    ASSERT_NULL(FindUpdateRegistration(KIND_ASSET, PROP_ID));
    ASSERT_TRUE(shown_by(g_actor[0]) == sheet);
    ASSERT_EQ(sheet->frame_count, 1);

    /* The hero takes something else: the next load or destroy frees it. */
    EOFF(g_actor[0], ENT_OFF_ATLAS_SLOT, uint32_t) = ent_ptr_intern(g_ebek_atlas);
    ScriptCallDestroyEnt(PROP_ID, 1);
    ASSERT_EQ(g_live_blocks, empty);
    teardown();
}

TEST(saved_atlas_lives_until_the_room_ends)
{
    ASSERT_TRUE(setup());
    g_actor[0] = SpawnActorEntity(EBEK_ID, g_ebek_atlas, 0, 100, 200);
    int empty = g_live_blocks;

    ScriptCallLoadAsset("SHEET.WYC", PROP_ID);
    AnimAsset *sheet = (AnimAsset *)FindUpdateRegistration(KIND_ASSET, PROP_ID);
    ScriptCallAttachProp(EBEK_ID, PROP_ID, 0);
    run_op(OP_SAVE_ATLAS, EBEK_ID, 0);
    EOFF(g_actor[0], ENT_OFF_ATLAS_SLOT, uint32_t) = ent_ptr_intern(g_ebek_atlas);
    ScriptCallDestroyEnt(PROP_ID, 1);

    run_op(OP_RESTORE_ATLAS, EBEK_ID, 0);
    ASSERT_TRUE(shown_by(g_actor[0]) == sheet);
    ASSERT_EQ(sheet->frame_count, 1);

    /* In the next room there is nothing to restore. */
    LoadKomnata(ROOM_EMPTY);
    ASSERT_EQ(g_live_blocks, empty);
    run_op(OP_RESTORE_ATLAS, EBEK_ID, 0);
    ASSERT_TRUE(shown_by(g_actor[0]) == g_ebek_atlas);
    teardown();
}

/* ---- scripts that wait for an entity --------------------------------------- */

/* Stands in for FlushQueuedClicks: a second script destroys the prop. */
static void destroy_prop(void) { ScriptCallDestroyEnt(PROP_ID, 1); }

/* Stands in for a queued click on an exit. */
static void leave_room(void)
{
    if (g_stub_process_frame_calls == 1) LoadKomnata(ROOM_EMPTY);
}

TEST(waiting_ends_when_the_entity_is_gone)
{
    static const uint8_t waits[] = { OP_WAIT_IDLE, OP_WAIT_FRAME, OP_WAIT_SPRITE_FRAME };
    void (*const ends[])(void) = { destroy_prop, leave_room };

    ASSERT_TRUE(setup());
    for (size_t w = 0; w < sizeof waits; ++w) {
        for (size_t i = 0; i < sizeof ends / sizeof ends[0]; ++i) {
            LoadKomnata(ROOM_FULL);
            Entity *prop = (Entity *)FindUpdateRegistration(KIND_SPRITE, PROP_ID);
            ASSERT_NOT_NULL(prop);
            EOFF(prop, ENT_OFF_WALKER_DX_REM, uint32_t) = 1;
            /* The masks answer to the verb as well; leave just the prop. */
            ScriptCallDestroyEnt(MASK_ID, 1);

            g_stub_process_frame_calls = 0;
            g_stub_frame_hook = ends[i];
            run_op(waits[w], waits[w] == OP_WAIT_SPRITE_FRAME ? PROP_ID : PROP_VERB, 99);
            g_stub_frame_hook = NULL;
            /* Leaving takes the two ticks of the room load on top. */
            ASSERT_TRUE(g_stub_process_frame_calls <= 3);
        }
    }
    teardown();
}

SUITE(room_release)
{
    RUN_TEST(leaving_a_room_frees_it);
    RUN_TEST(a_failed_load_frees_nothing);
    RUN_TEST(an_asset_with_two_ids_is_freed_once);
    RUN_TEST(heroes_leave_in_their_own_sheets);
    RUN_TEST(destroyed_asset_waits_for_who_shows_it);
    RUN_TEST(saved_atlas_lives_until_the_room_ends);
    RUN_TEST(waiting_ends_when_the_entity_is_gone);
}
