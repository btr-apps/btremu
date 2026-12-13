# Public package surface. Policy lives in the packaging modules; this file only composes them.
# Development outputs (the compiler, the CLI, the bezel tree) exist on every system; the product
# (bundle, emulators) where it runs: Linux, and macOS for the macos target. The bubblewrap
# release is Linux only.
{ btrc, steamPackage, renderer, retroarch, esde, emulatorFlakes, coreFlakes, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let
    pkgs = mkPkgs system;
    lib = pkgs.lib;
    repositoryRoot = ../../..;
    btrcpy = btrc.packages.${system}.btrcpy;
    nativePlan = btrc.packages.${system}.btrc-native-plan;
    semuProgram = pkgs.callPackage ../semu_program.nix { inherit btrcpy nativePlan steamPackage; };
    semuSource = pkgs.callPackage ../semu_source.nix { };
    semuCli = pkgs.callPackage ../semu_cli.nix { inherit semuProgram semuSource; };
    bezelTree = pkgs.callPackage ../bezel_tree.nix { inherit repositoryRoot; };
    bezelLayers = pkgs.callPackage ../bezel_layers.nix { inherit repositoryRoot; };
    semuCursor = pkgs.callPackage ../semu_cursor.nix { inherit btrcpy repositoryRoot; };
    visualAssets = import ./visual-assets.nix { inherit pkgs lib repositoryRoot; };
    development = {
      inherit btrcpy;
      btrc-native-plan = nativePlan;
      semu-program = semuProgram;
      semu-source = semuSource;
      semu-cli = semuCli;
      semu-cursor = semuCursor;
      bezel-tree = bezelTree;
      bezel-layers = bezelLayers;
      visual-assets = visualAssets.combined;  # shader presets and plates: data, so the Mac render host can use them
      asset-root = pkgs.symlinkJoin { name = "semu-asset-root"; paths = [ visualAssets.combined bezelLayers ]; };  # the bundle's data half, for the render host
    };
    product =
      let
        semuRenderer = renderer.packages.${system}.default;
        platform = if pkgs.stdenv.hostPlatform.isDarwin then "macos" else "linux";
        emulators = import ../emulators.nix { inherit lib repositoryRoot system platform emulatorFlakes coreFlakes; retroarchFlake = retroarch; };
        emulatorPackages = emulators.packages // lib.optionalAttrs (platform == "macos" && emulators.packages ? ryujinx) {
          ryujinx = pkgs.callPackage ../ryujinx_semu.nix { ryujinx = emulators.packages.ryujinx; inherit semuRenderer; };  # Semu's stand-in beside its MoltenVK
        };
        esDe = if platform == "linux" then pkgs.callPackage ../es_de_semu.nix { esDe = esde.packages.${system}.default; }  # on the bundle's glibc, so it can load current GPU drivers
          else esde.packages.${system}.default;
        retroarchAutoconfig = pkgs.callPackage ../retroarch_autoconfig.nix { inherit repositoryRoot; };  # first, so the Deck profiles win the merged autoconfig dir
        semu = pkgs.callPackage ../semu_bundle.nix {
          inherit semuCli esDe repositoryRoot platform;
          emulatorPackages = lib.attrValues emulatorPackages ++ emulators.corePackages;
          extraPackages = [ retroarchAutoconfig pkgs.retroarch-joypad-autoconfig semuRenderer visualAssets.combined bezelLayers ]
            ++ lib.optionals (platform == "linux") [ semuCursor ];
        };
      in {
        inherit semu;
        retroarch = emulators.packages.retroarch;
        semu-renderer = semuRenderer;
        default = semu;
        es-de = esDe;
      } // lib.optionalAttrs (platform == "linux") (let release = pkgs.callPackage ../release.nix { inherit semu repositoryRoot; }; in { inherit release; release-tree = release.tree; })
        // lib.mapAttrs' (id: package: lib.nameValuePair "emulator-${id}" package) emulatorPackages;
  in development // product)
