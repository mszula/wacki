/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * src/platform/web/sleep.js — replaces Emscripten's emscripten_sleep, which
 * SDL_Delay and every presented frame end in.
 *
 * A hidden tab gets one timer per second. The game would crawl on at that rate
 * and a film would run away from its sound, so in a hidden tab the sleep lasts
 * until the player is back. page/player.ts stops the sound for the same time. */
addToLibrary({
  emscripten_sleep__async: 'auto',
  emscripten_sleep: (ms) => new Promise((resolve) => {
    const wake = () => {
      if (!document.hidden) return resolve();
      document.addEventListener('visibilitychange', wake, { once: true });
    };
    setTimeout(wake, ms);
  }),
});
