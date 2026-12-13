{ self, forAllSystems, mkPkgs, ... }:

forAllSystems (system:
  let
    lib = (mkPkgs system).lib;
    packages = self.packages.${system};
    app = program: { type = "app"; inherit program; };
  in {
    btrcpy = app "${packages.btrcpy}/bin/btrcpy";
    btremu-cli = app "${packages.btremu-cli}/bin/btremu";
  } // lib.optionalAttrs (packages ? btremu) {
    default = app "${packages.btremu}/bin/btremu";
    es-de = app "${packages.btremu}/bin/btremu-es-de";
  })
