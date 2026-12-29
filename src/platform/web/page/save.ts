/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * page/save.ts — the save as a file, out of the browser and into it. It is the
 * same Wacki.sav as everywhere else, so a game begun here goes on on another
 * device. For a page that has these elements; without them nothing happens. */

const SAVE_BYTES = 0x1E0C0;              /* WackiSaveFile, see docs/save-file.md */
const SAVE_MAGIC = 'SAVE';

export function setUpSave(key: string) {
  const get = document.getElementById('saveGet') as HTMLButtonElement | null;
  const put = document.getElementById('savePut') as HTMLInputElement | null;
  const said = document.getElementById('saveSaid');
  if (!get || !put || !said) return;

  const kept = () => { try { return localStorage.getItem(key); } catch { return null; } };

  get.addEventListener('click', () => {
    if (!kept()) {
      said.textContent = 'Nie ma tu jeszcze żadnego zapisu.';
      return;
    }
    said.textContent = '';
    const bytes = Uint8Array.from(atob(kept() ?? ''), (letter) => letter.charCodeAt(0));
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob([bytes], { type: 'application/octet-stream' }));
    link.download = key;
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1000);
  });

  put.addEventListener('change', async () => {
    const file = put.files?.[0];
    if (!file) return;
    /* A letter for each byte, as storage_web.c keeps it. */
    const text = file.size === SAVE_BYTES ? new TextDecoder('x-user-defined').decode(await file.arrayBuffer()) : '';
    put.value = '';
    if (!text.startsWith(SAVE_MAGIC)) {
      said.textContent = 'To nie jest zapis z Wacków. Szukaj pliku Wacki.sav.';
      return;
    }
    if (kept() && !confirm('W tej przeglądarce jest już zapis. Zastąpić go tym z pliku?')) return;
    try {
      localStorage.setItem(key, btoa(text.replace(/[\uf780-\uf7ff]/g, (letter) => String.fromCharCode(letter.charCodeAt(0) & 0xff))));
      said.textContent = 'Zapis wgrany. W menu gry kliknij pana z piwem.';
    } catch {
      said.textContent = 'Przeglądarka nie pozwala nic tu zapisać.';
    }
  });
}
