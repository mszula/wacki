/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/sdl/host_path.h — open a file whose path came from SDL.
 *
 * SDL hands out UTF-8 paths on every platform. Windows' narrow fopen reads
 * them in the machine's ANSI code page, so a game installed under
 * "C:\Gry\Książę" was not found. Every other host takes UTF-8 as it is. */
#ifndef WACKI_HOST_PATH_H
#define WACKI_HOST_PATH_H

#include <stdio.h>

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wchar.h>

#define HOST_PATH_MAX_WCHARS  1024
#define HOST_MODE_MAX_WCHARS  8

/* UTF-8 → UTF-16. Returns 0 if `s` is not valid UTF-8 or does not fit. */
static inline int host_utf8_to_wide(const char *s, wchar_t *out, int outcap)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                               s, -1, out, outcap) > 0;
}

static inline FILE *host_fopen(const char *path, const char *mode)
{
    wchar_t wpath[HOST_PATH_MAX_WCHARS];
    wchar_t wmode[HOST_MODE_MAX_WCHARS];
    if (host_utf8_to_wide(path, wpath, HOST_PATH_MAX_WCHARS) &&
        host_utf8_to_wide(mode, wmode, HOST_MODE_MAX_WCHARS))
        return _wfopen(wpath, wmode);
    /* Not UTF-8: a path from getenv (WACKI_PATH) is in the ANSI code page. */
    return fopen(path, mode);
}

#else  /* !_WIN32 */

static inline FILE *host_fopen(const char *path, const char *mode)
{
    return fopen(path, mode);
}

#endif

#endif /* WACKI_HOST_PATH_H */
