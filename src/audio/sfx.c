/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/audio/sfx.c — frame-trigger SFX dispatch + Wacky.scr [sampl] parser.
 *
 * Drives the per-frame sound-trigger system. Every per-entity opcode that
 * sets a frame (SET_FRAME, RANDOM_FRAME, ADVANCE_FRAME) ticks the asset's
 * [sampl] tables, parsed from Wacky.scr by ParseSamplTagsForKomnata at
 * LoadKomnata time; a table whose trigger matches starts or stops its sound
 * on the shared mixer (channels MIX_CHAN_SFX_START..MIX_CHANNEL_COUNT).
 *
 * Whether a sound loops is a property of its WAV file, not of the script:
 * a file with a loop in its `smpl` chunk repeats until something stops it
 * (its stop frame, another pick of the same line, the asset or the room
 * going away), any other file plays once.
 *
 * PlaySfx / PlaySfxPanned / PlaySfxAndGetChannel are the fire-and-forget
 * public API used by other audio callers; those always play once.
 */

#include "wacki.h"
#include "wacki/log.h"
#include "mixer_internal.h"

#include <SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint32_t g_tick_counter;

void            PlaySfx(const char *wav_name);   /* fwd */
extern void     PlaySfxPanned(const char *wav_name,
                              uint8_t gain_l, uint8_t gain_r);
int             PlaySfxPannedAndGetChannel(const char *wav_name,
                                           uint8_t gain_l, uint8_t gain_r);

/* ======================================================================== *
 * Frame-trigger sound tables — Wacky.scr `[sampl]` tags.
 *
 * One table per [sampl] line, as in the original: the line's WAVs are a
 * random pool, its tuples are the frames that start and stop them, and the
 * line plays at most one WAV at a time. An asset can have several lines,
 * and those are independent: two lines that share a start frame both play
 * (engine + propeller), and a stop frame silences only its own line.
 *
 * The original hangs the tables off the loaded asset. We don't: they are
 * parsed for the whole [komnata] section at LoadKomnata time into one flat
 * array and found by asset name.
 * ====================================================================== */

#define SFX_TABLE_MAX               96      /* shipped rooms need up to 56 */
#define SFX_WAVS_PER_TABLE          8       /* shipped lines: up to 7 */
#define SFX_TRIGGERS_PER_TABLE      16      /* shipped lines: up to 12 */
#define SFX_FRAME_NONE              (-1)    /* number missing in a tuple */
#define SFX_STRPOOL_BYTES           8192
#define SFX_ASSET_NAME_MAX          32
#define SFX_DEFAULT_GAIN            128     /* identity (centred) */
#define SFX_PAN_MAX                 127     /* one side silent */
#define SFX_PAN_STEP_GAIN           0.99105f /* -0.078 dB on the far side */

/* One `(start,end)` tuple; either number may be SFX_FRAME_NONE. */
struct SfxTrigger {
    int start;
    int end;
};

struct SfxTable {
    /* From the script. Strings live in g_sfx_strpool, never in the asset,
     * which can be freed while its sound still rings. */
    const char       *asset;
    const char       *wavs[SFX_WAVS_PER_TABLE];
    struct SfxTrigger triggers[SFX_TRIGGERS_PER_TABLE];
    int               wav_count;
    int               trigger_count;

    /* Playback. */
    int               cur_wav;      /* index of the last pick, -1 = none */
    int               channel;      /* mixer channel we were given, or -1 */
    uint32_t          serial;       /* s_mix[channel].serial of our sound */
    unsigned          intro_heard;  /* bit per WAV: its loop has jumped back */
    int               off_screen;   /* see PlaceAssetSfx */
    int               pan;          /* -127 = left edge .. 127 = right edge */
};

enum SfxPlayMode {
    SFX_PLAY_ONCE,          /* ignore the file's loop */
    SFX_PLAY_LOOP,          /* loop if the file says so */
    SFX_PLAY_LOOP_ONLY,     /* same, but don't play a file without a loop */
    SFX_PLAY_SKIP_INTRO     /* same, but begin at the loop start */
};

static struct SfxTable g_sfx_table[SFX_TABLE_MAX];
static int             g_sfx_table_count = 0;
static char            g_sfx_strpool[SFX_STRPOOL_BYTES];
static int             g_sfx_strpool_used = 0;
static int             s_speakers_swapped = 0;

/* Intern a string into the per-komnata pool (equal strings share storage). */
static const char *strpool_intern(const char *s, size_t n)
{
    int i = 0;
    while (i < g_sfx_strpool_used) {
        const char *cur = g_sfx_strpool + i;
        size_t cur_n = strlen(cur);
        if (cur_n == n && memcmp(cur, s, n) == 0) return cur;
        i += (int)cur_n + 1;
    }
    if (g_sfx_strpool_used + (int)n + 1 > (int)sizeof g_sfx_strpool)
        return NULL;
    char *dst = g_sfx_strpool + g_sfx_strpool_used;
    memcpy(dst, s, n);
    dst[n] = 0;
    g_sfx_strpool_used += (int)n + 1;
    return dst;
}

void ResetFrameSfxState(void);   /* fwd */

void ResetDynamicSfxTable(void)
{
    ResetFrameSfxState();        /* the tables own the playing sounds */
    g_sfx_table_count  = 0;
    g_sfx_strpool_used = 0;
}

static int sfx_asset_has_table(const char *asset)
{
    for (int i = 0; i < g_sfx_table_count; ++i)
        if (strcmp(g_sfx_table[i].asset, asset) == 0) return 1;
    return 0;
}

/* Lenient `[keyword]` matcher — tolerates the `[ keyword]` and
 * `[keyword ]` typos found 13× in shipped Wacky.scr (e.g.
 * `[ sampl] CamKlik2.wav (31,)` in the foto3.pic camera animation).
 * On success advances *pp past the closing `]` and returns 1;
 * otherwise leaves *pp unchanged and returns 0. */
static int match_bracket_tag(const uint8_t **pp, const uint8_t *end,
                             const char *keyword)
{
    const uint8_t *p = *pp;
    if (p >= end || *p != '[') return 0;
    ++p;
    while (p < end && (*p == ' ' || *p == '\t')) ++p;
    size_t klen = strlen(keyword);
    if (p + klen > end) return 0;
    if (memcmp(p, keyword, klen) != 0) return 0;
    p += klen;
    while (p < end && (*p == ' ' || *p == '\t')) ++p;
    if (p >= end || *p != ']') return 0;
    ++p;
    *pp = p;
    return 1;
}

/* ParseSamplTagsForKomnata — Wacky.scr [sampl] tag parser.
 *
 * Walks a buffer between `start` and `end` (current Wacky.scr
 * [komnata] section per FindScriptByStageAndRoom). Tracks the
 * current [animacja] asset name and turns each [sampl] line
 * `WAV1 WAV2 .. (F1,M1) (F2,M2) ...` into one table.
 *
 * Token rules:
 *   "[animacja] NAME.wyc"        — set current asset (lowercased)
 *   "[sampl] WAV1 WAV2 ... (F,)" — at frame F play one of the WAVs
 *   "(F,M)"                      — same, and stop it at frame M (M does
 *                                  not make the sound loop, its file does)
 *   "(,M)"                       — only stop at frame M
 *   end of section / file        — stop
 *
 * An asset uses only its first [animacja] block in the section. One room
 * (wejkop2.pic) lists ebpije1d.wyc twice; counting both would play every
 * sound of it double.
 */
void ParseSamplTagsForKomnata(const uint8_t *start, const uint8_t *end)
{
    if (!start || !end || start >= end) return;
    const uint8_t *p = start;
    char cur_asset[SFX_ASSET_NAME_MAX] = {0};
    int  cur_asset_set = 0;
    int  added         = 0;

    while (p < end) {
        /* Skip whitespace + newlines. */
        while (p < end && (*p == ' ' || *p == '\t' ||
                           *p == '\r' || *p == '\n')) ++p;
        if (p >= end) break;
        /* Stop at next major section. */
        if (p + 9 <= end && memcmp(p, "[komnata]", 9) == 0) break;

        /* [animacja] NAME.wyc — record current asset. */
        if (match_bracket_tag(&p, end, "animacja")) {
            while (p < end && (*p == ' ' || *p == '\t')) ++p;
            const uint8_t *name_start = p;
            while (p < end && *p != ' ' && *p != '\t' &&
                   *p != '\r' && *p != '\n') ++p;
            size_t n = (size_t)(p - name_start);
            if (n >= sizeof cur_asset) n = sizeof cur_asset - 1;
            memcpy(cur_asset, name_start, n);
            cur_asset[n] = 0;
            /* Lowercase — Wacky.scr uses mixed case but AnimAsset.name
             * from LoadAssetFromDtaBase is normalised lowercase. */
            for (size_t i = 0; i < n; ++i) {
                if (cur_asset[i] >= 'A' && cur_asset[i] <= 'Z')
                    cur_asset[i] = (char)(cur_asset[i] + 32);
            }
            cur_asset_set = !sfx_asset_has_table(cur_asset);
            continue;
        }

        /* [sampl] WAV1 WAV2 ... (F,M) (F,) — must follow an [animacja]. */
        if (cur_asset_set && match_bracket_tag(&p, end, "sampl")) {
            /* Collect WAV tokens until '(' (= first frame trigger). */
            struct SfxTable t = { .cur_wav = -1, .channel = -1 };
            char            wav_buf[SFX_WAVS_PER_TABLE][32];
            int             wav_count = 0;
            while (p < end && *p != '(' && *p != '\r' && *p != '\n') {
                while (p < end && (*p == ' ' || *p == '\t')) ++p;
                if (p >= end || *p == '(' ||
                    *p == '\r' || *p == '\n') break;
                const uint8_t *tok_start = p;
                while (p < end && *p != ' ' && *p != '\t' &&
                       *p != '(' && *p != '\r' && *p != '\n') ++p;
                size_t tn = (size_t)(p - tok_start);
                if (tn == 0) break;
                if (wav_count < SFX_WAVS_PER_TABLE) {
                    if (tn >= sizeof wav_buf[0]) tn = sizeof wav_buf[0] - 1;
                    memcpy(wav_buf[wav_count], tok_start, tn);
                    wav_buf[wav_count][tn] = 0;
                    for (size_t i = 0; i < tn; ++i) {
                        if (wav_buf[wav_count][i] >= 'A' &&
                            wav_buf[wav_count][i] <= 'Z')
                        {
                            wav_buf[wav_count][i] =
                                (char)(wav_buf[wav_count][i] + 32);
                        }
                    }
                    ++wav_count;
                }
            }
            /* Parse each `(N,M)` tuple — digits → N (start), comma +
             * digits → M (end); a missing number → SFX_FRAME_NONE.
             * The original requires the comma to add the entry at all
             * but shipped Wacky.scr never uses `(N)`, so we mirror the
             * original-equivalent path. */
            while (p < end && *p == '(') {
                ++p;
                while (p < end && (*p == ' ' || *p == '\t')) ++p;
                int n_start = SFX_FRAME_NONE;
                {
                    const uint8_t *digit0 = p;
                    int n = 0;
                    while (p < end && *p >= '0' && *p <= '9') {
                        n = n * 10 + (*p - '0'); ++p;
                    }
                    if (p > digit0) n_start = n;
                }
                int n_end = SFX_FRAME_NONE;
                while (p < end && (*p == ' ' || *p == '\t')) ++p;
                if (p < end && *p == ',') {
                    ++p;
                    while (p < end && (*p == ' ' || *p == '\t')) ++p;
                    const uint8_t *digit0 = p;
                    int n = 0;
                    while (p < end && *p >= '0' && *p <= '9') {
                        n = n * 10 + (*p - '0'); ++p;
                    }
                    if (p > digit0) n_end = n;
                }
                while (p < end && *p != ')' && *p != '\n') ++p;
                if (p < end && *p == ')') ++p;
                /* `()` with no useful contents is skipped. */
                if ((n_start != SFX_FRAME_NONE || n_end != SFX_FRAME_NONE) &&
                    t.trigger_count < SFX_TRIGGERS_PER_TABLE)
                {
                    t.triggers[t.trigger_count++] =
                        (struct SfxTrigger){ n_start, n_end };
                }
                while (p < end && (*p == ' ' || *p == '\t')) ++p;
            }

            t.asset = strpool_intern(cur_asset, strlen(cur_asset));
            for (int i = 0; i < wav_count; ++i) {
                const char *w = strpool_intern(wav_buf[i], strlen(wav_buf[i]));
                if (w) t.wavs[t.wav_count++] = w;
            }
            if (t.asset && t.trigger_count > 0) {
                if (g_sfx_table_count < SFX_TABLE_MAX) {
                    g_sfx_table[g_sfx_table_count++] = t;
                    ++added;
                } else {
                    LOG_WARN("sampl", "table full — dropped a line of %s", t.asset);
                }
            }
            continue;
        }

        /* Unrecognised — skip to next newline. */
        while (p < end && *p != '\n') ++p;
    }
    LOG_INFO("sampl", "parser: %d tables from this [komnata]", added);
}

/* FindKomnataBgMusic — extract a komnata's room-level [sampl] background
 * tracks: the [sampl] WAVs that appear before the section's first
 * [animacja]/[rozmowa] block (1:1 with FUN_00409970's `local_20` boundary).
 * Those name the looping room ambience; the [animacja]-scoped [sampl] that
 * follow them are per-frame prop SFX (ParseSamplTagsForKomnata's job).
 *
 * Reads the first whitespace-delimited token after each room-level [sampl]
 * (the WAV name), lowercased, into out[]. Returns the track count — 0 means
 * the room lists no [sampl] music and plays silent, as in the original. */
int FindKomnataBgMusic(const uint8_t *start, const uint8_t *end,
                       char out[][KOMNATA_BG_MUSIC_NAME_MAX], int max)
{
    if (!start || !end || start >= end || max <= 0) return 0;
    const uint8_t *p = start;
    int count = 0;

    while (p < end && count < max) {
        while (p < end && (*p == ' ' || *p == '\t' ||
                           *p == '\r' || *p == '\n')) ++p;
        if (p >= end) break;

        /* Boundary: room-level [sampl] only precede the first [animacja]/
         * [rozmowa]; the next [komnata] ends the section. Peek with copies
         * so a non-match leaves p at the line start. */
        const uint8_t *pa = p, *pr = p, *pk = p;
        if (match_bracket_tag(&pa, end, "animacja") ||
            match_bracket_tag(&pr, end, "rozmowa")  ||
            match_bracket_tag(&pk, end, "komnata"))
            break;

        if (match_bracket_tag(&p, end, "sampl")) {
            while (p < end && (*p == ' ' || *p == '\t')) ++p;
            const uint8_t *tok = p;
            while (p < end && *p != ' ' && *p != '\t' &&
                   *p != '\r' && *p != '\n' && *p != '(') ++p;
            size_t n = (size_t)(p - tok);
            /* Original keeps only names starting with a printable > '/'
             * (digit/letter) — skips blank/garbage [sampl] lines. */
            if (n > 0 && *tok > '/') {
                if (n >= KOMNATA_BG_MUSIC_NAME_MAX)
                    n = KOMNATA_BG_MUSIC_NAME_MAX - 1;
                for (size_t i = 0; i < n; ++i) {
                    char c = (char)tok[i];
                    out[count][i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
                }
                out[count][n] = 0;
                ++count;
            }
        }
        /* Advance to the next line. */
        while (p < end && *p != '\n') ++p;
    }
    return count;
}

/* ======================================================================== *
 * Playback of the tables.
 * ====================================================================== */

/* The mixer channel `t`'s sound is playing on, or NULL. The channel may
 * have drained and been handed to another sound since (even one with the
 * same WAV name, started by another asset), hence the serial. The caller
 * holds MIX_DEV_LOCK. */
static struct MixChannel *sfx_own_channel(const struct SfxTable *t)
{
    if (t->channel < MIX_CHAN_SFX_START || t->channel >= MIX_CHANNEL_COUNT)
        return NULL;
    struct MixChannel *ch = &s_mix[t->channel];
    return ch->active && ch->serial == t->serial ? ch : NULL;
}

/* The line's start frame came again and picked the WAV it is already
 * playing. A loop is left alone, a one-shot starts over (footsteps closer
 * together than the sample is long). Returns 0 if the sound has ended. */
static int sfx_retrigger(struct SfxTable *t)
{
    MIX_DEV_LOCK();
    struct MixChannel *ch = sfx_own_channel(t);
    if (ch && !ch->loop) {
        ch->pos        = 0;
        ch->start_tick = g_tick_counter;
    }
    MIX_DEV_UNLOCK();
    return ch != NULL;
}

/* Silence `t`'s sound but remember which WAV it was. Leaves the mixer
 * channel alone when it no longer belongs to `t`. */
static void sfx_silence(struct SfxTable *t, const char *reason)
{
    MIX_DEV_LOCK();
    struct MixChannel *ch = sfx_own_channel(t);
    if (ch && ch->wrapped) t->intro_heard |= 1u << t->cur_wav;
    MIX_DEV_UNLOCK();
    if (ch) {
        LOG_TRACE("sfx", "stop '%s' (asset=%s ch=%d) — %s",
                  t->wavs[t->cur_wav], t->asset, t->channel, reason);
        mixer_stop_channel(t->channel);
    }
    t->channel = -1;
    t->serial  = 0;
}

/* Silence `t`'s sound and forget it. */
static void sfx_stop(struct SfxTable *t, const char *reason)
{
    sfx_silence(t, reason);
    t->cur_wav = -1;
}

/* The asset is gone: stop its sound, and let a reload start afresh. */
static void sfx_release(struct SfxTable *t, const char *reason)
{
    sfx_stop(t, reason);
    t->intro_heard = 0;
    t->off_screen  = 0;
    t->pan         = 0;
}

/* Stop every [sampl] sound. Called on scene transition and on leaving the
 * game for the menu: the original frees every asset of the komnata, which
 * stops its sounds. A loop whose stop frame never came (the player left the
 * room mid-animation) would otherwise bleed into the next room. */
void ResetFrameSfxState(void)
{
    for (int i = 0; i < g_sfx_table_count; ++i)
        sfx_release(&g_sfx_table[i], "komnata reset");
}

/* Stop the sounds of one asset. Called when the original would free it:
 * its slot is overwritten or its entity destroyed. Nothing ticks the
 * asset's frames after that, so a stop frame would never come. */
void StopAllSfxForAsset(const char *asset_name)
{
    if (!asset_name) return;
    for (int i = 0; i < g_sfx_table_count; ++i) {
        if (strcmp(g_sfx_table[i].asset, asset_name) == 0)
            sfx_release(&g_sfx_table[i], "asset gone");
    }
}

static int play_on_sfx_channel(const char *wav_name, uint8_t gain_l,
                               uint8_t gain_r, enum SfxPlayMode mode);

/* Loudness of each side for a sound at `pan`. Only the far side gets
 * quieter, by up to 10 dB, and it goes silent at the very edge.
 *
 * NOTE: with the default setting the sound comes from the side opposite to
 * where its source is on the screen, and "swapped speakers" puts it right.
 * That is what the original does. */
static void sfx_pan_gains(int pan, uint8_t *gain_l, uint8_t *gain_r)
{
    if (!s_speakers_swapped) pan = -pan;

    int   distance = pan < 0 ? -pan : pan;
    float far_gain = distance == SFX_PAN_MAX ? 0.0f : (float)SFX_DEFAULT_GAIN;
    for (int i = 0; i < distance; ++i) far_gain *= SFX_PAN_STEP_GAIN;

    *gain_l = pan > 0 ? (uint8_t)(far_gain + 0.5f) : SFX_DEFAULT_GAIN;
    *gain_r = pan < 0 ? (uint8_t)(far_gain + 0.5f) : SFX_DEFAULT_GAIN;
}

/* Move `t`'s sound, if it is playing, to the current pan of the line. */
static void sfx_update_gains(const struct SfxTable *t)
{
    uint8_t gain_l, gain_r;
    sfx_pan_gains(t->pan, &gain_l, &gain_r);

    MIX_DEV_LOCK();
    struct MixChannel *ch = sfx_own_channel(t);
    if (ch) {
        ch->gain_l = gain_l;
        ch->gain_r = gain_r;
    }
    MIX_DEV_UNLOCK();
}

void sfx_set_speakers_swapped(int swapped)
{
    if (s_speakers_swapped == swapped) return;
    s_speakers_swapped = swapped;
    for (int i = 0; i < g_sfx_table_count; ++i)
        sfx_update_gains(&g_sfx_table[i]);
}

/* Play the line's current WAV from its beginning. */
static void sfx_play(struct SfxTable *t, enum SfxPlayMode mode)
{
    uint8_t gain_l, gain_r;
    sfx_pan_gains(t->pan, &gain_l, &gain_r);

    /* Once a loop has jumped back, the original also starts the sound from
     * the loop start the next time, for as long as the asset stays loaded:
     * the film projector spins up only once. */
    if ((t->intro_heard >> t->cur_wav) & 1u) mode = SFX_PLAY_SKIP_INTRO;
    t->channel = play_on_sfx_channel(t->wavs[t->cur_wav], gain_l, gain_r, mode);
    t->serial  = t->channel >= 0 ? s_mix[t->channel].serial : 0;
}

/* Start frame: play a random WAV of the line in place of whatever the line
 * played before. */
static void sfx_start(struct SfxTable *t)
{
    if (t->wav_count == 0) return;
    int pick = (int)WackiRand((uint16_t)t->wav_count);
    if (pick == t->cur_wav && sfx_retrigger(t)) return;

    sfx_stop(t, "replaced");
    t->cur_wav = pick;
    if (!t->off_screen) sfx_play(t, SFX_PLAY_LOOP);
}

/* Pan of a sound whose source stands at column `x` of the screen. */
static int sfx_pan_for_x(int x)
{
    if (x < 0)               x = 0;
    if (x >= WACKI_SCREEN_W) x = WACKI_SCREEN_W - 1;
    int pan = x * 256 / WACKI_SCREEN_W - 128;
    return pan < -SFX_PAN_MAX ? -SFX_PAN_MAX : pan;
}

/* An entity showing `asset_name` was drawn at column `x`, on or off the
 * screen. Its sounds move between the speakers with it. The original keeps
 * an asset silent while it is off the screen: whatever it plays is cut when
 * it leaves, start frames out there make no sound, and a loop resumes when
 * it comes back. That is what ends the engine of a plane that has flown
 * away; its line has no stop frame.
 *
 * NOTE: in the original each WAV file of a random pool remembers its own
 * place, so a new pick starts in the middle until its source moves. Here
 * the place belongs to the line. */
void PlaceAssetSfx(const char *asset_name, int on_screen, int x)
{
    if (!asset_name) return;
    int pan = sfx_pan_for_x(x);
    for (int i = 0; i < g_sfx_table_count; ++i) {
        struct SfxTable *t = &g_sfx_table[i];
        int moved = on_screen && t->pan != pan;
        if (!moved && t->off_screen == !on_screen) continue;
        if (strcmp(t->asset, asset_name) != 0) continue;
        if (moved) {
            t->pan = pan;
            sfx_update_gains(t);
        }
        if (t->off_screen == !on_screen) continue;
        t->off_screen = !on_screen;
        if (t->cur_wav < 0) continue;
        if (t->off_screen) {
            sfx_silence(t, "off screen");
        } else {
            sfx_play(t, SFX_PLAY_LOOP_ONLY);
            /* A one-shot is over. Forgetting it saves loading the file
             * again every time the entity crosses the edge. */
            if (t->channel < 0) t->cur_wav = -1;
        }
    }
}

/* One frame change of `asset_name`: tick each of its tables. The first
 * tuple that names the frame decides, and only an exact match counts — a
 * `frame >= end` test would silence Ebek's headphone music (start 95, stops
 * 1/25/48/49/61) the moment it starts. */
void TriggerFrameSfx(const char *asset_name, int frame)
{
    if (!asset_name || frame < 0) return;

    for (int i = 0; i < g_sfx_table_count; ++i) {
        struct SfxTable *t = &g_sfx_table[i];
        if (strcmp(t->asset, asset_name) != 0) continue;
        for (int k = 0; k < t->trigger_count; ++k) {
            if (t->triggers[k].start == frame) {
                sfx_start(t);
                break;
            }
            if (t->triggers[k].end == frame) {
                sfx_stop(t, "stop frame");
                break;
            }
        }
    }
}

/* ======================================================================== *
 * Fire-and-forget public API — backed by the shared mixer channel pool
 * [MIX_CHAN_SFX_START .. MIX_CHANNEL_COUNT). Picks a free channel or
 * steals the oldest one-shot if all busy. Auto-frees the converted buffer
 * when the callback drains the channel (TickSfx).
 * ====================================================================== */

void PlaySfx(const char *wav_name)
{
    PlaySfxPanned(wav_name, SFX_DEFAULT_GAIN, SFX_DEFAULT_GAIN);
}

/* PlaySfxPanned — same as PlaySfx with explicit L/R gain. */
void PlaySfxPanned(const char *wav_name, uint8_t gain_l, uint8_t gain_r)
{
    (void)PlaySfxPannedAndGetChannel(wav_name, gain_l, gain_r);
}

/* Same, returning the mixer channel the WAV landed on, or -1 if it is not
 * playing. */
int PlaySfxPannedAndGetChannel(const char *wav_name,
                               uint8_t gain_l, uint8_t gain_r)
{
    return play_on_sfx_channel(wav_name, gain_l, gain_r, SFX_PLAY_ONCE);
}

/* Put a WAV on a channel of the SFX pool. Returns the channel, or -1 if the
 * file can't be loaded or no channel is available. */
static int play_on_sfx_channel(const char *wav_name, uint8_t gain_l,
                               uint8_t gain_r, enum SfxPlayMode mode)
{
    if (!wav_name) return -1;
    if (!mixer_ensure_open()) return -1;

    /* Find a free channel — or steal the oldest one-shot if all busy. A
     * loop is never stolen: its start frame may not come again, so it would
     * stay silent, while a lost one-shot is over in a moment anyway. */
    int      slot        = -1;
    uint32_t oldest      = 0xFFFFFFFFu;
    int      oldest_slot = -1;
    for (int i = MIX_CHAN_SFX_START; i < MIX_CHANNEL_COUNT; ++i) {
        if (!s_mix[i].active) { slot = i; break; }
        if (!s_mix[i].loop && s_mix[i].start_tick < oldest) {
            oldest      = s_mix[i].start_tick;
            oldest_slot = i;
        }
    }
    if (slot < 0) slot = oldest_slot;
    if (slot < 0) {
        LOG_TRACE("sfx", "no channel for '%s' — all hold loops", wav_name);
        return -1;
    }

    Uint8         *buf  = NULL;
    Uint32         len  = 0;
    struct MixLoop loop = { 0, 0 };
    if (!mixer_load_wav_loop(wav_name, &buf, &len, &loop)) {
        LOG_TRACE("sfx", "cannot load '%s'", wav_name);
        return -1;
    }
    if (mode == SFX_PLAY_LOOP_ONLY && loop.end == 0) {
        SDL_free(buf);
        return -1;
    }
    mixer_assign_region(slot, buf, len, mode == SFX_PLAY_ONCE ? NULL : &loop,
                        mode == SFX_PLAY_SKIP_INTRO ? loop.start : 0, wav_name);
    /* mixer_assign sets gain to 128/128 (identity); override here for
     * positional pan. Lock once for an atomic L+R update. */
    MIX_DEV_LOCK();
    s_mix[slot].gain_l = gain_l;
    s_mix[slot].gain_r = gain_r;
    MIX_DEV_UNLOCK();
    LOG_TRACE("sfx", "play '%s' on mixer ch %d (%u bytes, gain L=%u R=%u, %s)", wav_name, slot, len, gain_l, gain_r,
              s_mix[slot].loop ? "loop" : "once");
    return slot;
}

int PlaySfxAndGetChannel(const char *wav_name)
{
    return PlaySfxPannedAndGetChannel(wav_name,
                                      SFX_DEFAULT_GAIN, SFX_DEFAULT_GAIN);
}

/* ---- test-only accessors -----------------------------------------------
 *
 * Tests under tests/test_sampl_parser.c use these to verify
 * ParseSamplTagsForKomnata's output without depending on the (static)
 * table layout. They present the tables as a flat list: one entry per WAV
 * for a start tuple, one entry with frame_start -1 and no WAV for a
 * stop-only tuple. */

#define SFX_TEST_FRAME_END_NONE 0xFFFF

struct SfxTestEntry {
    const char *asset;
    int         frame_start;
    int         frame_end;
    const char *wav;
};

/* Entry `idx` of the flat list into *out; returns the list length. */
static int sfx_test_entry(int idx, struct SfxTestEntry *out)
{
    int n = 0;
    for (int i = 0; i < g_sfx_table_count; ++i) {
        const struct SfxTable *t = &g_sfx_table[i];
        for (int k = 0; k < t->trigger_count; ++k) {
            struct SfxTrigger tr = t->triggers[k];
            int stop_only = tr.start == SFX_FRAME_NONE;
            int rows      = stop_only ? 1 : t->wav_count;
            for (int w = 0; w < rows; ++w, ++n) {
                if (n != idx) continue;
                out->asset       = t->asset;
                out->frame_start = tr.start;
                out->frame_end   = tr.end == SFX_FRAME_NONE
                                   ? SFX_TEST_FRAME_END_NONE : tr.end;
                out->wav         = stop_only ? NULL : t->wavs[w];
            }
        }
    }
    return n;
}

int sfx_test_dynamic_count(void)
{
    struct SfxTestEntry e;
    return sfx_test_entry(-1, &e);
}

const char *sfx_test_dynamic_asset(int idx)
{
    struct SfxTestEntry e = {0};
    sfx_test_entry(idx, &e);
    return e.asset;
}

int sfx_test_dynamic_frame_start(int idx)
{
    struct SfxTestEntry e = {0};
    sfx_test_entry(idx, &e);
    return e.frame_start;
}

int sfx_test_dynamic_frame_end(int idx)
{
    struct SfxTestEntry e = {0};
    sfx_test_entry(idx, &e);
    return e.frame_end;
}

const char *sfx_test_dynamic_wav(int idx)
{
    struct SfxTestEntry e = {0};
    sfx_test_entry(idx, &e);
    return e.wav;
}
