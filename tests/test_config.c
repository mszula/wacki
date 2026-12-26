/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_config.c — display settings: WACKI_* environment over wacki.cfg,
 * and what the game writes back to it (src/config.c). Runs in a temporary
 * directory, like test_save_io.c. */

#include "test.h"
#include "wacki.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char s_orig_cwd[1024];
static char s_tmp_dir[1024];

/* SDL_setenv is not in the stub and Windows has no setenv. */
static void put_env(const char *name, const char *value)
{
#ifdef _WIN32
    char buf[128];
    snprintf(buf, sizeof buf, "%s=%s", name, value ? value : "");
    _putenv(buf);
#else
    if (value) setenv(name, value, 1);
    else       unsetenv(name);
#endif
}

/* Go to the temporary directory, with this wacki.cfg in it (NULL = none). */
static void enter_dir(const char *cfg)
{
    if (!getcwd(s_orig_cwd, sizeof s_orig_cwd)) s_orig_cwd[0] = 0;
    snprintf(s_tmp_dir, sizeof s_tmp_dir,
             "/tmp/wacki-test-config-%d", (int)getpid());
    test_mkdir(s_tmp_dir);
    chdir(s_tmp_dir);
    remove("wacki.cfg");
    if (cfg) {
        FILE *fp = fopen("wacki.cfg", "w");
        if (fp) { fputs(cfg, fp); fclose(fp); }
    }
}

static void leave_dir(void)
{
    remove("wacki.cfg");
    if (s_orig_cwd[0]) chdir(s_orig_cwd);
    rmdir(s_tmp_dir);
}

/* ConfigLoad as main.c calls it, from a clean start. NULL = unset. */
static void start_game(const char *scale, const char *fullscreen)
{
    put_env("WACKI_SCALE", scale);
    put_env("WACKI_FULLSCREEN", fullscreen);
    g_scale_factor = 0;
    g_fullscreen = 0;
    g_config_first_run = 0;

    ConfigLoad();

    put_env("WACKI_SCALE", NULL);
    put_env("WACKI_FULLSCREEN", NULL);
}

static void load_with(const char *cfg, const char *scale, const char *fullscreen)
{
    enter_dir(cfg);
    start_game(scale, fullscreen);
    leave_dir();
}

TEST(config_file_alone_sets_the_baseline)
{
    load_with("# comment\nfullscreen=1\nscale=3\n", NULL, NULL);
    ASSERT_EQ(g_fullscreen, 1);
    ASSERT_EQ(g_scale_factor, 3);
    ASSERT_EQ(g_config_first_run, 0);
}

TEST(config_env_wins_over_the_file)
{
    load_with("fullscreen=1\nscale=2\n", "4", "0");
    ASSERT_EQ(g_scale_factor, 4);
    ASSERT_EQ(g_fullscreen, 0);
    load_with("fullscreen=0\nscale=2\n", NULL, "1");
    ASSERT_EQ(g_scale_factor, 2);
    ASSERT_EQ(g_fullscreen, 1);
}

TEST(config_env_works_without_a_file)
{
    load_with(NULL, "3", NULL);
    ASSERT_EQ(g_scale_factor, 3);
    ASSERT_EQ(g_fullscreen, 0);
    ASSERT_EQ(g_config_first_run, 1);
}

TEST(config_bad_env_leaves_the_file_value)
{
    load_with("fullscreen=1\nscale=2\n", "duzo", "");
    ASSERT_EQ(g_scale_factor, 2);
    ASSERT_EQ(g_fullscreen, 1);
    load_with("scale=2\n", "99", NULL);
    ASSERT_EQ(g_scale_factor, 8);          /* clamped, like --scale */
}

TEST(config_f11_does_not_store_a_one_run_scale)
{
    enter_dir("fullscreen=0\nscale=3\n");
    start_game("1", NULL);
    ASSERT_EQ(g_scale_factor, 1);
    g_fullscreen = 1;
    ConfigSave(CFG_FULLSCREEN);

    start_game(NULL, NULL);
    ASSERT_EQ(g_fullscreen, 1);
    ASSERT_EQ(g_scale_factor, 3);
    leave_dir();
}

/* main.c writes --scale to the global after ConfigLoad. */
TEST(config_f11_does_not_store_a_command_line_scale)
{
    enter_dir("fullscreen=0\nscale=3\n");
    start_game(NULL, NULL);
    g_scale_factor = 5;
    g_fullscreen = 1;
    ConfigSave(CFG_FULLSCREEN);

    start_game(NULL, NULL);
    ASSERT_EQ(g_scale_factor, 3);
    leave_dir();
}

TEST(config_resize_does_not_store_a_one_run_window)
{
    enter_dir("fullscreen=1\nscale=2\n");
    start_game(NULL, "0");
    ASSERT_EQ(g_fullscreen, 0);
    g_scale_factor = 4;
    ConfigSave(CFG_SCALE);

    start_game(NULL, NULL);
    ASSERT_EQ(g_fullscreen, 1);
    ASSERT_EQ(g_scale_factor, 4);
    leave_dir();
}

TEST(config_keeps_every_change_made_in_the_game)
{
    enter_dir("fullscreen=0\nscale=3\n");
    start_game("1", NULL);
    g_scale_factor = 2;
    ConfigSave(CFG_SCALE);
    g_fullscreen = 1;
    ConfigSave(CFG_FULLSCREEN);

    start_game(NULL, NULL);
    ASSERT_EQ(g_fullscreen, 1);
    ASSERT_EQ(g_scale_factor, 2);
    leave_dir();
}

TEST(config_first_choice_is_stored)
{
    enter_dir(NULL);
    start_game(NULL, NULL);
    ASSERT_EQ(g_config_first_run, 1);
    g_scale_factor = 2;
    ConfigSave(CFG_FULLSCREEN | CFG_SCALE);

    start_game(NULL, NULL);
    ASSERT_EQ(g_config_first_run, 0);
    ASSERT_EQ(g_fullscreen, 0);
    ASSERT_EQ(g_scale_factor, 2);
    leave_dir();
}

SUITE(config)
{
    RUN_TEST(config_file_alone_sets_the_baseline);
    RUN_TEST(config_env_wins_over_the_file);
    RUN_TEST(config_env_works_without_a_file);
    RUN_TEST(config_bad_env_leaves_the_file_value);
    RUN_TEST(config_f11_does_not_store_a_one_run_scale);
    RUN_TEST(config_f11_does_not_store_a_command_line_scale);
    RUN_TEST(config_resize_does_not_store_a_one_run_window);
    RUN_TEST(config_keeps_every_change_made_in_the_game);
    RUN_TEST(config_first_choice_is_stored);
}
