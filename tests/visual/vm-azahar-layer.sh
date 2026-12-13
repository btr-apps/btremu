#!/usr/bin/env bash
# Azahar through VK_LAYER_BTREMU_compositor in the Linux VM: lavapipe Vulkan and llvmpipe OpenGL on a
# private Xvfb, so no real display is touched. Azahar runs with BTREmu's own compiled qt-config.ini.
# Captures the composed 3DS shell, then holds a click at TOUCH_X,TOUCH_Y on the composed picture and
# captures again; the layer logs where the click was mapped in Azahar's own layout (btremu-touch.patch).
# Then the cursor, as the Steam Deck's right trackpad moves it (parked at the top left, then moved
# relatively to POINT_X,POINT_Y over a static corner of the plate): 1.5 s later xwd, which sees the
# frame and never the X cursor, must hold BTREmu's whole crosshair centred there (tests/deck/cursor-crosshair.sh,
# from btremu_pointer_sample), and a capture with the X cursor (maim) must equal one without (maim -u),
# Azahar's own cursor being blank; 5 s after the move the crosshair is gone. The frame and both maim
# captures are grabbed back to back before any slow check: in M15, three runs under load took the maim
# pair 3.6-4.2 s after the move, across BTREmu's 3 s idle hide, and read BTREmu's own vanishing arrow (the
# same 276 pixels as the frame's) as a second cursor; a pair without BTREmu's crosshair in both now
# reads unchecked. HIDE_INACTIVE_MOUSE
# replaces BTREmu's hideInactiveMouse pin (Azahar's own hiding, for a run without BTREmu's layer).
# The ROM is mounted read-only; the container is left exited.
# usage: vm-azahar-layer.sh REPOSITORY ROM OUT_DIR   (env: WAIT seconds before the capture, TOUCH_X, TOUCH_Y, POINT_X, POINT_Y (40,44),
#   WIDTH and HEIGHT of the virtual screen, 1280x720 unless set; 1280x800 is the Steam Deck; SETTINGS, a settings
#   overlay for render-env such as {"visual":{"systems":{"n3ds":{"bezel_variant":"main_right"}}}}; TAPS, more clicks
#   as "X,Y X,Y", whose mapped touches land in OUT/touch.result)
set -euo pipefail
repository="$(cd "$1" && pwd)"; rom="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"; out="$(mkdir -p "$3" && cd "$3" && pwd)"
cat > "$out/inside.sh" <<'INSIDE'
set -u
export NIX_CONFIG="experimental-features = nix-command flakes
filter-syscalls = false"
git config --global --add safe.directory '*'
B() { nix build --no-link --print-out-paths "git+file:///src#packages.x86_64-linux.$1" 2>/dev/null | tail -1; }
P() { nix build --no-link --inputs-from /src "nixpkgs#$1" >/dev/null 2>&1; nix eval --raw --inputs-from /src "nixpkgs#$1.outPath"; }  # the flake's own nixpkgs: a newer Mesa needs a newer glibc than the emulators have
R=$(B btremu-renderer); AZ=$(B emulator-azahar); CLI=$(B btremu-cli); ASSETS=$(B asset-root)
MESA=$(P mesa); XVFB=$(P xvfb); XWD=$(P xwd); IM=$(P imagemagick); XDO=$(P xdotool); MAIM=$(P maim)
echo "renderer $R azahar $AZ"
$XVFB/bin/Xvfb :97 -screen 0 ${WIDTH}x${HEIGHT}x24 >/dev/null 2>&1 & X=$!
sleep 2
mkdir -p /tmp/home/config/azahar-emu /tmp/home/data
$CLI/bin/btremu build configs --target linux-desktop --project /src/config --asset-root $ASSETS --output /tmp/configs > /out/configs.log 2>&1
while IFS= read -r line; do  # BTREmu's file; HIDE_INACTIVE_MOUSE replaces its pin for a baseline (the image has no sed)
  case "$line" in hideInactiveMouse=*) [ -n "${HIDE_INACTIVE_MOUSE:-}" ] && line="hideInactiveMouse=$HIDE_INACTIVE_MOUSE" ;; esac
  printf '%s\n' "$line"
done < /tmp/configs/profiles/azahar/config/azahar-emu/qt-config.ini > /tmp/home/config/azahar-emu/qt-config.ini
grep -E '^(graphics_api|use_integer_scaling|fullscreen|hideInactiveMouse|confirmClose)=' /tmp/home/config/azahar-emu/qt-config.ini
mapfile -t envs < <($CLI/bin/btremu render-env --system n3ds --emulator azahar --project /src/config --asset-root $ASSETS ${SETTINGS:+--settings-json "$SETTINGS"} | grep '^BTREMU_' | grep -v '^BTREMU_RENDER_STATE_DIR')
env "${envs[@]}" BTREMU_RENDER_STATE_DIR=/out/state BTREMU_RENDER_DEBUG=1 DISPLAY=:97 QT_QPA_PLATFORM=xcb XDG_CONFIG_HOME=/tmp/home/config XDG_DATA_HOME=/tmp/home/data \
  VK_DRIVER_FILES=$(ls $MESA/share/vulkan/icd.d/lvp_icd*.json) __EGL_VENDOR_LIBRARY_DIRS=$MESA/share/glvnd/egl_vendor.d \
  VK_ADD_LAYER_PATH=$R/share/vulkan/explicit_layer.d VK_INSTANCE_LAYERS=VK_LAYER_BTREMU_compositor \
  timeout 900 $AZ/bin/azahar -f "/rom/$ROM_NAME" > /out/azahar.log 2>&1 & A=$!
sleep ${WAIT:-150}
for w in $(DISPLAY=:97 $XDO/bin/xdotool search --onlyvisible --name '.' 2>/dev/null); do DISPLAY=:97 $XDO/bin/xdotool windowmove $w 0 0 windowsize $w $WIDTH $HEIGHT 2>/dev/null; done
sleep 30
$XWD/bin/xwd -root -silent -display :97 | $IM/bin/magick xwd:- /out/azahar.png
DISPLAY=:97 $XDO/bin/xdotool mousemove ${TOUCH_X:-1100} ${TOUCH_Y:-400} mousedown 1 sleep 2 mouseup 1
sleep 20
$XWD/bin/xwd -root -silent -display :97 | $IM/bin/magick xwd:- /out/azahar-after-touch.png
for point in ${TAPS:-}; do  # more clicks at X,Y on the composed picture, each mapped by the layer into Azahar's touch screen (touch.result)
  DISPLAY=:97 $XDO/bin/xdotool mousemove ${point%,*} ${point#*,} mousedown 1 sleep 0.5 mouseup 1
  sleep 3
done
grab() {  # NAME: the frame (xwd, never the X cursor) and the screen with the X cursor (maim) and without it (maim -u), back to back before any slow check, so all three see one moment
  $XWD/bin/xwd -root -silent -display :97 > /out/$1.xwd; DISPLAY=:97 $MAIM/bin/maim /out/$1-with.png; DISPLAY=:97 $MAIM/bin/maim -u /out/$1-without.png
  echo "$1 grabbed $(( $(date +%s%3N) - moved )) ms after the move"
}
crosshair() {  # NAME [SUFFIX]: whether BTREmu's whole crosshair is centred on POINT_X,POINT_Y in the frame (or in the maim capture SUFFIX)
  [ -n "${2:-}" ] || { $IM/bin/magick xwd:/out/$1.xwd /out/$1.png; $IM/bin/magick /out/$1.png -crop 64x64+$((POINT_X - 32))+$((POINT_Y - 32)) +repage -scale 400% /out/$1-zoom.png; }
  PATH="$IM/bin:$PATH" bash /src/tests/deck/cursor-crosshair.sh /out/$1${2:+-$2}.png $POINT_X $POINT_Y
}
xcursor() {  # NAME: pixels where the capture with the X cursor differs from the one without it, around the crosshair
  $IM/bin/magick /out/$1-with.png -crop 64x64+$((POINT_X - 32))+$((POINT_Y - 32)) +repage /out/$1-with-crop.png
  $IM/bin/magick /out/$1-without.png -crop 64x64+$((POINT_X - 32))+$((POINT_Y - 32)) +repage /out/$1-without-crop.png
  $IM/bin/magick /out/$1-with-crop.png /out/$1-without-crop.png -compose difference -composite -alpha off -separate -evaluate-sequence max -threshold 0 -format '%[fx:round(mean*w*h)]' info:
}
DISPLAY=:97 $XDO/bin/xdotool mousemove_relative -- -4000 -4000; sleep 0.05  # as Steam's trackpad mouse: parked, then relative
DISPLAY=:97 $XDO/bin/xdotool mousemove_relative -- $POINT_X $POINT_Y; moved=$(date +%s%3N)
sleep 1.5
grabbed=$(grab cursor-moving)
while [ $(( $(date +%s%3N) - moved )) -lt 5000 ]; do sleep 0.1; done
grabbed="$grabbed; $(grab cursor-idle)"
shown=$(crosshair cursor-moving); shown_status=$?
hidden=$(crosshair cursor-idle); hidden_status=$?
blank=$(xcursor cursor-moving)
crosshair cursor-moving without > /dev/null; paired=$?  # BTREmu's crosshair is in the frame, so it is in the capture without the X cursor too, unless it hid between the grabs
[ "$paired" -eq 0 ] || blank="unchecked (BTREmu's crosshair hid between the grabs)"
{ echo "moved at $moved; $grabbed; 1.5 s later: $shown (exit $shown_status), X cursor pixels $blank; 5 s later: $hidden (exit $hidden_status)"
  grep 'btremu-renderer: cursor' /out/azahar.log | tail -4; } | tee /out/cursor.result
kill $A; sleep 2; kill $X
grep -E "touch|swapchain" /out/azahar.log | head -20
grep "btremu-vulkan: touch" /out/azahar.log > /out/touch.result
if [ "$shown_status" -eq 0 ] && [ "$blank" = 0 ] && [ "$hidden_status" -eq 1 ]; then echo "azahar cursor: BTREmu's crosshair shown after the move, Azahar's own cursor blank, the crosshair gone 5 s later" | tee -a /out/cursor.result; else echo "azahar cursor: FAIL" | tee -a /out/cursor.result; fi
INSIDE
podman run --name "btremu-azahar-layer-$(date +%Y%m%d%H%M%S)-$$" --platform linux/amd64 --privileged -e WAIT="${WAIT:-240}" -e WIDTH="${WIDTH:-1280}" -e HEIGHT="${HEIGHT:-720}" -e TOUCH_X="${TOUCH_X:-1100}" -e TOUCH_Y="${TOUCH_Y:-400}" -e POINT_X="${POINT_X:-40}" -e POINT_Y="${POINT_Y:-44}" -e HIDE_INACTIVE_MOUSE="${HIDE_INACTIVE_MOUSE:-}" -e SETTINGS="${SETTINGS:-}" -e TAPS="${TAPS:-}" \
  -e ROM_NAME="$(basename "$rom")" -v btremu-nix-x86:/nix -v "$repository":/src:ro -v "$out":/out -v "$(dirname "$rom")":/rom:ro \
  docker.io/nixos/nix:latest bash /out/inside.sh
