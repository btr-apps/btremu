# Semu

A declarative, Nix-built emulation environment that compiles ES-DE configs, emulator profiles, and launch plans from one JSON config tree.

Semu is written in BTRC and builds every emulator, libretro core, RetroArch, ES-DE, and its OpenGL shader/bezel renderer from pinned per-component Nix flakes (`allowSubstitutes = false`). One shared renderer (`libsemurenderer` for hooked emulators like RetroArch and PCSX2, plus `libsemupreload.so` for Flycast, PPSSPP, and Dolphin) drives shaders and Mega Bezel layouts across systems, with live variant switching from `semu settings` or the in-ES-DE `SEMU SETTINGS` menu. A `real-cores` check boots each RetroArch core and loads saved states from the prior lock so save-breaking core updates fail before shipping.

## Targets

| Target | System | Scope |
| --- | --- | --- |
| `linux-desktop` | `x86_64-linux` | Full NixOS bundle: ES-DE, RetroArch (13 cores), Azahar, Cemu, Dolphin, Flycast, melonDS, PCSX2, PPSSPP, Ryujinx |
| `steam-deck` | `x86_64-linux` | Self-contained bubblewrap release tarball for physical Steam Deck (no Nix or FUSE required on the Deck) |
| `macos` | `aarch64-darwin` | CLI, contract tests, bezel tools, offscreen CGL renderer checks, plus RetroArch, Dolphin, Azahar, and Ryujinx (GameController input; evdev is idle) |

Windows is declared `"planned"` in flake metadata and is not yet supported.

`semu-ui` (`ui/*.ui.toml`, `src/ui`) is a design prototype of a Semu-owned library and gameplay shell. Nothing runs behind it yet: it launches, saves and loads no game. ES-DE is the library until it is built on the library index and recyclable prefabs (`src/ui/prefabs.md`).

## Build and test

`make` uses the flake's pinned `btrcpy` if none is on `PATH` and links the external `Steam` BTRC package (`schiffy91/steam-cli`) into `build/steam-cli`.

```sh
make build      # transpile and compile the semu CLI at build/semu
make test       # link Mega Bezel shaders, run repository checks and contract tests
make configs    # emit ES-DE documents and emulator profiles into build/targets/<target>
make nix        # build the composed bundle (CLI, ES-DE, emulators) at build/nix/result
make nix-check  # build and run every flake check for this system
make doctor     # print resolved paths and missing assets
```

Emulator derivations do not depend on `btrcpy`; they compile committed C outputs (`src/renderer/loader/generated` and `src/renderer/retroarch/generated`, verified by `generated-c` and refreshed via `ci/generated.sh`).

## Usage

```sh
semu build configs --target linux-desktop [--output DIR]
semu prepare --target linux-desktop [--es-de-home DIR]
semu launch retroarch --system gb --core gambatte --rom "Tetris (World) (Rev 1).zip"
semu doctor --target linux-desktop
semu settings put visual.systems.gbc.bezel_variant berry
semu settings put visual.bezels false
semu mods list [--json] [--roms] | layout | init | repair
semu bezel resolve | emit | edit [--port 8765]
semu migrate --dry-run
semu steam shortcuts [--steam-root DIR] [--force] | status
```

`semu launch` regenerates the emulator's profile under the state root and watches gamepads for Start+Select within 250 ms to terminate the process group and return to ES-DE. Settings resolve in order: `config/settings/defaults.json` < `config/targets/<target>.json` < `$SEMU_HOME/semu.json` < `$SEMU_HOME/overrides/**/*.json` < `--settings-json`.

## Library layout

All user data lives under one library root (`paths.root`, defaulting to `~/Drive/media/Games/Emulation`, overridable with `$SEMU_ROOT`):

```text
roms/<system>/          game ROMs
media/<system>/         ES-DE scraped art
gamelists/ themes/ collections/
bios/                   firmware and keys (RetroArch system files, ps2, wiiu, switch, n3ds, nds, dc)
mods/<emulator>/        texture packs and mods
saves/<emulator>/       saves (RetroArch under saves/retroarch/<core>)
states/<emulator>/      save states
screenshots/
settings/<target>/      per-target semu.json
```

Per-machine emulator state, shader caches, logs, and generated ES-DE homes live in disposable `paths.state_root` (`~/.cache/semu` on Linux, `~/Library/Caches/Semu` on macOS) with save and ES-DE folders linked back into the library.

## Steam Deck release and LAN cache

```sh
nix build .#release --out-link build/release
sh build/release/install.sh install build/release/Semu-x86_64.tar.zst
sh build/release/install.sh rollback
DECK_HOST=deck tests/deck/deploy.sh install
```

On the Deck, `~/Applications/Semu/bin/semu-deck` launches ES-DE with the bundled Nix store mounted read-only at `/nix` via bubblewrap; `semu-deck-cli` invokes the CLI. For multi-machine setups without a public cache, run `make cache` (cleared code attrs) or `make cache-all` (adds local bundle and Deck release) and `make cache-serve` (`PORT=8080`).

## Licensing and repository rules

Semu-owned code is [MIT licensed](LICENSE). Third-party emulators, patches, and artwork keep separate licences documented in [packaging/LICENSES.md](packaging/LICENSES.md) and [config/assets/NOTICE.md](config/assets/NOTICE.md).

Personal-installation outputs (`bezel-layers`, `visual-assets`, `asset-root`, `semu`, `default`, `release`, `release-tree`) contain locally generated artwork and are not cleared for public redistribution. Build and deploy them on your own machines or LAN cache, never to GitHub Releases or a public Nix cache. Keep ROMs, BIOS, keys, and unreviewed media outside Git (`tests/integration/repository-content.sh HEAD`). Hardware observations and contracts live in `PLAN.md`; open work is tracked in [GitHub issues](https://github.com/schiffy91/semu/issues).
