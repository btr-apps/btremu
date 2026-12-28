# Compile the native adaptive BTREmu UI binary (AppKit/Metal on macOS; GTK4/libadwaita + Qt6 on Linux).
{ lib, stdenv, btrcBuild, makeWrapper, steamPackage, btremuSource
, gtk4 ? null, libadwaita ? null, wayland ? null, qt6 ? null }:

let
  repositoryRoot = ../.;
  uiSource = lib.fileset.toSource {
    root = repositoryRoot;
    fileset = lib.fileset.unions [
      (repositoryRoot + "/goals.toml")
      (lib.fileset.fileFilter
        (file: file.hasExt "btrc" || file.hasExt "c" || file.hasExt "h" || file.hasExt "toml")
        (repositoryRoot + "/src"))
    ];
  };
  linuxRuntimeLibs = lib.optionals stdenv.hostPlatform.isLinux (
    lib.filter (p: p != null) [ gtk4 libadwaita wayland (if qt6 != null then qt6.qtbase else null) ]
  );
  gsettingsSchemas = lib.optionalString (stdenv.hostPlatform.isLinux && gtk4 != null)
    "${gtk4}/share/gsettings-schemas/${gtk4.name}/glib-2.0/schemas";
  waylandClientLib = lib.optionalString (stdenv.hostPlatform.isLinux && wayland != null)
    "${wayland}/lib";
in
stdenv.mkDerivation {
  pname = "btremu-ui";
  version = "0.2.0";
  src = uiSource;
  nativeBuildInputs = [ btrcBuild makeWrapper ];
  dontConfigure = true;
  dontWrapQtApps = true;

  buildPhase = ''
    export HOME="$TMPDIR"
    chmod -R u+w .
    rm -rf build src/build src/ui/build src/bin/ui/build
    mkdir -p build
    ln -s ${steamPackage} build/steam-cli
    btrc-build build src/bin/ui --store "$TMPDIR/store" --jobs "''${NIX_BUILD_CORES:-1}" --profile release
    built_bin=$(find src/bin/ui/build/bin -mindepth 2 -maxdepth 2 -type f -name BtrEmuUiApp | head -n 1)
    test -f "$built_bin"
    cp "$built_bin" btremu-ui
  '';

  installPhase = ''
    mkdir -p "$out/lib/btremu" "$out/bin"
    install -Dm755 btremu-ui "$out/lib/btremu/btremu-ui"
    makeWrapper "$out/lib/btremu/btremu-ui" "$out/bin/btremu-ui" \
      --set-default BTREMU_PROJECT "${btremuSource}/share/btremu" \
      ${lib.optionalString (stdenv.hostPlatform.isLinux && linuxRuntimeLibs != [ ]) ''
        --suffix LD_LIBRARY_PATH : "${lib.makeLibraryPath linuxRuntimeLibs}" \
      ''} \
      ${lib.optionalString (gsettingsSchemas != "") ''
        --set-default BTRC_GSETTINGS_SCHEMAS "${gsettingsSchemas}" \
      ''} \
      ${lib.optionalString (waylandClientLib != "") ''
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
