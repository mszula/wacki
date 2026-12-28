/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * page/data.ts — where the game's bytes come from. Two classes answer the calls
 * of storage_web.c (GameData in engine.d.ts):
 *
 *   HostedData  packs with parts of the DANE files, on a server
 *               (tools/pack-web-data.py)
 *   OwnFiles    the DANE files from the player's own disc (disc.ts)
 *
 * Both keep packs in memory, the least used ones go first. */

import { openPicked, type OwnFile } from './disc.ts';
import type { GameData } from './engine.d.ts';

const MEMORY_BYTES = 96 * 1024 * 1024;   /* an asset must fit whole; music may have 10 MB */
const STREAM_AHEAD_BYTES = 256 * 1024;   /* of a film or music, read in order; more holds up the rest */
const PLAYER_AHEAD_BYTES = 10e6;         /* packed: what the next minutes of the game need */
const NEIGHBOURHOOD_PACKS = 12;          /* the player is where the game has read ... */
const NEIGHBOURS = 2;                    /* ... this many packs so close to each other: all a small room
                                          * reads when a saved game starts in it */
const BACKGROUND_DOWNLOADS = 3;          /* one alone waits a round trip after every pack */
const OWN_PACK_BYTES = 1024 * 1024;      /* of a file on the player's disc */
const RETRY_MS = 2000;

/* The game stands and waits (true), or goes on (false). */
export type OnWait = (started: boolean) => void;

interface NamedFile { readonly name: string; readonly size: number }

/* From offset starts[i] on, the bytes of a file lie in the pack number packs[i],
 * at[i] bytes from its beginning. A stream is read from front to back. */
interface FileMap {
  readonly starts: number[];
  readonly packs: number[];
  readonly at: number[];
  readonly stream: boolean;
}

const baseName = (path: string) => path.split(/[/\\]/).pop()!.toUpperCase();

abstract class PackMemory<Source extends NamedFile> implements GameData {
  private readonly byName: Map<string, number>;
  private readonly packs = new Map<number, Uint8Array>();        /* oldest use first */
  private readonly last = new Map<number, number>();             /* file → its part read last */
  private bytes = 0;
  protected readonly coming = new Map<number, Promise<void>>();
  protected readonly met = new Set<number>();                    /* packs the game has read from */

  constructor(readonly files: readonly Source[], private readonly maps: readonly FileMap[],
              private readonly onWait: OnWait) {
    this.byName = new Map(files.map((file, i) => [file.name.toUpperCase(), i]));
  }

  protected abstract fetchPack(pack: number): Promise<Uint8Array>;
  /* The first packs, in memory before the player gets to press the button. */
  abstract warmUp(bytes: number): Promise<void>;
  /* The game starts: time for downloads in the background. */
  abstract followPlayer(): Promise<void>;
  /* The first read from a pack. */
  protected onMeet(_pack: number) {}

  find(path: string) { return this.byName.get(baseName(path)) ?? -1; }
  size(file: number) { return this.files[file].size; }

  private partAt(file: number, off: number) {
    const { starts } = this.maps[file];
    let low = 0, high = starts.length - 1;
    while (low < high) {
      const middle = (low + high + 1) >> 1;
      if (starts[middle] <= off) low = middle; else high = middle - 1;
    }
    return low;
  }

  private range(file: number, off: number, n: number) { return [this.partAt(file, off), this.partAt(file, off + n - 1)]; }
  private end(file: number, part: number) { return this.maps[file].starts[part + 1] ?? this.size(file); }

  read(file: number, off: number, n: number, heap: Uint8Array, dst: number) {
    const [first, last] = this.range(file, off, n), { starts, packs, at, stream } = this.maps[file];
    for (let i = first; i <= last; ++i) if (!this.packs.has(packs[i])) return -1;
    for (let i = first; i <= last; ++i) {
      const pack = packs[i], bytes = this.packs.get(pack)!, shift = at[i] - starts[i];
      this.packs.delete(pack);
      this.packs.set(pack, bytes);
      const from = Math.max(off, starts[i]), to = Math.min(off + n, this.end(file, i));
      heap.set(bytes.subarray(from + shift, to + shift), dst + from - off);
      if (!this.met.has(pack)) {
        this.met.add(pack);
        this.onMeet(pack);
      }
    }
    if (last !== this.last.get(file)) {
      if (stream && last - 1 === this.last.get(file)) this.ahead(file, last);
      this.last.set(file, last);
    }
    return n;
  }

  private ahead(file: number, part: number) {
    const { starts, packs } = this.maps[file], from = this.end(file, part);
    for (let i = part + 1; i < starts.length && starts[i] < from + STREAM_AHEAD_BYTES; ++i) this.load(packs[i]).catch(() => {});
  }

  async wait(file: number, off: number, n: number) {
    const [first, last] = this.range(file, off, n);
    this.onWait(true);
    try {
      await Promise.all(this.maps[file].packs.slice(first, last + 1).map((pack) => this.insist(pack)));
    } finally { this.onWait(false); }
  }

  private async insist(pack: number) {
    for (;;) {
      try { return await this.load(pack); } catch (e) {
        console.warn('data:', e);
        await new Promise((next) => setTimeout(next, RETRY_MS));
      }
    }
  }

  protected load(pack: number): Promise<void> {
    if (this.packs.has(pack)) return Promise.resolve();
    let coming = this.coming.get(pack);
    if (!coming) {
      coming = this.fetchPack(pack)
        .then((bytes) => this.keep(pack, bytes))
        .finally(() => this.coming.delete(pack));
      this.coming.set(pack, coming);
    }
    return coming;
  }

  private keep(pack: number, bytes: Uint8Array) {
    this.packs.set(pack, bytes);
    this.bytes += bytes.length;
    for (const [old, { length }] of this.packs) {
      if (this.bytes <= MEMORY_BYTES) break;
      this.packs.delete(old);
      this.bytes -= length;
    }
  }
}

/* ---- packs on a server -------------------------------------------- *
 * A pack is a gzip under the name of its own checksum, so it never changes: it
 * goes to Cache Storage for good, and a new version of the game downloads only
 * the packs that differ. They are numbered in the order the game needs them. */
interface DataList {                     /* data.json */
  files: (NamedFile & FileMap)[];
  packs: string[];                       /* where each one lies, from data.json on */
  bytes: number[];                       /* how long it is, packed */
  ahead: number;                         /* packs from this one on have no known order */
}

export class HostedData extends PackMemory<NamedFile> {
  private readonly urls: string[];
  private readonly packedBytes: number[];
  private readonly numbered: number;
  private readonly cache: Promise<Cache | null>;
  private stored: Set<number> | null = null;     /* packs in Cache Storage, once followPlayer looked */
  private wanted: number[] = [];                 /* packs for the background, soonest first */
  private readonly behind = new Map<number, Promise<void>>();    /* their downloads */

  static async open(url: string, onWait: OnWait) {
    const response = await fetch(url, { cache: 'no-cache' });
    if (!response.ok) throw new Error(`${url}: ${response.status}`);
    const list: DataList = await response.json();
    return new HostedData(list, new URL('.', response.url), onWait);
  }

  private constructor(list: DataList, base: URL, onWait: OnWait) {
    super(list.files, list.files, onWait);
    this.urls = list.packs.map((path) => new URL(path, base).href);
    this.packedBytes = list.bytes;
    this.numbered = list.ahead;
    /* Not there on plain http or when the player blocks storage. */
    this.cache = Promise.resolve()
      .then(() => caches.open(`dta ${base.pathname}`)).catch(() => null);
  }

  private async packed(pack: number, priority: RequestPriority) {
    const url = this.urls[pack], cache = await this.cache;
    const kept = await cache?.match(url);
    if (kept) return kept;
    const response = await fetch(url, { priority });
    if (!response.ok) throw new Error(`${url}: ${response.status}`);
    await cache?.put(url, response.clone()).then(() => this.stored?.add(pack))
      .catch(() => { this.stored = null; });     /* full disk: the background would download in vain */
    return response;
  }

  protected async fetchPack(pack: number) {
    await this.behind.get(pack);         /* half here already: not a second time */
    const { body } = await this.packed(pack, 'high');
    const bytes = await new Response(body!.pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
    return new Uint8Array(bytes);
  }

  async warmUp(bytes: number) {
    const first: Promise<void>[] = [];
    for (let pack = 0; pack < this.numbered && bytes > 0; bytes -= this.packedBytes[pack++]) first.push(this.load(pack).catch(() => {}));
    await Promise.all(first);
  }

  /* From now on the background keeps the next minutes of the game in Cache
   * Storage, so a room does not wait for the network. Not the whole game: many
   * players see a part of it. */
  async followPlayer() {
    const cache = await this.cache;
    if (!cache || navigator.connection?.saveData) return;
    const numbers = new Map(this.urls.map((url, pack) => [url, pack])), stored = new Set<number>();
    for (const request of await cache.keys()) {
      const pack = numbers.get(request.url);
      if (pack !== undefined) stored.add(pack);
      else await cache.delete(request);  /* of an earlier version */
    }
    this.stored = stored;
    this.fillBackground();
  }

  /* A single pack from far away is a sound that a later room uses too. The
   * player is not there, so nothing around it is needed. */
  private playerIsAt(pack: number) {
    let met = 0;
    for (let i = pack - NEIGHBOURHOOD_PACKS; i <= pack + NEIGHBOURHOOD_PACKS; ++i) if (this.met.has(i)) ++met;
    return met >= NEIGHBOURS;
  }

  protected override onMeet(pack: number) {
    if (!this.playerIsAt(pack)) return;
    const next: number[] = [];
    for (let i = pack + 1, bytes = 0; i < this.numbered && bytes < PLAYER_AHEAD_BYTES; ++i) {
      bytes += this.packedBytes[i];
      next.push(i);
    }
    this.wanted = [...new Set([...next, ...this.wanted])];
    this.fillBackground();
  }

  private fillBackground() {
    const { stored } = this;
    if (!stored) return;
    while (this.behind.size < BACKGROUND_DOWNLOADS) {
      this.wanted = this.wanted.filter((pack) => !stored.has(pack) && !this.behind.has(pack));
      const pack = this.wanted.shift();
      if (pack === undefined) return;
      this.behind.set(pack, this.download(pack).finally(() => {
        this.behind.delete(pack);
        this.fillBackground();
      }));
    }
  }

  /* The game's own reads go first. */
  private async download(pack: number) {
    while (this.coming.size && !this.coming.has(pack)) await Promise.allSettled(this.coming.values());
    if (this.coming.has(pack)) return;
    await this.packed(pack, 'low').then((response) => response.body?.cancel()).catch(() => {});
  }
}

/* ---- the player's own disc ---------------------------------------- *
 * The browser keeps a copy of the picked files (IndexedDB, on the player's own
 * computer), so the next visit starts without asking for them again. */
function shelf<T>(mode: IDBTransactionMode, act: (own: IDBObjectStore) => IDBRequest<T>) {
  return new Promise<T>((done, failed) => {
    const open = indexedDB.open(`dta ${new URL('.', location.href).pathname}`, 1);
    open.onupgradeneeded = () => open.result.createObjectStore('own');
    open.onerror = () => failed(open.error);
    open.onsuccess = () => {
      const db = open.result, work = db.transaction('own', mode), request = act(work.objectStore('own'));
      work.oncomplete = () => { db.close(); done(request.result); };
      work.onabort = () => { db.close(); failed(work.error); };
    };
  });
}

const MAIN_ARCHIVE = 'DANE_02.DTA';      /* src/game.c does not start without it */

export class OwnFiles extends PackMemory<OwnFile> {
  private readonly slices: [file: OwnFile, start: number][];

  /* What the player picked on the last visit. */
  static async kept() {
    return await shelf<File[] | undefined>('readonly', (own) => own.get('files')).catch(() => null) ?? [];
  }

  static async open(picked: readonly File[], onWait: OnWait) {
    const { files, keep } = await openPicked(picked);
    return new OwnFiles(files, keep, onWait);
  }

  private constructor(files: OwnFile[], readonly picked: readonly File[], onWait: OnWait) {
    const slices: [OwnFile, number][] = [];      /* one for each pack */
    super(files, files.map((file) => {
      const map: FileMap = { starts: [], packs: [], at: [], stream: true };
      for (let start = 0; start < file.size; start += OWN_PACK_BYTES) {
        map.starts.push(start);
        map.packs.push(slices.push([file, start]) - 1);
        map.at.push(0);
      }
      return map;
    }), onWait);
    this.slices = slices;
  }

  /* Enough for the game to start. */
  get playable() { return this.find(MAIN_ARCHIVE) >= 0; }
  missing(names: readonly string[]) { return names.filter((name) => this.find(name) < 0); }

  /* No room or no permission: the page asks again next time. */
  async remember() {
    await navigator.storage?.persist?.().catch(() => {});
    await shelf('readwrite', (own) => own.put(this.picked, 'files')).catch((e) => console.warn('data:', e));
  }

  protected async fetchPack(pack: number) {
    const [file, start] = this.slices[pack];
    return file.bytes(start, Math.min(start + OWN_PACK_BYTES, file.size));
  }

  async warmUp() {}
  async followPlayer() {}
}
