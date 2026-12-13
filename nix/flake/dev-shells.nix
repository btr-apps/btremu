{ btrc, forAllSystems, ... }:

forAllSystems (system:
  let
    # Match btrc's nixpkgs so btrc-gpu, btrc-build, gcc, GTK4/libadwaita, and Qt6 share one glibc.
    pkgs = btrc.inputs.nixpkgs.legacyPackages.${system};
    lib = pkgs.lib;
  in {
    default = pkgs.mkShell ({
      packages = [
        btrc.packages.${system}.btrc
        btrc.packages.${system}.btrc-gpu
        btrc.packages.${system}.btrc-lsp
        pkgs.pkg-config
        pkgs.gitMinimal
        pkgs.python3
      ] ++ lib.optionals pkgs.stdenv.hostPlatform.isLinux [
        pkgs.gtk4.dev
        pkgs.glib.dev
        pkgs.libadwaita.dev
        pkgs.wayland.dev
        pkgs.wayland-protocols
        pkgs.wayland-scanner
        pkgs.libxkbcommon.dev
        pkgs.libglvnd.dev
        pkgs.qt6.qtbase
        pkgs.qt6.qtwayland
        pkgs.xvfb-run
      ];
    } // lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
      BTRC_GSETTINGS_SCHEMAS = "${pkgs.gtk4}/share/gsettings-schemas/${pkgs.gtk4.name}/glib-2.0/schemas";
      BTRC_WAYLAND_CLIENT_LIB = "${pkgs.wayland}/lib";
    });
  })
