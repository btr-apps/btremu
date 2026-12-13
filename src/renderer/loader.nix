# What an emulator links instead of the renderer: the three ABI 3 entry points forwarding to
# libbtremurenderer.so at run time. Built from the loader's committed C and the header alone, so neither
# a renderer change nor a new compiler changes this derivation or the emulators that link it.
# loader/generated/btremu_renderer_loader.c is what btrcpy makes of loader/btremu_renderer_loader.btrc;
# generated.nix makes it afresh and the check `generated-c` holds the two together.
{ lib, stdenv, writeText, rendererRoot }:

let
  loaderSource = lib.fileset.toSource {
    root = rendererRoot;
    fileset = lib.fileset.unions [ (rendererRoot + "/loader/generated") (rendererRoot + "/loader/dlfcn_abi.h") ];
  };
  rendererHeader = import (rendererRoot + "/btremu_render_header.nix") { inherit writeText; };
in
stdenv.mkDerivation {
  pname = "btremu-renderer-loader";
  version = "3";
  src = loaderSource;
  dontConfigure = true;
  allowSubstitutes = false;  # compiled by BTREmu, never a cache binary
  buildPhase = ''
    $CC -c loader/generated/btremu_renderer_loader.c -Iloader -o btremu_renderer_loader.o -std=c11 -O2 -fPIC -Wall -Wno-unused-function
    $AR rcs libbtremurendererloader.a btremu_renderer_loader.o
  '';
  installPhase = ''
    install -Dm644 ${rendererHeader} "$out/include/btremu_renderer.h"
    install -Dm644 libbtremurendererloader.a "$out/lib/libbtremurendererloader.a"
  '';
  meta.description = "Run-time loader for libbtremurenderer (link with -lbtremurendererloader -ldl)";
}
