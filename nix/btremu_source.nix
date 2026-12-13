# The immutable declarative configuration payload.
{ lib, stdenvNoCC }:

let
  repositoryRoot = ../.;
  runtimeSource = lib.fileset.toSource {
    root = repositoryRoot;
    fileset = lib.fileset.unions [
      (repositoryRoot + "/resources")
      (repositoryRoot + "/src/ui")
      (repositoryRoot + "/goals.toml")
    ];
  };
in
stdenvNoCC.mkDerivation {
  pname = "btremu-source";
  version = "0.2.0";
  src = runtimeSource;
  dontBuild = true;

  installPhase = ''
    mkdir -p "$out/share/btremu"
    cp -r resources "$out/share/btremu/resources"
    mkdir -p "$out/share/btremu/src"
    cp -r src/ui "$out/share/btremu/src/ui"
    cp goals.toml "$out/share/btremu/goals.toml"
  '';

  meta = {
    description = "BTREmu declarative configuration and assets";
    license = with lib.licenses; [ mit isc gpl2Plus gpl3Plus mpl20 ];
  };
}
