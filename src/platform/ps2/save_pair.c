/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/ps2/save_pair.c — two alternating save copies (see the header).
 *
 * File layout: the save image, then a 16-byte trailer with a save counter and
 * a checksum. The image comes first and unchanged, so a save written before
 * the trailer existed still loads (it counts as the oldest copy). */

#include "save_pair.h"

#include <stddef.h>
#include <string.h>

#define TRAILER_MAGIC       0x32565357u   /* "WSV2" */
#define SEQ_LEGACY          0u            /* a file with no trailer */

/* Bound on a single card transfer: one mcRead / mcWrite RPC. */
#define XFER_MAX            16384

/* Room for the directory entry, on top of the file itself (two 1 KB
 * clusters: the entry's own and one spare). */
#define DIR_ENTRY_BYTES     2048

#define FNV1A_BASIS         2166136261u
#define FNV1A_PRIME         16777619u

typedef struct {
    uint32_t magic;
    uint32_t seq;
    uint32_t size;          /* image bytes in front of the trailer */
    uint32_t checksum;      /* FNV-1a of the image, then the fields above */
} Trailer;

/* Scratch for passes that only check a copy. Aligned for the SIF DMA. */
static uint8_t s_xfer[XFER_MAX] __attribute__((aligned(64)));

static uint32_t fnv1a(uint32_t h, const void *data, int n)
{
    const uint8_t *p = (const uint8_t *)data;
    for (int i = 0; i < n; ++i)
        h = (h ^ p[i]) * FNV1A_PRIME;
    return h;
}

static uint32_t trailer_checksum(uint32_t image_hash, const Trailer *t)
{
    return fnv1a(image_hash, t, (int)offsetof(Trailer, checksum));
}

static int read_full(const SavePairIo *io, int fd, void *dst, int n)
{
    int total = 0;
    while (total < n) {
        int chunk = n - total < XFER_MAX ? n - total : XFER_MAX;
        int got = io->read(fd, (uint8_t *)dst + total, chunk);
        if (got <= 0) break;
        total += got;
    }
    return total;
}

static int write_full(const SavePairIo *io, int fd, const void *src, int n)
{
    int total = 0;
    while (total < n) {
        int chunk = n - total < XFER_MAX ? n - total : XFER_MAX;
        int put = io->write(fd, (const uint8_t *)src + total, chunk);
        if (put <= 0) break;
        total += put;
    }
    return total;
}

/* Read copy `c` from start to end and record what it is. The image goes to
 * `buf`, or nowhere when `buf` is NULL. */
static void scan_copy(SavePair *p, const SavePairIo *io, int c,
                      void *buf, int size)
{
    SaveCopy *copy = &p->copy[c];
    *copy = (SaveCopy){0};

    int fd = io->open(c, 0);
    if (fd < 0) return;

    uint32_t hash = FNV1A_BASIS;
    int total = 0;
    while (total < size) {
        int   chunk = size - total < XFER_MAX ? size - total : XFER_MAX;
        void *dst   = buf ? (void *)((uint8_t *)buf + total) : (void *)s_xfer;
        int   got   = read_full(io, fd, dst, chunk);
        hash = fnv1a(hash, dst, got);
        total += got;
        if (got < chunk) break;
    }
    Trailer t;
    int tail = total == size ? read_full(io, fd, &t, (int)sizeof t) : 0;
    io->close(fd);

    copy->bytes = total + tail;
    if (total < size) return;                        /* cut short */
    if (tail == 0) {                                 /* pre-trailer save */
        copy->valid = 1;
        copy->seq   = SEQ_LEGACY;
    } else if (tail == (int)sizeof t && t.magic == TRAILER_MAGIC &&
               t.size == (uint32_t)size &&
               t.checksum == trailer_checksum(hash, &t)) {
        copy->valid = 1;
        copy->seq   = t.seq;
    }
}

/* Whether copy `c` on the card is byte for byte `buf` + `t`. */
static int copy_matches(const SavePairIo *io, int c,
                        const void *buf, int size, const Trailer *t)
{
    int fd = io->open(c, 0);
    if (fd < 0) return 0;
    int total = 0;
    while (total < size) {
        int chunk = size - total < XFER_MAX ? size - total : XFER_MAX;
        if (read_full(io, fd, s_xfer, chunk) != chunk ||
            memcmp(s_xfer, (const uint8_t *)buf + total, (size_t)chunk) != 0)
            break;
        total += chunk;
    }
    Trailer back;
    int same = total == size &&
               read_full(io, fd, &back, (int)sizeof back) == (int)sizeof back &&
               memcmp(&back, t, sizeof back) == 0;
    io->close(fd);
    return same;
}

int save_pair_newest(const SavePair *p)
{
    int best = -1;
    for (int c = 0; c < SAVE_PAIR_COPIES; ++c)
        if (p->copy[c].valid &&
            (best < 0 || p->copy[c].seq > p->copy[best].seq))
            best = c;
    return best;
}

int save_pair_target(const SavePair *p, int size, int free_bytes)
{
    int newest = save_pair_newest(p);
    if (newest < 0) return 0;
    int other = 1 - newest;

    /* NOTE: on a card too full for a second copy the only choices are to
     * refuse every save or to replace the only copy in place, which is what
     * every save did before there were two. The player cannot free card space
     * from inside the game, so replace it. Done only when the card itself
     * reports too little room, never as a retry after a failed write. */
    int in_place = p->copy[other].bytes >= size;     /* reuses its own room */
    int need = size + (int)sizeof(Trailer) + DIR_ENTRY_BYTES;
    if (!in_place && free_bytes != SAVE_PAIR_FREE_UNKNOWN &&
        free_bytes + p->copy[other].bytes < need)
        return newest;
    return other;
}

int save_pair_load(SavePair *p, const SavePairIo *io, void *buf, int size)
{
    int in_buf = -1;                       /* copy whose image `buf` holds */
    for (int c = 0; c < SAVE_PAIR_COPIES; ++c) {
        scan_copy(p, io, c, buf, size);
        if (p->copy[c].bytes > 0) in_buf = c;
    }
    p->known = 1;

    int newest;
    while ((newest = save_pair_newest(p)) >= 0) {
        if (newest == in_buf) return size;
        /* The older copy was read last. A copy that fails this second read is
         * marked invalid, so the loop falls back to the other one. */
        scan_copy(p, io, newest, buf, size);
        in_buf = newest;
        if (p->copy[newest].valid) return size;
    }
    return 0;
}

int save_pair_store(SavePair *p, const SavePairIo *io,
                    const void *buf, int size, int free_bytes)
{
    if (!p->known)
        for (int c = 0; c < SAVE_PAIR_COPIES; ++c)
            scan_copy(p, io, c, NULL, size);

    int newest = save_pair_newest(p);
    int target = save_pair_target(p, size, free_bytes);

    Trailer t = { TRAILER_MAGIC,
                  newest >= 0 ? p->copy[newest].seq + 1 : SEQ_LEGACY + 1,
                  (uint32_t)size, 0 };
    t.checksum = trailer_checksum(fnv1a(FNV1A_BASIS, buf, size), &t);

    /* From here until the read-back agrees, look at the card again before
     * trusting copy[]: a failed write leaves the target in an unknown state. */
    p->known = 0;

    int fd = io->open(target, 1);
    if (fd < 0) return 0;
    int ok = write_full(io, fd, buf, size) == size &&
             write_full(io, fd, &t, (int)sizeof t) == (int)sizeof t;
    if (io->close(fd) < 0) ok = 0;
    if (!ok || !copy_matches(io, target, buf, size, &t)) return 0;

    p->copy[target] = (SaveCopy){ 1, t.seq, size + (int)sizeof t };
    p->known = 1;
    return 1;
}
