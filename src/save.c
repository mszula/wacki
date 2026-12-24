/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/save.c — Wacki.sav read / write / slot restore.
 *
 * The on-disk file is a verbatim dump of the in-memory `g_save`
 * (0x1E0C0 bytes). LoadSaveStateOrInitialize either re-reads it at
 * boot (and accepts it iff WACKI_SAVE_MAGIC matches) or initialises
 * a fresh slot table with default settings. LoadSaveSlot / QuickLoad
 * pour a slot's contents back into the live globals and call
 * LoadStage to rebuild the world. WriteSaveFile + QuickSaveToSlot
 * are the inverse — both go through a tmp+rename so a crash between
 * open and write doesn't leave a zero-byte Wacki.sav. */

#include "wacki.h"
#include "wacki/log.h"
#include "wacki/platform/storage.h"   /* plat_save_read / plat_save_write */
#include <string.h>

WackiSaveFile g_save;       /* in-memory image, paged to storage by WriteSaveFile */

/* World-state default template — copied into every fresh slot at
 * first launch so loading slot N right after install doesn't see
 * uninitialised script state. */
extern const uint8_t g_default_world_state[0x2664];

extern uint32_t  g_script_vars[];
extern uint16_t  g_active_actor;
extern uint16_t  g_cur_etap;
extern uint16_t  g_cur_komnata;
extern uint32_t  g_entity_state[0x11C];
extern uint32_t  g_scene_snapshot[0x1E];
extern int       LoadStage(uint16_t stage);

static const WackiSettings k_default_settings = {
    .video_mode = 1, .fades_on = 1, .all_sound_on = 1, .speakers_swapped = 0,
    .stereo_on = 1, .full_rate_on = 1, .dialogues_on = 1,
    .format = WACKI_SETTINGS_FORMAT
};

/* Older versions of the port kept switches of their own in four of the bytes:
 * SFX, music, voices and subtitles. Read as what they mean now, "music off"
 * would mute the whole game, so those four go back to the defaults. The
 * others have always meant the same.
 *
 * A file written by the original looks just like an old one of ours, so its
 * four bytes are lost too. */
static void upgrade_settings(WackiSettings *s)
{
    if (s->format != 0) return;
    s->fades_on     = k_default_settings.fades_on;
    s->all_sound_on = k_default_settings.all_sound_on;
    s->stereo_on    = k_default_settings.stereo_on;
    s->full_rate_on = k_default_settings.full_rate_on;
    s->format       = WACKI_SETTINGS_FORMAT;
}

/* ---- LoadSaveStateOrInitialize ----------------------------------- */
void LoadSaveStateOrInitialize(void)
{
    int loaded = 0;

    /* The save image is read through the storage HAL — a file on desktop/
     * handheld, the memory card (libmc) on PS2. */
    int got = plat_save_read(&g_save, (int)sizeof g_save);
    if (got == (int)sizeof g_save && g_save.magic == WACKI_SAVE_MAGIC)
        loaded = 1;
    else if (got > 0)
        LOG_WARN("save", "save is damaged (%d of %d bytes, magic %08x) — "
                         "starting with empty slots",
                 got, (int)sizeof g_save, (unsigned)g_save.magic);

    if (!loaded) {
        memset(&g_save, 0, sizeof g_save);
        g_save.magic = WACKI_SAVE_MAGIC;
        g_save.settings = k_default_settings;
        for (int i = 0; i < WACKI_SAVE_SLOTS; ++i) {
            WackiSlot *s = &g_save.slots[i];
            memcpy(s->world_default_snapshot,
                   g_default_world_state, sizeof s->world_default_snapshot);
            memcpy(s->name, WACKI_DEFAULT_SLOT_NAME,
                   sizeof WACKI_DEFAULT_SLOT_NAME);
        }
    } else {
        upgrade_settings(&g_save.settings);
        /* Slot names came from disk. A corrupt file may leave one with no
         * NUL in name[30], so the picker's strcmp / snprintf("%s", name)
         * would read past the field into script_vars. Force termination. */
        for (int i = 0; i < WACKI_SAVE_SLOTS; ++i)
            g_save.slots[i].name[sizeof g_save.slots[i].name - 1] = '\0';
    }
}

/* ---- LoadSaveSlot ------------------------------------------------ *
 *
 * Pour the slot's contents back into the live globals and call
 * LoadStage(etap) to rebuild the world. */
int LoadSaveSlot(uint16_t idx)
{
    if (idx >= WACKI_SAVE_SLOTS) return 0;
    WackiSlot *s = &g_save.slots[idx];
    if (s->stage_indicator == 0) return 0;

    /* Validate the disk-sourced stage and room BEFORE mutating any live
     * state: a corrupt or hand-edited slot must be refused, not poured into
     * a half-initialised world. LoadKomnata refuses an unknown room as well,
     * but by then the stage would be switched and the old room left on
     * screen under the new room's number. */
    if (!KomnataExists(s->etap_id, s->stage_indicator)) {
        LOG_WARN("save", "slot %u: no room %u in stage %u — load refused",
                 (unsigned)idx, (unsigned)s->stage_indicator,
                 (unsigned)s->etap_id);
        return 0;
    }
    /* T102 call order: LoadStage (which also sets g_cur_etap) runs BEFORE
     * the memcpy, so its stage init can't clobber the restored vars. */
    if (!LoadStage(s->etap_id)) {
        LOG_WARN("save", "slot %u: stage %u did not load — load refused",
                 (unsigned)idx, (unsigned)s->etap_id);
        return 0;
    }
    g_cur_komnata = s->stage_indicator;
    memcpy(g_script_vars,    s->script_vars,    sizeof s->script_vars);
    memcpy(g_entity_state,   s->entity_state,   sizeof s->entity_state);
    memcpy(g_scene_snapshot, s->scene_snapshot, sizeof s->scene_snapshot);
    return 1;
}

/* ---- WriteSaveFile ----------------------------------------------- *
 *
 * Originally embedded in RunGameStageLoop; extracted here. Returns 1 when
 * the save reached the disk, 0 when it exists in memory only. */
int WriteSaveFile(void)
{
    /* Written through the storage HAL — an atomic tmp+rename file commit on
     * desktop/handheld, the memory card (libmc) on PS2. Either way the engine
     * never observes a half-written save. */
    g_save.magic = WACKI_SAVE_MAGIC;
    if (!plat_save_write(&g_save, (int)sizeof g_save)) {
        LOG_ERROR("save", "save not written — it will be lost when the game exits");
        return 0;
    }
    return 1;
}

/* Tell the player that a save they asked for did not reach the disk. */
void ShowSaveFailedMessage(void)
{
    PlatformShowMessageBox("Wacki",
        "Nie uda\xC5\x82o si\xC4\x99 zapisa\xC4\x87 gry na dysku.\n"
        "Sprawd\xC5\xBA wolne miejsce i uprawnienia do zapisu, "
        "a potem spr\xC3\xB3" "buj ponownie.");
}

/* ---- T53 quicksave / quickload (port extension) ------------------ *
 *
 * Capture the current live globals (etap, komnata, script vars,
 * entity state, scene snapshot) into slot N, then write the file.
 * The slot's display name is set by the caller (the Save menu uses
 * the user's inline-edit input or a default; the F5 path stamps
 * "Quick%u"). Slot 0 is conventionally reserved for the F5/F9
 * cycle.
 *
 * Returns 0 when nothing was stored on disk. After a failed write the slot
 * is still filled in memory, so it can be loaded until the game exits and
 * the next successful write stores it too. */
int QuickSaveToSlot(uint16_t idx)
{
    if (idx >= WACKI_SAVE_SLOTS) return 0;
    /* Refuse to save when the game isn't in-progress (cur_etap == 0
     * means we're still in the menu). Otherwise the slot would be
     * written with stage_indicator=0 and LoadSaveSlot would reject
     * it. */
    if (g_cur_etap == 0 || g_cur_komnata == 0) return 0;

    WackiSlot *s = &g_save.slots[idx];
    s->stage_indicator = g_cur_komnata;
    s->etap_id         = g_cur_etap;
    memcpy(s->script_vars,    g_script_vars,    sizeof s->script_vars);
    memcpy(s->entity_state,   g_entity_state,   sizeof s->entity_state);
    memcpy(s->scene_snapshot, g_scene_snapshot, sizeof s->scene_snapshot);
    /* Slot name is owned by the caller — don't clobber it here. */

    if (!WriteSaveFile()) return 0;
    g_stats.total_quicksaves++;             /* T56 */
    LOG_INFO("save", "quicksave → slot %u (etap=%u komnata=%u)", idx, g_cur_etap, g_cur_komnata);
    return 1;
}

int QuickLoadFromSlot(uint16_t idx)
{
    if (idx >= WACKI_SAVE_SLOTS) return 0;
    WackiSlot *s = &g_save.slots[idx];
    if (s->stage_indicator == 0) {
        LOG_INFO("save", "quickload slot %u empty — skip", idx);
        return 0;
    }
    g_stats.total_quickloads++;             /* T56 */
    LOG_INFO("save", "quickload ← slot %u (etap=%u komnata=%u)", idx, s->etap_id, s->stage_indicator);
    return LoadSaveSlot(idx);
}
