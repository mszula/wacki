#!/usr/bin/env bash
# Build the browser version and lay it out as a folder for any static host.
#
#   tools/pack-web.sh [output folder]          default: dist/web
#
# The page of this repository carries no game data: the player picks the DANE
# files from their own disc and they stay on their computer. A game whose data
# may be given away puts them next to the page with tools/pack-web-data.py and
# names them in game.json (see src/platform/web/page/player.ts).
#
# Needs Emscripten (emcc), Node.js (npx gets the TypeScript compiler) and, like
# every build, data/WACKI.EXE. Try the result
# with `python3 -m http.server -d dist/web`: the page does not work from file://.

set -euo pipefail
cd "$(dirname "$0")/.."

out="${1:-dist/web}"
typescript=7.1.2        # one version for everybody: the same page from every build
mkdir -p "$out"
npx --yes -p "typescript@$typescript" tsc -p src/platform/web/page --outDir "$out"
make TARGET=web engine
cp dist/wacki.js dist/wacki.wasm "$out/"
cp src/platform/web/page/index.html src/platform/web/page/game.json "$out/"
cp -R LICENSE THIRD-PARTY.md licenses "$out/"
du -sh "$out"
