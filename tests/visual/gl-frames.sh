#!/usr/bin/env bash
# The renderer's frame path with no emulator and no window. `btremu render-env` configures a system, then
# tests/visual/gl-frames drives LIBRARY for FRAMES frames at WIDTHxHEIGHT and prints
# what each frame cost the emulator's render thread. PRESSES=N sends N live switches, one every GAP frames
# (default 30) from frame 60: shader selects cycling through the system's shaders, or bezel selects with
# KIND=bezel, or both with KIND=both. The gate: zero frames over one 120 Hz refresh through the presses.
#
#   gl-frames.sh GL_FRAMES LIBRARY BTREMU ASSET_ROOT WIDTHxHEIGHT FRAMES SYSTEM [SETTINGS_JSON]
#
# GL_FRAMES is the built tests/visual/gl-frames.c, BTREMU the CLI, ASSET_ROOT the bundle's data (plates,
# presets, layers). State lives in a fresh mktemp -d, left behind. GL_FRAMES_TIMES=1 prints every frame.
# GL_FRAMES_HOLD_BEZEL=1 tests a shader finishing first. Use 240 or more frames at 120 Hz with snes "{}".
set -euo pipefail
glFrames="$1"; library="$2"; btremu="$3"; assets="$(cd "$4" && pwd -P)"; size="$5"; frames="$6"; system="$7"; settings="${8:-{\}}"
root="$(cd "$(dirname "$0")/../.." && pwd -P)"
state="$(mktemp -d)"
export HOME="$state/home" BTREMU_ROOT="$state/library" BTREMU_HOME="$state/settings"
mkdir -p "$HOME" "$BTREMU_HOME" "$BTREMU_ROOT"
"$btremu" render-env --system "$system" --project "$root/resources" --asset-root "$assets" --settings-json "$settings" --variants-file "$state" > "$state/render.env"
while IFS= read -r line; do export "$line"; done < "$state/render.env"
count() { grep -m1 "^$1=" "$state/btremu-render-variants.env" | cut -d= -f2- | tr '|' '\n' | grep -c . || true; }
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
run=("$glFrames" "$library" "${size%x*}" "${size#*x}" "$frames")
if [[ ${GL_FRAMES_HOLD_BEZEL:-0} == 1 ]]; then
  # Stall one real plate until the renderer adopts the shader. Keep drawing while the image worker waits.
  log="$state/renderer.log"
  plate="${BTREMU_RENDER_LAYER_0%%|*}"
  [[ -s "$plate" && -s "$BTREMU_RENDER_SHADER_PRESET" && $presses == 0 ]] || exit 2
  export GL_FRAMES_UPLOAD_GATE="$state/release-upload"
  adopted="adopted worker chain for lane 0, images_ready=0"
  : > "$log"
  (
    until grep -Fq "gl-frames: holding worker upload" "$log" &&
          grep -Eq "worker prewarm lane 0 .* ok=1" "$log" &&
          grep -Fq "$adopted" "$log"; do sleep 0.01; done
    : > "$GL_FRAMES_UPLOAD_GATE"
  ) &
  feeder=$!
  trap 'kill "$feeder" 2>/dev/null || true' EXIT
  BTREMU_RENDER_DEBUG=1 timeout 20s "${run[@]}" 2>"$log" || { cat "$log" >&2; exit 1; }
  cat "$log" >&2
  if grep -Eq "shader chain for .* built in|did not load|stopped rendering" "$log"; then exit 1; fi
  grep -Eq "worker prewarm lane 0 .* ok=1" "$log"
  grep -Fq "$adopted" "$log"
  awk -v bezel="bezel $BTREMU_RENDER_BEZEL_ID " '
    /gl-frames: releasing worker upload/ { released = 1 }
    released && index($0, bezel) && /shaders=1 drew=1/ { drawn = 1 }
    END { exit !drawn }
  ' "$log"
  wait "$feeder"
  trap - EXIT
else
  "${run[@]}"
fi
echo "state $state"
