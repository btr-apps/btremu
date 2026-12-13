# BTREmu

A declarative, Nix-built emulation environment for the Steam Deck, Linux desktops and macOS. It compiles ES-DE configs, emulator profiles and launch plans from one JSON resource tree, and builds every emulator, libretro core, RetroArch, ES-DE and its own shader and bezel renderer from pinned Nix flakes.

Source: https://github.com/btr-apps/btremu

## Targets

| Target | System | Scope |
| --- | --- | --- |
| `linux-desktop` | `x86_64-linux` | ES-DE, RetroArch (13 cores), Azahar, Cemu, Dolphin, Flycast, melonDS, PCSX2, PPSSPP, Ryujinx |
| `steam-deck` | `x86_64-linux` | Self-contained bubblewrap release tarball (no Nix or FUSE on the Deck) |
| `macos` | `aarch64-darwin` | CLI, contract tests, bezel tools, RetroArch, Dolphin, Azahar, Ryujinx |

## Build and test

```sh
btrc-build task steam-cli    # link the pinned Steam BTRC package at build/steam-cli (once)
btrc-build                   # btremu CLI, contract runner and btremu-ui into build/bin
btrc-build task bezel-tree   # pinned Mega Bezel shaders for the contracts
btrc-build task contracts    # contract tests against resources/
btrc-build task bundle       # composed bundle (CLI, ES-DE, emulators) at build/nix/result
btrc-build task nix-check    # every flake check for this system
```

Emulator derivations compile committed C outputs (`src/renderer/loader/generated`, `src/renderer/retroarch/generated`); refresh them with `.github/ci/generated.sh`.

## Usage

```sh
btremu build configs --target linux-desktop [--output DIR]
btremu prepare --target linux-desktop
btremu launch retroarch --system gb --core gambatte --rom "Tetris (World) (Rev 1).zip"
btremu settings put visual.systems.gbc.bezel_variant berry
btremu doctor --target linux-desktop
```

Settings resolve in order: `resources/settings/defaults.json`, `resources/targets/<target>.json`, `$BTREMU_HOME/btremu.json`, `$BTREMU_HOME/overrides/**/*.json`, `--settings-json`. The library root defaults to `~/Drive/media/Games/Emulation` (`$BTREMU_ROOT`); per-machine state lives in `~/.cache/btremu` on Linux and `~/Library/Caches/BTREmu` on macOS.

## Steam Deck release

```sh
nix build .#release --out-link build/release
sh build/release/install.sh install build/release/BTREmu-x86_64.tar.zst
DECK_HOST=deck tests/deck/deploy.sh install
```

## Licensing

BTREmu's own code is [MIT licensed](LICENSE). Emulators, patches and artwork keep their own licences, listed in [resources/LICENSES.md](resources/LICENSES.md) and [resources/assets/NOTICE.md](resources/assets/NOTICE.md). Personal-installation outputs (`bezel-layers`, `visual-assets`, `asset-root`, `btremu`, `default`, `release`, `release-tree`) contain locally generated artwork and must not be published to GitHub Releases or a public Nix cache.
