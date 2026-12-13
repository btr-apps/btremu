# The btremu CLI: the compiled program plus its configuration payload.
{ lib, symlinkJoin, makeWrapper, btremuProgram, btremuSource }:

symlinkJoin {
  name = "btremu-cli";
  paths = [ btremuProgram btremuSource ];
  nativeBuildInputs = [ makeWrapper ];

  postBuild = ''
    mkdir -p "$out/bin"
    makeWrapper "$out/lib/btremu/btremu-btrc" "$out/bin/btremu" \
      --set BTREMU_SOURCE_ROOT "$out/share/btremu/resources"
  '';

  meta = {
    description = "BTREmu CLI";
    license = btremuSource.meta.license;
    mainProgram = "btremu";
  };
}
