{
  description = "BTREmu build of libretro core flycast 0-unstable-d8a76809e5 from its pinned upstream source";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/e554fab72f81915600f3f449b786fd9af40439a5";
    source = { url = "git+https://github.com/flyinghead/flycast?rev=d8a76809e57027da36d88bafb670983541de5ba1&submodules=1"; flake = false; };
  };

  outputs = { self, nixpkgs, source }:
    let
      lib = nixpkgs.lib;
      platforms = { linux = true; macos = false; windows = "planned"; };  # windows: nothing built yet, declared so the matrix is explicit
      systems = [ "x86_64-linux" ] ++ lib.optional platforms.macos "aarch64-darwin";
      build = system:
        let pkgs = import nixpkgs { inherit system; config.allowUnfreePredicate = package: lib.hasPrefix "libretro-" (lib.getName package); }; in
        pkgs.libretro.flycast.overrideAttrs (previous: {
          version = "0-unstable-d8a76809e5";
          src = source;
          allowSubstitutes = false;  # compiled by BTREmu, never a cache binary
          includeRetroArch = false;  # BTREmu wraps RetroArch itself; the nixpkgs launcher would drag in a Darwin-broken RetroArch
          patches = (previous.patches or [ ]) ++ [ ./btremu-state-size.patch ];  # a save state is written at the size just measured
        });
    in {
      btremu = {
        id = "flycast";
        version = "0-unstable-d8a76809e5";
        inherit platforms;
        source = { url = "git+https://github.com/flyinghead/flycast?rev=d8a76809e57027da36d88bafb670983541de5ba1&submodules=1"; rev = source.rev; narHash = source.narHash; };
      };
      packages = lib.genAttrs systems (system: { default = build system; });
    };
}
