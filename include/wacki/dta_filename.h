/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * include/wacki/dta_filename.h — may an archive entry's name become the name
 * of a file on disk? For the tools that unpack an archive (dta-extract and
 * the asset explorer's --dump-all); the engine never writes entries out. */

#ifndef WACKI_DTA_FILENAME_H
#define WACKI_DTA_FILENAME_H

#include <string.h>

/* A damaged or hostile archive can hold any 12 bytes as a name. Refuse the
 * ones that would leave the output folder, on any host: separators, "..",
 * a drive letter or a stream (':'). Control characters go too, since names
 * are printed. The shipped archive has none of these. */
static inline int DtaNameIsPlainFile(const char *name)
{
    if (!name[0] || strcmp(name, ".") == 0 || strstr(name, "..")) return 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        if (*p < ' ' || *p == '/' || *p == '\\' || *p == ':') return 0;
    }
    return 1;
}

#endif /* WACKI_DTA_FILENAME_H */
