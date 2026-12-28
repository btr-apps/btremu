# Compile the BTRC CLI program on its own; runtime data is a separate package.
{ lib, stdenv, btrcBuild, libxcb, steamPackage }:

let
  repositoryRoot = ../.;
  programSource = lib.fileset.toSource {
    root = repositoryRoot;
    fileset = lib.fileset.unions [
      (lib.fileset.fileFilter
        (file: file.hasExt "btrc" || file.hasExt "c" || file.hasExt "h" || file.name == "btrc.toml")
        (repositoryRoot + "/src"))
    ];
  };
  # Linux: the supervisor's optional X key adapter dlopens libxcb from its store path, which also
  # keeps it in the closure (the same libxcb Mesa already ships). macOS keeps the bare sonames,
  # which do not load there, so the adapter stays idle.
  xcbDefines = lib.optionals stdenv.hostPlatform.isLinux [
    "-DBTREMU_XCB_LIBRARY=\"${libxcb}/lib/libxcb.so.1\""
    "-DBTREMU_XCB_INPUT_LIBRARY=\"${libxcb}/lib/libxcb-xinput.so.0\""
    "-DBTREMU_XCB_TEST_LIBRARY=\"${libxcb}/lib/libxcb-xtest.so.0\""
  ];
in
stdenv.mkDerivation {
  pname = "btremu-program";
  version = "0.2.0";
  src = programSource;
  nativeBuildInputs = [ btrcBuild ];
  dontConfigure = true;
  NIX_CFLAGS_COMPILE = lib.concatStringsSep " " xcbDefines;

  buildPhase = ''
    export HOME="$TMPDIR"
    chmod -R u+w .
    rm -rf build src/build src/bin/cli/build
    mkdir -p build
    ln -s ${steamPackage} build/steam-cli
    btrc-build build src/bin/cli --store "$TMPDIR/store" --jobs "''${NIX_BUILD_CORES:-1}" --profile release
    built_bin=$(find src/bin/cli/build/bin -mindepth 2 -maxdepth 2 -type f -name BtrEmuCli | head -n 1)
    test -f "$built_bin"
    cp "$built_bin" btremu-btrc
  '';

  installPhase = ''
    install -Dm755 btremu-btrc "$out/lib/btremu/btremu-btrc"
  '';

  doInstallCheck = stdenv.hostPlatform.isLinux;
  installCheckPhase = ''
    grep -aqF "${libxcb}/lib/libxcb.so.1" "$out/lib/btremu/btremu-btrc"
  '';

  meta = {
    description = "Compiled BTREmu BTRC program";
    license = lib.licenses.mit;
  };
}
