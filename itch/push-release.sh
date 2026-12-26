#!/usr/bin/env bash
# Push a release's archives to the itch.io page (mszula/wacki), one channel per
# platform. The CI `release` job runs it on a v* tag; run it by hand for a
# one-off, e.g. to backfill an older release. Idempotent: re-running just
# re-pushes the same channels.
#
# Usage:
#   BUTLER_API_KEY='<your itch key>' itch/push-release.sh [--dry-run] [tag [dir]]
#
# `tag` defaults to the latest GitHub release. `dir` is a folder that already
# holds the archives (CI); without it they are downloaded from the release.
# --dry-run lists what each channel would get, uploads nothing, needs no key.
#
# Auth: butler reads the itch.io key from $BUTLER_API_KEY. Get one at
# itch.io -> Settings -> API keys (the same value as the BUTLER_API_KEY repo
# secret used by CI).
set -euo pipefail

dry_run=()
if [ "${1:-}" = "--dry-run" ]; then dry_run=(--dry-run); shift; fi
if [ "${#dry_run[@]}" -eq 0 ]; then
  : "${BUTLER_API_KEY:?set BUTLER_API_KEY (itch.io -> Settings -> API keys)}"
fi
TAG="${1:-$(gh release view --json tagName -q .tagName)}"
echo "Pushing release $TAG -> mszula/wacki"

# ---- ensure butler ----------------------------------------------------------
# Prefer one already on PATH; otherwise fetch the official binary from itch's
# broth into a cache dir (out of the repo). macOS ships only the amd64 build —
# it runs under Rosetta on Apple Silicon.
BUTLER=butler
if ! command -v butler >/dev/null 2>&1; then
  case "$(uname -s)-$(uname -m)" in
    Darwin-*) chan=darwin-amd64 ;;
    Linux-x86_64) chan=linux-amd64 ;;
    *) echo "::error:: no butler on PATH and no known build for $(uname -sm)"; exit 1 ;;
  esac
  dir="${XDG_CACHE_HOME:-$HOME/.cache}/itch-butler"
  mkdir -p "$dir"
  echo "-> fetching butler ($chan) into $dir"
  curl -fsSL -o "$dir/butler.zip" "https://broth.itch.zone/butler/$chan/LATEST/archive/default"
  unzip -oq "$dir/butler.zip" -d "$dir"
  chmod +x "$dir/butler"
  BUTLER="$dir/butler"
fi
"$BUTLER" -V

# ---- get the release archives ----------------------------------------------
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
src="${2:-}"
if [ -z "$src" ]; then
  src="$work/archives"
  echo "-> downloading $TAG assets"
  gh release download "$TAG" -D "$src" \
    -p 'wacki-*.tar.gz' -p 'wacki-*.zip' -p 'wacki-*.apk'
fi

# ---- push each archive to its channel --------------------------------------
# itch reads osx/linux/windows/android as platform tags; the handheld + console
# channels (miyoo/portmaster/ps2) are plain labels. Channels auto-create on the
# first push. --userversion stamps the tag so the page shows the version.
#
# butler looks inside a .zip as if it were a folder, but takes a .tar.gz for one
# opaque file: the itch app then finds nothing to launch and downloads every
# update whole. So the tarballs are pushed unpacked.
push() {
  local from="$src/$1" channel="$2"
  if [ ! -f "$from" ]; then
    echo "::warning::itch upload skipped for $channel — $1 not found in $TAG"
    return
  fi
  echo "-> $1 -> mszula/wacki:$channel"
  if [[ "$1" == *.tar.gz ]]; then
    mkdir -p "$work/$channel"
    tar xzf "$from" -C "$work/$channel"
    from="$work/$channel"
  fi
  "$BUTLER" push ${dry_run[@]+"${dry_run[@]}"} "$from" "mszula/wacki:$channel" --userversion "$TAG"
}
push wacki-macos-arm64.tar.gz   osx
push wacki-linux-x86_64.tar.gz  linux
push wacki-windows-x86_64.zip   windows
push wacki-miyoo.zip            miyoo
push wacki-portmaster.zip       portmaster
push wacki-ps2.zip              ps2
push wacki-android.apk          android

if [ "${#dry_run[@]}" -gt 0 ]; then
  echo "Dry run — nothing was uploaded"
else
  echo "OK — check the Uploads on https://mszula.itch.io/wacki"
fi
