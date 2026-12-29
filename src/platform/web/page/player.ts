/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * page/player.ts — the page around the canvas: the start screen, full screen,
 * the "loading" note, sound off in a hidden tab, the screen after leaving.
 *
 * It runs any page that has the elements listed below: index.html here, which is
 * nothing but the game, or the site of the project (website/layouts/platformy/
 * graj.html), where the game is a picture in the page. Such a page has a frame
 * around the canvas. While the game runs, <html> has the class "playing", and
 * "whole" when the frame should take the whole window.
 *
 * tools/pack-web.sh compiles it to player.js. */

import { HostedData, OwnFiles } from './data.ts';
import { openDropped } from './disc.ts';
import type { Engine } from './engine.d.ts';
import { setUpSave } from './save.ts';

/* game.json next to the page says which game this is. */
interface Game {
  title: string;                         /* of the tab and of the start screen */
  saveKey: string;                       /* localStorage entry of the save; two games on one address need two */
  picture?: string;                      /* of the start screen */
  data?: string;                         /* the list written by tools/pack-web-data.py */
  files?: string[];                      /* all there are on the game's disc: without `data`, or when it does
                                          * not answer, the page asks the player for them */
}

/* What the page has under each id. */
interface PageElements {
  canvas: HTMLCanvasElement;
  frame: HTMLElement | null;             /* where the game sits in a page that has more than the game */
  wide: HTMLButtonElement | null;
  fullscreen: HTMLButtonElement;
  note: HTMLElement;                     /* the game waits for data */
  start: HTMLElement;
  picture: HTMLImageElement | null;      /* a page with a title of its own has neither */
  title: HTMLElement | null;
  loading: HTMLElement;
  play: HTMLButtonElement;
  own: HTMLElement;                      /* what to pick; shown until the game can start */
  pick: HTMLElement;                     /* the button around `files` */
  pickText: HTMLElement;
  files: HTMLInputElement;
  said: HTMLElement;                     /* what is missing in the picked files */
  end: HTMLElement;
  endTitle: HTMLElement;
  endText: HTMLElement;
  again: HTMLButtonElement;
}

const WARM_UP_BYTES = 500e3;             /* packed: a second or so of the network */
const WAIT_NOTE_MS = 300;                /* shorter waits pass unseen */

const $ = <Id extends keyof PageElements>(id: Id) => document.getElementById(id) as PageElements[Id];
const show = (id: keyof PageElements, on = true) => {
  const element = $(id);
  if (element) element.hidden = !on;
};

/* ---- the note that the game waits for data ------------------------- */

let waits = 0, noteTimer = 0;
function onWait(started: boolean) {
  waits += started ? 1 : -1;
  clearTimeout(noteTimer);
  if (waits) noteTimer = setTimeout(() => show('note'), WAIT_NOTE_MS);
  else show('note', false);
}

/* ---- the game in a page -------------------------------------------- */

const root = document.documentElement;
const fillsWindow = () => !$('frame') || root.classList.contains('whole');

function resizeFrame() {
  dispatchEvent(new Event('resize'));    /* the only time SDL measures the canvas */
  if (!fillsWindow()) $('frame')?.scrollIntoView({ block: 'nearest', behavior: 'instant' });
}

function fillWindow(on: boolean) {
  if (!$('frame') || on === fillsWindow()) return;
  root.classList.toggle('whole', on);
  $('fullscreen').textContent = on ? 'Zamknij pełny ekran' : 'Pełny ekran';
  resizeFrame();
}

/* Between the frame and the full screen: as wide as the page, under its menu. */
function setUpWide() {
  const button = $('wide');
  if (!button) return;
  show('wide');
  button.addEventListener('click', () => {
    button.textContent = root.classList.toggle('wide') ? 'Zwykły widok' : 'Szeroki widok';
    resizeFrame();
    $('canvas').focus({ preventScroll: true });
  });
}

/* SDL listens to the whole window and keeps what it hears from the browser. In
 * a page the game gets the keys only after a click on it, and never Tab, the
 * shortcuts of the browser or the wheel, which belong to the page. */
function shareWithPage() {
  const canvas = $('canvas');
  const isForGame = (e: KeyboardEvent) =>
    document.activeElement === canvas && e.key !== 'Tab' && !e.ctrlKey && !e.metaKey;
  for (const type of ['keydown', 'keypress'] as const) {
    addEventListener(type, (e) => { if (!fillsWindow() && !isForGame(e)) e.stopImmediatePropagation(); }, true);
  }
  addEventListener('wheel', (e) => { if (!fillsWindow()) e.stopImmediatePropagation(); }, true);
}

/* ---- full screen --------------------------------------------------- *
 * Of the whole page and not of the canvas: SDL then only sees a larger window.
 * F11 is caught before SDL, which would ask for full screen its own way. ESC is
 * a key of the game (back in a menu, the quit question in a room); where the
 * browser agrees, it reaches the game and a longer press leaves full screen. */

async function openFullscreen() {
  fillWindow(true);
  if (!root.requestFullscreen) return;   /* iPhone: a frame can still fill the window */
  await root.requestFullscreen({ navigationUI: 'hide' });
  await navigator.keyboard?.lock?.(['Escape']).catch(() => {});
  await screen.orientation?.lock?.('landscape').catch(() => {});
}

async function closeFullscreen() {
  fillWindow(false);
  if (document.fullscreenElement) await document.exitFullscreen();
}

const toggleFullscreen = () =>
  document.fullscreenElement || ($('frame') && fillsWindow()) ? closeFullscreen() : openFullscreen();

function setUpFullscreen() {
  if (!root.requestFullscreen && !$('frame')) return;
  show('fullscreen');
  document.addEventListener('fullscreenchange', () => { if (!document.fullscreenElement) fillWindow(false); });
  $('fullscreen').addEventListener('click', () => { toggleFullscreen().catch(() => {}); $('canvas').focus({ preventScroll: true }); });
  addEventListener('keydown', (e) => {
    if (e.key !== 'F11') return;
    e.preventDefault();
    e.stopImmediatePropagation();
    if (!e.repeat) toggleFullscreen().catch(() => {});
  }, true);
}

/* The button leaves the picture alone while the mouse does not move. */
function hideButtonWhenIdle() {
  let timer = 0;
  const wake = () => {
    document.body.classList.remove('idle');
    clearTimeout(timer);
    timer = setTimeout(() => document.body.classList.add('idle'), 2500);
  };
  addEventListener('pointermove', wake);
  addEventListener('pointerdown', wake);
  wake();
}

/* SDL takes the position of the mouse from its moves only. The picture can move
 * under a mouse that rests (full screen, a turned phone), and the next click
 * would land in the old place, so every press is a move first. SDL also keeps
 * the press from giving the canvas the focus, and with it the keys. */
function moveBeforePress() {
  const canvas = $('canvas');
  addEventListener('mousedown', (e) => {
    if (e.target !== canvas) return;
    canvas.focus({ preventScroll: true });
    canvas.dispatchEvent(new MouseEvent('mousemove', e));
  }, true);
}

/* ---- the engine ---------------------------------------------------- */

/* Loaded before the start, run by the button: a browser plays no sound before
 * the first click. */
function loadEngine(game: Game) {
  return new Promise<Engine>((ready, failed) => {
    window.Module = {
      canvas: $('canvas'),
      wackiSaveKey: game.saveKey,
      onRuntimeInitialized: () => ready(window.Module as Engine),
      wackiExit: (code) => stop(code ? 'Gra nie ruszyła' : 'Koniec gry', ''),
      onAbort: (why) => { failed(why); stop('Coś się zepsuło', String(why)); },
      print: console.log, printErr: console.log,
    };
    const script = document.createElement('script');
    script.src = 'wacki.js';
    script.onerror = () => failed(new Error('wacki.js'));
    /* A crash later than callMain has nobody to catch it. */
    addEventListener('unhandledrejection', (e) => {
      if (e.reason instanceof WebAssembly.RuntimeError) stop('Coś się zepsuło', String(e.reason));
    });
    document.body.append(script);
  });
}

/* Leaving the page (a slip of the mouse, "back" on a phone) loses what was not
 * saved in the game, so the browser asks first. */
const askBeforeLeaving = (e: BeforeUnloadEvent) => e.preventDefault();

function stop(title: string, text: string) {
  removeEventListener('beforeunload', askBeforeLeaving);
  closeFullscreen().catch(() => {});
  show('fullscreen', false);
  show('wide', false);
  $('endTitle').textContent = title;
  $('endText').textContent = text;
  show('end');
}

/* A tab can be opened at a stage, for tests: ?args=--start-stage,3 */
const gameArguments = () => (new URLSearchParams(location.search).get('args') ?? '').split(',').filter(Boolean);

async function play(engine: Engine, data: HostedData | OwnFiles) {
  engine.wackiData = data;
  show('start', false);
  root.classList.add('playing');
  dispatchEvent(new Event('wackistart'));
  addEventListener('beforeunload', askBeforeLeaving);
  shareWithPage();
  setUpWide();
  setUpFullscreen();
  hideButtonWhenIdle();
  moveBeforePress();
  $('canvas').focus({ preventScroll: true });
  $('frame')?.scrollIntoView({ block: 'nearest' });
  document.addEventListener('visibilitychange', () => {
    const sound = engine.SDL2?.audioContext;
    if (document.hidden) sound?.suspend(); else sound?.resume();
  });
  data.followPlayer();
  engine.callMain(gameArguments());      /* returns at the first wait; the end is wackiExit */
}

/* ---- start screen -------------------------------------------------- */

/* On a phone the frame is too small to play in. The click that starts the game
 * has to ask, because later the browser would refuse. */
function growOnPhone() {
  if ($('frame') && matchMedia('(pointer: coarse)').matches) openFullscreen().catch(() => {});
}

async function offerOwnFiles(engine: Promise<Engine>, names: readonly string[]) {
  let own = await OwnFiles.open(await OwnFiles.kept(), onWait), picked = false;

  const say = (text: string) => { $('said').textContent = text; show('said', !!text); };
  const offer = () => {
    const missing = own.missing(names);
    show('own', !own.playable);
    show('play', own.playable);
    $('pick').classList.toggle('quiet', own.playable);
    $('pickText').textContent = !own.files.length ? 'Wybierz pliki' : missing.length ? 'Dodaj brakujące' : 'Wybierz inne pliki';
    if (!own.files.length) say('');
    else if (!own.playable) say('Brakuje jeszcze pliku DANE_02.DTA, bez niego gra nie ruszy.');
    else if (missing.length) say(`Możesz grać, ale brakuje: ${missing.map((name) => name.replace('.DTA', '')).join(', ')}. To filmy i muzyka, gra je pominie.`);
    else say('');
  };
  const begin = async () => {
    $('play').disabled = true;
    growOnPhone();
    play(await engine, own);
    if (picked) own.remember();
  };
  /* A phone often gives one file at a time, so they add up until the set is full. */
  const add = async (files: readonly File[], byClick: boolean) => {
    const more = await OwnFiles.open(files, onWait);
    if (!more.files.length) {
      say('Nie widzę tu plików gry. Szukaj DANE_*.DTA albo obrazu płyty: .bin lub .iso.');
      return;
    }
    own = own.missing(names).length ? await OwnFiles.open([...own.picked, ...more.picked], onWait) : more;
    picked = true;
    offer();
    /* A drop is no click, and without one the game would have no sound. */
    if (byClick && !own.missing(names).length) await begin();
  };

  $('play').addEventListener('click', begin);
  /* A phone does not know these endings and would let nothing be picked. */
  if (matchMedia('(pointer: coarse)').matches) $('files').removeAttribute('accept');
  $('files').addEventListener('change', async () => {
    const files = [...$('files').files ?? []];
    $('files').value = '';
    if (files.length) await add(files, true);
  });

  const waiting = () => !$('start').hidden;
  addEventListener('dragover', (e) => {
    if (!waiting()) return;
    e.preventDefault();
    $('start').classList.add('dropping');
  });
  addEventListener('dragleave', (e) => { if (!e.relatedTarget) $('start').classList.remove('dropping'); });
  addEventListener('drop', async (e) => {
    if (!waiting() || !e.dataTransfer) return;
    e.preventDefault();
    $('start').classList.remove('dropping');
    await add(await openDropped(e.dataTransfer.items), false);
  });

  show('pick');
  offer();
}

async function start() {
  const game: Game = await (await fetch('game.json', { cache: 'no-cache' })).json();
  const title = $('title'), picture = $('picture');
  if (title) document.title = title.textContent = game.title;
  if (picture && game.picture) {
    picture.src = game.picture;
    picture.alt = game.title;
    show('picture');
    show('title', false);
  }
  setUpSave(game.saveKey);
  $('again').addEventListener('click', () => location.reload());

  const engine = loadEngine(game);
  const data = game.data ? await HostedData.open(game.data, onWait).catch((e) => {
    if (!game.files) throw e;
    console.warn('data:', e);
    return null;
  }) : null;
  if (data) {
    const warm = data.warmUp(WARM_UP_BYTES);
    await engine;
    $('play').addEventListener('click', async () => {
      $('play').disabled = true;
      $('play').textContent = 'Wczytuję…';
      growOnPhone();
      await warm;
      play(await engine, data);
    }, { once: true });
    show('play');
  } else {
    await offerOwnFiles(engine, game.files ?? []);
  }
  show('loading', false);
}

start().catch((e) => {
  console.error(e);
  $('loading').textContent = 'Nie udało się wczytać gry. Odśwież stronę.';
});
