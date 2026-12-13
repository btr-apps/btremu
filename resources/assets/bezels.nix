# The bezel-art asset tree for BTREmu, driven by resources/assets/bezels.json (recipe types copy,
# flatten, recolor, glass, scene).
#
# (default / `btremu-bezels`) bakes every recipe here, on the machine that builds BTREmu: verbatim
#   `copy` files are byte-checked against their pinned hashes;
#   plates derived from the Duimon and Soqueroeu packs are rendered with imagemagick over the
#   pinned upstreams and checked for their declared size and PNG type only. The repository
#   carries no bezel art. Duimon's licence forbids sharing adaptations; see NOTICE.md.
#
# Output layout: share/btremu/<asset key> (what the launcher joins "assets/..." onto).
{ lib, stdenvNoCC, fetchFromGitHub, imagemagick }:

let
  sources = lib.importJSON ./bezels.json;

  githubTrees = lib.mapAttrs
    (_: spec: fetchFromGitHub {
      inherit (spec) owner repo rev;
      hash = spec.nar_hash;
    })
    (lib.filterAttrs (_: spec: spec.kind == "github") sources.upstreams);

  imageTypes = [ "copy" "flatten" "recolor" "glass" "scene" ];
  imageAssets = lib.filterAttrs (_: recipe: lib.elem recipe.type imageTypes)
    sources.assets;

  validOutputMetadata = recipe:
    let output = recipe.output or { };
    in recipe ? output
      && output ? width && builtins.isInt output.width && output.width > 0
      && output ? height && builtins.isInt output.height && output.height > 0
      && output ? bit_depth && builtins.isInt output.bit_depth
      && lib.elem output.bit_depth [ 8 16 ]
      && output ? color_type && builtins.isInt output.color_type
      && lib.elem output.color_type [ 2 6 ]
      && (!(output ? sha256) || (builtins.isString output.sha256
        && builtins.match "^[0-9a-f]{64}$" output.sha256 != null));  # generated art is baked here, so only its shape is pinned
  invalidOutputMetadata = lib.attrNames
    (lib.filterAttrs (_: recipe: recipe ? output && !validOutputMetadata recipe)
      imageAssets);
  outputMatchesCrop = recipe:
    let
      crop = builtins.match
        "^([0-9]+)x([0-9]+)[+][0-9]+[+][0-9]+$"
        (recipe.crop or "");
    in !(recipe ? output && recipe ? crop)
      || (crop != null
        && recipe.output.width == builtins.fromJSON (builtins.elemAt crop 0)
        && recipe.output.height == builtins.fromJSON (builtins.elemAt crop 1));
  outputCropMismatches = lib.attrNames
    (lib.filterAttrs (_: recipe: !outputMatchesCrop recipe) imageAssets);

  copyAssets = lib.filterAttrs (_: recipe: recipe.type == "copy") imageAssets;
  copyAssetsMissingHashes = lib.attrNames
    (lib.filterAttrs (_: recipe: !(recipe ? file_sha256)) copyAssets);

  outFile = key: ''"$out/share/btremu/${key}"'';
  treePath = recipe: path: "${githubTrees.${recipe.from}}/${path}";
  treeFile = recipe: path: ''"${treePath recipe path}"'';

  copyUpstreamFile = key: recipe:
    let source = treePath recipe recipe.path;
    in ''
      if [ ! -f "${source}" ]; then
        echo "btremu-bezels: missing pinned upstream file for ${key}: ${source}" >&2
        exit 1
      fi
      actualHash="$(sha256sum "${source}" | cut -d ' ' -f 1)"
      if [ "$actualHash" != "${recipe.file_sha256}" ]; then
        echo "btremu-bezels: file hash mismatch for ${key}: $actualHash != ${recipe.file_sha256}" >&2
        exit 1
      fi
      cp "${source}" ${outFile key}
      if ! cmp -s "${source}" ${outFile key}; then
        echo "btremu-bezels: staged bytes differ from pinned upstream for ${key}" >&2
        exit 1
      fi
    '';

  # Composite an already-baked, pixel-aligned asset (e.g. the GBC glass layer,
  # which carries Duimon's authentic rainbow "GAME BOY COLOR" wordmark) over a
  # rendered device as the LAST step, so it survives any recolor tint. The
  # overlay asset shares the shell's crop, so no resize/placement is needed.
  overlayAssetPass = recipe:
    lib.optionalString (recipe ? overlay_asset)
      '' \( ${outFile recipe.overlay_asset} \) -compose Over -composite '';

  # Output metadata binds the checked-in package bytes to the deterministic
  # generator. Read the PNG IHDR directly so the normal stager stays free of
  # ImageMagick and cannot silently ship an old, differently cropped bitmap.
  verifyOutput = key: recipe:
    lib.optionalString (recipe ? output) ''
      set -- $(od -An -tu1 -N10 -j16 ${outFile key})
      actualWidth=$(( $1 * 16777216 + $2 * 65536 + $3 * 256 + $4 ))
      actualHeight=$(( $5 * 16777216 + $6 * 65536 + $7 * 256 + $8 ))
      actualBitDepth=$9
      actualColorType=''${10}
      if [ "$actualWidth" -ne ${toString recipe.output.width} ] \
          || [ "$actualHeight" -ne ${toString recipe.output.height} ] \
          || [ "$actualBitDepth" -ne ${toString recipe.output.bit_depth} ] \
          || [ "$actualColorType" -ne ${toString recipe.output.color_type} ]; then
        echo "btremu-bezels: PNG metadata mismatch for ${key}: ''${actualWidth}x''${actualHeight} depth=''${actualBitDepth} color=''${actualColorType}" >&2
        exit 1
      fi
    '' + lib.optionalString (recipe ? output && recipe.output ? sha256) ''
      actualHash="$(sha256sum ${outFile key} | cut -d ' ' -f 1)"
      if [ "$actualHash" != "${recipe.output.sha256}" ]; then
        echo "btremu-bezels: output hash mismatch for ${key}: $actualHash != ${recipe.output.sha256}" >&2
        exit 1
      fi
    '';

  render = key: recipe:
    ''
      mkdir -p "$(dirname "$out/share/btremu/${key}")"
    '' + ({
      copy = copyUpstreamFile key recipe;
      # -flatten merges the whole layer stack; pairwise -composite would only
      # merge the last two layers (the GBC LED-layer regression). A layer set
      # may include its own screen-lens/glass layer (e.g. GBC_Glass with the
      # authentic wordmark) as the topmost entry so the logo bakes in aligned.
      flatten =
        if recipe ? crop then ''
          magick ${lib.concatMapStringsSep " " (layer: treeFile recipe layer) recipe.layers} \
            -background none -flatten -resize '2048x2048>' \
            -crop ${recipe.crop} +repage ${outFile key}
        ''
        else ''
          magick ${lib.concatMapStringsSep " " (layer: treeFile recipe layer) recipe.layers} \
            -background none -flatten -resize '2048x2048>' ${outFile key}
        '';
      # scene: flatten pinned layers, multiply the ambient lighting plate over
      # them (opacity blends the plate toward white first, so 1.0 is the full
      # late-night darkening and 0.0 is daylight), then downscale.
      scene = let
        ambient = recipe.ambient or null;
        ambientFile = ''"${githubTrees.${ambient.from}}/${ambient.path}"'';
        lift = toString (builtins.floor ((1.0 - (ambient.opacity or 1.0)) * 100.0 + 0.5));
      in ''
        magick ${lib.concatMapStringsSep " " (layer: treeFile recipe layer) recipe.layers} \
          -background none -flatten "PNG32:$TMPDIR/scene.png"
        sceneDims=$(magick identify -format "%wx%h" "$TMPDIR/scene.png")
        magick "$TMPDIR/scene.png" ${lib.optionalString (ambient != null)
          ''\( ${ambientFile} -resize "$sceneDims!" -fill white -colorize ${lift}% \) -compose Multiply -composite ''} \
          ${lib.optionalString (recipe ? resize) "-resize '${recipe.resize}' "}"PNG32:$out/share/btremu/${key}"
      '';
      # glass keeps the live cutout mask in .a and reflections in .rgb;
      # PNG32 forces RGBA to survive the downscale.
      glass = ''
        magick ${treeFile recipe recipe.path} -resize '2048x2048>' \
          ${lib.optionalString (recipe ? crop) "-crop ${recipe.crop} +repage "}"PNG32:$out/share/btremu/${key}"
      '';
      # desaturate then Multiply a solid tint: preserves plastic shading + alpha.
      # Optional "brightness" (percent, default 100) lifts the base first —
      # multiply can only darken, so dark shells need the lift to hit
      # saturated colorway hues.
      recolor = ''
        magick ${outFile recipe.base} -modulate ${toString (recipe.brightness or 100)},0,100 \
          \( +clone -fill "${recipe.color}" -colorize 100% \) \
          -compose Multiply -composite -alpha on ${overlayAssetPass recipe}"PNG32:$out/share/btremu/${key}"
      '';
    }.${recipe.type}) + verifyOutput key recipe;

  # recolor reads its base from $out, so bases render first.
  phases = lib.partition (entry: entry.recipe.type != "recolor")
    (lib.mapAttrsToList (key: recipe: { inherit key recipe; }) imageAssets);
  renderScript = lib.concatMapStrings (entry: render entry.key entry.recipe)
    (phases.right ++ phases.wrong);

  # The stager bakes every derived plate from the pinned upstreams here, on the machine that
  # builds BTREmu: the repository carries recipes, never Duimon or Soqueroeu derivatives (their
  # licences forbid distributing adapted material). Verbatim copies stay byte-checked.

  imageAssetNames = lib.attrNames imageAssets;
in
assert lib.assertMsg (copyAssetsMissingHashes == [ ])
  "upstream copy recipes missing file_sha256: ${toString copyAssetsMissingHashes}";
assert lib.assertMsg (invalidOutputMetadata == [ ])
  "bezel recipes have invalid output metadata: ${toString invalidOutputMetadata}";
assert lib.assertMsg (outputCropMismatches == [ ])
  "bezel output geometry disagrees with its crop: ${toString outputCropMismatches}";
stdenvNoCC.mkDerivation {
  pname = "btremu-bezels";
  version = toString sources.schema_version;

  dontUnpack = true;

  nativeBuildInputs = [ imagemagick ];

  installPhase = ''
    runHook preInstall
    ${renderScript}
    runHook postInstall
  '';

  passthru = {
    inherit imageAssetNames;
  };

  meta = {
    description = "BTREmu bezel art baked from bezels.json recipes over the pinned upstreams";
    platforms = lib.platforms.all;
  };
}
