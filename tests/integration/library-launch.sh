#!/usr/bin/env bash
# Verify both launch paths with the pinned SNES_09 test ROM and a real BTREmu bundle.
set -euo pipefail
cli="$1"; assets="$2"; rom="$3"; target="$4"
project="$(cd "$(dirname "$0")/../.." && pwd -P)"
work="$(mktemp -d "${TMPDIR:-/tmp}/btremu-library.XXXXXXXX")"
export HOME="$work/home" BTREMU_HOME="$work/settings" BTREMU_ROOT="$work/library"
export BTREMU_TARGET="$target" BTREMU_SOURCE_ROOT="$project/resources" BTREMU_ASSET_ROOT="$assets"
export XDG_CONFIG_HOME="$HOME/config" XDG_CACHE_HOME="$HOME/cache" XDG_DATA_HOME="$HOME/data"
mkdir -p "$HOME" "$BTREMU_HOME" "$BTREMU_ROOT/roms/snes/Sub"
cp "$rom" "$BTREMU_ROOT/roms/snes/Sub/SNES_09.sfc"
cd "$project"
"$cli" library --list > "$work/list"
grep -F $'snes\tSNES_09\tsnes/Sub/SNES_09.sfc\t' "$work/list"
if [[ -n ${5:-} ]]; then BTREMU_QA_REPORT="$work/library-qa.json" "$5"; fi
"$cli" settings put visual.bezels false
test "$("$cli" settings get visual.bezels)" = false
"$cli" settings undo
test "$("$cli" settings get visual.bezels)" = true
"$cli" settings put visual.bezels false
"$cli" settings reset
"$cli" settings undo
test "$("$cli" settings get visual.bezels)" = false
"$cli" settings reset
"$cli" launch --system snes --library-game snes/Sub/SNES_09.sfc --print-plan > "$work/indexed.json"
"$cli" launch retroarch --system snes --core snes9x --rom Sub/SNES_09.sfc --print-plan > "$work/direct.json"
python3 - "$work" <<'PY'
import json
from pathlib import Path
import sys

work = Path(sys.argv[1])
indexed = json.loads((work / 'indexed.json').read_text())
direct = json.loads((work / 'direct.json').read_text())
assert not indexed['error'] and not direct['error']
assert (indexed['system'], indexed['emulator'], indexed['core']) == ('snes', 'retroarch', 'snes9x')
assert indexed['argv'] == direct['argv'] and Path(indexed['argv'][0]).is_file()
assert Path(indexed['rom']).samefile(work / 'library/roms/snes/Sub/SNES_09.sfc')
assert indexed['rom'] in indexed['argv']
assert any('snes9x_libretro' in arg and Path(arg).is_file() for arg in indexed['argv'])
PY
mv "$BTREMU_ROOT/roms/snes/Sub/SNES_09.sfc" "$work/removed.sfc"
if "$cli" launch --system snes --library-game snes/Sub/SNES_09.sfc --print-plan > "$work/stale.json" 2> "$work/stale.err"; then
  echo "BTREmu accepted a stale library selection" >&2
  exit 1
fi
grep -Fq 'no compatible game' "$work/stale.err"
echo "Library and direct launch plans match. Evidence in $work"
