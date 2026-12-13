{ btrc, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let pkgs = mkPkgs system;
  in {
    default = pkgs.mkShell {
      packages = [
        btrc.packages.${system}.btrc-build
        btrc.packages.${system}.btrcc
        btrc.packages.${system}.btrcpy
        btrc.packages.${system}.btrc-format
        btrc.packages.${system}.btrc-ui-preview
        btrc.packages.${system}.btrc-native-plan
        btrc.packages.${system}.btrc-gpu
        btrc.packages.${system}.btrc-lsp
        pkgs.pkg-config
        pkgs.gitMinimal
        pkgs.python3
      ];
    };
  })
