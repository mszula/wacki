/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_save_io.c — Wacki.sav file I/O roundtrip.
 *
 * src/save.c uses fopen("Wacki.sav", "rb"/"wb") with a relative path
 * baked in via WACKI_SAVE_FILE. To test without polluting the project
 * directory we chdir into a temp dir before each test and restore
 * the original cwd after.
 *
 * Coverage:
 *   - LoadSaveStateOrInitialize sets correct defaults when no file exists
 *     (the same ones as the original's)
 *   - "Pusty" name on every slot
 *   - WriteSaveFile + LoadSaveStateOrInitialize roundtrip preserves bytes
 *   - Atomic write: Wacki.sav.tmp doesn't leak on success
 *   - Failed write (disk full, target not replaceable): reported, the old
 *     save stays byte-identical, no Wacki.sav.tmp left behind
 *   - A save the loader refused is kept as Wacki.sav.bad, not overwritten
 *   - Existing valid file is loaded (magic check)
 *   - Saves of older versions, where some settings bytes meant something
 *     else, never mute the game
 *
 * Reference: src/save.c.
 */

#include "test.h"
#include "wacki.h"
#include "wacki/platform/storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>           /* chdir, getcwd */
#include <sys/stat.h>         /* mkdir */
#ifndef _WIN32
#  include <signal.h>
#  include <sys/resource.h>   /* RLIMIT_FSIZE — a disk that fills up */
#endif

/* Externs from save.c — these are not in wacki.h. */
extern WackiSaveFile g_save;
extern void LoadSaveStateOrInitialize(void);
extern int  WriteSaveFile(void);

/* save.c also pulls extern uint32_t g_script_vars[0x200], extern uint16_t
 * g_active_actor / g_cur_etap / g_cur_komnata, extern uint32_t
 * g_entity_state[0x11C], extern uint32_t g_scene_snapshot[0x1E], extern
 * int LoadStage(...) — these are referenced by LoadSaveSlot /
 * QuickSaveToSlot / QuickLoadFromSlot, which we do NOT test here. But the
 * linker still needs the symbols. Stubs live in test_engine_stubs.c. */

/* ---- helpers ------------------------------------------------------------ */

static char s_orig_cwd[1024];
static char s_tmp_dir[1024];

static void set_test_cwd(void)
{
    /* Make a fresh per-test temp dir under /tmp; chdir into it. */
    if (!getcwd(s_orig_cwd, sizeof s_orig_cwd)) s_orig_cwd[0] = 0;
    snprintf(s_tmp_dir, sizeof s_tmp_dir,
             "/tmp/wacki-test-save-%d", (int)getpid());
    test_mkdir(s_tmp_dir);
    chdir(s_tmp_dir);
    remove("Wacki.sav");
    remove("Wacki.sav.tmp");
    remove("Wacki.sav.bad");
}

static void restore_test_cwd(void)
{
    remove("Wacki.sav");
    remove("Wacki.sav.tmp");
    remove("Wacki.sav.bad");
    if (s_orig_cwd[0]) chdir(s_orig_cwd);
    rmdir(s_tmp_dir);
}

/* ---- tests -------------------------------------------------------------- */

TEST(load_with_no_file_zeroes_then_sets_defaults)
{
    set_test_cwd();

    /* Scribble random data into g_save first — defaults must overwrite. */
    memset(&g_save, 0xAB, sizeof g_save);
    LoadSaveStateOrInitialize();

    /* Magic */
    ASSERT_EQ(g_save.magic, WACKI_SAVE_MAGIC);

    ASSERT_EQ(g_save.settings.video_mode,       1);
    ASSERT_EQ(g_save.settings.fades_on,         1);
    ASSERT_EQ(g_save.settings.all_sound_on,     1);
    ASSERT_EQ(g_save.settings.speakers_swapped, 0);
    ASSERT_EQ(g_save.settings.stereo_on,        1);
    ASSERT_EQ(g_save.settings.full_rate_on,     1);
    ASSERT_EQ(g_save.settings.dialogues_on,     1);
    ASSERT_EQ(g_save.settings.format, WACKI_SETTINGS_FORMAT);

    /* Every slot's name is "Pusty" + NUL. */
    for (int i = 0; i < WACKI_SAVE_SLOTS; ++i) {
        ASSERT_STREQ(g_save.slots[i].name, WACKI_DEFAULT_SLOT_NAME);
        /* stage_indicator = 0 → slot is "empty" */
        ASSERT_EQ(g_save.slots[i].stage_indicator, 0);
        ASSERT_EQ(g_save.slots[i].etap_id, 0);
    }

    restore_test_cwd();
}

TEST(write_then_load_roundtrip_preserves_state)
{
    set_test_cwd();

    /* Build a save state by hand and write. */
    memset(&g_save, 0, sizeof g_save);
    g_save.magic = WACKI_SAVE_MAGIC;
    g_save.settings.fades_on     = 1;
    g_save.settings.all_sound_on = 0;
    g_save.settings.format       = WACKI_SETTINGS_FORMAT;
    g_save.slots[3].stage_indicator = 42;
    g_save.slots[3].etap_id         = 2;
    memcpy(g_save.slots[3].name, "MyTestSlot", 10);
    /* Put a marker in script_vars[5] so we can verify it survives. */
    g_save.slots[3].script_vars[5] = 0xDEADBEEFu;

    WriteSaveFile();

    /* Clear in-memory image, then load from disk. */
    memset(&g_save, 0, sizeof g_save);
    LoadSaveStateOrInitialize();

    ASSERT_EQ(g_save.magic, WACKI_SAVE_MAGIC);
    ASSERT_EQ(g_save.settings.fades_on, 1);
    ASSERT_EQ(g_save.settings.all_sound_on, 0);
    ASSERT_EQ(g_save.slots[3].stage_indicator, 42);
    ASSERT_EQ(g_save.slots[3].etap_id, 2);
    ASSERT_STREQ(g_save.slots[3].name, "MyTestSlot");
    ASSERT_EQ(g_save.slots[3].script_vars[5], 0xDEADBEEFu);

    /* Other slots stayed empty. */
    ASSERT_EQ(g_save.slots[0].stage_indicator, 0);
    ASSERT_EQ(g_save.slots[7].stage_indicator, 0);

    restore_test_cwd();
}

TEST(write_does_not_leak_tmp_file)
{
    set_test_cwd();

    memset(&g_save, 0, sizeof g_save);
    g_save.magic = WACKI_SAVE_MAGIC;
    WriteSaveFile();

    /* After a successful WriteSaveFile, Wacki.sav.tmp must NOT exist
     * (T131 atomic rename) — but Wacki.sav must. */
    FILE *fp_real = fopen("Wacki.sav", "rb");
    ASSERT_NOT_NULL(fp_real);
    fclose(fp_real);

    FILE *fp_tmp = fopen("Wacki.sav.tmp", "rb");
    ASSERT_NULL(fp_tmp);
    if (fp_tmp) fclose(fp_tmp);

    restore_test_cwd();
}

TEST(loading_corrupt_magic_falls_back_to_defaults)
{
    set_test_cwd();

    /* Create a Wacki.sav with the right size but WRONG magic. */
    FILE *fp = fopen("Wacki.sav", "wb");
    ASSERT_NOT_NULL(fp);
    uint8_t garbage[WACKI_SAVE_SIZE];
    memset(garbage, 0xCC, sizeof garbage);
    /* Stamp WRONG magic. */
    uint32_t bad_magic = 0xDEADBEEFu;
    memcpy(garbage, &bad_magic, 4);
    fwrite(garbage, 1, sizeof garbage, fp);
    fclose(fp);

    LoadSaveStateOrInitialize();

    /* Should fall back to defaults — magic restored to SAVE. */
    ASSERT_EQ(g_save.magic, WACKI_SAVE_MAGIC);
    ASSERT_STREQ(g_save.slots[0].name, WACKI_DEFAULT_SLOT_NAME);

    restore_test_cwd();
}

TEST(loading_short_file_falls_back)
{
    set_test_cwd();

    /* File exists but is too short — loader must reject. */
    FILE *fp = fopen("Wacki.sav", "wb");
    ASSERT_NOT_NULL(fp);
    uint32_t magic = WACKI_SAVE_MAGIC;
    fwrite(&magic, 1, 4, fp);              /* only 4 bytes */
    fclose(fp);

    /* Pre-scribble to detect reset. */
    memset(&g_save, 0x55, sizeof g_save);
    LoadSaveStateOrInitialize();

    ASSERT_EQ(g_save.magic, WACKI_SAVE_MAGIC);
    /* Defaults must be installed. */
    ASSERT_EQ(g_save.settings.all_sound_on, 1);

    restore_test_cwd();
}

/* ---- saves of older versions ------------------------------------------- *
 *
 * They wrote 0 in the last settings byte and used bytes 5, 6, 8 and 9 of the
 * file for "SFX", "music", "voices" and "subtitles". */

/* Store a save with these settings bytes, as an old version would. */
static void write_old_save(const uint8_t bytes[8])
{
    memset(&g_save, 0, sizeof g_save);
    g_save.magic = WACKI_SAVE_MAGIC;
    memcpy(&g_save.settings, bytes, sizeof g_save.settings);
    g_save.slots[2].stage_indicator = 7;
    g_save.slots[2].script_vars[5]  = 0xDEADBEEFu;
    WriteSaveFile();
    memset(&g_save, 0xFF, sizeof g_save);
}

TEST(old_save_with_everything_off_does_not_mute_the_game)
{
    const uint8_t all_off[8] = { 0 };
    set_test_cwd();
    write_old_save(all_off);
    LoadSaveStateOrInitialize();

    ASSERT_EQ(g_save.settings.all_sound_on, 1);
    ASSERT_EQ(g_save.settings.full_rate_on, 1);
    ASSERT_EQ(g_save.settings.stereo_on,    1);
    ASSERT_EQ(g_save.settings.fades_on,     1);
    /* These two meant the same back then. */
    ASSERT_EQ(g_save.settings.video_mode,   0);
    ASSERT_EQ(g_save.settings.dialogues_on, 0);

    /* The games themselves are left alone. */
    ASSERT_EQ(g_save.slots[2].stage_indicator, 7);
    ASSERT_EQ(g_save.slots[2].script_vars[5], 0xDEADBEEFu);
    restore_test_cwd();
}

TEST(old_save_with_the_usual_settings_reads_as_the_defaults)
{
    const uint8_t usual[8] = { 1, 1, 1, 0, 1, 1, 1, 0 };
    set_test_cwd();
    write_old_save(usual);
    LoadSaveStateOrInitialize();
    WackiSettings loaded = g_save.settings;

    remove("Wacki.sav");
    LoadSaveStateOrInitialize();
    ASSERT_EQ(memcmp(&loaded, &g_save.settings, sizeof loaded), 0);
    restore_test_cwd();
}

TEST(sound_switched_off_after_the_upgrade_stays_off)
{
    const uint8_t usual[8] = { 1, 1, 1, 0, 1, 1, 1, 0 };
    set_test_cwd();
    write_old_save(usual);
    LoadSaveStateOrInitialize();
    g_save.settings.all_sound_on = 0;
    g_save.settings.stereo_on    = 0;
    g_save.settings.full_rate_on = 0;
    g_save.settings.fades_on     = 0;
    WriteSaveFile();

    memset(&g_save, 0xFF, sizeof g_save);
    LoadSaveStateOrInitialize();
    ASSERT_EQ(g_save.settings.all_sound_on, 0);
    ASSERT_EQ(g_save.settings.stereo_on,    0);
    ASSERT_EQ(g_save.settings.full_rate_on, 0);
    ASSERT_EQ(g_save.settings.fades_on,     0);
    restore_test_cwd();
}

TEST(write_produces_exactly_save_size_bytes)
{
    set_test_cwd();

    memset(&g_save, 0, sizeof g_save);
    g_save.magic = WACKI_SAVE_MAGIC;
    WriteSaveFile();

    FILE *fp = fopen("Wacki.sav", "rb");
    ASSERT_NOT_NULL(fp);
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fclose(fp);

    ASSERT_EQ(sz, (long)WACKI_SAVE_SIZE);

    restore_test_cwd();
}

static int file_exists(const char *path)
{
    FILE *fp = fopen(path, "rb");
    if (fp) fclose(fp);
    return fp != NULL;
}

/* Fill g_save with `fill` as a loadable image. */
static void fill_save_image(uint8_t fill)
{
    memset(&g_save, fill, sizeof g_save);
    g_save.magic = WACKI_SAVE_MAGIC;
}

#ifndef _WIN32
/* Try to write a save while no file may grow past `max_bytes`, which fails
 * just like a disk that fills up. Returns plat_save_write's result. */
static int write_save_with_file_limit(rlim_t max_bytes)
{
    struct rlimit old, low;
    getrlimit(RLIMIT_FSIZE, &old);
    low          = old;
    low.rlim_cur = max_bytes;

    void (*old_handler)(int) = signal(SIGXFSZ, SIG_IGN);
    setrlimit(RLIMIT_FSIZE, &low);
    int ok = plat_save_write(&g_save, (int)sizeof g_save);
    setrlimit(RLIMIT_FSIZE, &old);
    signal(SIGXFSZ, old_handler);
    return ok;
}

TEST(full_disk_fails_the_write_and_keeps_the_old_save)
{
    /* Out of space early, and only for the last buffered bytes: in the
     * second case fwrite succeeds and the flush is what fails. */
    static const rlim_t kLimits[] = { 4096, WACKI_SAVE_SIZE - 172 };
    static WackiSaveFile on_disk;

    for (size_t i = 0; i < sizeof kLimits / sizeof kLimits[0]; ++i) {
        set_test_cwd();
        fill_save_image(0x11);
        ASSERT_EQ(plat_save_write(&g_save, (int)sizeof g_save), 1);

        fill_save_image(0x22);
        ASSERT_EQ(write_save_with_file_limit(kLimits[i]), 0);
        ASSERT_FALSE(file_exists("Wacki.sav.tmp"));

        fill_save_image(0x11);
        ASSERT_EQ(plat_save_read(&on_disk, (int)sizeof on_disk),
                  (int)sizeof on_disk);
        ASSERT_MEMEQ(&on_disk, &g_save, sizeof on_disk);
        restore_test_cwd();
    }
}
#endif

TEST(failed_replace_is_reported_and_leaves_no_tmp)
{
    set_test_cwd();
    /* A directory in the save's place can be neither loaded nor replaced,
     * and the non-empty one next to it stops it from being set aside. */
    test_mkdir("Wacki.sav");
    test_mkdir("Wacki.sav.bad");
    test_mkdir("Wacki.sav.bad/x");

    fill_save_image(0x33);
    int ok = plat_save_write(&g_save, (int)sizeof g_save);
    int tmp_left = file_exists("Wacki.sav.tmp");
    rmdir("Wacki.sav");
    rmdir("Wacki.sav.bad/x");
    rmdir("Wacki.sav.bad");

    ASSERT_EQ(ok, 0);
    ASSERT_FALSE(tmp_left);
    restore_test_cwd();
}

/* Write `size` bytes of `fill` behind a magic, i.e. a truncated save. */
static void write_damaged_save(uint8_t fill, size_t size)
{
    static uint8_t raw[WACKI_SAVE_SIZE];
    uint32_t magic = WACKI_SAVE_MAGIC;
    memset(raw, fill, sizeof raw);
    memcpy(raw, &magic, sizeof magic);

    FILE *fp = fopen("Wacki.sav", "wb");
    if (fp) { fwrite(raw, 1, size, fp); fclose(fp); }
}

/* Size of the kept copy (-1 = none); its last byte goes to `last`. */
static long damaged_copy_size(int *last)
{
    FILE *fp = fopen("Wacki.sav.bad", "rb");
    if (!fp) return -1;
    fseek(fp, -1, SEEK_END);
    *last = fgetc(fp);
    long size = ftell(fp);
    fclose(fp);
    return size;
}

TEST(refused_save_is_kept_when_defaults_are_written)
{
    enum { TRUNCATED_SIZE = WACKI_SAVE_SIZE - 172, FILL = 0x44 };
    int last = 0;

    set_test_cwd();
    write_damaged_save(FILL, TRUNCATED_SIZE);
    LoadSaveStateOrInitialize();
    ASSERT_STREQ(g_save.slots[0].name, WACKI_DEFAULT_SLOT_NAME);

    ASSERT_EQ(WriteSaveFile(), 1);
    ASSERT_EQ(damaged_copy_size(&last), TRUNCATED_SIZE);
    ASSERT_EQ(last, FILL);

    /* The save is good again, so later writes leave the copy alone. */
    ASSERT_EQ(WriteSaveFile(), 1);
    ASSERT_EQ(damaged_copy_size(&last), TRUNCATED_SIZE);
    restore_test_cwd();
}

TEST(only_the_latest_refused_save_is_kept)
{
    int last = 0;

    set_test_cwd();
    write_damaged_save(0x55, 1000);
    ASSERT_EQ(WriteSaveFile(), 1);
    write_damaged_save(0x66, 2000);
    ASSERT_EQ(WriteSaveFile(), 1);

    ASSERT_EQ(damaged_copy_size(&last), 2000);
    ASSERT_EQ(last, 0x66);
    restore_test_cwd();
}

TEST(good_or_empty_save_is_not_set_aside)
{
    int last = 0;

    set_test_cwd();
    fill_save_image(0x11);
    ASSERT_EQ(WriteSaveFile(), 1);
    ASSERT_EQ(WriteSaveFile(), 1);
    ASSERT_EQ(damaged_copy_size(&last), -1);

    fclose(fopen("Wacki.sav", "wb"));
    ASSERT_EQ(WriteSaveFile(), 1);
    ASSERT_EQ(damaged_copy_size(&last), -1);
    restore_test_cwd();
}

SUITE(save_io)
{
    RUN_TEST(load_with_no_file_zeroes_then_sets_defaults);
    RUN_TEST(write_then_load_roundtrip_preserves_state);
    RUN_TEST(write_does_not_leak_tmp_file);
    RUN_TEST(loading_corrupt_magic_falls_back_to_defaults);
    RUN_TEST(loading_short_file_falls_back);
    RUN_TEST(old_save_with_everything_off_does_not_mute_the_game);
    RUN_TEST(old_save_with_the_usual_settings_reads_as_the_defaults);
    RUN_TEST(sound_switched_off_after_the_upgrade_stays_off);
    RUN_TEST(write_produces_exactly_save_size_bytes);
#ifndef _WIN32
    RUN_TEST(full_disk_fails_the_write_and_keeps_the_old_save);
#endif
    RUN_TEST(failed_replace_is_reported_and_leaves_no_tmp);
    RUN_TEST(refused_save_is_kept_when_defaults_are_written);
    RUN_TEST(only_the_latest_refused_save_is_kept);
    RUN_TEST(good_or_empty_save_is_not_set_aside);
}
