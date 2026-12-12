# Semu's UI as prefabs

Semu has two UI surfaces with different runtimes:

- **semu-ui** (`src/ui`, `ui/*.ui.toml`): a btrc app with the full stdlib. It can mount stdlib prefabs directly.
- **The in-game overlay** (`src/renderer/renderer_menu*.btrc`, `renderer_post_ui.btrc`): compiled `--no-stdlib` into `libsemurenderer`, which runs inside the emulator's process on its render thread. It has no btrc runtime, no `StateCell`, no native views. Its parts can only be drawn, by the renderer's own GL path. Here a prefab can only be a compiled description: a layout and a draw list computed ahead, bound by index to a plain C record.

Every prefab below names its props (bindable, set only when they change), slots, commands (from `SemuActions` / `Library.Core.Commands`), and which parts are native and which are drawn.

## Data sources (index-bound)

| Source | Row | Backing |
|---|---|---|
| `library.games` | one game: `title`, `system`, `art` (tile offset), `aspect`, `last_played`, `has_state` | the library index (audit item 10): a mapped columnar file, row `i` read in O(1), no per-row strings built |
| `library.systems` | one system: `id`, `label`, `count` | the same index's system table |
| `state.slots` | one slot: `slot`, `exists`, `saved_at`, `thumb` (pool slot) | the save-state RAM cache (audit item 8) |
| `menu.rows` | one overlay row: `label`, `value`, `kind` (action, value, toggle) | `RendererPostUiState.actions` and the variants catalog, already fixed arrays |

A view binds a source and a prefab; it asks for rows `[first, last)` and recycles slots as `index mod ring`.

## semu-ui prefabs

### GameCard (repeated: the library gallery)
- Props: `title` (string), `system` (string), `art` (texture slot or none), `aspect` (number), `selected` (bool), `has_state` (bool), `last_played` (string).
- Slots: none.
- Commands: `game.launch` (primary), `game.context` (context action: opens GameActions for this index).
- Native: focus ring and accessibility element (button role, label = title + system).
- Drawn: art tile, title band, system chip, resume dot. One instanced batch for every visible card.

### SystemChip (repeated: library filter row, card corner)
- Props: `label`, `count` (int), `active` (bool).
- Commands: `library.filter`.
- Native: segmented control on platforms that have one. Drawn: in themed mode.

### SaveSlotCard (repeated: Save States sheet)
- Props: `slot` (int), `exists` (bool), `saved_at` (string), `thumb` (texture slot).
- Commands: `state.load`, `state.save`, `state.delete` (all with the slot index).
- Native: buttons. Drawn: the thumbnail.

### GameActions (composite: modal for one game)
- Props: `title`, `emulator` (choice), `shader` (choice), `bezel` (choice), `mods_enabled` (bool).
- Slots: `extra` (per-system rows).
- Commands: `game.launch`, `state.load`, `visual.shader.select`, `visual.bezel.select`, `game.mods.toggle`.
- Native: the form (inspector prefab). Drawn: none.

### SettingsSheet (composite: modal)
- Props: `crt_shaders`, `bezels`, `placement` (choice), `performance_overlay`, `roms`, `bios`, `p1_layout` (choice), `theme` (choice).
- Commands: `settings.apply`, `settings.revert`.
- Native: the form. Drawn: none.

### Hud (composite: gameplay top bar)
- Props: `fps` (number, from the renderer's frame timing, never a literal), `slot` (int), `fast_forward` (bool), `menu_open` (bool).
- Slots: `trailing`.
- Commands: `quick_menu.toggle`, `state.save`, `state.load`, `emu.fast_forward`, `settings.open`.
- Native: toolbar buttons and toggle. Drawn: the FPS readout (mono digits), redrawn only when `fps` changes.

## In-game overlay prefabs (drawn only, inside the renderer)

### MenuRow (repeated: the overlay menu, up to 14 rows)
- Props: `label`, `value`, `selected` (bool), `kind` (action, value, toggle).
- Commands: the row's `SemuActions` id (`visual.bezel.next`, `state.save`, ...).
- Drawn: one quad per glyph from a glyph atlas, plus the selection bar. Today it is a CPU raster of the whole menu (`renderer_menu_raster.btrc`); the prefab form is a fixed-capacity instance buffer, one record per row, where a bind rewrites only the row that changed.

### Toast (single, reused)
- Props: `text`, `until_ms`, `loading` (bool).
- Drawn: one band; the text as glyph instances.

### RadialChoice (repeated: the Wii-pointer radial)
- Props: `label`, `angle`, `selected`.
- Commands: the choice's action id.
- Drawn only.

### Cursor (single)
- Props: `x`, `y`, `visible`.
- Drawn: one quad from its own texture (audit G6 asks to split it from the menu texture).

## What the stdlib prefab API has to cover for Semu

- semu-ui: `GameCard` and `SaveSlotCard` need the virtualized gallery (B3) with an index-bound source and a texture-slot prop type (art and thumbnails come from a residency pool, B6, not from a path string).
- The overlay: the renderer cannot call the stdlib. It needs prefab templates compiled ahead into plain C data (a row layout and a glyph-instance draw list) that a `--no-stdlib` module can fill by index. If the prefab compiler can emit that, the overlay uses the same `MenuRow`/`Toast` definitions as semu-ui; if it cannot, that is the gap.
