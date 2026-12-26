/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_options.c — the buttons of the option screens.
 *
 * Runs the real options menu without its pictures. There is nothing to
 * hit-test then, so the scripted player presses the buttons through the
 * click handlers of the scenes, as in tests/test_menu.c.
 *
 * Reference: src/menu/options.c. What the settings do to the sound is
 * covered by tests/test_mixer.c, old save files by tests/test_save_io.c.
 */

#include "test.h"
#include "wacki.h"
#include "test_engine_stubs.h"
#include "fake_audio.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>           /* chdir, getcwd */

extern SceneDef g_opszyns_scene;
extern SceneDef g_solund_scene;
extern SceneDef g_grafika_scene;
extern void     OpenOptionsMenu(void);
extern void     LoadSaveStateOrInitialize(void);
extern void     menu_set_player(void (*player)(int frame));  /* test_menu.c */
extern uint16_t g_key_state;

#define KEY_ESC              0x1B
#define TRIGGER_IDLE         (-1)
#define RC_EXIT              3

#define OPSZYNS_GRAFIKA      0x12
#define OPSZYNS_SOLUND       0x13

#define SOLUND_SOUND         0x12
#define SOLUND_RATE          0x13
#define SOLUND_STEREO        0x14
#define SOLUND_DIALOGUES     0x15
#define SOLUND_SPEAKERS      0x16
#define SOLUND_EXIT          0x17

#define GRAFIKA_LIGHT        0x12
#define GRAFIKA_FADES        0x13
#define GRAFIKA_EXIT         0x14

/* ---- helpers --------------------------------------------------------- */

static char s_orig_cwd[1024];
static char s_tmp_dir[64];

/* A first launch in an empty directory. */
static void setup(void)
{
    if (!getcwd(s_orig_cwd, sizeof s_orig_cwd)) s_orig_cwd[0] = 0;
    snprintf(s_tmp_dir, sizeof s_tmp_dir,
             "/tmp/wacki-test-options-%d", (int)getpid());
    test_mkdir(s_tmp_dir);
    chdir(s_tmp_dir);
    remove(WACKI_SAVE_FILE);
    LoadSaveStateOrInitialize();
    ApplySavedSettings();
}

static void teardown(void)
{
    menu_set_player(NULL);
    remove(WACKI_SAVE_FILE);
    LoadSaveStateOrInitialize();
    ApplySavedSettings();
    if (s_orig_cwd[0]) chdir(s_orig_cwd);
    rmdir(s_tmp_dir);
}

static int save_file_exists(void)
{
    FILE *f = fopen(WACKI_SAVE_FILE, "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* A button and the settings byte it stands for (offset in WackiSettings). */
struct Toggle {
    int    trigger;
    size_t byte;
};

/* Press every button of `t` twice. It must flip its own byte and no other,
 * and show it: `on` and `off` are its frames in the two states. */
static int toggles_work(SceneDef *scene, const struct Toggle *t, int count)
{
    for (int i = 0; i < count; ++i) {
        for (int press = 0; press < 2; ++press) {
            uint8_t  before[sizeof(WackiSettings)], after[sizeof before];
            uint16_t def   = scene->buttons[i].def_anim;
            uint16_t hover = scene->buttons[i].hover_anim;

            memcpy(before, &g_save.settings, sizeof before);
            if (scene->on_click(t[i].trigger) != 0) return 0;
            memcpy(after, &g_save.settings, sizeof after);

            before[t[i].byte] = !before[t[i].byte];
            if (memcmp(before, after, sizeof after) != 0) return 0;
            if (scene->buttons[i].def_anim   == def)      return 0;
            if (scene->buttons[i].hover_anim == hover)    return 0;
        }
    }
    return 1;
}

/* ---- what a button changes ------------------------------------------- */

TEST(solund_buttons_flip_their_own_setting)
{
    static const struct Toggle toggles[] = {
        { SOLUND_SOUND,     offsetof(WackiSettings, all_sound_on) },
        { SOLUND_RATE,      offsetof(WackiSettings, full_rate_on) },
        { SOLUND_STEREO,    offsetof(WackiSettings, stereo_on) },
        { SOLUND_DIALOGUES, offsetof(WackiSettings, dialogues_on) },
        { SOLUND_SPEAKERS,  offsetof(WackiSettings, speakers_swapped) },
    };
    setup();
    g_solund_scene.on_click(TRIGGER_IDLE);
    ASSERT_TRUE(toggles_work(&g_solund_scene, toggles, 5));
    teardown();
}

TEST(grafika_buttons_flip_their_own_setting)
{
    static const struct Toggle toggles[] = {
        { GRAFIKA_LIGHT, offsetof(WackiSettings, video_mode) },
        { GRAFIKA_FADES, offsetof(WackiSettings, fades_on) },
    };
    setup();
    g_grafika_scene.on_click(TRIGGER_IDLE);
    ASSERT_TRUE(toggles_work(&g_grafika_scene, toggles, 2));

    ASSERT_EQ(GraphicsAlphaFxEnabled(), 1);
    ASSERT_EQ(ScreenFadesEnabled(), 1);
    g_grafika_scene.on_click(GRAFIKA_LIGHT);
    ASSERT_EQ(GraphicsAlphaFxEnabled(), 0);
    ASSERT_EQ(ScreenFadesEnabled(), 1);
    g_grafika_scene.on_click(GRAFIKA_FADES);
    ASSERT_EQ(ScreenFadesEnabled(), 0);
    teardown();
}

TEST(exit_buttons_and_idle_frames_change_nothing)
{
    setup();
    WackiSettings before = g_save.settings;
    ASSERT_EQ(g_solund_scene.on_click(SOLUND_EXIT),   RC_EXIT);
    ASSERT_EQ(g_grafika_scene.on_click(GRAFIKA_EXIT), RC_EXIT);
    ASSERT_EQ(g_solund_scene.on_click(TRIGGER_IDLE),  0);
    ASSERT_EQ(g_grafika_scene.on_click(TRIGGER_IDLE), 0);
    ASSERT_EQ(memcmp(&before, &g_save.settings, sizeof before), 0);
    teardown();
}

/* The atlas has the four pictures of a button 6 frames apart: off + hover,
 * off, on + hover, on. */
TEST(solund_pictures_show_the_saved_state)
{
    setup();
    g_save.settings.all_sound_on = 0;
    g_solund_scene.on_click(TRIGGER_IDLE);
    ASSERT_EQ(g_solund_scene.buttons[0].def_anim,   6);     /* sound: off */
    ASSERT_EQ(g_solund_scene.buttons[0].hover_anim, 0);
    ASSERT_EQ(g_solund_scene.buttons[1].def_anim,   18 + 1); /* 22 kHz: on */
    ASSERT_EQ(g_solund_scene.buttons[1].hover_anim, 12 + 1);
    ASSERT_EQ(g_solund_scene.buttons[4].def_anim,   6 + 4);  /* swapped: off */
    teardown();
}

/* ---- the whole trip through the menu --------------------------------- *
 *
 * The player runs once per menu frame. Opening a sub-menu from it nests:
 * the frames that follow belong to the sub-menu until it closes. */

static int s_heard_before, s_heard_in_menu;

static int heard(void)
{
    int16_t lr[2];
    fake_audio_pull(lr, 1);
    return lr[0];
}

static void switch_everything_in_solund(int frame)
{
    switch (frame) {
    case 1: g_opszyns_scene.on_click(OPSZYNS_SOLUND); break;
    case 2:
        g_solund_scene.on_click(SOLUND_SOUND);
        g_solund_scene.on_click(SOLUND_RATE);
        g_solund_scene.on_click(SOLUND_STEREO);
        g_solund_scene.on_click(SOLUND_DIALOGUES);
        g_solund_scene.on_click(SOLUND_SPEAKERS);
        s_heard_in_menu = heard();
        break;
    default: g_key_state = KEY_ESC;         /* out of Solund, out of options */
    }
}

static void switch_fades_off(int frame)
{
    if      (frame == 1) g_opszyns_scene.on_click(OPSZYNS_GRAFIKA);
    else if (frame == 2) g_grafika_scene.on_click(GRAFIKA_FADES);
    else                 g_key_state = KEY_ESC;
}

static void just_leave(int frame)
{
    (void)frame;
    g_key_state = KEY_ESC;
}

/* Forget everything and start again from the file. */
static void restart_game(void)
{
    memset(&g_save, 0xFF, sizeof g_save);
    LoadSaveStateOrInitialize();
    ApplySavedSettings();
}

TEST(solund_settings_survive_a_restart)
{
    const WackiSettings expected = {
        .video_mode = 1, .fades_on = 1, .all_sound_on = 0,
        .speakers_swapped = 1, .stereo_on = 0, .full_rate_on = 0,
        .dialogues_on = 0, .format = WACKI_SETTINGS_FORMAT
    };
    setup();
    menu_set_player(switch_everything_in_solund);
    OpenOptionsMenu();
    ASSERT_EQ(memcmp(&g_save.settings, &expected, sizeof expected), 0);
    ASSERT_EQ(g_dialogues_on, 0);

    g_dialogues_on = 1;
    restart_game();
    ASSERT_EQ(memcmp(&g_save.settings, &expected, sizeof expected), 0);
    ASSERT_EQ(g_dialogues_on, 0);
    teardown();
}

TEST(grafika_settings_survive_a_restart)
{
    setup();
    menu_set_player(switch_fades_off);
    OpenOptionsMenu();
    restart_game();
    ASSERT_EQ(ScreenFadesEnabled(), 0);
    ASSERT_EQ(GraphicsAlphaFxEnabled(), 1);
    teardown();
}

TEST(sound_changes_when_the_window_closes)
{
    struct FakeWav tone = { .name = "tone.wav", .rate = 22050,
                            .frames = 100, .base = 5000, .flat = 1 };
    setup();
    fake_audio_enable(1);
    fake_wav_dir_enter();
    fake_wav_write(&tone);
    PlayMenuMusic("tone.wav", 1);
    s_heard_before = heard();

    menu_set_player(switch_everything_in_solund);
    OpenOptionsMenu();
    ASSERT_EQ(s_heard_before,  5000);
    ASSERT_EQ(s_heard_in_menu, 5000);
    ASSERT_EQ(heard(), 0);

    StopMenuMusic();
    fake_wav_dir_leave();
    fake_audio_enable(0);
    teardown();
}

TEST(looking_at_the_options_writes_nothing)
{
    setup();
    menu_set_player(just_leave);
    OpenOptionsMenu();
    ASSERT_EQ(save_file_exists(), 0);
    menu_set_player(switch_fades_off);
    OpenOptionsMenu();
    ASSERT_EQ(save_file_exists(), 1);
    teardown();
}

SUITE(options)
{
    RUN_TEST(solund_buttons_flip_their_own_setting);
    RUN_TEST(grafika_buttons_flip_their_own_setting);
    RUN_TEST(exit_buttons_and_idle_frames_change_nothing);
    RUN_TEST(solund_pictures_show_the_saved_state);
    RUN_TEST(solund_settings_survive_a_restart);
    RUN_TEST(grafika_settings_survive_a_restart);
    RUN_TEST(sound_changes_when_the_window_closes);
    RUN_TEST(looking_at_the_options_writes_nothing);
}
