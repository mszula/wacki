/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * page/engine.d.ts — where the page and the C code meet: Emscripten's Module.
 * The compiler sees one side only, so a change here needs the same change in
 * storage_web.c or hooks_web.c. */

/* The DANE files, as storage_web.c asks for them. A file is a number from find(). */
export interface GameData {
  find(path: string): number;            /* -1: no such file */
  size(file: number): number;
  /* All n bytes at off into heap at dst, or -1 when some are not in memory yet:
   * then the C code sleeps in wait() and reads once more. */
  read(file: number, off: number, n: number, heap: Uint8Array, dst: number): number;
  wait(file: number, off: number, n: number): Promise<void>;
}

/* What the page puts into Module before wacki.js loads. */
export interface EngineSettings {
  canvas: HTMLCanvasElement;
  wackiSaveKey: string;                  /* localStorage entry of the save */
  wackiData?: GameData;                  /* set before callMain */
  wackiExit(code: number): void;         /* plat_system_exit */
  onRuntimeInitialized(): void;
  onAbort(why: unknown): void;
  print(line: string): void;
  printErr(line: string): void;
}

/* What wacki.js adds to it. */
export interface Engine extends EngineSettings {
  callMain(args: string[]): void;        /* returns at the first wait of the game */
  SDL2?: { audioContext?: AudioContext };
}

declare global {
  interface Window { Module: EngineSettings }

  /* Not in every browser, so not in TypeScript's own list. */
  interface Navigator {
    readonly keyboard?: { lock?(keys: string[]): Promise<void> };
    readonly connection?: { readonly saveData?: boolean };
  }
}
