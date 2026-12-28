# mk/web.mk — the browser (WebAssembly through Emscripten). SDL2 comes from
# Emscripten's own port, so no sdl2-config is needed. Build and pack with
# tools/pack-web.sh; `make TARGET=web` alone gives dist/wacki.js + wacki.wasm.
BIN_NAME := wacki.js

CC      := emcc
SDL_CFG := -sUSE_SDL=2
SDL_LIB := -sUSE_SDL=2

WEB_JS := src/platform/web/sleep.js

# ASYNCIFY: the engine is written as loops that wait (SDL_Delay, a file read),
# and a page must never wait. Asyncify unwinds the C stack at such a place,
# returns to the browser and winds it back later, in every browser there is.
# JSPI does the same for free, but not everywhere yet.
# No threads on purpose: they need COOP/COEP headers, which most static hosts
# cannot send.
#
# ASYNCIFY_STACK_SIZE holds the unwound frames. A load deep in the script VM is
# many frames down, and running out aborts the game.
LDFLAGS_SIZE := -sASYNCIFY -sASYNCIFY_STACK_SIZE=262144 \
                -sSTACK_SIZE=1048576 -sINITIAL_MEMORY=67108864 -sALLOW_MEMORY_GROWTH \
                -sENVIRONMENT=web -sINVOKE_RUN=0 -sEXPORTED_RUNTIME_METHODS=callMain \
                --js-library $(WEB_JS)

# Platform HAL: the shared SDL family for the picture, the sound and the pads;
# files, films and the save are the browser's own (storage_web.c), so is the end
# of the program (hooks_web.c).
ENGINE_SRCS += src/platform/web/hooks_web.c src/platform/web/storage_web.c \
               src/platform/sdl/audio_sdl.c src/platform/sdl/video_sdl.c \
               src/platform/sdl/gamepad_sdl.c
