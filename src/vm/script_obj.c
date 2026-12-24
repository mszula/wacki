/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/vm/script_obj.c — .scr file loading + tag-based section lookup.
 *
 * Wacki ships its scripts as text-tagged files (.scr extension). A
 * file is a flat blob of mixed UTF-8 prose tags and binary bytecode:
 *
 * [etap]N ← stage N start
 * [komnata]M ← room M start (binary bytecode follows)
 * <bytecode>
 * [komnata]M2
 * ...
 * [etap]N2
 * ...
 * [rozmowa]<name> ← dialog by name (Gadki.scr)
 * [sampl]<asset> ← per-asset sample table (Wacky.scr)
 *
 * The loader (LoadScriptFile) reads the file once. The lookup helpers
 * (FindScriptByStageAndRoom, ScriptObjFindSection) advance the
 * ScriptObj's start/end pointers to a specific section. The script VM
 * then steps through `start..end` interpreting bytecode.
 *
 * NOTE: tags are linear ASCII text — there's no index, every lookup
 * scans the whole file. Wacky.scr is small (~50 KB) so this is fine.
 */

#include "wacki.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct ScriptObj {
    const uint8_t *start;
    const uint8_t *end;
    uint32_t       size;
    uint8_t       *buf;
} ScriptObj;

/* Compare `n` characters, ignoring case (ASCII only). The files and the
 * EXE do not agree on case: the EXE's room `LewyBrz.pic` is
 * `[komnata] lewybrz.pic` in Wacky.scr. */
static int same_text(const uint8_t *text, const char *want, size_t n)
{
    for (size_t i = 0; i < n; ++i) {
        uint8_t a = text[i], b = (uint8_t)want[i];
        if (a >= 'A' && a <= 'Z') a = (uint8_t)(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = (uint8_t)(b + ('a' - 'A'));
        if (a != b) return 0;
    }
    return 1;
}

/* First occurrence of `tag` in [from..to), or NULL. */
static const uint8_t *scan_text_tag(const uint8_t *from, const uint8_t *to,
                                    const char *tag)
{
    size_t tlen = strlen(tag);
    for (const uint8_t *p = from; (size_t)(to - p) >= tlen; ++p) {
        if (same_text(p, tag, tlen)) return p;
    }
    return NULL;
}

int LoadScriptFile(void *self_, const char *name)
{
    ScriptObj *self = (ScriptObj *)self_;

    /* First try the host filesystem (for testing / development overrides). */
    FILE *fp = fopen(name, "rb");
    if (fp) {
        fseek(fp, 0, SEEK_END);
        self->size = (uint32_t)ftell(fp);
        fseek(fp, 0, SEEK_SET);
        self->buf = (uint8_t *)malloc(self->size);
        if (self->buf) fread(self->buf, 1, self->size, fp);
        fclose(fp);
        return self->buf != NULL;
    }

    /* Fall back to the shipped DTA archive. */
    void    *buf = NULL;
    uint32_t sz  = 0;
    if (!LoadFileFromDta(name, &buf, &sz)) return 0;
    self->buf  = (uint8_t *)buf;
    self->size = sz;
    return 1;
}

/* Look in [from..to) for `tag` followed by a parameter that matches
 * `param` (e.g. `[komnata]` `3`). On success sets self->start/end to the
 * section range: from after the param up to the next occurrence of the
 * same tag, or up to `altparam` if it appears first, or up to `to`.
 *
 * The altparam path supports section ranges delimited by a DIFFERENT
 * tag — e.g. a `[rozmowa]` body in Gadki.scr ends at the next
 * `[rozmowa]` OR at the next `[animacja]`, whichever comes first. */
static int find_tag_in_script(ScriptObj *self,
                              const uint8_t *from, const uint8_t *to,
                              const char *tag, const char *param,
                              const char *altparam)
{
    size_t tlen = strlen(tag);
    size_t plen = strlen(param);

    for (const uint8_t *p = scan_text_tag(from, to, tag); p;
         p = scan_text_tag(p, to, tag)) {
        p += tlen;
        while (p < to && isspace(*p)) ++p;
        if ((size_t)(to - p) < plen || !same_text(p, param, plen)) continue;

        self->start = p + plen;
        const uint8_t *next = scan_text_tag(self->start, to, tag);
        const uint8_t *alt  = altparam ? scan_text_tag(self->start, to, altparam)
                                       : NULL;
        if (alt && (!next || alt < next)) next = alt;
        self->end = next ? next : to;
        return 1;
    }
    self->start = self->end = NULL;
    return 0;
}

/* The room is looked up inside its stage's section only: every stage has
 * its own `[komnata] init` block. */
int FindScriptByStageAndRoom(void *self_, const char *etap, const char *komnata)
{
    ScriptObj *self = (ScriptObj *)self_;
    if (!self->buf) return 0;
    return find_tag_in_script(self, self->buf, self->buf + self->size,
                              "[etap]", etap, NULL)
        && find_tag_in_script(self, self->start, self->end,
                              "[komnata]", komnata, NULL);
}

/* Searches the whole file, whatever section was found before. */
int ScriptObjFindSection(void *self_, const char *tag,
                         const char *param, const char *altparam)
{
    ScriptObj *self = (ScriptObj *)self_;
    if (!self->buf) return 0;
    return find_tag_in_script(self, self->buf, self->buf + self->size,
                              tag, param, altparam);
}

/* Accessors used by Wacky.scr [sampl] table parser (audio.c) — exposes
 * the section pointers without leaking the ScriptObj layout. */
const uint8_t *ScriptObjGetSectionStart(void *self_)
{
    return self_ ? ((ScriptObj *)self_)->start : NULL;
}

const uint8_t *ScriptObjGetSectionEnd(void *self_)
{
    return self_ ? ((ScriptObj *)self_)->end : NULL;
}
