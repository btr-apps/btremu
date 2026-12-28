# Public package surface. Policy lives in the nix modules; this file only composes them.
# Development outputs (the compiler, the CLI, the bezel tree) exist on every system; the product
# (bundle, emulators) where it runs: Linux, and macOS for the macos target. The bubblewrap
# release is Linux only.
{ btrc, steamPackage, renderer, retroarch, esde, emulatorFlakes, coreFlakes, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let
    pkgs = mkPkgs system;
    lib = pkgs.lib;
    repositoryRoot = ../..;
    btrcBuild = btrc.packages.${system}.btrc-build;
    btrcpy = btrc.packages.${system}.btrcpy;
    btremuProgram = pkgs.callPackage ../btremu_program.nix { inherit btrcBuild steamPackage; };
    btremuSource = pkgs.callPackage ../btremu_source.nix { };
    btremuCli = pkgs.callPackage ../btremu_cli.nix { inherit btremuProgram btremuSource; };
    btremuUi = pkgs.callPackage ../btremu_ui.nix { inherit btrcBuild steamPackage btremuSource; };
    bezelTree = pkgs.callPackage ../bezel_tree.nix { inherit repositoryRoot; };
    bezelLayers = pkgs.callPackage ../bezel_layers.nix { inherit repositoryRoot; };
    btremuCursor = pkgs.callPackage ../btremu_cursor.nix { inherit btrcBuild repositoryRoot; };
    visualAssets = import ./visual-assets.nix { inherit pkgs lib repositoryRoot; };
    development = {
      btrc-build = btrcBuild;
      inherit btrcpy;
      btremu-program = btremuProgram;
      btremu-source = btremuSource;
      btremu-cli = btremuCli;
      btremu-ui = btremuUi;
      btremu-cursor = btremuCursor;
      bezel-tree = bezelTree;
      bezel-layers = bezelLayers;
      visual-assets = visualAssets.combined;  # shader presets and plates: data, so the Mac render host can use them
      asset-root = pkgs.symlinkJoin { name = "btremu-asset-root"; paths = [ visualAssets.combined bezelLayers ]; };  # the bundle's data half, for the render host
    };
    product =
      let
        btremuRenderer = renderer.packages.${system}.default;
        platform = if pkgs.stdenv.hostPlatform.isDarwin then "macos" else "linux";
        emulators = import ../emulators.nix { inherit lib repositoryRoot system platform emulatorFlakes coreFlakes; retroarchFlake = retroarch; };
        emulatorPackages = emulators.packages // lib.optionalAttrs (platform == "macos" && emulators.packages ? ryujinx) {
          ryujinx = pkgs.callPackage ../ryujinx_btremu.nix { ryujinx = emulators.packages.ryujinx; inherit btremuRenderer; };  # BTREmu's stand-in beside its MoltenVK
        };
        esDe = if platform == "linux" then pkgs.callPackage ../es_de_btremu.nix { esDe = esde.packages.${system}.default; }  # on the bundle's glibc, so it can load current GPU drivers
          else esde.packages.${system}.default;
        retroarchAutoconfig = pkgs.callPackage ../retroarch_autoconfig.nix { inherit repositoryRoot; };  # first, so the Deck profiles win the merged autoconfig dir
        btremu = pkgs.callPackage ../btremu_bundle.nix {
          inherit btremuCli btremuUi esDe repositoryRoot platform;
          emulatorPackages = lib.attrValues emulatorPackages ++ emulators.corePackages;
          extraPackages = [ retroarchAutoconfig pkgs.retroarch-joypad-autoconfig btremuRenderer visualAssets.combined bezelLayers ]
            ++ lib.optionals (platform == "linux") [ btremuCursor ];
        };
      in {
        inherit btremu;
        retroarch = emulators.packages.retroarch;
        btremu-renderer = btremuRenderer;
        default = btremu;
        es-de = esDe;
      } // lib.optionalAttrs (platform == "linux") (let release = pkgs.callPackage ../release.nix { inherit btremu repositoryRoot; }; in { inherit release; release-tree = release.tree; })
        // lib.mapAttrs' (id: package: lib.nameValuePair "emulator-${id}" package) emulatorPackages;
  in development // product)
