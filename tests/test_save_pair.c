/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/test_save_pair.c — the PS2 two-copy save (src/platform/ps2/save_pair.c)
 * on a simulated memory card whose power can be cut after any written byte. */

#include "test.h"
#include "../src/platform/ps2/save_pair.h"

#include <stdint.h>
#include <string.h>

#define IMG            40000      /* spans several 16 KB transfers */
#define TRAILER        16
#define FILE_CAP       (IMG + 64)
#define NO_LIMIT       (-1)

static struct {
    int     exists[SAVE_PAIR_COPIES];
    int     len[SAVE_PAIR_COPIES];
    uint8_t data[SAVE_PAIR_COPIES][FILE_CAP];
    int     write_budget;         /* bytes until the power goes; NO_LIMIT = on */
    int     dead;                 /* power is out: every call fails */
    int     flip_at;              /* silently corrupt this written offset */
    int     close_fails;
    int     opens_for_write[SAVE_PAIR_COPIES];
    int     fd_copy, fd_pos;
} card;

static int c_open(int copy, int for_write)
{
    if (card.dead) return -1;
    if (for_write) {
        ++card.opens_for_write[copy];
        card.exists[copy] = 1;
        card.len[copy] = 0;
    } else if (!card.exists[copy]) {
        return -4;
    }
    card.fd_copy = copy;
    card.fd_pos = 0;
    return copy;
}

static int c_read(int fd, void *dst, int n)
{
    if (card.dead || fd != card.fd_copy) return -1;
    int left = card.len[fd] - card.fd_pos;
    if (n > left) n = left;
    memcpy(dst, card.data[fd] + card.fd_pos, (size_t)n);
    card.fd_pos += n;
    return n;
}

static int c_write(int fd, const void *src, int n)
{
    if (card.dead || fd != card.fd_copy) return -1;
    if (card.write_budget != NO_LIMIT && n >= card.write_budget) {
        n = card.write_budget;
        card.dead = 1;
    }
    memcpy(card.data[fd] + card.fd_pos, src, (size_t)n);
    if (card.flip_at >= card.fd_pos && card.flip_at < card.fd_pos + n)
        card.data[fd][card.flip_at] ^= 0x40;
    card.fd_pos += n;
    card.len[fd] = card.fd_pos;
    if (card.write_budget != NO_LIMIT) card.write_budget -= n;
    return card.dead ? -1 : n;
}

static int c_close(int fd)
{
    (void)fd;
    return card.dead || card.close_fails ? -1 : 0;
}

static const SavePairIo IO = { c_open, c_read, c_write, c_close };

static uint8_t s_img[IMG], s_buf[IMG];

/* A recognisable image: the first byte names it, the rest depends on it. */
static const uint8_t *image(int id)
{
    for (int i = 0; i < IMG; ++i) s_img[i] = (uint8_t)(id * 31 + i * 7);
    s_img[0] = (uint8_t)id;
    return s_img;
}

static void card_reset(void)
{
    memset(&card, 0, sizeof card);
    card.write_budget = NO_LIMIT;
    card.flip_at = -1;
}

/* Power back on, engine rebooted: nothing remembered. Returns the image id
 * the loader finds, or -1. The whole image is checked, not only the id. */
static int reboot_and_load(void)
{
    card.dead = 0;
    card.write_budget = NO_LIMIT;
    SavePair p = {0};
    if (save_pair_load(&p, &IO, s_buf, IMG) != IMG) return -1;
    int id = s_buf[0];
    return memcmp(s_buf, image(id), IMG) == 0 ? id : -2;
}

TEST(save_pair_round_trip_and_alternation)
{
    card_reset();
    SavePair p = {0};
    ASSERT_EQ(save_pair_load(&p, &IO, s_buf, IMG), 0);
    for (int id = 1; id <= 5; ++id) {
        ASSERT_EQ(save_pair_store(&p, &IO, image(id), IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
        ASSERT_EQ(reboot_and_load(), id);
    }
    ASSERT_EQ(card.opens_for_write[0], 3);
    ASSERT_EQ(card.opens_for_write[1], 2);
}

/* The point of the module: cut the power at every stage of a save. The card
 * must then hold either the previous save or the new one, whole. */
TEST(save_pair_power_cut_never_loses_the_save)
{
    for (int prior = 1; prior <= 2; ++prior) {       /* next target = copy 1, 0 */
        for (int cut = 0; cut <= IMG + TRAILER + 1; cut += (cut < IMG - 5 ? 997 : 1)) {
            card_reset();
            SavePair p = {0};
            for (int id = 1; id <= prior; ++id)
                ASSERT_EQ(save_pair_store(&p, &IO, image(id), IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
            card.write_budget = cut;
            int ok = save_pair_store(&p, &IO, image(9), IMG, SAVE_PAIR_FREE_UNKNOWN);
            int found = reboot_and_load();
            ASSERT_TRUE(found == prior || found == 9);
            if (ok) ASSERT_EQ(found, 9);
        }
    }
}

/* A failed save must not make the next one go over the surviving copy. */
TEST(save_pair_retry_after_failure_keeps_the_good_copy)
{
    card_reset();
    SavePair p = {0};
    ASSERT_EQ(save_pair_store(&p, &IO, image(1), IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
    for (int i = 0; i < 3; ++i) {
        card.write_budget = 20000;
        ASSERT_EQ(save_pair_store(&p, &IO, image(2), IMG, SAVE_PAIR_FREE_UNKNOWN), 0);
        card.dead = 0;
    }
    ASSERT_EQ(card.opens_for_write[0], 1);
    ASSERT_EQ(reboot_and_load(), 1);
    ASSERT_EQ(save_pair_store(&p, &IO, image(3), IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
    ASSERT_EQ(reboot_and_load(), 3);
}

TEST(save_pair_reports_silent_corruption_and_failed_close)
{
    card_reset();
    SavePair p = {0};
    ASSERT_EQ(save_pair_store(&p, &IO, image(1), IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
    card.flip_at = 33333;
    ASSERT_EQ(save_pair_store(&p, &IO, image(2), IMG, SAVE_PAIR_FREE_UNKNOWN), 0);
    ASSERT_EQ(reboot_and_load(), 1);
    card.flip_at = -1;
    card.close_fails = 1;
    ASSERT_EQ(save_pair_store(&p, &IO, image(3), IMG, SAVE_PAIR_FREE_UNKNOWN), 0);
    ASSERT_EQ(card.opens_for_write[0], 1);
}

/* Bit rot in the newest copy after a good save: fall back to the older one. */
TEST(save_pair_falls_back_when_the_newest_rots)
{
    card_reset();
    SavePair p = {0};
    save_pair_store(&p, &IO, image(1), IMG, SAVE_PAIR_FREE_UNKNOWN);
    save_pair_store(&p, &IO, image(2), IMG, SAVE_PAIR_FREE_UNKNOWN);
    card.data[1][12345] ^= 1;
    ASSERT_EQ(reboot_and_load(), 1);
}

/* A save made before there were two copies: bare image, no trailer. */
TEST(save_pair_reads_and_supersedes_a_legacy_save)
{
    card_reset();
    card.exists[0] = 1;
    card.len[0] = IMG;
    memcpy(card.data[0], image(7), IMG);
    ASSERT_EQ(reboot_and_load(), 7);

    SavePair p = {0};
    ASSERT_EQ(save_pair_store(&p, &IO, image(8), IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
    ASSERT_EQ(card.opens_for_write[0], 0);           /* legacy file untouched */
    ASSERT_EQ(reboot_and_load(), 8);

    card.len[1] = IMG / 2;                           /* new copy torn */
    ASSERT_EQ(reboot_and_load(), 7);
    card.len[0] = IMG / 2;                           /* and the legacy one */
    ASSERT_EQ(reboot_and_load(), -1);
}

/* No room for a second copy: keep saving over the only one. With room, or
 * once the second copy exists, never touch the newest. */
TEST(save_pair_full_card_policy)
{
    SavePair p = {0};
    p.copy[0] = (SaveCopy){ 1, 4, IMG + TRAILER };
    ASSERT_EQ(save_pair_target(&p, IMG, 1024), 0);
    ASSERT_EQ(save_pair_target(&p, IMG, IMG + 4096), 1);
    ASSERT_EQ(save_pair_target(&p, IMG, SAVE_PAIR_FREE_UNKNOWN), 1);
    p.copy[1] = (SaveCopy){ 1, 3, IMG + TRAILER };
    ASSERT_EQ(save_pair_target(&p, IMG, 0), 1);
    p.copy[1] = (SaveCopy){ 0, 0, IMG / 2 };         /* torn: its room counts */
    ASSERT_EQ(save_pair_target(&p, IMG, IMG / 2 + 4096), 1);
    ASSERT_EQ(save_pair_target(&p, IMG, 0), 0);
}

/* Another card in the slot: the owner clears `known`, and the store looks at
 * the new card before it picks what to replace. */
TEST(save_pair_rescans_a_changed_card)
{
    card_reset();
    SavePair p = {0};
    save_pair_store(&p, &IO, image(1), IMG, SAVE_PAIR_FREE_UNKNOWN);
    save_pair_store(&p, &IO, image(2), IMG, SAVE_PAIR_FREE_UNKNOWN);  /* next: 0 */

    card_reset();                                     /* the other card */
    SavePair q = {0};
    save_pair_store(&q, &IO, image(5), IMG, SAVE_PAIR_FREE_UNKNOWN);  /* in 0 */
    p.known = 0;
    card.write_budget = 100;
    ASSERT_EQ(save_pair_store(&p, &IO, image(3), IMG, SAVE_PAIR_FREE_UNKNOWN), 0);
    ASSERT_EQ(reboot_and_load(), 5);
}

SUITE(save_pair)
{
    RUN_TEST(save_pair_round_trip_and_alternation);
    RUN_TEST(save_pair_power_cut_never_loses_the_save);
    RUN_TEST(save_pair_retry_after_failure_keeps_the_good_copy);
    RUN_TEST(save_pair_reports_silent_corruption_and_failed_close);
    RUN_TEST(save_pair_falls_back_when_the_newest_rots);
    RUN_TEST(save_pair_reads_and_supersedes_a_legacy_save);
    RUN_TEST(save_pair_full_card_policy);
    RUN_TEST(save_pair_rescans_a_changed_card);
}
