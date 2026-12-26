#!/usr/bin/env bash
#
# discord-release.sh — announce a release on the project's Discord server.
#
# Usage:
#   tools/discord-release.sh <tag>            post it to $DISCORD_WEBHOOK_URL
#   tools/discord-release.sh --print <tag>    only print the message (JSON)
#
# <tag> is an engine tag (v1.2.4) or a viewer tag (assets-explorer-v1.0.1).
# The post has the version, the first few changes, a screenshot and links.
#
# It reads the commits itself instead of gen-changelog.sh's output: that
# one drops the scopes, and here fix(ci) or feat(website) must stay out —
# the channel is for players.
#
# Without DISCORD_WEBHOOK_URL (forks) nothing is posted. Whoever knows the
# address can write to the channel, so curl gets it on stdin and not on
# the command line. Needs git with all tags, jq and curl.
set -euo pipefail

print_only=""
if [ "${1:-}" = "--print" ]; then print_only=1; shift; fi
tag="${1:?usage: discord-release.sh [--print] <tag>}"
repo="${GITHUB_REPOSITORY:-mszula/wacki}"
cd "$(dirname "$0")/.."

MAX_CHANGES=6
BRAND_COLOR=$((0xe8330d))          # theme-color of the website

# The site's address lives in one place, so a move needs no change here.
site="$(sed -nE 's/^baseURL *= *"([^"]+)".*/\1/p' website/hugo.toml)"

case "$tag" in
  assets-explorer-v*)
    title="Wacki Assets Explorer ${tag#assets-explorer-v}"
    tag_glob='assets-explorer-v*'
    paths=(assets-explorer)
    hidden_scopes='ci|build|test|tests|docs'
    page="${site}eksplorer.html"
    picture=explorer.png
    ;;
  *)
    title="Wacki ${tag#v}"
    tag_glob='v*'
    paths=(.)
    hidden_scopes='ci|build|test|tests|docs|tools|website|site|itch|viewer|explorer|assets-explorer'
    page="$site"
    picture=screenshot-gameplay.png
    ;;
esac

# Subjects of the feat/fix commits since the previous tag of the same kind,
# features first, without the "type(scope): " prefix.
prev="$(git describe --tags --abbrev=0 --match "$tag_glob" "$tag^" 2>/dev/null || true)"
subjects="$(git log --no-merges --pretty=%s "${prev:+$prev..}$tag" -- "${paths[@]}")"
pick() {
  printf '%s\n' "$subjects" |
    grep -E "^$1(\([^)]*\))?!?: " |
    grep -vE "^$1\(($hidden_scopes)\)" |
    sed -E 's/^[a-z]+(\([^)]*\))?!?: +//' || true
}
changes="$(pick feat; pick fix)"

# An annotated tag can bring its own title: "Wacki 1.2.5 — saves no longer
# get lost". Anything else, or a whole paragraph, leaves the plain version.
tag_title="$(git tag -l --format='%(contents:subject)' "$tag")"
if [[ "$tag_title" == "$title"* && ${#tag_title} -le 120 ]]; then title="$tag_title"; fi

# The picture is read at the tag, so an old post keeps it when the site changes.
message="$(printf '%s\n' "$changes" | jq -Rn \
  --arg title   "$title" \
  --arg release "https://github.com/$repo/releases/tag/$tag" \
  --arg page    "$page" \
  --arg picture "https://raw.githubusercontent.com/$repo/$tag/website/static/assets/$picture" \
  --argjson color "$BRAND_COLOR" \
  --argjson max   "$MAX_CHANGES" '
  # Markdown signs in a subject are plain text, but `code` stays code.
  def plain: split("`") | to_entries
    | map(if .key % 2 == 0 then .value | gsub("(?<c>[*_~|\\[\\]])"; "\\\(.c)") else .value end) | join("`");
  def ucfirst: (.[:1] | ascii_upcase) + .[1:];
  [inputs | select(. != "")] as $all
  | ($all[:$max] | map("- " + (ucfirst | plain))) as $shown
  | (if ($all | length) > $max then ["- [and \(($all | length) - $max) more](\($release))"] else [] end) as $more
  | {
      allowed_mentions: {parse: []},
      embeds: [{
        title: $title,
        url: $release,
        description: ($shown + $more
          + ["", "**[Download](\($release))** · [Website (in Polish)](\($page))"] | join("\n")),
        color: $color,
        image: {url: $picture}
      }]
    }')"

if [ -n "$print_only" ]; then printf '%s\n' "$message"; exit; fi
if [ -z "${DISCORD_WEBHOOK_URL:-}" ]; then echo "DISCORD_WEBHOOK_URL is not set — nothing posted"; exit; fi
printf 'url = "%s"\n' "$DISCORD_WEBHOOK_URL" |
  curl -sS --fail-with-body --retry 3 -K - -H 'Content-Type: application/json' --data-binary "$message"
echo "Posted $tag to Discord"
