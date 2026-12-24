/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_config.c — display settings: WACKI_* environment over wacki.cfg
 * (src/config.c). Runs in a temporary directory, like test_save_io.c. */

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

/* ConfigLoad as main.c calls it, from a clean start. NULL = no file / unset. */
static void load_with(const char *cfg, const char *scale, const char *fullscreen)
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
    put_env("WACKI_SCALE", scale);
    put_env("WACKI_FULLSCREEN", fullscreen);
    g_scale_factor = 0;
    g_fullscreen = 0;
    g_config_first_run = 0;

    ConfigLoad();

    put_env("WACKI_SCALE", NULL);
    put_env("WACKI_FULLSCREEN", NULL);
    remove("wacki.cfg");
    if (s_orig_cwd[0]) chdir(s_orig_cwd);
    rmdir(s_tmp_dir);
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

SUITE(config)
{
    RUN_TEST(config_file_alone_sets_the_baseline);
    RUN_TEST(config_env_wins_over_the_file);
    RUN_TEST(config_env_works_without_a_file);
    RUN_TEST(config_bad_env_leaves_the_file_value);
}
