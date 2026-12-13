# Steam Input Binding Icons

These PNGs are BTREmu-owned raster derivatives of icons from the official
[Lucide](https://github.com/lucide-icons/lucide) repository at commit
`b442632ee6fe6250bf24fef026e44244a33812c9`.

Each upstream 24px SVG was rendered on a transparent canvas, scaled to 192px,
centered in a 256x256 PNG, converted to a white stroke, and stripped of
nonessential metadata. No RetroDECK artwork is copied.

`src/tools/render-icons.sh` is that recipe (bash, curl and ImageMagick):
it renders every row below whose source is a backticked Lucide name, from the
commit above. `render-icons.sh --check` re-renders them all into a scratch
directory and requires each committed file to match at RMSE 0; a new icon is a
new row plus `render-icons.sh resources/input/steam/icons btremu-<name>.png`.

The Wii controller-mode icons use original BTREmu-owned 24px line drawings. They
follow the same 2px rounded white stroke and the same 192px-on-256px raster
pipeline as the Lucide derivatives.

| BTREmu file | Lucide source icon |
| --- | --- |
| `btremu-aspect.png` | `ratio` |
| `btremu-back.png` | `undo-2` |
| `btremu-bezel-toggle.png` | `square-dashed` |
| `btremu-bezel.png` | `picture-in-picture-2` |
| `btremu-classic-controller.png` | Original BTREmu Classic Controller line drawing |
| `btremu-close.png` | `circle-x` |
| `btremu-confirm.png` | `circle-check-big` |
| `btremu-controller.png` | `gamepad-2` |
| `btremu-down.png` | `circle-arrow-down` |
| `btremu-fast-forward.png` | `fast-forward` |
| `btremu-fit.png` | `scaling` |
| `btremu-fullscreen.png` | `scan` |
| `btremu-gamecube-controller.png` | Original BTREmu GameCube Controller line drawing |
| `btremu-load.png` | `folder-down` |
| `btremu-menu.png` | `menu` |
| `btremu-next.png` | `circle-chevron-right` |
| `btremu-open.png` | `folder-open` |
| `btremu-pause.png` | `circle-pause` |
| `btremu-players.png` | `users` |
| `btremu-previous.png` | `circle-chevron-left` |
| `btremu-quit.png` | `power` |
| `btremu-reset.png` | `rotate-ccw` |
| `btremu-restart.png` | `refresh-cw` |
| `btremu-rewind.png` | `rewind` |
| `btremu-save.png` | `save` |
| `btremu-scale.png` | `zoom-in` |
| `btremu-screenshot.png` | `camera` |
| `btremu-settings.png` | `settings` |
| `btremu-shader-toggle.png` | `wand-sparkles` |
| `btremu-shader.png` | `sparkles` |
| `btremu-swap.png` | `arrow-left-right` |
| `btremu-up.png` | `circle-arrow-up` |
| `btremu-wiimote-nunchuk.png` | Original BTREmu Wiimote and Nunchuk line drawing |
| `btremu-wiimote.png` | Original BTREmu Wiimote line drawing |

Lucide is distributed under the ISC license, with the upstream Feather-derived
subset covered by MIT. The complete upstream notice is preserved in
`LICENSE.lucide.txt`.
