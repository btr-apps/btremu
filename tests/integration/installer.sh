#!/bin/sh
# Contract for src/tools/install.sh: digest gate, digest-named releases,
# stable launcher symlinks, one previous release, rollback, pruning.
set -eu
work="${TMPDIR:-/tmp}/btremu-installer"
chmod -R u+w "$work" 2>/dev/null || true; rm -rf "$work"  # earlier runs leave read-only store fixtures
mkdir -p "$work/home" "$work/src"
export HOME="$work/home" BTREMU_INSTALL_ROOT="$work/root"
installer="${INSTALLER:?path to install.sh}"

release() {  # release NAME VERSION: build a tiny fake release tarball
  dir="$work/src/$1"
  mkdir -p "$dir/bin" "$dir/nix/store/x-$1"; printf %s "$1" > "$dir/nix/store/x-$1/data"
  printf '%s\n' "$2" > "$dir/VERSION"
  printf '#!/bin/sh\necho %s\n' "$1" > "$dir/bin/btremu-deck"
  printf '#!/bin/sh\necho cli-%s\n' "$1" > "$dir/bin/btremu-deck-cli"
  chmod +x "$dir/bin/"*
  tar -C "$dir" -cf - . | zstd -q -o "$work/$1.tar.zst"
  (cd "$work" && sha256sum "$1.tar.zst" > "$1.tar.zst.sha256")
}

release one 1
release two 2

if sh "$installer" install "$work/one.tar.zst" >/dev/null 2>&1; then :; else echo "install one failed" >&2; exit 1; fi
[ "$("$work/root/bin/btremu-deck")" = "one" ] || { echo "stable launcher does not run release one" >&2; exit 1; }
[ -f "$HOME/.local/share/applications/btremu.desktop" ] || { echo "desktop entry missing" >&2; exit 1; }

cp "$work/two.tar.zst" "$work/bad.tar.zst"; cp "$work/two.tar.zst.sha256" "$work/bad.tar.zst.sha256"
printf 'x' >> "$work/bad.tar.zst"
if sh "$installer" install "$work/bad.tar.zst" >/dev/null 2>&1; then echo "corrupt artifact was accepted" >&2; exit 1; fi
[ "$("$work/root/bin/btremu-deck")" = "one" ] || { echo "corrupt install changed current" >&2; exit 1; }

sh "$installer" install "$work/two.tar.zst" >/dev/null
[ "$("$work/root/bin/btremu-deck")" = "two" ] || { echo "current is not release two" >&2; exit 1; }
[ "$(cat "$(readlink "$work/root/previous")/VERSION")" = "1" ] || { echo "previous is not release one" >&2; exit 1; }

sh "$installer" rollback >/dev/null
[ "$("$work/root/bin/btremu-deck")" = "one" ] || { echo "rollback did not restore release one" >&2; exit 1; }
sh "$installer" rollback >/dev/null
[ "$("$work/root/bin/btremu-deck")" = "two" ] || { echo "second rollback did not return to two" >&2; exit 1; }

release three 3
sh "$installer" install "$work/three.tar.zst" >/dev/null
count="$(find "$work/root/releases" -mindepth 1 -maxdepth 1 -type d | wc -l)"
[ "$count" -eq 2 ] || { echo "expected two retained releases, found $count" >&2; exit 1; }
sh "$installer" status | grep -q 'version: 3' || { echo "status does not report version 3" >&2; exit 1; }

delta() {  # delta NAME VERSION CARRIED NEEDED...: a release tree carrying CARRIED, needing NEEDED (store path names)
  dir="$work/src/$1"; name="$1"; version="$2"; carried="$3"; shift 3
  mkdir -p "$dir/bin" "$dir/nix/store/$carried"; printf %s "$carried" > "$dir/nix/store/$carried/data"
  printf '%s\n' "$version" > "$dir/VERSION"
  printf '#!/bin/sh\necho %s\n' "$name" > "$dir/bin/btremu-deck"
  printf '#!/bin/sh\necho cli-%s\n' "$name" > "$dir/bin/btremu-deck-cli"
  chmod +x "$dir/bin/"*
  printf '%s\n' "$@" | sort > "$dir/store-paths"
  chmod a-w "$dir/nix/store/$carried"  # store paths arrive read-only
  tar -C "$dir" -cf - . | zstd -q -o "$work/$name.delta.tar.zst"
  (cd "$work" && sha256sum "$name.delta.tar.zst" > "$name.delta.tar.zst.sha256")
}

delta four 4 x-four x-three x-four
sh "$installer" install-delta "$work/four.delta.tar.zst" >/dev/null || { echo "install-delta four failed" >&2; exit 1; }
[ "$("$work/root/bin/btremu-deck")" = "four" ] || { echo "delta four is not current" >&2; exit 1; }
[ "$(stat -c %i "$work/root/current/nix/store/x-three/data" 2>/dev/null || stat -f %i "$work/root/current/nix/store/x-three/data")" = "$(stat -c %i "$work/root/previous/nix/store/x-three/data" 2>/dev/null || stat -f %i "$work/root/previous/nix/store/x-three/data")" ] \
  || { echo "a shared store path was copied, not hard-linked from the current release" >&2; exit 1; }

cp "$work/four.delta.tar.zst" "$work/torn.delta.tar.zst"; cp "$work/four.delta.tar.zst.sha256" "$work/torn.delta.tar.zst.sha256"
printf 'x' >> "$work/torn.delta.tar.zst"
if sh "$installer" install-delta "$work/torn.delta.tar.zst" >/dev/null 2>&1; then echo "corrupt delta was accepted" >&2; exit 1; fi

delta five 5 x-five x-five x-nowhere
if sh "$installer" install-delta "$work/five.delta.tar.zst" >/dev/null 2>&1; then echo "a delta needing a path nobody has was accepted" >&2; exit 1; fi
[ "$("$work/root/bin/btremu-deck")" = "four" ] || { echo "a refused delta changed current" >&2; exit 1; }

delta six 6 x-six x-four x-six
sh "$installer" install-delta "$work/six.delta.tar.zst" >/dev/null || { echo "install-delta six failed" >&2; exit 1; }
[ "$("$work/root/bin/btremu-deck")" = "six" ] || { echo "delta six is not current" >&2; exit 1; }
count="$(find "$work/root/releases" -mindepth 1 -maxdepth 1 -type d | wc -l)"
[ "$count" -eq 2 ] || { echo "read-only store paths blocked pruning: $count releases kept" >&2; exit 1; }

dir="$work/src/seven"  # the same store as six, new launchers: a fixed tree must not reuse six
mkdir -p "$dir/bin"; printf '7\n' > "$dir/VERSION"; printf 'x-four\nx-six\n' > "$dir/store-paths"
printf '#!/bin/sh\necho seven\n' > "$dir/bin/btremu-deck"; printf '#!/bin/sh\necho cli-seven\n' > "$dir/bin/btremu-deck-cli"; chmod +x "$dir/bin/"*
tar -C "$work/src/seven" -cf - . | zstd -q -f -o "$work/seven.delta.tar.zst"; (cd "$work" && sha256sum seven.delta.tar.zst > seven.delta.tar.zst.sha256)
sh "$installer" install-delta "$work/seven.delta.tar.zst" >/dev/null || { echo "install-delta seven failed" >&2; exit 1; }
[ "$("$work/root/bin/btremu-deck")" = "seven" ] || { echo "a delta with the same store but new launchers reused the old release" >&2; exit 1; }

steam() {  # steam NAME VERSION: a release whose CLI writes down what it is asked, and refuses while "Steam runs"
  dir="$work/src/$1"
  mkdir -p "$dir/bin" "$dir/nix/store/x-$1"; printf %s "$1" > "$dir/nix/store/x-$1/data"
  printf '%s\n' "$2" > "$dir/VERSION"
  printf '#!/bin/sh\necho %s\n' "$1" > "$dir/bin/btremu-deck"
  printf '#!/bin/sh\n[ ! -e "%s/steam-runs" ] || exit 1\necho "$*" >> "%s/asked"\n' "$work" "$work" > "$dir/bin/btremu-deck-cli"
  chmod +x "$dir/bin/"*
  tar -C "$dir" -cf - . | zstd -q -o "$work/$1.tar.zst"
  (cd "$work" && sha256sum "$1.tar.zst" > "$1.tar.zst.sha256")
}
steam eight 8
touch "$work/steam-runs"
said="$(sh "$installer" install "$work/eight.tar.zst")"
case "$said" in *"quit Steam, then run"*) ;; *) echo "with Steam running the Steam steps were not left to the owner" >&2; exit 1 ;; esac
[ ! -e "$work/asked" ] || { echo "with Steam running a Steam step was done all the same" >&2; exit 1; }
rm "$work/steam-runs"
steam nine 9
said="$(sh "$installer" install "$work/nine.tar.zst")"
[ "$(cat "$work/asked")" = "steam shortcuts
steam input" ] || { echo "with Steam closed the installer did not do the shortcut and then the controller profile" >&2; exit 1; }
case "$said" in *"added to Steam"*) ;; *) echo "the installer did not say that it added BTREmu to Steam" >&2; exit 1 ;; esac
echo "installer: pass"
