{ self, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let
    lib = (mkPkgs system).lib;
    packages = self.packages.${system};
    app = program: { type = "app"; inherit program; };
  in {
    btrc-build = app "${packages.btrc-build}/bin/btrc-build";
    btrcpy = app "${packages.btrcpy}/bin/btrcpy";
    btremu-cli = app "${packages.btremu-cli}/bin/btremu";
    btremu-ui = app "${packages.btremu-ui}/bin/btremu-ui";
  } // lib.optionalAttrs (packages ? btremu) {
    default = app "${packages.btremu}/bin/btremu";
    es-de = app "${packages.btremu}/bin/btremu-es-de";
  })
