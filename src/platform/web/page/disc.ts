/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Mateusz Szuła
 *
 * page/disc.ts — the DANE files in what the player picked: the files themselves,
 * or an image of the whole disc (.iso, .bin). The image is read where it lies,
 * so nobody has to mount or unpack it. */

/* One DANE file, wherever its bytes are. */
export interface OwnFile {
  readonly name: string;
  readonly size: number;
  bytes(from: number, to: number): Promise<Uint8Array>;
}

const DANE = /^dane_\d\d\.dta$/i;

/* ---- ISO 9660 ------------------------------------------------------ *
 * A disc is a row of sectors with 2048 bytes of data in each. An .iso holds
 * just the data. A .bin holds sectors as they are on the disc, with a header in
 * front of the data and checksums (and sometimes subchannels) behind it. */

const SECTOR_DATA = 2048;
const SECTORS = [                        /* how the images in use keep a sector */
  { bytes: 2048, skip: 0 },
  { bytes: 2352, skip: 16 }, { bytes: 2352, skip: 24 },
  { bytes: 2448, skip: 16 }, { bytes: 2448, skip: 24 },
];
const VOLUME_SECTOR = 16;
const VOLUME_MARK = '\u0001CD001';
const ROOT_RECORD = 156;                 /* in the volume sector */
const FOLDER_DEPTH = 4;
const FOLDER_FLAG = 2;

const readBytes = async (file: Blob, from: number, to: number) => new Uint8Array(await file.slice(from, to).arrayBuffer());

class DiscImage {
  end = 0;                               /* of the last DANE file: the music tracks behind it are of no use */

  private constructor(private readonly image: File, private readonly sector: { bytes: number; skip: number }) {}

  static async open(image: File) {
    for (const sector of SECTORS) {
      const disc = new DiscImage(image, sector);
      const mark = await disc.read(VOLUME_SECTOR, 0, VOLUME_MARK.length);
      if (String.fromCharCode(...mark) === VOLUME_MARK) return disc;
    }
    return null;
  }

  /* Bytes from..to of what begins at `start`. */
  async read(start: number, from: number, to: number) {
    const { bytes, skip } = this.sector, first = Math.floor(from / SECTOR_DATA), last = Math.ceil(to / SECTOR_DATA);
    const raw = await readBytes(this.image, (start + first) * bytes, (start + last) * bytes);
    if (bytes === SECTOR_DATA) return raw.subarray(from - first * SECTOR_DATA, to - first * SECTOR_DATA);
    const data = new Uint8Array(to - from);
    for (let i = first; i < last; ++i) {
      const begin = Math.max(from, i * SECTOR_DATA), end = Math.min(to, (i + 1) * SECTOR_DATA);
      const at = (i - first) * bytes + skip - i * SECTOR_DATA;
      data.set(raw.subarray(begin + at, end + at), begin - from);
    }
    return data;
  }

  async daneFiles() {
    const found = new Map<string, OwnFile>();
    const volume = await this.read(VOLUME_SECTOR, 0, SECTOR_DATA);
    let folders = [this.record(volume, ROOT_RECORD)];
    for (let depth = 0; folders.length && depth < FOLDER_DEPTH; ++depth) {
      const inside = (await Promise.all(folders.map((folder) => this.list(folder)))).flat();
      for (const { name, start, size, folder } of inside) {
        if (folder || !DANE.test(name) || found.has(name)) continue;
        found.set(name, { name, size, bytes: (from, to) => this.read(start, from, to) });
        this.end = Math.max(this.end, (start + Math.ceil(size / SECTOR_DATA)) * this.sector.bytes);
      }
      folders = inside.filter((entry) => entry.folder);
    }
    return [...found.values()];
  }

  private record(bytes: Uint8Array, at: number) {
    const view = new DataView(bytes.buffer, bytes.byteOffset + at);
    const name = String.fromCharCode(...bytes.subarray(at + 33, at + 33 + bytes[at + 32]));
    return { name: name.replace(/;\d+$/, '').toUpperCase(), start: view.getUint32(2, true), size: view.getUint32(10, true),
             folder: (bytes[at + 25] & FOLDER_FLAG) !== 0 };
  }

  private async list(folder: { start: number; size: number }) {
    const bytes = await this.read(folder.start, 0, folder.size), entries = [];
    for (let at = 0; at < bytes.length;) {
      if (!bytes[at]) {                  /* no record goes over the edge of a sector */
        at = (Math.floor(at / SECTOR_DATA) + 1) * SECTOR_DATA;
        continue;
      }
      const entry = this.record(bytes, at);
      if (entry.name > '\u0001') entries.push(entry);       /* \0 and \1: this folder and the one above */
      at += bytes[at];
    }
    return entries;
  }
}

/* ---- what the player picked ---------------------------------------- */

/* An archive, a film or music: every file of the game starts with one of these.
 * The engine trusts them, and hangs on anything else under that name. */
const FILE_MARKS = ['BASE', 'RIFF'];

const isWhole = async (file: OwnFile) =>
  file.size > 4 && FILE_MARKS.includes(String.fromCharCode(...await file.bytes(0, 4)));

/* The DANE files in it, and the files to keep for the next visit. Of two with
 * the same name the later one counts. */
export async function openPicked(picked: readonly File[]) {
  const files = new Map<string, OwnFile>(), keep = new Map<string, File>();
  for (const file of picked) {
    const name = file.name.toUpperCase();
    if (DANE.test(name)) {
      const own: OwnFile = { name, size: file.size, bytes: (from, to) => readBytes(file, from, to) };
      if (!await isWhole(own)) continue;
      files.set(name, own);
      keep.set(name, file);
      continue;
    }
    const disc = await DiscImage.open(file), inside: OwnFile[] = [];
    for (const dane of await disc?.daneFiles() ?? []) if (await isWhole(dane)) inside.push(dane);
    if (!disc || !inside.length) continue;
    for (const dane of inside) files.set(dane.name, dane);
    keep.set(name, new File([file.slice(0, disc.end)], file.name));
  }
  return { files: [...files.values()], keep: [...keep.values()] };
}

/* Not `instanceof`: Chrome has no such global classes, it calls them otherwise. */
const isFile = (entry: FileSystemEntry): entry is FileSystemFileEntry => entry.isFile;
const isFolder = (entry: FileSystemEntry): entry is FileSystemDirectoryEntry => entry.isDirectory;

/* What was dropped on the page, folders opened: a player may drop the whole disc.
 * The deepest files come first, so that one closer to the top counts when both
 * have the same name. */
export async function openDropped(items: DataTransferItemList) {
  const files: { file: File; depth: number }[] = [];
  const open = async (entry: FileSystemEntry, depth: number): Promise<void> => {
    if (isFile(entry)) {
      files.push({ file: await new Promise<File>((done, failed) => entry.file(done, failed)), depth });
    } else if (isFolder(entry)) {
      const reader = entry.createReader();
      for (;;) {                         /* it gives a hundred entries at a time */
        const some = await new Promise<FileSystemEntry[]>((done, failed) => reader.readEntries(done, failed));
        if (!some.length) break;
        await Promise.all(some.map((inner) => open(inner, depth + 1)));
      }
    }
  };
  /* All entries at once: the list is empty after the first wait. */
  await Promise.all([...items].map((item) => item.webkitGetAsEntry()).filter((entry) => entry !== null)
    .map((entry) => open(entry, 0)));
  return files.sort((a, b) => b.depth - a.depth).map(({ file }) => file);
}
