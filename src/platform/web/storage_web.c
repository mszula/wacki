/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/web/storage_web.c — the storage HAL in a browser.
 *
 * Game data: the DANE_*.DTA files lie in packs (tools/pack-web-data.py)
 * and page/data.ts downloads a pack when a read needs it, so the game starts
 * after a few of them instead of after all the data. A read first asks for what
 * is already in memory; only a miss waits, and the wait goes through Asyncify:
 * the C code sees an ordinary blocking read.
 *
 * Save: one localStorage entry. */

#include "wacki.h"
#include "wacki/log.h"
#include "wacki/platform/storage.h"

#include <emscripten.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* ---- bridge to page/data.ts --------------------------------------- */

#define WEB_NO_FILE   (-1)
#define WEB_NOT_YET   (-1)

/* Number of the file with that name (only the last path component counts, in any
 * case), or WEB_NO_FILE. */
EM_JS(int, web_file_find, (const char *path), {
    return Module.wackiData.find(UTF8ToString(path));
})

EM_JS(int, web_file_size, (int file), {
    return Module.wackiData.size(file);
})

/* Copy `n` bytes at `off`, all of them or none: WEB_NOT_YET when a part is
 * not in memory. */
EM_JS(int, web_file_read, (int file, int off, void *dst, int n), {
    return Module.wackiData.read(file, off, n, HEAPU8, dst >>> 0);
})

/* Wait until those bytes are in memory. A lost connection is retried in there,
 * with a note to the player: to the engine a short read is a damaged archive. */
EM_ASYNC_JS(void, web_file_wait, (int file, int off, int n), {
    await Module.wackiData.wait(file, off, n);
})

/* ---- a read position over such a file ----------------------------- */

typedef struct WebFile {
    int     id;
    int32_t size;
    int32_t pos;
} WebFile;

static int web_open(WebFile *f, const char *path)
{
    f->id = web_file_find(path);
    if (f->id == WEB_NO_FILE) return 0;
    f->size = web_file_size(f->id);
    f->pos  = 0;
    return 1;
}

static uint32_t web_read(WebFile *f, void *dst, uint32_t n)
{
    if (f->pos < 0 || f->pos >= f->size) return 0;
    if (n > (uint32_t)(f->size - f->pos)) n = (uint32_t)(f->size - f->pos);
    if (n == 0) return 0;
    while (web_file_read(f->id, f->pos, dst, (int)n) == WEB_NOT_YET)
        web_file_wait(f->id, f->pos, (int)n);
    f->pos += (int32_t)n;
    return n;
}

static void web_seek(WebFile *f, int32_t off, int whence)
{
    int32_t base = whence == SEEK_END ? f->size : whence == SEEK_CUR ? f->pos : 0;
    f->pos = base + off;
}

/* ---- file I/O ------------------------------------------------------ */

struct CygFile { WebFile f; };        /* completes storage.h's opaque CygFile */

CygFile *fopen_cyg(const char *name, const char *mode)
{
    WebFile f;
    if (!mode || mode[0] != 'r' || !web_open(&f, name)) return NULL;
    CygFile *c = (CygFile *)malloc(sizeof *c);
    if (c) c->f = f;
    return c;
}

void     fclose_cyg(CygFile *c)                          { free(c); }
void     fseek_cyg(CygFile *c, int32_t off, int whence)  { web_seek(&c->f, off, whence); }
int32_t  ftell_cyg(CygFile *c)                           { return c->f.pos; }

uint32_t fread_cyg(void *dst, uint32_t sz, uint32_t n, CygFile *c)
{
    return sz ? web_read(&c->f, dst, sz * n) / sz : 0;
}

/* ---- films --------------------------------------------------------- *
 * One at a time, read from front to back. data.ts sees that and downloads a few
 * seconds ahead. */

static WebFile s_film;
static int     s_film_open = 0;

int      plat_flic_open(const char *path)        { return s_film_open = web_open(&s_film, path); }
uint32_t plat_flic_read(void *dst, uint32_t n)   { return s_film_open ? web_read(&s_film, dst, n) : 0; }
void     plat_flic_seek(int32_t off, int whence) { if (s_film_open) web_seek(&s_film, off, whence); }
int32_t  plat_flic_tell(void)                    { return s_film_open ? s_film.pos : 0; }
void     plat_flic_close(void)                   { s_film_open = 0; }

/* ---- where the data are -------------------------------------------- *
 * Names are looked up without their folder, so the engine's first try (the
 * current folder) already finds them. */

int plat_data_roots(int (*probe)(const char *root))         { return probe("."); }
int plat_prompt_data_folder(int (*probe)(const char *root)) { (void)probe; return 0; }

int plat_resolve_path_ci(const char *in, char *out, size_t outcap)
{
    (void)in; (void)out; (void)outcap;
    return 0;                                    /* web_file_find ignores case */
}

/* ---- save ---------------------------------------------------------- *
 * As base64, because localStorage keeps text: about 160 kB of the 5 MB a page
 * may have. setItem writes all or nothing, so there is no torn save to guard
 * against. It throws when the player blocks storage; the game then goes on, and
 * says that the save failed. */

EM_JS(int, web_save_read, (void *buf, int size), {
    try {
        const text = localStorage.getItem(Module.wackiSaveKey);
        if (!text) return 0;
        const bytes = atob(text);
        const n = Math.min(bytes.length, size);
        for (let i = 0; i < n; ++i) HEAPU8[(buf >>> 0) + i] = bytes.charCodeAt(i);
        return n;
    } catch (e) {
        return 0;
    }
})

EM_JS(int, web_save_write, (const void *buf, int size), {
    try {
        let bytes = "";
        for (let i = 0; i < size; ++i) bytes += String.fromCharCode(HEAPU8[(buf >>> 0) + i]);
        localStorage.setItem(Module.wackiSaveKey, btoa(bytes));
        return 1;
    } catch (e) {
        return 0;
    }
})

int plat_save_read(void *buf, int size) { return web_save_read(buf, size); }

int plat_save_write(const void *buf, int size)
{
    if (web_save_write(buf, size)) return 1;
    LOG_ERROR("save", "the browser does not let this page store anything");
    return 0;
}
