/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * tests/sdl_stub/SDL.h — minimal SDL.h replacement for the test build.
 *
 * Production source files that `#include <SDL.h>` and get linked into
 * the test binary (script.c, stubs.c) need the SDL types + a handful
 * of function declarations to compile. The test binary's actual SDL
 * usage is zero — every function is stubbed as a no-op in
 * tests/test_engine_stubs.c. Types are kept opaque-ish (forward decls
 * only) so we never depend on SDL internals.
 *
 * This header is picked up via `-I tests/sdl_stub` which comes BEFORE
 * any real SDL include path in TEST_CFLAGS. Production builds use the
 * system SDL2 headers from `sdl2-config --cflags`.
 */
#ifndef WACKI_TEST_SDL_STUB_H
#define WACKI_TEST_SDL_STUB_H

#include <stddef.h>
#include <stdint.h>

/* ---- functions actually called by script.c / stubs.c ---------------- */

void     SDL_Delay(uint32_t ms);
uint32_t SDL_GetTicks(void);
const char *SDL_GetError(void);

/* ---- types referenced by stubs.c debug-screenshot path -------------- *
 * The screenshot path (DebugScreenshot in stubs.c, called from no test)
 * uses these types but tests never reach the code. Keep them as
 * forward decls / minimal struct shells so the compiler is happy. */

typedef struct SDL_Surface       SDL_Surface;
typedef struct SDL_PixelFormat   SDL_PixelFormat;
typedef struct SDL_Palette       SDL_Palette;

/* SDL_Color is a value type used in arrays — needs concrete layout. */
typedef struct SDL_Color {
    uint8_t r, g, b, a;
} SDL_Color;

/* SDL pixel format constants — only INDEX8 is referenced. */
#define SDL_PIXELFORMAT_INDEX8 ((uint32_t)0x13000001u)

/* Internal layout used by the screenshot path: `s->format->palette`.
 * Provide minimal nested struct stubs so stubs.c compiles. The
 * concrete layout is irrelevant — tests never read these fields. */
struct SDL_PixelFormat {
    SDL_Palette *palette;
};
struct SDL_Surface {
    SDL_PixelFormat *format;
};

/* Debug-screenshot function stubs (called by stubs.c
 * DebugScreenshot path — tests never reach it). */
SDL_Surface *SDL_CreateRGBSurfaceWithFormatFrom(
    void *pixels, int width, int height,
    int depth, int pitch, uint32_t format);
int  SDL_SetPaletteColors(SDL_Palette *palette, const SDL_Color *colors,
                           int firstcolor, int ncolors);
int  SDL_SaveBMP(SDL_Surface *surface, const char *file);
void SDL_FreeSurface(SDL_Surface *surface);

/* ---- audio types + functions used by the real mixer (src/audio.c,
 * src/audio/sfx.c, src/audio/music_stream.c), which IS linked into the
 * test binary. tests/fake_audio.c implements them without a sound card:
 * memory from malloc, a small RIFF reader, and a nearest-sample converter
 * to the mixer's output format. */
typedef uint8_t  Uint8;
typedef uint16_t Uint16;
typedef uint32_t Uint32;

typedef Uint16 SDL_AudioFormat;
#define AUDIO_U8      ((SDL_AudioFormat)0x0008)
#define AUDIO_S16SYS  ((SDL_AudioFormat)0x8010)
#define SDL_AUDIO_BITSIZE(x)  ((x) & 0xFF)

typedef struct SDL_AudioSpec {
    int             freq;
    SDL_AudioFormat format;
    Uint8           channels;
} SDL_AudioSpec;

typedef struct SDL_AudioCVT {
    SDL_AudioFormat src_format, dst_format;
    int             src_channels, dst_channels;
    int             src_rate, dst_rate;
    Uint8          *buf;
    int             len;
    int             len_cvt;
    int             len_mult;
} SDL_AudioCVT;

typedef struct SDL_RWops SDL_RWops;

void *SDL_malloc(size_t n);
void  SDL_free(void *p);
void *SDL_memcpy(void *dst, const void *src, size_t n);
void *SDL_memset(void *dst, int c, size_t n);

SDL_RWops     *SDL_RWFromConstMem(const void *mem, int size);
SDL_AudioSpec *SDL_LoadWAV_RW(SDL_RWops *src, int freesrc, SDL_AudioSpec *spec,
                              Uint8 **audio_buf, Uint32 *audio_len);
void           SDL_FreeWAV(Uint8 *audio_buf);
int            SDL_BuildAudioCVT(SDL_AudioCVT *cvt,
                                 SDL_AudioFormat src_format, Uint8 src_channels,
                                 int src_rate,
                                 SDL_AudioFormat dst_format, Uint8 dst_channels,
                                 int dst_rate);
int            SDL_ConvertAudio(SDL_AudioCVT *cvt);

#endif
