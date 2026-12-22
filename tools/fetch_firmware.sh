#!/bin/sh
# Fetch the BBC-side ROMs published by PiTubeDirect and Pi1MHz into
# pitubedirect/ and pi1mhz/. Both folders are ignored by git; rerun this to
# pick up upstream changes. PiTubeDirect development and releases are on
# indigo-dev, not its default branch.
set -eu

top=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -r "$work"' EXIT

fetch() {
    repo=$1 branch=$2 dest=$3
    shift 3
    git clone --quiet --depth 1 --filter=blob:none --sparse \
        --branch "$branch" "https://github.com/$repo.git" "$work/$dest"
    git -C "$work/$dest" sparse-checkout set --no-cone "$@"
    mkdir -p "$top/$dest"
    (cd "$work/$dest" && git ls-files "$@") | while read -r f; do
        cp "$work/$dest/$f" "$top/$dest/"
    done
    git -C "$work/$dest" log -1 --format="$repo $branch %H %cs" > "$top/$dest/SOURCE"
}

fetch hoglet67/PiTubeDirect indigo-dev pitubedirect \
    'src/NS32016/pandora/*.rom' 'src/cpu80186/*.rom'
fetch dp111/Pi1MHz master pi1mhz \
    'firmware/Pi1MHz/*.rom' 'firmware/FujiNet/*.ssd'

ls "$top/pitubedirect" "$top/pi1mhz"
