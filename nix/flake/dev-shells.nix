{ btrc, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let pkgs = mkPkgs system;
  in {
    default = pkgs.mkShell {
      packages = [
        btrc.packages.${system}.btrc
        btrc.packages.${system}.btrc-gpu
        btrc.packages.${system}.btrc-lsp
        pkgs.pkg-config
        pkgs.gitMinimal
        pkgs.python3
      ];
    };
  })
