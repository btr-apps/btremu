#!/bin/bash
# Every system on the Steam Deck, off-screen. Each case runs the installed release the way ES-DE
# does (btremu-deck-cli launch), inside a private headless gamescope at the Deck's 1280x800 with the
# sound in a silent null sink (below; cut, SDL gets its dummy driver, as Ryujinx refuses to start without an
# audio device), so the Deck's own screen, speakers, Steam and Game Mode are left alone. A case is captured at each of its
# waits (seconds after launch), with the emulator's state and bytes read, and then quit the way
# BTREmu quits: SIGTERM to btremu-btrc, which ends the emulator's whole process group. Everything is
# tracked by PID. The script writes only below OUT and removes nothing.
#
#   system-matrix.sh CASES OUT
#
# CASES has one case per line: SYSTEM EMULATOR CORE|- WAIT... -- ROM-GLOB (relative to the ROM
# folder of SYSTEM; the first match is played). OUT/<case>/ gets at-<wait>.png for each wait,
# run.log (everything BTREmu and the emulator printed), render-env (the BTREMU_RENDER_* the emulator
# saw), cmdline (its argv, one argument per line, read the moment the emulator is first seen, so an
# emulator that exits at once still shows which file it was given) and result (one line per check);
# a second case of the same SYSTEM-EMULATOR[-CORE] gets a -2, -3 suffix. OUT/summary collects every
# result; OUT/done marks the end. The result names the second the first composed frame was logged,
# so a run right after a release and a second run give the first and second boot times.
#
#   BTREMU_MATRIX_SETTINGS='{"visual":{"performance_overlay":true}}' system-matrix.sh CASES OUT
#
# passes that JSON as every launch's --settings-json, the highest settings overlay, so the owner's
# btremu.json is never written. BTREMU_MATRIX_LAUNCH_ARGS='--project DIR' launches from a trial copy of the
# config tree instead (PLAN M16 item 8: Flycast with render_preload false, BTREmu's renderer not loaded). With the performance overlay on, Dolphin logs one line per frame and
# per VI; a Dolphin case copies Logs/render_times.txt and vblank_times.txt beside its result and
# notes their rates (VIs per second against 59.94 or 50 is the emulation speed; presents undercount,
# as Dolphin skips duplicate frames).
# The private gamescope runs at the refresh rate Game Mode's own display runs (xrandr on :0, rounded: 90 on
# the Deck OLED), as input-check.sh does; BTREMU_MATRIX_REFRESH=HZ sets it, and 60 when it cannot be read.
# The sound plays as it does in Game Mode, through the session's PipeWire, but into a silent null sink made for each
# case (pactl load-module module-null-sink), which the emulator alone reaches (PULSE_SINK, SDL on its pulse driver;
# ALSA and native PipeWire clients stay silent) and which is unloaded after the case; the default sink never moves (a
# sink that moved it is unloaded at once and the case runs with the sound cut) and nothing is unmuted. So an emulator
# that paces itself by its sound runs at its Game Mode speed: RetroArch's audio_sync waits on the sink, and with the
# sound cut RetroArch ran its cores at the screen's refresh (90 frames a second at 90 Hz, 1.5 times a 60 Hz game's
# speed, M16's Deck probe). BTREMU_MATRIX_SOUND=cut cuts it as every run before that did (SDL's dummy driver, a null
# ALSA device, no pulse server). Each wait notes the case's streams into its sink and the loudest sample over one second.
# BTREMU_MATRIX_COUNTER='ADDRESS BYTES' (a RetroArch case) asks RetroArch's command port for those bytes of the
# core's memory (READ_CORE_MEMORY, the core's own addresses) every second and notes the counter's rate against the
# wall clock: a game's frame counter there is its speed (Super Mario 64's global timer, 8032d5d4 4 on
# mupen64plus_next, counts 30 a second at full speed). Only a core that declares its memory map answers (mupen64plus_next
# and mednafen_psx do; snes9x replies "no memory map defined").
set -u
cases="$1"; out="$2"
sound="${BTREMU_MATRIX_SOUND:-sink}"
case "$sound" in sink|cut) ;; *) echo "system-matrix: BTREMU_MATRIX_SOUND is sink or cut, not $sound" >&2; exit 64 ;; esac
counter="${BTREMU_MATRIX_COUNTER:-}"
case "$counter" in ''|[0-9a-f]*' '[1-4]) ;; *) echo "system-matrix: BTREMU_MATRIX_COUNTER is 'HEX-ADDRESS BYTES' (1 to 4), not $counter" >&2; exit 64 ;; esac
refresh="${BTREMU_MATRIX_REFRESH:-$(DISPLAY=:0 xrandr --current 2>/dev/null | awk '/\*/ { for (field = 2; field <= NF; field++) if ($field ~ /\*/) { sub(/[*+]+$/, "", $field); printf "%d", $field + 0.5; exit } }')}"
case "$refresh" in '') refresh=60 ;; [1-9][0-9]|[1-9][0-9][0-9]) ;; *) echo "system-matrix: BTREMU_MATRIX_REFRESH is whole hertz, not $refresh" >&2; exit 64 ;; esac
cli="${BTREMU_CLI:-$(command -v btremu 2>/dev/null || echo "$HOME/Applications/BTREmu/bin/btremu-deck-cli")}"
roms="${BTREMU_ROMS:-$("$cli" path roms --target steam-deck 2>/dev/null || echo /run/media/deck/SD/Emulation/roms)}"
state="${BTREMU_STATE_ROOT:-$("$cli" path state_root --target steam-deck 2>/dev/null || echo "$HOME/.cache/btremu")}"  # the steam-deck target's state_root
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
emulators='retroarch|azahar|dolphin|pcsx2|ppsspp|melonds|flycast|cemu|ryujinx|btremu-btrc'
mkdir -p "$out"
printf "pcm.!default {\n  type null\n}\nctl.!default {\n  type hw\n  card 0\n}\n" > "$out/alsa-null.conf"  # cubeb (PCSX2) falls back to ALSA: a silent device, or a modal error dialog hides the game

descendants() { local child; for child in $(pgrep -P "$1"); do echo "$child"; descendants "$child"; done; }
battery() { cat /sys/class/power_supply/BAT1/capacity 2>/dev/null || echo 100; }
charging() { grep -q -E 'Charging|Full' /sys/class/power_supply/BAT1/status 2>/dev/null; }
emulator_pids() { pgrep -f "/($emulators)([^/]*)( |$)" 2>/dev/null | sort; }
leaf_of() { local leaf="$1" child; while [ -n "$leaf" ] && child=$(pgrep -P "$leaf" | tail -1) && [ -n "$child" ]; do leaf=$child; done; echo "$leaf"; }
threads() {  # PID: its four busiest threads over one second, name:percent of one core, and the GPU load and clock meanwhile
  local task before="" after=""
  for task in /proc/$1/task/[0-9]*; do before="$before ${task##*/}:$(awk '{ print $14 + $15 }' "$task/stat" 2>/dev/null)"; done
  local busy; busy="$(cat /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -1)"; sleep 1; busy="$busy/$(cat /sys/class/drm/card*/device/gpu_busy_percent 2>/dev/null | head -1)"
  for task in /proc/$1/task/[0-9]*; do after="$after ${task##*/}:$(awk '{ print $14 + $15 }' "$task/stat" 2>/dev/null):$(tr -d ' ' < "$task/comm" 2>/dev/null)"; done
  echo "gpu busy ${busy}% at $(sed -n 's/^[0-9]*: \([0-9]*Mhz\) \*$/\1/p' /sys/class/drm/card*/device/pp_dpm_sclk 2>/dev/null | head -1), threads $(awk -v before="$before" -v after="$after" -v hertz="$(getconf CLK_TCK)" 'BEGIN {
    count = split(before, list, " "); for (item = 1; item <= count; item++) { split(list[item], pair, ":"); start[pair[1]] = pair[2] }
    count = split(after, list, " "); for (item = 1; item <= count; item++) { split(list[item], triple, ":"); if (triple[1] in start) printf "%d %s\n", (triple[2] - start[triple[1]]) * 100 / hertz, triple[3] } }' | sort -n -r | head -4 | awk '{ printf "%s%s:%d%%", separator, $2, $1; separator = " " }')"
}
record_argv() {  # $1 the emulator: its argv once it has exec'd, silently nothing if it is already gone
  local leaf="$1"
  if [ -s "$dir/cmdline" ] || [ -z "$leaf" ] || [ "$leaf" = "$game" ] || [ "$(cat "/proc/$leaf/comm" 2>/dev/null)" = btremu-btrc ]; then return 0; fi
  { tr '\0' '\n' < "/proc/$leaf/cmdline"; } > "$dir/cmdline" 2>/dev/null
  [ -s "$dir/cmdline" ] && note "argv-last: $(tail -1 "$dir/cmdline")"  # the file the emulator was told to open
  return 0
}
module=""  # the null sink of the case running now, unloaded after it and on any exit
sink_open() {  # NAME: loads a null sink, prints its module; fails (nothing left loaded) if pactl fails or the default sink moved
  local before loaded
  before="$(pactl get-default-sink 2>/dev/null)"
  loaded="$(pactl load-module module-null-sink sink_name="$1" sink_properties=device.description="$1" 2>/dev/null)" || return 1
  [ "$(pactl get-default-sink 2>/dev/null)" = "$before" ] || { pactl unload-module "$loaded" 2>/dev/null; return 1; }
  echo "$loaded"
}
sink_close() { [ -n "$module" ] && pactl unload-module "$module" 2>/dev/null; module=""; return 0; }
trap sink_close EXIT
sound_line() {  # the streams playing into this case's sink and the loudest sample over one second (32767 full scale; parec's own 2 s fragment would hand over nothing)
  local number streams peak
  number="$(pactl list short sinks 2>/dev/null | awk -v name="$sink" '$2 == name { print $1 }')"
  streams="$(pactl list sink-inputs 2>/dev/null | awk -v number="$number" '/^Sink Input #/ { into = 0 } /^[ \t]*Sink: / { into = ($2 == number) }
    into && /application.name = / { sub(/.*application.name = /, ""); printf "%s%s", separator, $0; separator = ", "; count++ } END { printf " (%d)", count }')"
  peak="$(timeout 1 parec --latency-msec=50 -d "$sink.monitor" --raw --format=s16le --rate=48000 --channels=2 2>/dev/null | od -A n -t d2 -v -w2 | awk '{ value = $1 < 0 ? -$1 : $1; if (value > loudest) loudest = value } END { print loudest + 0 }')"
  echo "sound: streams $streams into $sink, peak $peak"
}
counter_samples() {  # every second until the case's btremu-btrc ends: wall ms and the counter's bytes from RetroArch's command port
  local reply
  while kill -0 "$game" 2>/dev/null; do  # dd takes the reply in one read: bash's read takes a byte, and UDP drops the rest of the datagram
    reply="$(exec 3<> /dev/udp/127.0.0.1/55355 && printf 'READ_CORE_MEMORY %s\n' "$counter" >&3 && timeout 1 dd bs=4096 count=1 status=none <&3 2>/dev/null)"
    echo "$(date +%s%3N) ${reply:-no reply}"
    sleep 1
  done
}
counter_rate() {  # FROM_MS: the counter's mean rate per second over its samples from then on (wrapping at its width), and its slowest and fastest second
  awk -v bytes="${counter#* }" -v from="$1" -v label="$counter" 'function byte(text) { return index("0123456789ABCDEF", substr(toupper(text), 1, 1)) * 16 + index("0123456789ABCDEF", substr(toupper(text), 2, 1)) - 17 }
    $1 >= from && $2 == "READ_CORE_MEMORY" && NF == 3 + bytes && $4 ~ /^[0-9A-Fa-f][0-9A-Fa-f]$/ {
      value = 0; for (field = 3 + bytes; field >= 4; field--) value = value * 256 + byte($field)  # little endian, as the core stores it
      if (seen) { step = (value - last + 256 ^ bytes) % (256 ^ bytes); rate = step * 1000 / ($1 - when); total += step; span += $1 - when
        if (!count || rate < slowest) slowest = rate; if (!count || rate > fastest) fastest = rate; count++ }
      seen = 1; last = value; when = $1 }
    END { if (count) printf "counter %s: %.2f per second over %d s from the first wait (each second %.1f to %.1f)\n", label, total * 1000 / span, span / 1000, slowest, fastest
          else print "counter: no readable samples (no memory map at that address, or the command port was closed)" }' "$dir/counter.log"
}

before="$(emulator_pids)"
while IFS= read -r line; do
  case "$line" in ''|'#'*) continue ;; esac
  head="${line%% -- *}"; pattern="${line#* -- }"
  read -r system emulator core waits <<< "$head"
  name="$system-$emulator"; [ "$core" = - ] || name="$name-$core"
  base="$name"; suffix=2; while [ -e "$out/$name" ]; do name="$base-$suffix"; suffix=$((suffix + 1)); done  # a second case of one emulator keeps its own results
  dir="$out/$name"; mkdir -p "$dir"; : > "$dir/result"
  note() { echo "$*" >> "$dir/result"; }
  if [ "$(battery)" -lt 20 ] && ! charging; then note "skipped: battery $(battery)% and not charging"; continue; fi
  for pid in $(pgrep -f "/(es-de|$emulators)([^/]*)( |$)" 2>/dev/null); do  # the owner is playing: leave the Deck to them
    tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null | grep -q '^BTREMU_MATRIX_ROM=' && continue
    note "stopped: the owner's $(cat "/proc/$pid/comm" 2>/dev/null) (pid $pid) is running"; { echo "== $name"; cat "$dir/result"; } >> "$out/summary"; date > "$out/done"; exit 0
  done
  rom="$(compgen -G "$roms/$system/$pattern" | head -1)"
  if [ -z "$rom" ]; then note "skipped: no ROM matches $system/$pattern"; continue; fi
  note "rom: ${rom#"$roms/"} (gamescope at 1280x800, $refresh Hz)"
  core_argument=""; [ "$core" = - ] || core_argument="--core $core"
  printf '#!/bin/sh\nexec "%s" launch %s --system %s %s %s ${BTREMU_MATRIX_SETTINGS:+--settings-json "$BTREMU_MATRIX_SETTINGS"} --rom "$BTREMU_MATRIX_ROM"\n' "$cli" "$emulator" "$system" "$core_argument" "${BTREMU_MATRIX_LAUNCH_ARGS:-}" > "$dir/inner.sh"  # BTREMU_MATRIX_LAUNCH_ARGS: e.g. --project DIR for a trial config
  chmod +x "$dir/inner.sh"

  audio=(PULSE_SERVER=unix:/nonexistent PIPEWIRE_REMOTE=btremu-none SDL_AUDIODRIVER=dummy SDL_AUDIO_DRIVER=dummy)  # the sound cut
  sink=""
  if [ "$sound" = sink ]; then
    sink="btremu_matrix_$$_$(date +%s)"
    if module="$(sink_open "$sink")"; then
      audio=(PULSE_SINK="$sink" PIPEWIRE_REMOTE=btremu-none SDL_AUDIODRIVER=pulseaudio SDL_AUDIO_DRIVER=pulseaudio)  # only the pulse server's own clients reach the sink
      note "sound: into the null sink $sink (module $module), the default sink $(pactl get-default-sink 2>/dev/null)"
    else
      module=""; sink=""; note "sound: cut (no null sink: pactl failed, or loading it moved the default sink)"
    fi
  fi
  start=$(date +%s)
  env "${audio[@]}" ALSA_CONFIG_PATH="$out/alsa-null.conf" BTREMU_RENDER_GPU_TIME=1 BTREMU_RENDER_DEBUG=1 BTREMU_MATRIX_ROM="$rom" \
    gamescope --backend headless -W 1280 -H 800 -w 1280 -h 800 -r "$refresh" -- "$dir/inner.sh" > "$dir/run.log" 2>&1 &
  headless=$!
  game=""; display=""
  for _ in $(seq 1 300); do  # every 0.2 s for 60 s: an emulator that exits within a second is still seen
    for pid in $(descendants "$headless"); do
      [ -z "$display" ] && display="$(tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null | sed -n 's/^GAMESCOPE_WAYLAND_DISPLAY=//p')"
      [ "$(cat "/proc/$pid/comm" 2>/dev/null)" = btremu-btrc ] && game=$pid
    done
    [ -n "$game" ] && break
    kill -0 "$headless" 2>/dev/null || break
    sleep 0.2
  done
  [ -n "$game" ] && note "btremu-btrc: pid $game after $(( $(date +%s) - start )) s" || note "btremu-btrc: never started"
  for _ in $(seq 1 100); do  # the emulator's argv the moment it appears, before any wait
    [ -n "$game" ] || break
    record_argv "$(leaf_of "$game")"
    [ -s "$dir/cmdline" ] && break
    kill -0 "$game" 2>/dev/null || break
    sleep 0.1
  done
  sampler=""
  [ -n "$counter" ] && [ -n "$game" ] && { counter_samples > "$dir/counter.log" 2>&1 & sampler=$!; }

  first=""
  for wait in $waits; do
    while [ $(( $(date +%s) - start )) -lt "$wait" ]; do
      if [ -z "$first" ] && grep -q 'btremu-compose: first frame' "$dir/run.log" 2>/dev/null; then first=$(( $(date +%s) - start )); note "first frame: after $first s"; fi
      sleep 1
    done
    running=no; [ -n "$game" ] && kill -0 "$game" 2>/dev/null && running=yes
    shot="$dir/at-$wait.png"
    [ -n "$display" ] && GAMESCOPE_WAYLAND_DISPLAY="$display" timeout 20 gamescopectl screenshot "$shot" > /dev/null 2>&1
    for _ in $(seq 1 10); do [ -s "$shot" ] && break; sleep 1; done
    leaf="$(leaf_of "$game")"; record_argv "$leaf"
    io=""; [ -n "$leaf" ] && io="$(cat "/proc/$leaf/comm" 2>/dev/null) state $(awk '{print $3}' "/proc/$leaf/stat" 2>/dev/null), read $(( $(sed -n 's/^rchar: //p' "/proc/$leaf/io" 2>/dev/null || echo 0) / 1048576 )) MB, cpu $(ps -o pcpu= -p "$leaf" 2>/dev/null | tr -d ' ')%"
    note "t=$wait running=$running shot=$([ -s "$shot" ] && echo yes || echo no) $io"
    [ -n "$leaf" ] && note "  $(threads "$leaf"), disk read $(( $(sed -n 's/^read_bytes: //p' "/proc/$leaf/io" 2>/dev/null || echo 0) / 1048576 )) MB"
    [ -n "$sink" ] && note "  $(sound_line)"
  done
  leaf="$(leaf_of "$game")"; record_argv "$leaf"
  [ -s "$dir/cmdline" ] || note "argv: the emulator was never seen"
  [ -n "$leaf" ] && { tr '\0' '\n' < "/proc/$leaf/environ" | grep '^BTREMU_RENDER_' | sort; } > "$dir/render-env" 2>/dev/null
  [ -n "$leaf" ] && note "emulator: $(cat "/proc/$leaf/comm" 2>/dev/null) pid $leaf, $(ps -o pcpu=,rss= -p "$leaf" 2>/dev/null | awk '{printf "%s%% cpu, %d MB", $1, $2/1024}')"

  if [ -n "$game" ] && kill -0 "$game" 2>/dev/null; then
    kill -TERM "$game"
    for _ in $(seq 1 40); do kill -0 "$game" 2>/dev/null || break; sleep 0.5; done
    kill -0 "$game" 2>/dev/null && note "quit: btremu-btrc still running 20 s after SIGTERM" || note "quit: clean"
  else
    note "quit: btremu-btrc had already exited"
  fi
  for _ in $(seq 1 20); do kill -0 "$headless" 2>/dev/null || break; sleep 0.5; done
  if kill -0 "$headless" 2>/dev/null; then  # the private gamescope outlived its game: stop what is left of this case
    for pid in $(descendants "$headless"); do kill -TERM "$pid" 2>/dev/null; done
    kill -TERM "$headless" 2>/dev/null; sleep 3
    for pid in $(descendants "$headless") "$headless"; do kill -0 "$pid" 2>/dev/null && kill -KILL "$pid" 2>/dev/null; done
    note "cleanup: the private gamescope had to be stopped"
  fi
  orphans=""  # started by this case (they carry its BTREMU_MATRIX_ROM) and outlived it; anyone else's are left alone
  for pid in $(comm -13 <(echo "$before") <(emulator_pids)); do
    tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null | grep -q '^BTREMU_MATRIX_ROM=' && orphans="$orphans $pid"
  done
  if [ -n "$orphans" ]; then
    note "cleanup: orphans $(for pid in $orphans; do printf '%s(%s) ' "$pid" "$(cat "/proc/$pid/comm" 2>/dev/null)"; done)"
    for pid in $orphans; do kill -TERM "$pid" 2>/dev/null; done; sleep 2
    for pid in $orphans; do kill -0 "$pid" 2>/dev/null && kill -KILL "$pid" 2>/dev/null; done
  fi
  if [ -n "$sampler" ]; then
    kill -TERM "$sampler" 2>/dev/null; wait "$sampler" 2>/dev/null
    note "$(counter_rate $(( (start + ${waits%% *}) * 1000 )))"
  fi
  [ -n "$module" ] && { sink_close; note "sound: the null sink unloaded, the default sink $(pactl get-default-sink 2>/dev/null)"; }
  if [ "$emulator" = dolphin ]; then  # Dolphin's frame logs, written only while the performance overlay is on
    for log in render_times vblank_times; do
      file="$state/dolphin/dolphin-user/Logs/$log.txt"
      [ "$file" -nt "$dir/inner.sh" ] || continue
      cp "$file" "$dir/$log.txt"
      note "$log: $(awk '{ value[NR] = $1; total += $1 } END { for (line = int(NR / 2) + 1; line <= NR; line++) { late += value[line]; count++ } if (total > 0 && late > 0) printf "%d lines, %.2f per second overall, %.2f per second in the second half", NR, 1000 * NR / total, 1000 * count / late }' "$file")"
    done
  fi
  grep -a -o 'btremu-renderer: [0-9]* frames in .* max[^m]*' "$dir/run.log" | sed 's/^btremu-renderer: /rate: /' | awk 'NR % 5 == 1' | head -12 >> "$dir/result"  # every tenth second: frame rate, longest gap, the composition's CPU and GPU cost
  grep -a -E 'btremu-compose: first frame|btremu:|error|Error|fatal|Fatal' "$dir/run.log" | grep -v -i 'fontconfig' | head -12 | sed 's/^/log: /' >> "$dir/result"
  { echo "== $name"; cat "$dir/result"; } >> "$out/summary"
  sleep 3
done < "$cases"
date > "$out/done"
