/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/android/touch_overlay.c — Android full-window touch layout.
 *
 * The engine canvas is 640×480 (4:3); a phone held landscape is far wider. We
 * DON'T let SDL letterbox the canvas (video_sdl.c skips SDL_RenderSetLogicalSize
 * on Android) — instead this module owns the whole window: the game texture is
 * drawn into a centred 4:3 rect, and the side panels left over become real,
 * touchable control surfaces:
 *
 *   - left panel:  virtual joystick → drives the cursor (precise, analog)
 *   - right panel: big circle = left click (walk/use), small = right click
 *
 * Where there are no side panels (4:3 screens) the two buttons overlay the right
 * edge of the picture, see touch_layout.h. A spot under them is still reachable:
 * a drag started elsewhere moves the cursor there, then the big button clicks.
 *
 * Why full-window instead of controls-in-the-bars: with SDL's logical-size
 * letterbox, the emulator (BlueStacks) maps touch to the rendered 4:3 canvas and
 * saturates anything in the bars to the canvas edge — the bars are unreachable.
 * Rendering full-window (no sub-canvas) makes the whole window the touch
 * surface, so the panels are addressable. This also unifies the mapping across
 * emulator and real hardware.
 *
 * All geometry here is in WINDOW pixels (no logical-size transform is active on
 * Android). Game-area touch maps window-px → 640×480 via the game rect. */

#include "wacki.h"          /* g_mouse_x/y, g_lmb_clicked, g_rmb_clicked, WACKI_SCREEN_* */
#include "wacki/platform/android_touch.h"
#include "touch_layout.h"

#include <SDL.h>
#include <math.h>

#define STICK_DEADZONE    0.18f
#define STICK_SPEED       6.0f      /* logical px / tick at full deflection */
#define TAP_MS            350u
#define TAP_SLOP_FRAC     0.02f     /* of window width */

#define A_STICK_BASE  46
#define A_STICK_KNOB  100
#define A_LMB         70
#define A_RMB         54
#define A_BTN_SHADE   90
#define BTN_RIM_PX    3

/* ---- layout, recomputed each frame from the renderer output size ---- */
static int s_have_geom = 0;
static int s_win_w = 0, s_win_h = 0;
static SDL_Rect s_game = { 0, 0, 0, 0 };
static TouchCircle s_stick, s_lmb, s_rmb;
static int s_tap_slop = 8;

/* ---- runtime state ---- */
static float s_def_x = 0.0f, s_def_y = 0.0f;   /* stick deflection, -1..1 */
static int   s_stick_on = 0;
static float s_cur_x = 0.0f, s_cur_y = 0.0f;   /* stick-driven cursor accumulator */

enum { ROLE_NONE = 0, ROLE_STICK, ROLE_LMB, ROLE_RMB, ROLE_GAME };
typedef struct {
    SDL_FingerID id; int used; int role;
    uint32_t t0; int sx, sy, moved;            /* ROLE_GAME tap detection (window px) */
} Finger;
#define MAX_FINGERS 8
static Finger s_fingers[MAX_FINGERS];

static int clampi(int v, int lo, int hi){ return v < lo ? lo : (v > hi ? hi : v); }

static Finger *finger_get(SDL_FingerID id, int create)
{
    Finger *free_slot = NULL;
    for (int i = 0; i < MAX_FINGERS; ++i) {
        if (s_fingers[i].used && s_fingers[i].id == id) return &s_fingers[i];
        if (!s_fingers[i].used && !free_slot) free_slot = &s_fingers[i];
    }
    if (create && free_slot) {
        free_slot->used = 1; free_slot->id = id; free_slot->role = ROLE_NONE;
        free_slot->moved = 0;
        return free_slot;
    }
    return NULL;
}

static int in_circle(int x, int y, const TouchCircle *c)
{
    if (c->r <= 0) return 0;
    long dx = x - c->cx, dy = y - c->cy;
    return dx * dx + dy * dy <= (long)c->r * c->r;
}

static int in_rect(int x, int y, const SDL_Rect *r)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

/* ---- layout ---- */
void wacki_overlay_compute_layout(SDL_Renderer *ren)
{
    if (!ren) return;
    SDL_GetRendererOutputSize(ren, &s_win_w, &s_win_h);
    if (s_win_w <= 0 || s_win_h <= 0) return;

    TouchLayout t;
    touch_layout_compute(s_win_w, s_win_h, &t);
    s_game.x = t.game_x; s_game.y = t.game_y;
    s_game.w = t.game_w; s_game.h = t.game_h;
    s_stick = t.stick;
    s_lmb   = t.lmb;
    s_rmb   = t.rmb;

    s_tap_slop = (int)(s_win_w * TAP_SLOP_FRAC);
    s_have_geom = 1;
}

SDL_Rect wacki_overlay_game_rect(void) { return s_game; }

static void stick_set(int px, int py)
{
    if (s_stick.r <= 0) return;
    float dx = (float)(px - s_stick.cx) / s_stick.r;
    float dy = (float)(py - s_stick.cy) / s_stick.r;
    float m  = sqrtf(dx * dx + dy * dy);
    if (m > 1.0f) { dx /= m; dy /= m; }
    s_def_x = dx; s_def_y = dy;
}

/* ---- drawing (window px) ---- */
static void fill_circle(SDL_Renderer *ren, int cx, int cy, int r,
                        Uint8 grey, Uint8 A)
{
    if (r <= 0) return;
    SDL_SetRenderDrawColor(ren, grey, grey, grey, A);
    for (int dy = -r; dy <= r; ++dy) {
        int dx = (int)floor(sqrt((double)r * r - (double)dy * dy));
        SDL_RenderDrawLine(ren, cx - dx, cy + dy, cx + dx, cy + dy);
    }
}

/* A button: white over a slightly bigger dark disc. The dark one cannot be
 * seen on the black side panel; over the picture it keeps the button visible on
 * a bright background. */
static void draw_button(SDL_Renderer *ren, const TouchCircle *c, Uint8 A)
{
    if (c->r <= 0) return;
    fill_circle(ren, c->cx, c->cy, c->r + BTN_RIM_PX, 0, A_BTN_SHADE);
    fill_circle(ren, c->cx, c->cy, c->r, 255, A);
}

void wacki_overlay_draw(SDL_Renderer *ren)
{
    if (!ren || !s_have_geom) return;

    SDL_BlendMode prev_bm;
    SDL_GetRenderDrawBlendMode(ren, &prev_bm);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    Uint8 pr, pg, pb, pa;
    SDL_GetRenderDrawColor(ren, &pr, &pg, &pb, &pa);

    fill_circle(ren, s_stick.cx, s_stick.cy, s_stick.r, 255, A_STICK_BASE);
    fill_circle(ren, s_stick.cx + (int)(s_def_x * s_stick.r),
                     s_stick.cy + (int)(s_def_y * s_stick.r), s_stick.r / 2,
                     255, A_STICK_KNOB);
    draw_button(ren, &s_lmb, A_LMB);
    draw_button(ren, &s_rmb, A_RMB);

    SDL_SetRenderDrawColor(ren, pr, pg, pb, pa);
    SDL_SetRenderDrawBlendMode(ren, prev_bm);
}

/* ---- input (we own all touch; synth is disabled) ---- */
int wacki_overlay_owns_touch(void) { return 1; }

static void game_set_cursor(int px, int py)
{
    if (s_game.w <= 0 || s_game.h <= 0) return;
    int gx = (px - s_game.x) * WACKI_SCREEN_W / s_game.w;
    int gy = (py - s_game.y) * WACKI_SCREEN_H / s_game.h;
    g_mouse_x = (int16_t)clampi(gx, 0, WACKI_SCREEN_W - 1);
    g_mouse_y = (int16_t)clampi(gy, 0, WACKI_SCREEN_H - 1);
}

void wacki_overlay_finger_down(SDL_FingerID id, float nx, float ny)
{
    if (!s_have_geom) return;
    int px = (int)(nx * s_win_w), py = (int)(ny * s_win_h);
    Finger *f = finger_get(id, 1);
    if (!f) return;

    if (in_circle(px, py, &s_stick)) {
        f->role = ROLE_STICK;
        if (!s_stick_on) { s_cur_x = g_mouse_x; s_cur_y = g_mouse_y; }
        s_stick_on = 1;
        stick_set(px, py);
    } else if (in_circle(px, py, &s_lmb)) {
        f->role = ROLE_LMB; g_lmb_clicked = 1;
    } else if (in_circle(px, py, &s_rmb)) {
        f->role = ROLE_RMB; g_rmb_clicked = 1;
    } else if (in_rect(px, py, &s_game)) {
        f->role = ROLE_GAME; f->t0 = SDL_GetTicks();
        f->sx = px; f->sy = py; f->moved = 0;
        game_set_cursor(px, py);
    } else {
        f->role = ROLE_NONE;          /* empty panel space — ignore */
    }
}

void wacki_overlay_finger_motion(SDL_FingerID id, float nx, float ny)
{
    Finger *f = finger_get(id, 0);
    if (!f) return;
    int px = (int)(nx * s_win_w), py = (int)(ny * s_win_h);
    if (f->role == ROLE_STICK) {
        stick_set(px, py);
    } else if (f->role == ROLE_GAME) {
        if (abs(px - f->sx) > s_tap_slop || abs(py - f->sy) > s_tap_slop) f->moved = 1;
        game_set_cursor(px, py);
    }
}

void wacki_overlay_finger_up(SDL_FingerID id, float nx, float ny)
{
    (void)nx; (void)ny;
    Finger *f = finger_get(id, 0);
    if (!f) return;
    if (f->role == ROLE_STICK) { s_stick_on = 0; s_def_x = s_def_y = 0.0f; }
    else if (f->role == ROLE_GAME && !f->moved && (SDL_GetTicks() - f->t0) <= TAP_MS)
        g_lmb_clicked = 1;
    f->used = 0;
}

void wacki_overlay_tick(void)
{
    if (!s_stick_on) return;
    float m = sqrtf(s_def_x * s_def_x + s_def_y * s_def_y);
    if (m < STICK_DEADZONE) return;
    s_cur_x += s_def_x * STICK_SPEED;
    s_cur_y += s_def_y * STICK_SPEED;
    s_cur_x = (float)clampi((int)s_cur_x, 0, WACKI_SCREEN_W - 1);
    s_cur_y = (float)clampi((int)s_cur_y, 0, WACKI_SCREEN_H - 1);
    g_mouse_x = (int16_t)s_cur_x;
    g_mouse_y = (int16_t)s_cur_y;
}
