# Compile the native adaptive BTREmu UI binary (AppKit/Metal on macOS; GTK4/libadwaita + Qt6 on Linux).
# Uses btrc's nixpkgs set on Linux so btrc-gpu, GTK4, libadwaita, and Qt6 share one unified glibc.
{ lib, stdenv, btrcc, nativePlan, btrcGpu, pkg-config, makeWrapper, steamPackage, btremuSource
, gtk4 ? null, glib ? null, libadwaita ? null, wayland ? null, wayland-protocols ? null, wayland-scanner ? null
, libxkbcommon ? null, libglvnd ? null, qt6 ? null }:

let
  repositoryRoot = ../.;
  uiSource = lib.fileset.toSource {
    root = repositoryRoot;
    fileset = lib.fileset.unions [
      (repositoryRoot + "/btrc.toml")
      (repositoryRoot + "/btrc.lock")
      (repositoryRoot + "/goals.toml")
      (lib.fileset.fileFilter (file: file.hasExt "btrc" || file.hasExt "h" || file.hasExt "toml") (repositoryRoot + "/src"))
      # btrc validates every module named in [[native.bindings]], including contract test modules.
      (repositoryRoot + "/tests/contracts/main.btrc")
      (repositoryRoot + "/tests/contracts/spec/input_delivery.btrc")
      (repositoryRoot + "/tests/contracts/spec/input_devices.btrc")
      (repositoryRoot + "/tests/contracts/spec/menu_modal.btrc")
      (repositoryRoot + "/tests/contracts/spec/visual_cycle.btrc")
    ];
  };
  linuxGuiInputs = lib.optionals stdenv.hostPlatform.isLinux [
    gtk4.dev
    glib.dev
    libadwaita.dev
    wayland.dev
    wayland-protocols
    wayland-scanner
    libxkbcommon.dev
    libglvnd.dev
    qt6.qtbase
    qt6.qtwayland
  ];
  allBuildInputs = [ btrcGpu ] ++ linuxGuiInputs;
  gsettingsSchemas = lib.optionalString (stdenv.hostPlatform.isLinux && gtk4 != null)
    "${gtk4}/share/gsettings-schemas/${gtk4.name}/glib-2.0/schemas";
  waylandClientLib = lib.optionalString (stdenv.hostPlatform.isLinux && wayland != null)
    "${wayland}/lib";
in
stdenv.mkDerivation {
  pname = "btremu-ui";
  version = "0.2.0";
  src = uiSource;
  nativeBuildInputs = [ btrcc nativePlan pkg-config makeWrapper ];
  buildInputs = allBuildInputs;
  CPATH = lib.makeSearchPath "include" (map lib.getDev allBuildInputs);
  dontConfigure = true;
  dontWrapQtApps = true;

  buildPhase = ''
    export HOME="$TMPDIR"
    export BTRC_CACHE_DIR="$TMPDIR/btrc-cache"
    export BTRC_STATE_DIR="$TMPDIR/btrc-state"
    export BTRC_PKG_CACHE="$TMPDIR/btrc-packages"
    mkdir -p build/bin build/objects
    ln -s ${steamPackage} build/steam-cli
    btrcc --strict-imports --emit-link-plan btremu-ui.link.json src/ui/Main.btrc -o btremu-ui.c
    btrc-native-plan \
      --plan btremu-ui.link.json \
      --generated-c btremu-ui.c \
      --output build/bin/btremu-ui \
      --object-cache "$PWD/build/objects" \
      --cc ${stdenv.cc}/bin/cc \
      --cxx ${stdenv.cc}/bin/c++ \
      --pkg-config ${pkg-config}/bin/pkg-config \
      --compile-flag=-Wno-tautological-compare ${lib.optionalString stdenv.hostPlatform.isLinux "--compile-flag=-Wno-maybe-uninitialized"} \
      --optimization 2
  '';

  installPhase = ''
    mkdir -p "$out/lib/btremu" "$out/bin"
    install -Dm755 build/bin/btremu-ui "$out/lib/btremu/btremu-ui"
    for shim in build/bin/libbtrc-toolkit-*.so; do
      if [ -f "$shim" ]; then
        install -Dm755 "$shim" "$out/lib/btremu/$(basename "$shim")"
      fi
    done
    makeWrapper "$out/lib/btremu/btremu-ui" "$out/bin/btremu-ui" \
      --set-default BTREMU_PROJECT "${btremuSource}/share/btremu" \
      ${lib.optionalString stdenv.hostPlatform.isLinux ''
        --set-default BTRC_GSETTINGS_SCHEMAS "${gsettingsSchemas}" \
        --set-default BTRC_WAYLAND_CLIENT_LIB "${waylandClientLib}"
      ''}
  '';

  doInstallCheck = true;
  installCheckPhase = ''
    "$out/bin/btremu-ui" --audit
  '';

  passthru = {
    inherit gsettingsSchemas waylandClientLib;
  };

  meta = {
    description = "BTREmu native adaptive UI (Library, Gameplay HUD, Quick Menu, Settings, MCP)";
    license = lib.licenses.mit;
    mainProgram = "btremu-ui";
  };
}
