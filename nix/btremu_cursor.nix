# BTREmu Xcursor theme: the exact 15x15 crosshair from src/renderer/renderer_cursor.btrc at whole
# scales 1 to 8 (15 to 120 px, hotspot 7*scale + scale/2), installed under share/icons/btremu and
# inherited by share/icons/default so X11/Xwayland emulators (Switch, Wii U, standalone melonDS)
# display BTREmu's crosshair instead of the system arrow while keeping blank/hidden cursors blank.
{ lib, stdenv, btrcpy, repositoryRoot }:

let
  rendererRoot = repositoryRoot + "/src/renderer";
  cursorSource = lib.fileset.toSource {
    root = rendererRoot;
    fileset = lib.fileset.unions [
      (rendererRoot + "/cursor_theme.btrc")
      (rendererRoot + "/renderer_cursor.btrc")
      (rendererRoot + "/renderer_abi.btrc")
    ];
  };
  cursorAliases = [
    "left_ptr" "arrow" "top_left_arrow" "pointer" "hand" "hand1" "hand2" "pointing_hand"
    "openhand" "closedhand" "grab" "grabbing" "crosshair" "cross" "tcross" "plus"
    "text" "xterm" "ibeam" "wait" "watch" "progress" "left_ptr_watch" "half-busy"
    "move" "fleur" "all-scroll" "size_all" "not-allowed" "crossed_circle" "forbidden"
    "no-drop" "dnd-none" "context-menu" "help" "question_arrow" "whats_this" "alias"
    "copy" "dnd-copy" "dnd-move" "dnd-link" "cell" "zoom-in" "zoom-out" "vertical-text"
    "col-resize" "row-resize" "ew-resize" "ns-resize" "nesw-resize" "nwse-resize"
    "n-resize" "s-resize" "e-resize" "w-resize" "ne-resize" "nw-resize" "se-resize" "sw-resize"
    "sb_h_double_arrow" "sb_v_double_arrow" "size_hor" "size_ver" "size_bdiag" "size_fdiag"
    "bottom_left_corner" "bottom_right_corner" "top_left_corner" "top_right_corner"
    "bottom_side" "top_side" "left_side" "right_side" "X_cursor" "pirate" "dotbox"
    "draped_box" "center_ptr" "right_ptr" "draft_large" "draft_small" "circle"
    "08e8e1c95fe2fc01f976f1e063a24ccd" "3ecb610c1bf2410f44200f48c40d3599"
    "4498f0e0c1937ffe01fd06f973665830" "9d800788f1b08800ae810202380a0822"
    "e29285e634086352946a0e7090d73106" "c7088f0f3e6c8088236ef8e1e3e70000"
    "fcf1c3c7cd4491d801f1e1c78f100000"
  ];
in
stdenv.mkDerivation {
  pname = "btremu-cursor";
  version = "1";
  src = cursorSource;
  dontConfigure = true;
  allowSubstitutes = false;  # compiled from renderer_cursor.btrc
  nativeBuildInputs = [ btrcpy ];

  buildPhase = ''
    export HOME="$TMPDIR"
    btrcpy cursor_theme.btrc -o cursor_theme.c --strict-imports --no-cache --no-stdlib --no-dce
    $CC -std=c11 -O2 -Wall -Wno-unused-function cursor_theme.c -o cursor_theme
  '';

  installPhase = ''
    mkdir -p "$out/share/icons/btremu/cursors" "$out/share/icons/default"
    ./cursor_theme "$out/share/icons/btremu/cursors/default"
    for alias in ${lib.escapeShellArgs cursorAliases}; do
      ln -s default "$out/share/icons/btremu/cursors/$alias"
    done
    cat > "$out/share/icons/btremu/index.theme" <<'THEME'
[Icon Theme]
Name=BTREmu
Comment=BTREmu touch crosshair cursor
THEME
    cat > "$out/share/icons/default/index.theme" <<'THEME'
[Icon Theme]
Inherits=btremu
THEME
  '';

  meta.description = "BTREmu Xcursor crosshair theme generated from renderer_cursor.btrc";
}
