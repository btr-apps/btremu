{ btrc, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let pkgs = mkPkgs system;
  in {
    default = pkgs.mkShell {
      packages = [
        btrc.packages.${system}.btrcpy
        btrc.packages.${system}.btrc-native-plan
        pkgs.gnumake
        pkgs.gitMinimal
        pkgs.python3
      ];
    };
  })
