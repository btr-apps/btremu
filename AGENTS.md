# BTREmu

Declarative emulation environment in BTRC: the `btremu` CLI emits ES-DE configs, emulator profiles and launch plans from `resources/`, and Nix builds the emulators, cores, ES-DE and the renderer (`src/renderer`).

- Layout: `src/` CLI, renderer, launch supervisor, `src/ui/` prototype shell, `src/tools/` installer and cache scripts; `resources/` systems, emulators (each a pinned flake with its patches), input, bezels, assets, settings; `nix/` flake modules and the ES-DE flake; `tests/` contracts, integration, visual and Deck harnesses; `.github/ci/` CI scripts and cache targets.
- Build: `btrc-build task steam-cli` once, then `btrc-build`. Tests: `btrc-build task bezel-tree` then `btrc-build task contracts`; `btrc-build test` for the UI tests; `btrc-build task nix-check` for flake checks.
- `~/Drive/media/Games/Emulation` (ROMs, BIOS, keys, firmware, saves) is read-only.
- Emulator-native files are compiled output; hand-edit only BTREmu-owned files.
- After changing `src/renderer`, regenerate the committed C with `.github/ci/generated.sh`.
- Never commit ROMs, BIOS, keys or unreviewed media (`tests/integration/repository-content.sh HEAD`). Personal-installation outputs never go to a public cache or GitHub Releases.
