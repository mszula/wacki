#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Mateusz Szuła
"""Lays DANE_*.DTA out in the packs the browser build downloads (src/platform/web/page/data.ts).

    tools/pack-web-data.py <folder with DANE_*.DTA> <output folder> [--first order.txt]

Writes <output>/data.json and <output>/data/<checksum>.bin. A pack is a gzip of one or more
parts of the files, so any static host will do: no range requests, no large files.

The game reads whole assets, so the main archive is taken apart between them. Small assets
that the game asks for one after another travel together, wherever they lie in the archive:
a request for each would cost more than the bytes. Long ones are split. Films and music are
read from front to back and are cut evenly. Lengths are counted packed, because the
drawings of the game may shrink twenty times.

Packs are numbered in the order the game needs them; the page downloads a few ahead of the
player. --first tells that order: lines "<file> <offset> <length>" as the game reads them;
what it does not name is downloaded only when the game asks. Without --first: the main
archive as it lies. For the game of 1998 that order is tools/web-data/order.txt: the start
and the menu, then room after room as the scripts name their assets, films between stages.
"""
import argparse
import bisect
import gzip
import hashlib
import json
import math
import pathlib
import re
import struct
from collections import namedtuple
from concurrent.futures import ThreadPoolExecutor

SHORT_PACK_BYTES = 100_000            # when the player waits for a pack
LONG_PACK_BYTES = 200_000             # when it comes ahead of time: fewer requests
SHORT_START_BYTES = 15_000_000        # nothing is ahead of time yet in this much of the beginning
OVERFULL = 1.25                       # a pack may be this much longer than it should
SPLIT_FROM = 2.5                      # a longer asset is split in parts of up to this many packs
UNPACKED_BYTES = 4 * 1024 * 1024      # of one pack, in the memory of the page
STREAM_BYTES = 256 * 1024             # a part of a film or of music, unpacked
MAIN_ARCHIVE = "DANE_02.DTA"
BLOB_MAGIC = b"PKv2"                  # an asset; its whole length follows (docs/asset-format.md)
ARCHIVE_HEADER_BYTES = 4

Part = namedtuple("Part", "file start end")


def archive_parts(file, data):
    """The header, every asset, the index."""
    parts, at = [Part(file, 0, ARCHIVE_HEADER_BYTES)], ARCHIVE_HEADER_BYTES
    while data[at:at + 4] == BLOB_MAGIC:
        length, = struct.unpack_from("<I", data, at + 4)
        parts.append(Part(file, at, at + length))
        at += length
    return parts + [Part(file, at, len(data))]


def even_parts(part, count):
    length = part.end - part.start
    edges = [part.start + length * i // count for i in range(count + 1)]
    return [Part(part.file, a, b) for a, b in zip(edges, edges[1:])]


def fill_packs(order, packed_bytes, main_file, short_bytes):
    """[[part, ...]] in the order of the download; the first short_bytes in short packs."""
    packs, shared, sent = [], None, 0
    weight = lambda parts: sum(packed_bytes[p] for p in parts)
    for part in order:
        limit = SHORT_PACK_BYTES if sent < short_bytes else LONG_PACK_BYTES
        full = OVERFULL * limit - packed_bytes[part]
        sent += packed_bytes[part]
        if part.file != main_file:                    # the next part of the same film joins the last one
            last = packs[-1] if packs else None
            if last and last[-1].file == part.file and last[-1].end == part.start and weight(last) <= full:
                last.append(part)
            else:
                packs.append([part])
        elif packed_bytes[part] >= limit:
            packs += [[p] for p in even_parts(part, math.ceil(packed_bytes[part] / (SPLIT_FROM * limit)))]
        else:
            if not shared or weight(shared) > full or sum(p.end - p.start for p in shared) + part.end - part.start > UNPACKED_BYTES:
                shared = []
                packs.append(shared)
            shared.append(part)
    return packs


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("--first", type=pathlib.Path)
    arguments = parser.parse_args()

    sources = sorted((p for p in arguments.source.iterdir() if re.fullmatch(r"(?i)dane_\d\d\.dta", p.name)),
                     key=lambda p: p.name.upper())
    names = [p.name.upper() for p in sources]
    if MAIN_ARCHIVE not in names:
        raise SystemExit(f"no {MAIN_ARCHIVE} in {arguments.source}")
    main_file = names.index(MAIN_ARCHIVE)
    data = [p.read_bytes() for p in sources]
    parts = [archive_parts(i, d) if i == main_file else
             even_parts(Part(i, 0, len(d)), math.ceil(len(d) / STREAM_BYTES)) for i, d in enumerate(data)]

    order = {parts[main_file][-1]: None}              # the index comes before everything else
    if arguments.first:
        starts = [[p.start for p in ps] for ps in parts]
        for line in arguments.first.read_text().splitlines():
            name, offset, length = line.split()
            file, offset, length = names.index(name.upper()), int(offset), int(length)
            first, last = (bisect.bisect_right(starts[file], at) - 1 for at in (offset, offset + max(length, 1) - 1))
            order |= dict.fromkeys(parts[file][first:last + 1])
    else:
        order |= dict.fromkeys(parts[main_file])
    known = len(order)
    order |= dict.fromkeys(p for ps in parts for p in ps)
    order = list(order)

    squeeze = lambda pack: gzip.compress(b"".join(data[p.file][p.start:p.end] for p in pack), 9, mtime=0)
    with ThreadPoolExecutor() as pool:
        packed_bytes = dict(zip(order, pool.map(lambda part: len(squeeze([part])), order)))
        packs = fill_packs(order[:known], packed_bytes, main_file, SHORT_START_BYTES)
        ahead = len(packs)
        packs += fill_packs(order[known:], packed_bytes, main_file, math.inf)
        packed = list(pool.map(squeeze, packs))

    pieces = [[] for _ in names]                      # (start, end, pack, place in the pack)
    for number, pack in enumerate(packs):
        at = 0
        for part in pack:
            pieces[part.file].append((part.start, part.end, number, at))
            at += part.end - part.start
    files = []
    for name, whole, own in zip(names, data, pieces):
        own.sort()
        assert [p[0] for p in own] == [0] + [p[1] for p in own[:-1]] and own[-1][1] == len(whole), name
        files.append({"name": name, "size": len(whole), "stream": name != MAIN_ARCHIVE,
                      "starts": [p[0] for p in own], "packs": [p[2] for p in own], "at": [p[3] for p in own]})

    folder = arguments.out / "data"
    folder.mkdir(parents=True, exist_ok=True)
    packs_out = [f"data/{hashlib.sha256(p).hexdigest()[:20]}.bin" for p in packed]
    for name, content in zip(packs_out, packed):
        (arguments.out / name).write_bytes(content)
    for old in folder.iterdir():                      # of an earlier packing
        if f"data/{old.name}" not in packs_out:
            old.unlink()
    (arguments.out / "data.json").write_text(json.dumps(
        {"files": files, "packs": packs_out, "bytes": [len(p) for p in packed], "ahead": ahead}, separators=(",", ":")))
    lengths = sorted(map(len, packed))
    print(f"{len(packed)} packs, {sum(lengths) / 1e6:.0f} MB (from {sum(map(len, data)) / 1e6:.0f} MB), "
          f"{lengths[0] // 1000} to {lengths[-1] // 1000} kB, usually {lengths[len(lengths) // 2] // 1000} kB; "
          f"{ahead} of them ahead of the player, the rest when the game asks")


if __name__ == "__main__":
    main()
