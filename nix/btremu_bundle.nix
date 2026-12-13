# The composed bundle: CLI, ES-DE, emulators, launcher shims. Its root is BTREMU_ASSET_ROOT.
# `platform` picks the system bindings and the default target: linux-desktop or macos.
{ lib, symlinkJoin, makeWrapper, btremuCli, btremuUi ? null, esDe, emulatorPackages ? [ ], extraPackages ? [ ], repositoryRoot, platform ? "linux" }:

let
  systemsDir = repositoryRoot + "/resources/systems";
  systemIds = lib.attrNames (lib.filterAttrs (_: type: type == "directory") (builtins.readDir systemsDir));
  systemContracts = map (id: lib.importJSON (systemsDir + "/${id}/system.json")) systemIds;
  platformEmulators = lib.unique (lib.concatMap (system:
    map (entry: entry.emulator) (lib.filter (entry: entry ? emulator && lib.elem platform (entry.platforms or [ platform ])) (system.emulators or [ ]))
  ) systemContracts);
  defaultTarget = if platform == "macos" then "macos" else "linux-desktop";
  shim = emulator: ''
    cat > "$out/bin/btremu-${emulator}" <<SHIM
    #!/bin/sh
    exec "$out/bin/btremu" launch ${emulator} "\$@"
    SHIM
    chmod +x "$out/bin/btremu-${emulator}"
  '';
in
symlinkJoin {
  name = "btremu";
  paths = [ btremuCli esDe ] ++ lib.optional (btremuUi != null) btremuUi ++ emulatorPackages ++ extraPackages;
  nativeBuildInputs = [ makeWrapper ];

  postBuild = ''
    rm -f "$out/bin/btremu"
    makeWrapper "$out/lib/btremu/btremu-btrc" "$out/bin/btremu" \
      --set BTREMU_ASSET_ROOT "$out" \
      --set BTREMU_SOURCE_ROOT "$out/share/btremu/resources" \
      --set-default BTREMU_TARGET "${defaultTarget}" \
      --prefix PATH : "$out/bin"
    ${lib.optionalString (btremuUi != null) ''
    rm -f "$out/bin/btremu-ui"
    makeWrapper "$out/lib/btremu/btremu-ui" "$out/bin/btremu-ui" \
      --set-default BTREMU_PROJECT "$out/share/btremu" \
      --set BTREMU_ASSET_ROOT "$out" \
      --set BTREMU_SOURCE_ROOT "$out/share/btremu/resources" \
      --set-default BTREMU_TARGET "${defaultTarget}" \
      --prefix PATH : "$out/bin" \
      ${lib.optionalString (platform == "linux" && (btremuUi.passthru.gsettingsSchemas or "") != "") ''--set-default BTRC_GSETTINGS_SCHEMAS "${btremuUi.passthru.gsettingsSchemas}"''} \
      ${lib.optionalString (platform == "linux" && (btremuUi.passthru.waylandClientLib or "") != "") ''--set-default BTRC_WAYLAND_CLIENT_LIB "${btremuUi.passthru.waylandClientLib}"''}
    ''}
    ${lib.concatMapStrings shim platformEmulators}

    cat > "$out/bin/btremu-es-de" <<LAUNCHER
    #!/bin/sh
    export PATH="$out/bin:\$PATH"  # ES-DE finds the btremu-* shims on PATH; an app opened from Finder has only /usr/bin:/bin
    target="\''${BTREMU_TARGET:-${defaultTarget}}"
    export BTREMU_TARGET="\$target"  # games ES-DE starts run through the btremu-* shims, which must use the same target
    ${lib.optionalString (platform == "linux") ''export SDL_AUDIO_DRIVER="\''${SDL_AUDIO_DRIVER:-pulseaudio,pipewire,dummy}"  # SDL3's PipeWire backend held its device lock against ES-DE's main thread: stutter on every move, then a freeze; PipeWire serves Pulse clients too. dummy last: with no sound server ES-DE fed a null stream to SDL_AudioStreamPut and crashed on its first sound''}
    "$out/bin/btremu" prepare --target "\$target" || exit 1
    home="\$("$out/bin/btremu" path esde_home --target "\$target")" || exit 1
    ${lib.optionalString (platform == "macos") ''/usr/bin/defaults write org.es-de.frontend ApplePersistenceIgnoreState -bool YES  # after a crash macOS would hold ES-DE at a modal "reopen windows?" prompt''}
    exec "$out/bin/es-de" --home "\$home" "\$@"
    LAUNCHER
    chmod +x "$out/bin/btremu-es-de"

  '' + lib.optionalString (platform == "macos") ''
    mkdir -p "$out/Applications/BTREmu.app/Contents/MacOS"
    cat > "$out/Applications/BTREmu.app/Contents/MacOS/BTREmu" <<APP
    #!/bin/sh
    exec "$out/bin/btremu-es-de" "\$@"
    APP
    chmod +x "$out/Applications/BTREmu.app/Contents/MacOS/BTREmu"
    cat > "$out/Applications/BTREmu.app/Contents/Info.plist" <<PLIST
    <?xml version="1.0" encoding="UTF-8"?>
    <!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
    <plist version="1.0"><dict>
    <key>CFBundleExecutable</key><string>BTREmu</string>
    <key>CFBundleIdentifier</key><string>com.btrapps.btremu</string>
    <key>CFBundleName</key><string>BTREmu</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>LSMinimumSystemVersion</key><string>11.0</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.games</string>
    <key>NSBluetoothAlwaysUsageDescription</key><string>ES-DE shows the Bluetooth status and emulators read Bluetooth controllers.</string>
    <key>NSMicrophoneUsageDescription</key><string>Emulators pass the microphone to games that use one.</string>
    <key>NSCameraUsageDescription</key><string>Emulators pass the camera to games that use one.</string>
    </dict></plist>
    PLIST
  '' + lib.optionalString (platform == "linux") ''
    mkdir -p "$out/share/applications"
    cat > "$out/share/applications/btremu.desktop" <<DESKTOP
    [Desktop Entry]
    Type=Application
    Name=BTREmu
    Comment=Emulation frontend with every emulator bundled
    Exec=$out/bin/btremu-es-de
    Icon=es-de
    Categories=Game;Emulator;
    DESKTOP
  '';

  passthru = { inherit platformEmulators; redistributable = false; };

  meta = {
    description = "BTREmu with ES-DE and every selected emulator";
    # This aggregate includes restricted third-party artwork.
    mainProgram = "btremu";
  };
}
