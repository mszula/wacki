/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_save_slot.c — LoadSaveSlot field-copy + T102 order.
 *
 * save_io covers the file-I/O half (read + write + atomic rename).
 * This file covers the SLOT RESTORE half: LoadSaveSlot pours a slot's
 * stored state back into live globals (g_script_vars, g_entity_state,
 * g_scene_snapshot) and updates g_cur_etap/g_cur_komnata.
 *
 * Critical regression test for T102 (round 31): LoadStage MUST be called
 * BEFORE the memcpy block. Earlier port had LoadStage after, which
 * clobbered the just-restored script_vars with stage defaults.
 *
 * Our LoadStage stub in test_engine_stubs.c is a no-op (returns 1) so
 * the test can't directly verify the call-ORDER — but we CAN verify
 * that after LoadSaveSlot:
 *   - g_cur_etap matches slot.etap_id (set BEFORE LoadStage call)
 *   - g_cur_komnata matches slot.stage_indicator (set AFTER LoadStage)
 *   - g_script_vars/entity_state/scene_snapshot match slot contents
 *
 * Reference: src/save.c LoadSaveSlot lines 72-95.
 */

#include "test.h"
#include "wacki.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

extern WackiSaveFile g_save;
extern int  LoadSaveSlot(uint16_t idx);
extern int  QuickSaveToSlot(uint16_t idx);
extern int  QuickLoadFromSlot(uint16_t idx);

/* Engine globals (script.c + test_engine_stubs.c). */
extern uint32_t g_script_vars[0x200];
extern uint16_t g_cur_etap;
extern uint16_t g_cur_komnata;
extern uint32_t g_entity_state[0x11C];
extern uint32_t g_scene_snapshot[0x1E];

/* ---- room tables ---------------------------------------------------- *
 *
 * LoadSaveSlot looks the slot's room up in its stage's room table, so map a
 * minimal PE image that gives every stage the same ROOM_COUNT rooms. */

extern int      PeLoaderInitFromMemory(const uint8_t *file, size_t fsz,
                                       const char *label);
extern void     PeLoaderFree(void);
extern uint32_t g_stage_va_table[5];

#define ROOM_COUNT        12
#define ROOM_ENTRY_SIZE   14
#define ROOM_FLAGS_OFF    4
#define PE_IMAGE_BASE     0x00400000u
#define PE_SECTION_RVA    0x1000u
#define PE_SECTION_FILE   0x140u
#define PE_SECTION_SIZE   0x200u
#define FAKE_STAGE_VA     (PE_IMAGE_BASE + PE_SECTION_RVA)
#define FAKE_ROOMS_VA     (FAKE_STAGE_VA + 4)

static void put_u32(uint8_t *p, uint32_t v) { memcpy(p, &v, sizeof v); }
static void put_u16(uint8_t *p, uint16_t v) { memcpy(p, &v, sizeof v); }

static void map_room_tables(void)
{
    static uint8_t pe[PE_SECTION_FILE + PE_SECTION_SIZE];
    memset(pe, 0, sizeof pe);

    memcpy(pe, "MZ", 2);
    put_u32(pe + 0x3C, 0x80);                 /* offset of the PE header */
    memcpy(pe + 0x80, "PE", 2);
    put_u16(pe + 0x84, 0x014C);               /* machine: i386 */
    put_u16(pe + 0x86, 1);                    /* one section */
    put_u16(pe + 0x94, 0x60);                 /* optional header size */
    put_u16(pe + 0x96, 0x0103);
    put_u16(pe + 0x98, 0x010B);               /* PE32 */
    put_u32(pe + 0xB4, PE_IMAGE_BASE);
    memcpy(pe + 0xF8, ".data", 5);
    put_u32(pe + 0x100, PE_SECTION_SIZE);
    put_u32(pe + 0x104, PE_SECTION_RVA);
    put_u32(pe + 0x108, PE_SECTION_SIZE);
    put_u32(pe + 0x10C, PE_SECTION_FILE);

    /* Stage descriptor: its first field points at the room table, which a
     * zeroed entry terminates. */
    uint8_t *data = pe + PE_SECTION_FILE;
    put_u32(data, FAKE_ROOMS_VA);
    for (int i = 0; i < ROOM_COUNT; ++i)
        put_u16(data + 4 + i * ROOM_ENTRY_SIZE + ROOM_FLAGS_OFF, 0x0007);

    PeLoaderFree();
    PeLoaderInitFromMemory(pe, sizeof pe, "save-slot-test");
    for (int i = 0; i < 5; ++i) g_stage_va_table[i] = FAKE_STAGE_VA;
}

static void unmap_room_tables(void)
{
    PeLoaderFree();
    memset(g_stage_va_table, 0, sizeof g_stage_va_table);
}

/* ---- LoadSaveSlot field copy ---------------------------------------- */

TEST(load_slot_copies_script_vars)
{
    /* Pre-fill slot 3 with a known pattern of script_vars values.
     * After LoadSaveSlot(3), g_script_vars should match. */
    memset(&g_save, 0, sizeof g_save);
    WackiSlot *s = &g_save.slots[3];
    s->stage_indicator = 7;
    s->etap_id         = 2;
    for (int i = 0; i < 0x129; ++i) s->script_vars[i] = (uint32_t)(0xA000 + i);

    /* Scrub live state. */
    memset(g_script_vars, 0, sizeof g_script_vars);

    int rc = LoadSaveSlot(3);
    ASSERT_EQ(rc, 1);

    /* Spot-check several indices. */
    ASSERT_EQ(g_script_vars[0],     0xA000u);
    ASSERT_EQ(g_script_vars[1],     0xA001u);
    ASSERT_EQ(g_script_vars[100],   0xA000u + 100);
    ASSERT_EQ(g_script_vars[0x128], 0xA000u + 0x128);
}

TEST(load_slot_copies_entity_state)
{
    memset(&g_save, 0, sizeof g_save);
    WackiSlot *s = &g_save.slots[2];
    s->stage_indicator = 5;
    s->etap_id         = 1;
    for (int i = 0; i < 0x11C; ++i) s->entity_state[i] = (uint32_t)(0xB000 + i);

    memset(g_entity_state, 0, sizeof g_entity_state);

    ASSERT_EQ(LoadSaveSlot(2), 1);
    ASSERT_EQ(g_entity_state[0],      0xB000u);
    ASSERT_EQ(g_entity_state[0x11Bu - 1], 0xB000u + (0x11B - 1));
}

TEST(load_slot_copies_scene_snapshot)
{
    memset(&g_save, 0, sizeof g_save);
    WackiSlot *s = &g_save.slots[1];
    s->stage_indicator = 3;
    s->etap_id         = 1;
    for (int i = 0; i < 0x1E; ++i) s->scene_snapshot[i] = (uint32_t)(0xC000 + i);

    memset(g_scene_snapshot, 0, sizeof g_scene_snapshot);

    ASSERT_EQ(LoadSaveSlot(1), 1);
    ASSERT_EQ(g_scene_snapshot[0],  0xC000u);
    ASSERT_EQ(g_scene_snapshot[29], 0xC000u + 29);
}

TEST(load_slot_sets_cur_etap_and_komnata)
{
    memset(&g_save, 0, sizeof g_save);
    g_save.slots[5].stage_indicator = 11;
    g_save.slots[5].etap_id         = 4;

    g_cur_etap = g_cur_komnata = 0;
    ASSERT_EQ(LoadSaveSlot(5), 1);
    ASSERT_EQ(g_cur_etap,    4);
    ASSERT_EQ(g_cur_komnata, 11);
}

/* ---- LoadSaveSlot rejects invalid / empty slots --------------------- */

TEST(load_slot_out_of_range_returns_zero)
{
    memset(&g_save, 0, sizeof g_save);
    ASSERT_EQ(LoadSaveSlot(10), 0);    /* slot index >= WACKI_SAVE_SLOTS */
    ASSERT_EQ(LoadSaveSlot(99), 0);
}

TEST(load_slot_empty_returns_zero)
{
    /* Empty slot has stage_indicator == 0. Loader should reject. */
    memset(&g_save, 0, sizeof g_save);
    g_save.slots[4].stage_indicator = 0;
    g_save.slots[4].etap_id         = 0;

    /* Pre-fill live state with sentinels — should NOT be overwritten. */
    g_script_vars[0]  = 0xDEADBEEFu;
    g_entity_state[0] = 0xCAFEBABEu;

    int rc = LoadSaveSlot(4);
    ASSERT_EQ(rc, 0);
    /* Sentinels preserved. */
    ASSERT_EQ(g_script_vars[0],  0xDEADBEEFu);
    ASSERT_EQ(g_entity_state[0], 0xCAFEBABEu);
}

TEST(load_slot_invalid_etap_returns_zero)
{
    /* A slot can carry a non-zero stage_indicator but an out-of-range
     * etap_id (corrupt / hand-edited file). LoadStage rejects it, so
     * LoadSaveSlot must refuse and leave live state untouched — not pour
     * the slot's vars into a wrong-stage world and report success. */
    memset(&g_save, 0, sizeof g_save);
    g_save.slots[2].stage_indicator = 5;
    g_save.slots[2].etap_id         = 7;       /* only 1..5 are valid */
    for (int i = 0; i < 0x129; ++i) g_save.slots[2].script_vars[i] = 0x1234u;

    g_script_vars[0]  = 0xDEADBEEFu;
    g_entity_state[0] = 0xCAFEBABEu;
    g_cur_etap        = 3;
    g_cur_komnata     = 0xAAAA;

    int rc = LoadSaveSlot(2);
    ASSERT_EQ(rc, 0);
    /* Refused before anything was touched. */
    ASSERT_EQ(g_script_vars[0],  0xDEADBEEFu);
    ASSERT_EQ(g_entity_state[0], 0xCAFEBABEu);
    ASSERT_EQ(g_cur_etap,        3);
    ASSERT_EQ(g_cur_komnata,     0xAAAAu);
}

TEST(load_slot_unknown_room_changes_nothing)
{
    /* A valid stage with a room past the end of its table: the stage must
     * not be switched under the room that is still on screen. */
    memset(&g_save, 0, sizeof g_save);
    g_save.slots[2].stage_indicator = ROOM_COUNT + 1;
    g_save.slots[2].etap_id         = 4;

    g_script_vars[0] = 0xDEADBEEFu;
    g_cur_etap       = 2;
    g_cur_komnata    = 5;

    ASSERT_EQ(LoadSaveSlot(2), 0);
    ASSERT_EQ(g_script_vars[0], 0xDEADBEEFu);
    ASSERT_EQ(g_cur_etap,       2);
    ASSERT_EQ(g_cur_komnata,    5);

    /* The last room of the table is still fine. */
    g_save.slots[2].stage_indicator = ROOM_COUNT;
    ASSERT_EQ(LoadSaveSlot(2), 1);
    ASSERT_EQ(g_cur_etap,       4);
    ASSERT_EQ(g_cur_komnata,    ROOM_COUNT);
}

/* ---- T102 order check (indirect) ----------------------------------- */

TEST(load_slot_t102_etap_set_before_komnata)
{
    /* After LoadSaveSlot completes both should be set. The actual order
     * matters only when LoadStage is non-trivial — our stub is no-op so
     * we can only confirm both end up correct. */
    memset(&g_save, 0, sizeof g_save);
    g_save.slots[6].stage_indicator = 9;
    g_save.slots[6].etap_id         = 3;

    g_cur_etap = g_cur_komnata = 0xFFFF;
    ASSERT_EQ(LoadSaveSlot(6), 1);
    ASSERT_EQ(g_cur_etap,    3);
    ASSERT_EQ(g_cur_komnata, 9);
}

/* ---- QuickSaveToSlot / QuickLoadFromSlot --------------------------- */

TEST(quicksave_refuses_when_not_in_game)
{
    /* T53: refuse QuickSave when g_cur_etap == 0 or g_cur_komnata == 0
     * (i.e. still in menu — saving here would write stage_indicator=0,
     * which LoadSaveSlot then rejects on reload). */
    g_cur_etap    = 0;
    g_cur_komnata = 0;
    memset(&g_save, 0, sizeof g_save);

    int rc = QuickSaveToSlot(0);
    ASSERT_EQ(rc, 0);
    /* Slot 0 stage_indicator should remain 0. */
    ASSERT_EQ(g_save.slots[0].stage_indicator, 0);
}

TEST(quicksave_out_of_range_returns_zero)
{
    g_cur_etap = 1; g_cur_komnata = 1;
    ASSERT_EQ(QuickSaveToSlot(99), 0);
}

TEST(quickload_empty_slot_returns_zero)
{
    memset(&g_save, 0, sizeof g_save);
    int rc = QuickLoadFromSlot(7);
    ASSERT_EQ(rc, 0);
}

TEST(quickload_out_of_range_returns_zero)
{
    ASSERT_EQ(QuickLoadFromSlot(50), 0);
}

SUITE(save_slot)
{
    map_room_tables();
    RUN_TEST(load_slot_copies_script_vars);
    RUN_TEST(load_slot_copies_entity_state);
    RUN_TEST(load_slot_copies_scene_snapshot);
    RUN_TEST(load_slot_sets_cur_etap_and_komnata);
    RUN_TEST(load_slot_out_of_range_returns_zero);
    RUN_TEST(load_slot_empty_returns_zero);
    RUN_TEST(load_slot_invalid_etap_returns_zero);
    RUN_TEST(load_slot_unknown_room_changes_nothing);
    RUN_TEST(load_slot_t102_etap_set_before_komnata);
    RUN_TEST(quicksave_refuses_when_not_in_game);
    RUN_TEST(quicksave_out_of_range_returns_zero);
    RUN_TEST(quickload_empty_slot_returns_zero);
    RUN_TEST(quickload_out_of_range_returns_zero);
    unmap_room_tables();
}
