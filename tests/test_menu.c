/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_menu.c — RunMenuScene input handling + save/load slot picker.
 *
 * Runs the real menu loop over tiny SceneDefs without any assets. The
 * loop polls the keyboard through HasPendingKey exactly once per frame, so
 * that stub doubles as the "player": each test installs a hook that
 * presses keys / raises latches on a given frame.
 *
 * Not covered here (needs SDL events): the key-repeat filter in
 * platform_sdl.c::handle_keydown.
 *
 * Reference: src/menu/menu_loop.c, src/menu/slot_picker.c.
 */

#include "test.h"
#include "wacki.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>           /* chdir, getcwd */

/* ---- engine symbols the menu code links against -------------------- */

uint8_t    g_rmb_clicked;
uint16_t   g_key_state;
uint8_t    g_pause_menu_request;
uint8_t    g_quicksave_request;
uint8_t    g_quickload_request;
AnimAsset *g_menu_asset_10;
uint8_t    g_save_thumb_pending[SAVE_THUMB_W * SAVE_THUMB_H];

/* Text input: the last state asked for, plus a queue of typed chars. */
static int         s_text_input_on;
static const char *s_typed = "";
void    PlatformSetTextInput(int on)  { s_text_input_on = on; }
uint8_t PlatformPollTypedChar(void)   { return *s_typed ? (uint8_t)*s_typed++ : 0; }

void UpdateCursorState(void) {}
void PaintCursor(void)       {}
void paint_anim_button_at(AnimAsset *atlas, uint16_t frame,
                          int16_t dx, int16_t dy, int opaque)
{ (void)atlas; (void)frame; (void)dx; (void)dy; (void)opaque; }

/* The scripted player: called once per menu frame with the frame number. */
static void (*s_player)(int frame);
static int    s_frame;

void menu_set_player(void (*player)(int frame))
{
    s_player = player;
    s_frame  = 0;
}

int HasPendingKey(void)
{
    if (s_player) s_player(++s_frame);
    return (g_key_state & 0xFF) != 0;
}
uint16_t WaitForKey(void)
{
    uint16_t k = g_key_state & 0xFF;
    g_key_state &= 0xFF00;
    return k;
}

/* ---- helpers -------------------------------------------------------- */

#define KEY_ESC          0x1B
#define RC_ESC           4
#define RC_CLOSED        3
#define FRAME_PRESS      2     /* the player acts on this frame */
#define FRAME_CLOSE      4     /* ... and the scene closes on this one */

static int run_scene(SceneDef *scene, void (*player)(int))
{
    menu_set_player(player);
    int rc = RunMenuScene(1, scene);
    menu_set_player(NULL);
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

/* ---- slot picker helpers --------------------------------------------- *
 *
 * Without assets there is no atlas to hit-test, so the scripted player
 * presses the picker's buttons through the SceneDef's own click handler. */

extern SceneDef g_save_menu_scene;
extern SceneDef g_load_menu_scene;

#define BTN_COMMIT       0x13
#define BTN_SLOT(n)      (0x14 + (n))
#define SAVED_SLOT       3
#define OTHER_SLOT       5
#define SAVED_ROOM       11
#define CURRENT_ROOM     12
#define CURRENT_STAGE    4
#define FRAME_ESC        6

extern int      g_stub_message_boxes;   /* test_engine_stubs.c */

static SceneDef *s_open_picker;
static int       s_commit_rc;

/* Committing writes Wacki.sav to the current directory, so run in a
 * scratch one. */
static char s_orig_cwd[1024];
static char s_tmp_dir[64];

/* A game in progress in CURRENT_ROOM, plus an older save in SAVED_SLOT. */
static void setup_picker(void)
{
    if (!getcwd(s_orig_cwd, sizeof s_orig_cwd)) s_orig_cwd[0] = 0;
    snprintf(s_tmp_dir, sizeof s_tmp_dir,
             "/tmp/wacki-test-menu-%d", (int)getpid());
    test_mkdir(s_tmp_dir);
    chdir(s_tmp_dir);

    memset(&g_save, 0, sizeof g_save);
    g_save.magic = WACKI_SAVE_MAGIC;
    g_save.slots[SAVED_SLOT].stage_indicator = SAVED_ROOM;
    g_save.slots[SAVED_SLOT].etap_id         = CURRENT_STAGE;
    strcpy(g_save.slots[SAVED_SLOT].name, "OLD");
    g_cur_etap    = CURRENT_STAGE;
    g_cur_komnata = CURRENT_ROOM;
    s_typed       = "";
}

static void teardown_picker(void)
{
    remove(WACKI_SAVE_FILE);
    if (s_orig_cwd[0]) chdir(s_orig_cwd);
    rmdir(s_tmp_dir);

    g_cur_etap    = 0;
    g_cur_komnata = 0;
    s_open_picker = NULL;
    s_typed       = "";
}

static int run_picker(SceneDef *scene, void (*player)(int))
{
    s_open_picker = scene;
    return run_scene(scene, player);
}

static void pick_slot_then_esc(int frame)
{
    if (frame == FRAME_PRESS) s_open_picker->on_click(BTN_SLOT(SAVED_SLOT));
    if (frame == FRAME_ESC)   g_key_state = KEY_ESC;
}

static void commit_then_esc(int frame)
{
    if (frame == FRAME_PRESS) s_commit_rc = s_open_picker->on_click(BTN_COMMIT);
    if (frame == FRAME_ESC)   g_key_state = KEY_ESC;
}

static void pick_other_slot_and_type(int frame)
{
    if (frame == FRAME_PRESS) {
        s_open_picker->on_click(BTN_SLOT(OTHER_SLOT));
        s_typed = "NEW\r";
    }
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

#define CUT_PIC_NAME   "CUT.PIC"
#define CUT_PIC_BYTES  4u       /* 'RAWB' and nothing more: no width, no height */
#define CUT_PIC_BODY   20u      /* what the archive stores, a raw stream's minimum */

static void put_pkv2(FILE *f, uint32_t body, uint32_t unpacked)
{
    const uint32_t head[3] = { PKV2_MAGIC, 12 + body, unpacked };
    fwrite(head, sizeof head, 1, f);
}

/* Mount an archive that holds only a background cut off after its magic. */
static int mount_cut_pic(const char *path)
{
    const uint32_t base = DTA_MAGIC_BASE, spis = DTA_MAGIC_SPIS;
    const uint32_t entry_off = 4, spis_size = 12 + 32;
    const char body[CUT_PIC_BODY] = "RAWB";
    uint8_t dir[32] = CUT_PIC_NAME;
    memcpy(dir + DTA_NAME_LEN, &entry_off, sizeof entry_off);

    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    fwrite(&base, 4, 1, f);
    put_pkv2(f, CUT_PIC_BODY, CUT_PIC_BYTES);
    fwrite(body, sizeof body, 1, f);
    fwrite(&spis, 4, 1, f);
    put_pkv2(f, sizeof dir, sizeof dir);
    fwrite(dir, sizeof dir, 1, f);
    fwrite(&spis_size, 4, 1, f);
    fclose(f);

    int ok = OpenDtaArchiveFile(path);
    remove(path);
    return ok;
}

static void just_watch(int frame) { (void)frame; }

/* The width and height used to be read past the end of the file (seen by
 * the ASan build; the second visit gets a buffer of exactly its size). */
TEST(menu_with_a_cut_off_background_still_runs)
{
    char path[64];
    snprintf(path, sizeof path, "/tmp/wacki-test-cut-%d.dta", (int)getpid());
    SceneDef scene = { .on_click = close_on_frame, .background_pic = CUT_PIC_NAME };

    ASSERT_EQ(mount_cut_pic(path), 1);
    ASSERT_EQ(run_scene(&scene, just_watch), RC_CLOSED);
    ASSERT_EQ(run_scene(&scene, just_watch), RC_CLOSED);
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

TEST(save_picker_forgets_the_slot_after_esc)
{
    setup_picker();
    ASSERT_EQ(run_picker(&g_save_menu_scene, pick_slot_then_esc), RC_ESC);

    /* Reopened: "Zapisz" with nothing chosen must not touch any slot. */
    run_picker(&g_save_menu_scene, commit_then_esc);
    ASSERT_EQ(s_commit_rc, 0);
    ASSERT_EQ(g_save.slots[SAVED_SLOT].stage_indicator, SAVED_ROOM);
    ASSERT_STREQ(g_save.slots[SAVED_SLOT].name, "OLD");
    teardown_picker();
}

TEST(slot_picked_in_load_menu_is_not_armed_in_save_menu)
{
    setup_picker();
    ASSERT_EQ(run_picker(&g_load_menu_scene, pick_slot_then_esc), RC_ESC);

    run_picker(&g_save_menu_scene, commit_then_esc);
    ASSERT_EQ(s_commit_rc, 0);
    ASSERT_EQ(g_save.slots[SAVED_SLOT].stage_indicator, SAVED_ROOM);
    teardown_picker();
}

TEST(esc_while_typing_a_name_switches_text_input_off)
{
    setup_picker();
    run_picker(&g_save_menu_scene, pick_slot_then_esc);
    ASSERT_EQ(s_text_input_on, 0);
    ASSERT_STREQ(g_save.slots[SAVED_SLOT].name, "OLD");
    teardown_picker();
}

TEST(save_picker_saves_the_chosen_slot_under_the_typed_name)
{
    setup_picker();
    ASSERT_EQ(run_picker(&g_save_menu_scene, pick_other_slot_and_type), RC_CLOSED);
    ASSERT_EQ(g_save.slots[OTHER_SLOT].stage_indicator, CURRENT_ROOM);
    ASSERT_STREQ(g_save.slots[OTHER_SLOT].name, "NEW");
    ASSERT_EQ(g_save.slots[SAVED_SLOT].stage_indicator, SAVED_ROOM);
    teardown_picker();
}

static void pick_and_commit_then_esc(int frame)
{
    if (frame == FRAME_PRESS) {
        s_open_picker->on_click(BTN_SLOT(OTHER_SLOT));
        s_commit_rc = s_open_picker->on_click(BTN_COMMIT);
    }
    if (frame == FRAME_ESC) g_key_state = KEY_ESC;
}

TEST(failed_save_keeps_the_picker_open_and_tells_the_player)
{
    setup_picker();
    uint32_t quicksaves = g_stats.total_quicksaves;
    g_stub_message_boxes = 0;

    /* The temporary file cannot be created over a directory. */
    test_mkdir(WACKI_SAVE_FILE ".tmp");
    int rc = run_picker(&g_save_menu_scene, pick_and_commit_then_esc);
    rmdir(WACKI_SAVE_FILE ".tmp");

    ASSERT_EQ(s_commit_rc, 0);                  /* still open ... */
    ASSERT_EQ(rc, RC_ESC);                      /* ... until ESC */
    ASSERT_EQ(g_stub_message_boxes, 1);
    ASSERT_EQ(g_stats.total_quicksaves, quicksaves);
    teardown_picker();
}

SUITE(menu)
{
    RUN_TEST(hotkeys_pressed_in_a_menu_die_with_it);
    RUN_TEST(menu_with_a_cut_off_background_still_runs);
    RUN_TEST(esc_closes_the_menu_and_is_consumed);
    RUN_TEST(discard_pending_input_clears_clicks_and_keys);
    RUN_TEST(save_picker_forgets_the_slot_after_esc);
    RUN_TEST(slot_picked_in_load_menu_is_not_armed_in_save_menu);
    RUN_TEST(esc_while_typing_a_name_switches_text_input_off);
    RUN_TEST(save_picker_saves_the_chosen_slot_under_the_typed_name);
    RUN_TEST(failed_save_keeps_the_picker_open_and_tells_the_player);
}
