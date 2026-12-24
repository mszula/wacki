/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/sdl/save_host.c — file-based save storage (storage HAL).
 *
 * Desktop + handheld implementation of plat_save_read/write: the save is a
 * file (WACKI_SAVE_FILE), written atomically via tmp + rename so a crash
 * mid-write can never leave a zero-byte save (a truncating fopen("wb")
 * would). The PS2 memory-card implementation lives in src/platform/ps2/storage_ps2.c. */

#include "wacki.h"
#include "wacki/log.h"
#include "wacki/platform/storage.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Where a save the loader refused is kept (see keep_damaged_save). */
#define DAMAGED_SAVE_FILE  WACKI_SAVE_FILE ".bad"

/* Windows rename() refuses to overwrite an existing destination, breaking
 * the tmp+rename pattern; MoveFileExA with MOVEFILE_REPLACE_EXISTING is the
 * correct POSIX-rename equivalent. */
#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
static int atomic_replace(const char *from, const char *to)
{
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
}
#else
static int atomic_replace(const char *from, const char *to)
{
    return rename(from, to);
}
#endif

/* Flush a file's data to physical storage before we rename it into place.
 * tmp+rename gives atomicity against a crash; fsync adds durability
 * against POWER LOSS — on ext4/f2fs (handhelds) the rename can otherwise
 * commit while the file's bytes are still only in the page cache, so a
 * hard power cut leaves a zero/garbage save that the loader then resets.
 * Returns 1 on success, 0 when the data did not reach the disk. */
#ifdef _WIN32
#  include <io.h>
static int sync_file(FILE *fp) { return _commit(_fileno(fp)) == 0; }
#else
#  include <unistd.h>
static int sync_file(FILE *fp)
{
    if (fsync(fileno(fp)) == 0) return 1;
    /* "This filesystem cannot sync" says nothing about the data — some
     * SD-card and network mounts answer so to every fsync. */
    return errno == EINVAL || errno == ENOTSUP || errno == ENOSYS;
}
#endif

int plat_save_read(void *buf, int size)
{
    FILE *fp = fopen(WACKI_SAVE_FILE, "rb");
    if (!fp) return 0;
    size_t n = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    return (int)n;
}

/* Write `size` bytes to a new file at `path`. Returns 1 only if every byte
 * is known to be stored: stdio keeps the tail of the image in its buffer,
 * so on a full disk fwrite succeeds and only fflush (or, on network mounts
 * and quotas, fclose) reports the failure. */
static int write_file(const char *path, const void *buf, int size)
{
    FILE *fp = fopen(path, "wb");
    if (!fp) return 0;

    int ok = fwrite(buf, 1, (size_t)size, fp) == (size_t)size
          && fflush(fp) == 0
          && sync_file(fp);
    int write_errno = errno;

    if (fclose(fp) != 0) {
        if (ok) write_errno = errno;
        ok = 0;
    }
    errno = write_errno;
    return ok;
}

/* Would the loader refuse the save that is on disk now? Same rule as
 * LoadSaveStateOrInitialize: a complete image that starts with the magic.
 * A missing or empty file has nothing worth keeping, so it does not count. */
static int existing_save_is_damaged(int size)
{
    FILE *fp = fopen(WACKI_SAVE_FILE, "rb");
    if (!fp) return 0;

    uint32_t magic = 0;
    size_t   got   = fread(&magic, 1, sizeof magic, fp);
    fseek(fp, 0, SEEK_END);
    long     len   = ftell(fp);
    fclose(fp);

    if (len == 0) return 0;
    return got != sizeof magic || magic != WACKI_SAVE_MAGIC || len < size;
}

/* A refused save leaves the player with ten empty slots, and the first
 * write after that — toggling an option is enough — would destroy the
 * original for good. Set it aside so it can still be repaired by hand.
 * There is only ever one such copy. */
static void keep_damaged_save(int size)
{
    if (!existing_save_is_damaged(size)) return;
    if (atomic_replace(WACKI_SAVE_FILE, DAMAGED_SAVE_FILE) == 0)
        LOG_WARN("save", "%s was damaged — kept as %s",
                 WACKI_SAVE_FILE, DAMAGED_SAVE_FILE);
    else
        LOG_ERROR("save", "%s is damaged and could not be kept as %s",
                  WACKI_SAVE_FILE, DAMAGED_SAVE_FILE);
}

int plat_save_write(const void *buf, int size)
{
    const char *tmp_path = WACKI_SAVE_FILE ".tmp";

    if (!write_file(tmp_path, buf, size)) {
        LOG_ERROR("save", "writing %s failed (%s) — keeping the previous save",
                  tmp_path, strerror(errno));
        remove(tmp_path);
        return 0;
    }
    keep_damaged_save(size);
    if (atomic_replace(tmp_path, WACKI_SAVE_FILE) != 0) {
        LOG_ERROR("save", "replacing %s failed — keeping the previous save",
                  WACKI_SAVE_FILE);
        remove(tmp_path);
        return 0;
    }
    return 1;
}
