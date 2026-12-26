/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_dialog_stack.c — who owns the dialogue speakers (op 0x52 / 0x53).
 *
 * Runs real scripts through RunScriptInterpreter. Op 0x52 swaps the
 * speaker's sprite sheet and script while lines play; the swap must be
 * undone by the script run that made it, also when a second script starts
 * a dialogue on the same actor in the middle of a line (a queued click
 * runs inside the frame tick).
 */

#include "test.h"
#include "wacki.h"
#include "fake_audio.h"
#include "../src/audio/mixer_internal.h"
#include "test_engine_stubs.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int     RunScriptInterpreter(uint16_t this_id, uint16_t that_id,
                                    uint8_t *bytecode);
extern int     PeLoaderInitFromMemory(const uint8_t *file, size_t fsz,
                                      const char *label);
extern void    PeLoaderFree(void);
extern void    test_inject_entity_for_verb(Entity *e, uint16_t verb_id);
extern void    test_set_click_list(Entity **list, int n);
extern void   *g_dialogues_obj;
extern uint8_t g_dialog_active;

extern Entity *g_render_list_head;
extern Entity *FindEntityByVerbId(uint16_t verb);
extern void   (*g_stub_frame_hook)(void);

#define LINE_FRAMES    16                  /* length of the line's WAV */

#define SPEAKER_VERB   0x29
#define NOBODY_VERB    0x77

#define OP_PUSH        0x52
#define OP_PLAY        0x53
#define OP_END_SCRIPT  0x56

/* ---- synthetic PE: strings the script operands point at -------------- */

#define IMAGE_BASE  0x00400000u
#define SEC_VA_REL  0x00001000u
#define SEC_RPTR    0x140u
#define SEC_SIZE    0x100u
#define ASSET_VA    0x00401000u            /* "TALK.WYC" */
#define OPTS_VA     0x00401020u            /* ""         */
#define SECTION_VA  0x00401030u            /* "hello"    */
#define VERBS_VA    0x00401040u            /* click verbs: 1, SPEAKER_VERB */

static uint8_t s_pe[SEC_RPTR + SEC_SIZE];

static void put(size_t off, uint32_t v, size_t n) { memcpy(s_pe + off, &v, n); }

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
    strcpy((char *)s_pe + SEC_RPTR + (ASSET_VA   - IMAGE_BASE - SEC_VA_REL), "TALK.WYC");
    strcpy((char *)s_pe + SEC_RPTR + (SECTION_VA - IMAGE_BASE - SEC_VA_REL), "hello");
    put(SEC_RPTR + (VERBS_VA - IMAGE_BASE - SEC_VA_REL), 1, 2);
    put(SEC_RPTR + (VERBS_VA - IMAGE_BASE - SEC_VA_REL) + 2, SPEAKER_VERB, 2);
}

/* ---- archive with one tiny sprite sheet -------------------------------- */

static const char kTmpDta[]    = "/tmp/wacki-test-dialog.dta";
static const char kTmpGadki[]  = "/tmp/wacki-test-gadki.scr";

#define SHEET_SIZE 64

static uint32_t put_pkv2(uint8_t *out, const uint8_t *payload, uint32_t n)
{
    Pkv2Header h = { PKV2_MAGIC, 12 + n, n };
    memcpy(out, &h, 12);
    memcpy(out + 12, payload, n);
    return 12 + n;
}

static int write_file(const char *path, const void *buf, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    size_t w = fwrite(buf, 1, n, f);
    fclose(f);
    return w == n;
}

static int write_archive(void)
{
    /* One 2x2 frame: header, four 1-entry tables, pixel table, pixels. */
    uint8_t  sheet[SHEET_SIZE] = { 0 };
    uint32_t magic = ASSET_MAGIC_ANIM, pixels = 0x20;
    uint16_t head[6] = { 1, 0x14, 0x16, 0x18, 0x1A, 0x1C };
    uint16_t two = 2;
    memcpy(sheet, &magic, 4);
    memcpy(sheet + 4, head, sizeof head);
    memcpy(sheet + 0x14, &two, 2);
    memcpy(sheet + 0x16, &two, 2);
    memcpy(sheet + 0x1C, &pixels, 4);

    uint8_t  blob[256] = { 0 }, dir[32] = { 0 };
    uint32_t base = DTA_MAGIC_BASE, spis = DTA_MAGIC_SPIS, file_off = 4;
    memcpy(blob, &base, 4);
    uint32_t n = 4 + put_pkv2(blob + 4, sheet, sizeof sheet);
    memcpy(blob + n, &spis, 4);
    n += 4;
    memcpy(dir, "TALK.WYC", 8);
    memcpy(dir + 12, &file_off, 4);
    uint32_t dir_size = put_pkv2(blob + n, dir, sizeof dir);
    n += dir_size;
    memcpy(blob + n, &dir_size, 4);
    return write_file(kTmpDta, blob, n + 4);
}

/* ---- scripts ------------------------------------------------------------ */

static size_t emit_push(uint32_t *p, uint16_t speaker)
{
    p[0] = OP_PUSH | (4u << 8) | ((uint32_t)speaker << 16);
    p[1] = ASSET_VA;
    p[2] = OPTS_VA;
    p[3] = 0;                              /* no mouth script */
    return 4;
}

static size_t emit_play(uint32_t *p)
{
    p[0] = OP_PLAY | (2u << 8);
    p[1] = SECTION_VA;
    return 2;
}

static size_t emit_end(uint32_t *p) { p[0] = OP_END_SCRIPT | (1u << 8); return 1; }

static uint32_t s_talk[8];                 /* push, play, end */
static uint32_t s_push_only[8];            /* push, end */

/* ---- fixture ------------------------------------------------------------ */

static uint8_t  s_own_sheet[4], s_own_script[4];   /* the speaker's own */

static Entity   s_speaker;
static int      s_nested_runs;
static void    *s_sheet_before_nested, *s_sheet_after_nested;

static void *speaker_sheet(void)
{
    return ent_ptr_resolve(EOFF(&s_speaker, ENT_OFF_ATLAS_SLOT, uint32_t));
}

static void *speaker_script(void)
{
    return ent_ptr_resolve(EOFF(&s_speaker, ENT_OFF_BYTECODE_SLOT, uint32_t));
}

/* Stands in for a room load during a line: it keeps the actors' pointers
 * but gives them new slot numbers. */
static void renumber_slots(void)
{
    static uint8_t room_things[4];
    void *sheet  = speaker_sheet();
    void *script = speaker_script();
    ent_ptr_reset();
    for (size_t i = 0; i < sizeof room_things; ++i) ent_ptr_intern(&room_things[i]);
    EOFF(&s_speaker, ENT_OFF_ATLAS_SLOT,    uint32_t) = ent_ptr_intern(sheet);
    EOFF(&s_speaker, ENT_OFF_BYTECODE_SLOT, uint32_t) = ent_ptr_intern(script);
}

/* Stands in for FlushQueuedClicks: one more script during the first tick. */
static void run_nested_dialogue(void)
{
    if (s_nested_runs++) return;
    s_sheet_before_nested = speaker_sheet();
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    s_sheet_after_nested = speaker_sheet();
}

/* One game frame while a line plays: the test's own event first, then
 * enough time for the line to end. */
static void (*s_during_line)(void);

static void line_frame(void)
{
    if (s_during_line) s_during_line();
    fake_audio_pull(NULL, LINE_FRAMES + 1);
}

/* Lines started since setup(). Every sound gets the next serial, and nothing
 * else plays here; setup() plays one line itself to learn the current one. */
static uint32_t s_first_serial;

static int lines_played(void)
{
    return (int)(s_mix[MIX_CHAN_DIALOG].serial - s_first_serial);
}

static int setup(void)
{
    static const char kGadki[] = "[rozmowa] hello\r\n[sampl] a.wav\r\n[nic]\r\n";

    g_actor[0] = g_actor[1] = NULL;
    vm_stubs_reset();
    build_pe();
    PeLoaderFree();
    PeLoaderInitFromMemory(s_pe, sizeof s_pe, "dialog-stack-test");
    if (!write_archive() || !write_file(kTmpGadki, kGadki, sizeof kGadki - 1))
        return 0;
    if (!OpenDtaArchiveFile(kTmpDta)) return 0;

    static uint64_t script_obj[8];
    memset(script_obj, 0, sizeof script_obj);
    if (!LoadScriptFile(script_obj, kTmpGadki)) return 0;
    g_dialogues_obj = script_obj;

    memset(&s_speaker, 0, sizeof s_speaker);
    ent_ptr_reset();
    EOFF(&s_speaker, ENT_OFF_ATLAS_SLOT,    uint32_t) = ent_ptr_intern(s_own_sheet);
    EOFF(&s_speaker, ENT_OFF_BYTECODE_SLOT, uint32_t) = ent_ptr_intern(s_own_script);
    test_inject_entity_for_verb(&s_speaker, SPEAKER_VERB);

    size_t n = emit_push(s_talk, SPEAKER_VERB);
    n += emit_play(s_talk + n);
    emit_end(s_talk + n);
    n = emit_push(s_push_only, SPEAKER_VERB);
    emit_end(s_push_only + n);

    fake_audio_enable(1);
    fake_wav_dir_enter();
    fake_wav_write(&(struct FakeWav){ .name = "a.wav", .rate = MIX_OUT_FREQ,
                                      .frames = LINE_FRAMES });
    PlayDialogLine("a.wav");
    StopDialogLine();
    s_first_serial    = s_mix[MIX_CHAN_DIALOG].serial;
    s_nested_runs     = 0;
    s_during_line     = NULL;
    g_stub_frame_hook = line_frame;
    return 1;
}

static void teardown(void)
{
    g_stub_frame_hook = NULL;
    g_dialogues_obj   = NULL;
    mixer_stop_channel(MIX_CHAN_DIALOG);
    fake_wav_dir_leave();
    fake_audio_enable(0);
    test_set_click_list(NULL, 0);
    PeLoaderFree();
    remove(kTmpDta);
    remove(kTmpGadki);
}

/* ---- tests -------------------------------------------------------------- */

TEST(dialogue_restores_speaker)
{
    ASSERT_TRUE(setup());
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    ASSERT_EQ(lines_played(), 1);
    ASSERT_TRUE(speaker_sheet() == s_own_sheet);
    ASSERT_TRUE(speaker_script() == s_own_script);
    ASSERT_EQ(g_dialog_active, 0);
    teardown();
}

/* The inner dialogue must leave the outer one's sheet bound (and alive);
 * the outer one then puts back the speaker's own. */
TEST(nested_run_leaves_outer_dialogue_alone)
{
    ASSERT_TRUE(setup());
    s_during_line = run_nested_dialogue;
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);

    ASSERT_EQ(lines_played(), 2);
    ASSERT_TRUE(s_sheet_before_nested != s_own_sheet);
    ASSERT_TRUE(s_sheet_after_nested == s_sheet_before_nested);
    ASSERT_TRUE(speaker_sheet() == s_own_sheet);
    ASSERT_TRUE(speaker_script() == s_own_script);
    ASSERT_EQ(g_dialog_active, 0);
    teardown();
}

TEST(room_load_during_line_keeps_speaker)
{
    ASSERT_TRUE(setup());
    s_during_line = renumber_slots;
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    ASSERT_TRUE(speaker_sheet() == s_own_sheet);
    ASSERT_TRUE(speaker_script() == s_own_script);
    teardown();
}

/* ---- a room load frees what the dialogue holds ------------------------- */

#define PROP_ID        5
#define EBEK_ID        1
#define KIND_ASSET     1

extern AnimAsset *g_ebek_atlas;
extern Entity    *SpawnActorEntity(uint16_t id, AnimAsset *atlas, uint16_t frame,
                                   int16_t x, int16_t y);
extern void      *FindUpdateRegistration(uint16_t kind, uint16_t id);
extern void       ScriptCallLoadAsset(const char *name, uint16_t id);
extern void       ScriptCallSpawnEntity(uint16_t id, uint16_t flags,
                                        uint32_t click, uint32_t script);
extern void       ScriptCallDestroyEnt(uint16_t id, int also_unreg_asset);
extern void       ScriptCallAttachProp(uint16_t actor, uint16_t prop, int keep);

static Entity *s_next_tenant;

/* Leave the room and let the next one spawn an entity, very likely where
 * the speaker was. */
static void leave_room_once(void)
{
    if (s_next_tenant) return;
    ReleaseRoom();
    s_next_tenant = AllocEntity(0, 0, 1, 0);
    memset(s_next_tenant, 0x5A, sizeof *s_next_tenant);
}

TEST(speaker_that_left_with_the_room_is_not_touched)
{
    ASSERT_TRUE(setup());
    test_set_click_list(NULL, 0);          /* no static speaker here */
    ScriptCallLoadAsset("TALK.WYC", PROP_ID);
    ScriptCallSpawnEntity(PROP_ID, 0, VERBS_VA, 0);
    ASSERT_NOT_NULL(FindEntityByVerbId(SPEAKER_VERB));

    s_next_tenant = NULL;
    s_during_line = leave_room_once;
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    ASSERT_NOT_NULL(s_next_tenant);
    for (size_t i = 0; i < offsetof(Entity, pixels); ++i)
        ASSERT_EQ(((uint8_t *)s_next_tenant)[i], 0x5A);
    ASSERT_EQ(g_dialog_active, 0);

    s_next_tenant->pixels = NULL;
    FreeEntity(s_next_tenant);
    teardown();
}

/* Ebek talks while he wears a sheet of the room: it is gone when the line
 * ends in the next room. */
TEST(hero_ends_the_line_in_his_own_sheet)
{
    static AnimAsset walk_sheet = { .name = "ebek.wyc" };
    ASSERT_TRUE(setup());
    test_set_click_list(NULL, 0);          /* no static speaker here */
    g_ebek_atlas = &walk_sheet;
    g_actor[0]   = SpawnActorEntity(EBEK_ID, g_ebek_atlas, 0, 0, 0);
    ScriptCallLoadAsset("TALK.WYC", PROP_ID);
    ScriptCallAttachProp(EBEK_ID, PROP_ID, 0);
    size_t n = emit_push(s_talk, EBEK_ID);
    n += emit_play(s_talk + n);
    emit_end(s_talk + n);

    s_next_tenant = NULL;
    s_during_line = leave_room_once;
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    ASSERT_TRUE(ent_ptr_resolve(EOFF(g_actor[0], ENT_OFF_ATLAS_SLOT, uint32_t))
                == &walk_sheet);

    s_next_tenant->pixels = NULL;
    FreeEntity(s_next_tenant);
    g_actor[0] = NULL;
    ReleaseRoom();
    g_ebek_atlas = NULL;
    teardown();
}

/* A script drops the sheet the speaker wears, in the same room: the speaker
 * gets it back after the line, so it has to be there still. */
static void destroy_prop(void) { ScriptCallDestroyEnt(PROP_ID, 1); }

TEST(sheet_dropped_during_line_is_kept_for_the_speaker)
{
    ASSERT_TRUE(setup());
    FreeAsset(LoadAssetFromDtaBase("TALK.WYC"));   /* the archive caches it */
    int before = g_live_blocks;
    ScriptCallLoadAsset("TALK.WYC", PROP_ID);
    AnimAsset *sheet = (AnimAsset *)FindUpdateRegistration(KIND_ASSET, PROP_ID);
    EOFF(&s_speaker, ENT_OFF_ATLAS_SLOT, uint32_t) = ent_ptr_intern(sheet);
    LinkEntityToList(&g_render_list_head, &s_speaker, 0);

    s_during_line = destroy_prop;
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    ASSERT_TRUE(speaker_sheet() == sheet);
    ASSERT_EQ(sheet->frame_count, 1);

    UnlinkEntity(&s_speaker);
    SweepRetiredAssets();
    ASSERT_EQ(g_live_blocks, before);
    teardown();
}

TEST(script_end_releases_speakers)
{
    ASSERT_TRUE(setup());
    RunScriptInterpreter(0, 0, (uint8_t *)s_push_only);
    ASSERT_EQ(g_dialog_active, 0);
    ASSERT_TRUE(speaker_sheet() == s_own_sheet);
    teardown();
}

/* No speaker entity: the original opens no stack, and op 0x53 without a
 * stack does nothing. */
TEST(play_without_speaker_is_silent)
{
    ASSERT_TRUE(setup());
    size_t n = emit_push(s_talk, NOBODY_VERB);
    n += emit_play(s_talk + n);
    emit_end(s_talk + n);
    RunScriptInterpreter(0, 0, (uint8_t *)s_talk);
    ASSERT_EQ(lines_played(), 0);
    ASSERT_EQ(g_dialog_active, 0);
    teardown();
}

SUITE(dialog_stack)
{
    RUN_TEST(dialogue_restores_speaker);
    RUN_TEST(nested_run_leaves_outer_dialogue_alone);
    RUN_TEST(room_load_during_line_keeps_speaker);
    RUN_TEST(speaker_that_left_with_the_room_is_not_touched);
    RUN_TEST(hero_ends_the_line_in_his_own_sheet);
    RUN_TEST(sheet_dropped_during_line_is_kept_for_the_speaker);
    RUN_TEST(script_end_releases_speakers);
    RUN_TEST(play_without_speaker_is_silent);
}
