{ btrc, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let
    pkgs = mkPkgs system;
    lib = pkgs.lib;
  in {
    default = pkgs.mkShell ({
      packages = [
        btrc.packages.${system}.btrc-build
        btrc.packages.${system}.btrc-format
        btrc.packages.${system}.btrc-test
        btrc.packages.${system}.btrc-lsp
        btrc.packages.${system}.btrcpy
        pkgs.pkg-config
        pkgs.gitMinimal
      ] ++ lib.optionals pkgs.stdenv.hostPlatform.isLinux [
        pkgs.gtk4
        pkgs.libadwaita
        pkgs.wayland
        pkgs.qt6.qtbase
        pkgs.xvfb-run
      ];
    } // lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
      BTRC_GSETTINGS_SCHEMAS = "${pkgs.gtk4}/share/gsettings-schemas/${pkgs.gtk4.name}/glib-2.0/schemas";
      BTRC_WAYLAND_CLIENT_LIB = "${pkgs.wayland}/lib";
    });
  })
