# Compile the BTRC program on its own; runtime data is a separate package.
{ lib, stdenv, btrcpy, nativePlan, libxcb, steamPackage }:

let
  repositoryRoot = ../.;
  programSource = lib.fileset.toSource {
    root = repositoryRoot;
    fileset = lib.fileset.unions [
      (repositoryRoot + "/btrc.toml")  # names the Steam package, and binds src/input_codes_abi.h
      (repositoryRoot + "/btrc.lock")
      (lib.fileset.fileFilter (file: file.hasExt "btrc" || file.hasExt "h") (repositoryRoot + "/src"))
      # btrc validates every module named in [[native.bindings]], including contract test modules.
      (repositoryRoot + "/tests/contracts/main.btrc")
      (repositoryRoot + "/tests/contracts/spec/input_delivery.btrc")
      (repositoryRoot + "/tests/contracts/spec/input_devices.btrc")
      (repositoryRoot + "/tests/contracts/spec/menu_modal.btrc")
      (repositoryRoot + "/tests/contracts/spec/visual_cycle.btrc")
    ];
  };
  # Linux: the supervisor's optional X key adapter dlopens libxcb from its store path, which also
  # keeps it in the closure (the same libxcb Mesa already ships). macOS keeps the bare sonames,
  # which do not load there, so the adapter stays idle.
  xcbDefines = lib.optionals stdenv.hostPlatform.isLinux [
    "--compile-flag=-DBTREMU_XCB_LIBRARY=\"${libxcb}/lib/libxcb.so.1\""
    "--compile-flag=-DBTREMU_XCB_INPUT_LIBRARY=\"${libxcb}/lib/libxcb-xinput.so.0\""
    "--compile-flag=-DBTREMU_XCB_TEST_LIBRARY=\"${libxcb}/lib/libxcb-xtest.so.0\""
  ];
in
stdenv.mkDerivation {
  pname = "btremu-program";
  version = "0.2.0";
  src = programSource;
  nativeBuildInputs = [ btrcpy nativePlan ];
  dontConfigure = true;

  buildPhase = ''
    export HOME="$TMPDIR"  # btrcpy writes its cache under $HOME
    mkdir -p build
    ln -s ${steamPackage} build/steam-cli  # where btrc.toml names the Steam package
    btrcpy src/btremu.btrc -o btremu.c --strict-imports --no-cache --emit-link-plan btremu.link.json
    btrc-native-plan --plan btremu.link.json --generated-c btremu.c --output btremu-btrc \
      --cc ${stdenv.cc}/bin/cc --optimization 2 \
      --compile-flag=-Wno-tautological-compare ${lib.optionalString stdenv.hostPlatform.isLinux "--compile-flag=-Wno-maybe-uninitialized"} \
      ${lib.escapeShellArgs xcbDefines}
  '';

  installPhase = ''
    install -Dm755 btremu-btrc "$out/lib/btremu/btremu-btrc"
  '';

  meta = {
    description = "Compiled BTREmu BTRC program";
    license = lib.licenses.mit;
  };
}
