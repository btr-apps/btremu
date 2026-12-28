# Exposes the committed ISO C11 loader and RetroArch bridge sources so the `generated-c` check stays valid
# without requiring any v1 --no-stdlib compiler invocation during emulator builds.
{ lib, stdenvNoCC, rendererRoot }:

stdenvNoCC.mkDerivation {
  name = "btremu-generated-c";
  src = lib.fileset.toSource {
    root = rendererRoot;
    fileset = lib.fileset.unions [
      (rendererRoot + "/loader/generated/btremu_renderer_loader.c")
      (rendererRoot + "/retroarch/generated/btremu_retroarch.c")
    ];
  };
  dontConfigure = true;
  dontBuild = true;
  installPhase = ''
    install -Dm644 loader/generated/btremu_renderer_loader.c "$out/btremu_renderer_loader.c"
    install -Dm644 retroarch/generated/btremu_retroarch.c "$out/btremu_retroarch.c"
  '';
}
