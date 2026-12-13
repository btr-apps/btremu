#!/usr/bin/env bash
# A compositor edit mid-game must change nothing but the program: render, edit, render, compare (macOS render host).
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
(cd "$root" && btrc-build build btremu && btrc-build task render-host) >/dev/null
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
cp -R "$root/resources/render" "$work/compositor"
while IFS= read -r line; do export "$line"; done < <("$root/build/bin/btremu" render-env --system "${1:-gba}" --project "$root/resources" --asset-root "$root/build/asset-stub")
export BTREMU_RENDER_COMPOSITOR_DIR="$work/compositor"
export BTREMU_HOT_RELOAD_SHADERS=1
"$root/build/render-host" 1280 800 "$work/before.ppm" --reload "$work/after.ppm" 2>"$work/log"
grep -q "compositor shader reloaded" "$work/log" || { echo "hot reload: the edit was never picked up"; cat "$work/log"; exit 1; }
changed="$(magick compare -metric AE "$work/before.ppm" "$work/after.ppm" null: 2>&1 | cut -d' ' -f1 || true)"
[ "$changed" = "0" ] || { echo "hot reload: $changed pixels changed after the reload"; exit 1; }
echo "hot reload: the reloaded program draws the same frame"
