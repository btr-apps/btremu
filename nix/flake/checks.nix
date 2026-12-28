# Flake checks: every package evaluates, the contract & UI tests pass, and real RetroArch runs headless.
{ self, forAllSystems, mkPkgs, steamPackage, renderer, retroarch, esde, emulatorFlakes, coreFlakes, ... }:

forAllSystems (system:
  let
    pkgs = mkPkgs system;
    lib = pkgs.lib;
    packages = self.packages.${system};
    repositoryRoot = ../..;
    contracts = pkgs.stdenv.mkDerivation {
      name = "btremu-contracts";
      src = lib.fileset.toSource {
        root = repositoryRoot;
        fileset = lib.fileset.unions [ ../../btrc.toml ../../README.md ../../.github ../../src ../../tests ../../resources ../../nix ];  # the specs read the publishing workflows and README, the ES-DE patch and package, the Deck scripts' plan and display rule, the adaptive .ui.toml manifests, and the integration and visual harnesses' own text
      };
      nativeBuildInputs = [ packages.btrc-build ];
      BTREMU_BEZEL_TREE = "${packages.bezel-tree}/share/btremu/bezel/shaders";  # the placement and layer contracts run from pinned inputs
      dontConfigure = true;
      buildPhase = ''
        export HOME="$TMPDIR"
        chmod -R u+w .
        rm -rf build src/build src/renderer/build tests/contracts/build
        mkdir -p build
        ln -s ${steamPackage} build/steam-cli
        btrc-build build tests/contracts --store "$TMPDIR/store" --jobs "''${NIX_BUILD_CORES:-1}"
        contracts_bin=$(find tests/contracts/build/bin -mindepth 2 -maxdepth 2 -type f -name BtrEmuContracts | head -n 1)
        test -f "$contracts_bin"
        cp "$contracts_bin" ./contracts
      '';
      installPhase = ''
        export HOME="$TMPDIR/home"
        mkdir -p "$HOME"
        BTREMU_PROJECT="$PWD" ./contracts
        touch "$out"
      '';
    };
    uiTests = pkgs.stdenv.mkDerivation {
      name = "btremu-ui-tests";
      src = lib.fileset.toSource {
        root = repositoryRoot;
        fileset = lib.fileset.unions [ ../../btrc.toml ../../goals.toml ../../src ../../tests/ui ../../tests/fixtures ../../resources ];
      };
      nativeBuildInputs = [ packages.btrc-build ];
      dontConfigure = true;
      buildPhase = ''
        export HOME="$TMPDIR"
        chmod -R u+w .
        rm -rf build src/build src/ui/build tests/ui/build
        mkdir -p build
        ln -s ${steamPackage} build/steam-cli
        BTREMU_PROJECT="$PWD" btrc-build test tests/ui --store "$TMPDIR/store" --jobs "''${NIX_BUILD_CORES:-1}"
      '';
      installPhase = ''
        touch "$out"
      '';
    };
    syntheticCore = pkgs.stdenv.mkDerivation {
      name = "btremu-synthetic-libretro";
      src = lib.fileset.toSource {
        root = repositoryRoot;
        fileset = ../../tests/integration/synthetic_core.c;
      };
      dontConfigure = true;
      buildPhase = ''
        $CC tests/integration/synthetic_core.c -std=gnu11 -O2 -shared -fPIC \
          -I${retroarch.sourceTree}/libretro-common/include -o synthetic_libretro.so
      '';
      installPhase = ''
        install -Dm644 synthetic_libretro.so "$out/lib/retroarch/cores/synthetic_libretro.so"
      '';
    };
    retroarchHeadless = pkgs.stdenv.mkDerivation {
      name = "btremu-retroarch-headless";
      src = lib.fileset.toSource {
        root = repositoryRoot;
        fileset = ../../tests/integration/retroarch-headless.sh;
      };
      nativeBuildInputs = [ pkgs.xvfb-run pkgs.socat pkgs.imagemagick pkgs.mesa pkgs.findutils pkgs.gawk ];
      dontConfigure = true;
      dontBuild = true;
      installPhase = ''
        export BTREMU_CLI="${packages.btremu-cli}/bin/btremu"
        export RETROARCH="${packages.retroarch.unwrapped or packages.retroarch}/bin/retroarch"  # the synthetic core needs no core packages
        export CORE="${syntheticCore}/lib/retroarch/cores/synthetic_libretro.so"
        export LIBGL_DRIVERS_PATH="${pkgs.mesa}/lib/dri"
        export __EGL_VENDOR_LIBRARY_DIRS="${pkgs.mesa}/share/glvnd/egl_vendor.d"
        export __GLX_VENDOR_LIBRARY_NAME=mesa
        export LD_LIBRARY_PATH="${pkgs.mesa}/lib"
        xvfb-run --auto-servernum --server-args="-screen 0 1280x800x24" sh tests/integration/retroarch-headless.sh
        touch "$out"
      '';
    };
    launchSystems = pkgs.stdenv.mkDerivation {  # every RetroArch system through btremu launch, the synthetic core as each core file
      name = "btremu-launch-systems";
      src = lib.fileset.toSource {
        root = repositoryRoot;
        fileset = ../../tests/integration/launch-systems.sh;
      };
      nativeBuildInputs = [ pkgs.xvfb-run pkgs.socat pkgs.jq pkgs.procps pkgs.mesa pkgs.findutils ];
      dontConfigure = true;
      dontBuild = true;
      installPhase = ''
        export BTREMU_CLI="${packages.btremu-cli}/bin/btremu"
        export RETROARCH="${packages.retroarch.unwrapped or packages.retroarch}/bin/retroarch"  # the synthetic core needs no core packages
        export CORE="${syntheticCore}/lib/retroarch/cores/synthetic_libretro.so"
        export RENDERER="${packages.btremu-renderer}/lib"
        export LIBGL_DRIVERS_PATH="${pkgs.mesa}/lib/dri"
        export __EGL_VENDOR_LIBRARY_DIRS="${pkgs.mesa}/share/glvnd/egl_vendor.d"
        export __GLX_VENDOR_LIBRARY_NAME=mesa
        export LD_LIBRARY_PATH="${pkgs.mesa}/lib"
        xvfb-run --auto-servernum --server-args="-screen 0 1280x800x24" sh tests/integration/launch-systems.sh
        touch "$out"
      '';
    };
    # Real cores booting freely licensed test programs (tests/integration/test_roms.json), one derivation
    # for each: they run side by side, each in its sandbox with a network of its own (RetroArch's command
    # port is the same number in all of them), and a core that fails is named and built again alone.
    coreChecks = let
      manifest = lib.importJSON (repositoryRoot + "/tests/integration/test_roms.json");
      coreFile = core: "${coreFlakes.${core}.packages.${system}.default}/lib/retroarch/cores/${core}_libretro.so";
      romFile = rom: if (rom.archive or null) == "zip"
        then "${pkgs.fetchzip { inherit (rom) url hash; stripRoot = false; }}/${rom.file}"  # the named file inside a release zip
        else pkgs.fetchurl { inherit (rom) url hash; name = rom.file; };
      # The state this program left under the lock before this one, where one is kept (.github/ci/states.sh keeps
      # them). They are saved on x86_64, which is what the machines that hold real states are.
      previousState = rom: let kept = repositoryRoot + "/tests/integration/states/${rom.system}-${rom.core}.state";
        in lib.optionalString (system == "x86_64-linux" && builtins.pathExists kept) "${kept}";
      realCore = indexed: rom: pkgs.stdenv.mkDerivation {
        name = if indexed then "btremu-library-launch" else "btremu-real-core-${rom.system}-${rom.core}";
        src = lib.fileset.toSource { root = repositoryRoot; fileset = ../../tests/integration/real-cores.sh; };
        nativeBuildInputs = [ pkgs.xvfb-run pkgs.socat pkgs.jq pkgs.imagemagick pkgs.mesa pkgs.findutils ];
        dontConfigure = true;
        dontBuild = true;
        installPhase = ''
          export BTREMU_CLI="${packages.btremu-cli}/bin/btremu"
          export RETROARCH="${packages.retroarch.unwrapped or packages.retroarch}/bin/retroarch"
          export RENDERER="${packages.btremu-renderer}/lib"
          export SYSTEM=${rom.system} CORE=${rom.core} ROM="${romFile rom}" COREFILE="${coreFile rom.core}"
          export LIBGL_DRIVERS_PATH="${pkgs.mesa}/lib/dri"
          export __EGL_VENDOR_LIBRARY_DIRS="${pkgs.mesa}/share/glvnd/egl_vendor.d"
          export __GLX_VENDOR_LIBRARY_NAME=mesa
          export LD_LIBRARY_PATH="${pkgs.mesa}/lib"
          mkdir -p "$out"
          export STATE_OUT="$out/state" PREVIOUS_STATE="${previousState rom}"
          ${lib.optionalString indexed ''export LIBRARY_EVIDENCE="$out"''}
          export BTRC_GUI_BACKGROUND=1 BTRC_UI_WATCHDOG_FAIL=1 MTL_DEBUG_LAYER=1
          timeout 89s xvfb-run --auto-servernum --server-args="-screen 0 1280x800x24" sh tests/integration/real-cores.sh | tee "$out/log"
        '';
      };
    in {
      all = pkgs.linkFarm "btremu-real-cores" (map (rom: { name = "${rom.system}-${rom.core}"; path = realCore false rom; }) manifest.roms);
      library = realCore true (lib.findFirst (rom: rom.system == "snes" && rom.core == "snes9x") (throw "Missing SNES library fixture") manifest.roms);
    };
    installer = pkgs.stdenv.mkDerivation {
      name = "btremu-installer-contract";
      src = lib.fileset.toSource {
        root = repositoryRoot;
        fileset = lib.fileset.unions [ ../../tests/integration/installer.sh ../../src/tools/install.sh ];
      };
      nativeBuildInputs = [ pkgs.zstd pkgs.gnutar ];
      dontConfigure = true;
      dontBuild = true;
      installPhase = ''
        INSTALLER="$PWD/src/tools/install.sh" sh tests/integration/installer.sh
        touch "$out"
      '';
    };
    platformMatrix =  # every sub-flake declares linux, macos and windows; linux and macos packages must evaluate
      let
        flakes = { inherit renderer retroarch esde; }
          // lib.mapAttrs' (id: flake: lib.nameValuePair "emulator-${id}" flake) emulatorFlakes
          // lib.mapAttrs' (id: flake: lib.nameValuePair "core-${id}" flake) coreFlakes;
        emulatorDirectory = name:  # the emulator.json and package.json an emulator flake builds for, or null
          if name == "retroarch" then repositoryRoot + "/resources/emulators/retroarch"
          else if lib.hasPrefix "emulator-" name then repositoryRoot + "/resources/emulators/${lib.removePrefix "emulator-" name}"
          else null;
        row = name: flake:
          let
            meta = flake.btremu; linux = flake.packages.x86_64-linux.default; inner = linux.passthru.unwrapped or linux;
            directory = emulatorDirectory name;
            slices = if directory == null then null else lib.attrNames ((lib.importJSON (directory + "/emulator.json")).platforms or { });
            declaredSlices = lib.filter (os: meta.platforms.${os} == true) [ "linux" "macos" "windows" ];
            packageSystems = if directory == null then null else lib.sort lib.lessThan ((lib.importJSON (directory + "/package.json")).platforms or [ ]);
          in
          assert lib.assertMsg (meta.platforms.linux == true && flake.packages ? x86_64-linux) "${name}: needs a linux package";
          assert lib.assertMsg (meta.platforms.windows == "planned") "${name}: windows must be declared as planned until it is built";
          assert lib.assertMsg (meta.platforms.macos == (flake.packages ? aarch64-darwin)) "${name}: the macos flag must match its aarch64-darwin package";
          assert lib.assertMsg ((inner.allowSubstitutes or true) == false) "${name}: must be compiled here, never substituted";
          assert lib.assertMsg (slices == null || lib.sort lib.lessThan slices == declaredSlices)
            "${name}: emulator.json platform slices [${lib.concatStringsSep " " (lib.sort lib.lessThan slices)}] must be the flake's btremu.platforms [${lib.concatStringsSep " " declaredSlices}]";
          assert lib.assertMsg (packageSystems == null || packageSystems == lib.attrNames flake.packages)
            "${name}: package.json platforms [${lib.concatStringsSep " " packageSystems}] must be the flake's package systems [${lib.concatStringsSep " " (lib.attrNames flake.packages)}]";
          {
            inherit (meta) platforms;
            inherit slices;
            linux = builtins.unsafeDiscardStringContext linux.drvPath;  # evaluation is the proof; the check must not build Darwin here
            macos = if meta.platforms.macos then builtins.unsafeDiscardStringContext flake.packages.aarch64-darwin.default.drvPath else null;
            source = meta.source or null;
          };
      in pkgs.writeText "btremu-platform-matrix.json" (builtins.toJSON (lib.mapAttrs row flakes));
    # The emulators build from the committed C of the loader and the RetroArch bridge, so that a new
    # compiler is no input of theirs. Here the compiler makes both afresh, and they must be the same.
    takesCompiler = file: let args = lib.functionArgs (import file); in (args ? btrcpy) || (args ? btrcBuild);
    generatedC = assert lib.assertMsg (!takesCompiler ../../src/renderer/loader.nix && !takesCompiler ../../resources/emulators/retroarch/package.nix && !takesCompiler ../../resources/emulators/retroarch/darwin.nix)
      "the loader and RetroArch must not take the compiler: a new compiler would rebuild every emulator";
      pkgs.runCommand "btremu-generated-c" { } ''
      current() {
        ${pkgs.diffutils}/bin/diff -u "$1" "$2" && return
        echo "$3 is not what the compiler makes of its source: run .github/ci/generated.sh and commit what it changes" >&2
        exit 1
      }
      current ${../../src/renderer/loader/generated/btremu_renderer_loader.c} ${renderer.packages.${system}.generated}/btremu_renderer_loader.c src/renderer/loader/generated/btremu_renderer_loader.c
      current ${../../src/renderer/retroarch/generated/btremu_retroarch.c} ${renderer.packages.${system}.generated}/btremu_retroarch.c src/renderer/retroarch/generated/btremu_retroarch.c
      touch "$out"
    '';
  in { inherit contracts; ui-tests = uiTests; generated-c = generatedC; } // lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
    inherit installer;
    platform-matrix = platformMatrix;
    launch-systems = launchSystems;
    real-cores = coreChecks.all;
    library-launch = coreChecks.library;
    synthetic-core = syntheticCore;
    retroarch-headless = retroarchHeadless;
    btremu = packages.btremu;
    retroarch = packages.retroarch;
    es-de = packages.es-de;
  })
