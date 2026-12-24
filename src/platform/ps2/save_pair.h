/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/ps2/save_pair.h — a save image kept as two alternating copies.
 *
 * The memory card has no usable rename, so the tmp + rename commit of the
 * desktop backend is not available. Instead every save goes over the OLDER of
 * two files and the newer one is not touched: whatever moment the power or the
 * card goes away, one complete copy is left, and the loader picks the newest
 * copy that is complete.
 *
 * Pure logic: the card is reached only through SavePairIo, so the host unit
 * tests (tests/test_save_pair.c) can cut the power after any byte. */
#ifndef WACKI_PLATFORM_PS2_SAVE_PAIR_H
#define WACKI_PLATFORM_PS2_SAVE_PAIR_H

#include <stdint.h>

#define SAVE_PAIR_COPIES          2

/* `free_bytes` of save_pair_store when the card did not say: assume room. */
#define SAVE_PAIR_FREE_UNKNOWN  (-1)

/* The card, as the pair sees it. `copy` is 0 or 1; handles are >= 0. */
typedef struct {
    int (*open) (int copy, int for_write);     /* handle, < 0 = failed;
                                                * for_write creates + truncates */
    int (*read) (int fd, void *dst, int n);    /* bytes, <= 0 = end or error */
    int (*write)(int fd, const void *src, int n);          /* bytes written */
    int (*close)(int fd);                      /* < 0 = data not all on card */
} SavePairIo;

typedef struct {
    int      valid;     /* complete, checksum matches */
    uint32_t seq;       /* save counter; the higher valid one is the newest */
    int      bytes;     /* file length found (0 = no such file) */
} SaveCopy;

typedef struct {
    int      known;     /* copy[] describes the card that is in the slot;
                         * clear it when the card was changed */
    SaveCopy copy[SAVE_PAIR_COPIES];
} SavePair;

/* Index of the newest valid copy, -1 if there is none. */
int save_pair_newest(const SavePair *p);

/* Which copy the next save of `size` bytes should replace. */
int save_pair_target(const SavePair *p, int size, int free_bytes);

/* Read the newest valid copy into `buf`. Returns `size`, or 0 if no copy is
 * usable (`buf` is then undefined). */
int save_pair_load(SavePair *p, const SavePairIo *io, void *buf, int size);

/* Write `buf` as the new newest copy and read it back. Returns 1 only when
 * the card really holds it; on 0 the previous save is still there. */
int save_pair_store(SavePair *p, const SavePairIo *io,
                    const void *buf, int size, int free_bytes);

#endif /* WACKI_PLATFORM_PS2_SAVE_PAIR_H */
