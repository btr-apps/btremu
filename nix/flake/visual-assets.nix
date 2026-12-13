{
  pkgs,
  lib,
  repositoryRoot,
}:

let
  bezels = pkgs.callPackage (repositoryRoot + "/resources/assets/bezels.nix") { };
  shaders = pkgs.callPackage (repositoryRoot + "/resources/assets/shaders.nix") { };
  bezelManifest = lib.importJSON (repositoryRoot + "/resources/assets/bezels.json");
  shaderManifest = lib.importJSON (repositoryRoot + "/resources/assets/shaders.json");
  declaredNames = lib.attrNames bezelManifest.assets ++ lib.attrNames shaderManifest.assets;
  builtNames = bezels.imageAssetNames ++ shaders.shaderAssetNames;
  missingRecipes = lib.filter (name: !(lib.elem name builtNames)) declaredNames;
in
assert lib.assertMsg (
  missingRecipes == [ ]
) "assets missing a Nix recipe: ${toString missingRecipes}";
{
  combined = pkgs.symlinkJoin {
    name = "btremu-visual-assets";
    paths = [
      bezels
      shaders
    ];
    passthru = {
      assetNames = declaredNames;
      assetCount = lib.length declaredNames;
    };
  };
}
