/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/web/hooks_web.c — the browser's hooks provider + system HAL.
 *
 * The window is the page: it always fills the frame it is in, and full screen
 * belongs to the page's own button (page/player.ts), so there is no display
 * mode to ask about or to remember. */

#include "wacki.h"                   /* g_pause_menu_request */
#include "wacki/platform/system.h"   /* plat_restore_system_volume */
#include "wacki/platform/input.h"    /* plat_handle_platform_key, plat_pad_read_extra */
#include "wacki/platform/video.h"    /* plat_apply_video_prefs */

#include <SDL.h>
#include <emscripten.h>

void plat_apply_video_prefs(void)                { }
void plat_restore_system_volume(void)            { }
void plat_pad_read_extra(float *ax, float *ay)   { (void)ax; (void)ay; }
int  plat_input_has_keyboard(void)               { return 1; }

/* NOTE: in the original ESC drops the game to the title at once, unsaved. In a
 * browser ESC is also the key that leaves full screen, so a player who only
 * wants the window back would lose the game. Here it opens the quit window
 * first. Menus still close on ESC: they read the key itself and discard this
 * request. */
int plat_handle_platform_key(int sym)
{
    if (sym == SDLK_ESCAPE) g_pause_menu_request = 1;
    return 0;
}

/* ---- process ------------------------------------------------------- */

void plat_system_early_init(void)                { }

/* The page cannot tell from main() itself: with Asyncify it returns to the
 * browser at the first wait. */
EM_JS(void, web_exit, (int rc), { Module.wackiExit(rc); })

void plat_system_exit(int rc)                    { web_exit(rc); }

/* One coherent memory, and no trace buffer to read from outside. */
void plat_dcache_flush(void *p, unsigned int n)  { (void)p; (void)n; }
void plat_trace_mark(unsigned int code)          { (void)code; }
