{
  description = "libbtremurenderer and libbtremupreload: the one shader and bezel renderer every BTREmu emulator draws through";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/e554fab72f81915600f3f449b786fd9af40439a5";
    btrc.url = "github:btr-apps/btrc";  # keeps its own nixpkgs for Darwin-cached python314
  };

  outputs = { self, nixpkgs, btrc }:
    let
      lib = nixpkgs.lib;
      platforms = { linux = true; macos = true; windows = "planned"; };  # OpenGL: EGL/GLX on Linux, CGL on macOS; D3D is planned
      systems = [ "x86_64-linux" "aarch64-darwin" ];
    in {
      btremu = { id = "renderer"; inherit platforms; };
      # Compiled into RetroArch's gl3 driver by the retroarch flake: the bridge's committed C and the header it names.
      retroarchBridge = lib.fileset.toSource { root = ./retroarch; fileset = lib.fileset.unions [ ./retroarch/generated ./retroarch/btremu_render_abi.h ]; };
      packages = lib.genAttrs systems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          # A filter chain built on a worker's shared context, then drawn on the emulator's: the two calls
          # that hand its unshared objects (framebuffers, vertex array) from one context to the other.
          librashader = pkgs.librashader.overrideAttrs (old: { patches = (old.patches or [ ]) ++ [ ./librashader-gl-context-handoff.patch ]; });
          btrcGpu = btrc.packages.${system}.btrc-gpu;
        in {
          inherit librashader btrcGpu;
          default = pkgs.callPackage ./package.nix { btrcpy = btrc.packages.${system}.btrcpy; nativePlan = btrc.packages.${system}.btrc-native-plan; rendererRoot = ./.; inherit librashader btrcGpu; };
          loader = pkgs.callPackage ./loader.nix { rendererRoot = ./.; };  # what emulators link
          generated = pkgs.callPackage ./generated.nix { btrcpy = btrc.packages.${system}.btrcpy; rendererRoot = ./.; };  # what the committed C must equal
        });
    };
}
