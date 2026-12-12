#!/usr/bin/env bash
# The renderer's frame path on Linux with no emulator and no window: `semu render-env` for a system, then
# tests/visual/gl-frames drives LIBRARY (libsemurenderer.so) for FRAMES frames at WIDTHxHEIGHT and prints
# what each frame cost the emulator's render thread. PRESSES=N sends N live switches, one every GAP frames
# (default 30) from frame 60: shader selects cycling through the system's shaders, or bezel selects with
# KIND=bezel, or both with KIND=both. The gate: zero frames over one 120 Hz refresh through the presses.
#
#   gl-frames.sh GL_FRAMES LIBRARY SEMU ASSET_ROOT WIDTHxHEIGHT FRAMES SYSTEM [SETTINGS_JSON]
#
# GL_FRAMES is the built tests/visual/gl-frames.c, SEMU the CLI, ASSET_ROOT the bundle's data (plates,
# presets, layers). State lives in a fresh mktemp -d, left behind. GL_FRAMES_TIMES=1 prints every frame.
set -euo pipefail
glFrames="$1"; library="$2"; semu="$3"; assets="$(cd "$4" && pwd -P)"; size="$5"; frames="$6"; system="$7"; settings="${8:-{\}}"
root="$(cd "$(dirname "$0")/../.." && pwd -P)"
state="$(mktemp -d)"
while IFS= read -r line; do export "$line"; done < <("$semu" render-env --system "$system" --project "$root/config" --asset-root "$assets" --settings-json "$settings" --variants-file "$state")
count() { grep -m1 "^$1=" "$state/semu-render-variants.env" | cut -d= -f2- | tr '|' '\n' | grep -c . || true; }
presses="${PRESSES:-0}"; gap="${GAP:-30}"; kind="${KIND:-shader}"
actions=""
shaders="$(count shaders)"; bezels="$(count bezels)"
for ((press = 1; press <= presses; press++)); do
  frame=$((60 + (press - 1) * gap))
  case "$kind" in
    shader) actions="$actions,$frame:80:$((press % shaders))" ;;
    bezel) actions="$actions,$frame:79:$((press % bezels))" ;;
    *) if ((press % 2)); then actions="$actions,$frame:80:$(((press / 2 + 1) % shaders))"; else actions="$actions,$frame:79:$(((press / 2) % bezels))"; fi ;;
  esac
done
export GL_FRAMES_ACTIONS="${actions#,}"
"$glFrames" "$library" "${size%x*}" "${size#*x}" "$frames"
echo "state $state"
