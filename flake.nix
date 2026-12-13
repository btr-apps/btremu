{
  description = "BTREmu: a declarative, Nix-built emulation environment";

  # Every emulator, core, RetroArch, ES-DE and the renderer is its own flake with its own
  # pinned source; this flake only composes them. nixpkgs is shared through follows.
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    btrc.url = "github:btr-apps/btrc";  # keeps its own nixpkgs: its macOS 27 python314 overlay rebuilds LLVM when python3 is 3.14
    steam-cli = {  # the Steam BTRC package: btrc.toml names it at build/steam-cli
      url = "github:schiffy-gaming/steam-cli";
      inputs = { nixpkgs.follows = "nixpkgs"; btrc.follows = "btrc"; };
    };
    renderer = {
      url = "path:./src/renderer";
      inputs = { nixpkgs.follows = "nixpkgs"; btrc.follows = "btrc"; };
    };
    retroarch = {
      url = "path:./resources/emulators/retroarch";
      inputs = { nixpkgs.follows = "nixpkgs"; renderer.follows = "renderer"; btrc.follows = "btrc"; };
    };
    esde.url = "path:./nix/esde";  # keeps its own older nixpkgs for FreeImage
    emulator-azahar = { url = "path:./resources/emulators/azahar"; inputs.nixpkgs.follows = "nixpkgs"; };
    emulator-cemu = { url = "path:./resources/emulators/cemu"; inputs.nixpkgs.follows = "nixpkgs"; };
    emulator-dolphin = { url = "path:./resources/emulators/dolphin"; inputs.nixpkgs.follows = "nixpkgs"; };
    emulator-flycast = { url = "path:./resources/emulators/flycast"; inputs.nixpkgs.follows = "nixpkgs"; };
    emulator-melonds = { url = "path:./resources/emulators/melonds"; inputs.nixpkgs.follows = "nixpkgs"; };
    emulator-pcsx2 = {  # one libbtremurenderer and one btrc across the bundle
      url = "path:./resources/emulators/pcsx2";
      inputs = { nixpkgs.follows = "nixpkgs"; renderer.follows = "renderer"; btrc.follows = "btrc"; };
    };
    emulator-ppsspp = { url = "path:./resources/emulators/ppsspp"; inputs.nixpkgs.follows = "nixpkgs"; };
    emulator-ryujinx = { url = "path:./resources/emulators/ryujinx"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-azahar = { url = "path:./resources/emulators/retroarch/cores/azahar"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-citra = { url = "path:./resources/emulators/retroarch/cores/citra"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-desmume = { url = "path:./resources/emulators/retroarch/cores/desmume"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-flycast = { url = "path:./resources/emulators/retroarch/cores/flycast"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-gambatte = { url = "path:./resources/emulators/retroarch/cores/gambatte"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-genesis_plus_gx = { url = "path:./resources/emulators/retroarch/cores/genesis_plus_gx"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-mednafen_psx = { url = "path:./resources/emulators/retroarch/cores/mednafen_psx"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-melonds = { url = "path:./resources/emulators/retroarch/cores/melonds"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-mesen = { url = "path:./resources/emulators/retroarch/cores/mesen"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-mgba = { url = "path:./resources/emulators/retroarch/cores/mgba"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-mupen64plus_next = { url = "path:./resources/emulators/retroarch/cores/mupen64plus_next"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-ppsspp = { url = "path:./resources/emulators/retroarch/cores/ppsspp"; inputs.nixpkgs.follows = "nixpkgs"; };
    core-snes9x = { url = "path:./resources/emulators/retroarch/cores/snes9x"; inputs.nixpkgs.follows = "nixpkgs"; };
  };

  outputs = inputs@{ self, nixpkgs, btrc, steam-cli, renderer, retroarch, esde, ... }:
    let
      lib = nixpkgs.lib;
      systems = [ "x86_64-linux" "aarch64-darwin" ];  # linux: desktop and Deck; darwin: the macos target and dev host
      forAllSystems = f: lib.genAttrs systems (system: f system);
      mkPkgs = system: import nixpkgs {
        inherit system;
        config.allowUnfreePredicate = pkg: lib.hasPrefix "libretro-" (lib.getName pkg);
      };
      byPrefix = prefix: lib.mapAttrs' (name: flake: lib.nameValuePair (lib.removePrefix prefix name) flake)
        (lib.filterAttrs (name: _: lib.hasPrefix prefix name) inputs);
      shared = {
        inherit self nixpkgs btrc renderer retroarch esde forAllSystems mkPkgs;
        steamPackage = steam-cli.outPath;
        emulatorFlakes = byPrefix "emulator-";
        coreFlakes = byPrefix "core-";
      };
    in {
      lib.steamPackage = shared.steamPackage;  # `btrc-build task steam-cli` links it at build/steam-cli
      packages = import ./nix/flake/packages.nix shared;
      apps = import ./nix/flake/apps.nix shared;
      checks = import ./nix/flake/checks.nix shared;
      devShells = import ./nix/flake/dev-shells.nix shared;
    };
}
