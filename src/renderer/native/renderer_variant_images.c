// The images a bezel variant draws (art plate, layers, background, glass) as textures. Loaded once a
// context is ready, and again when a live choice changes the variants; the program, the composition
// target, the menu texture and the shader chains stay as they are.

#include <string.h>

/* BTREMU_STRUCT_FWDS */
struct RendererConfig;
struct RendererGlApi;
struct RendererGlResources;
/* BTREMU_PROTOS */
void RendererVariantImages_unload(struct RendererGlApi* graphics, struct RendererGlResources* resources);
bool RendererVariantImages_loadVariant(struct RendererGlApi* graphics, struct RendererGlResources* resources, struct RendererConfig* config, int variantIndex);
bool RendererVariantImages_load(struct RendererGlApi* graphics, struct RendererGlResources* resources, struct RendererConfig* config);
bool RendererVariantImages_ensureActive(struct RendererGlApi* graphics, struct RendererGlResources* resources, struct RendererConfig* config);
bool RendererVariantImages_due(struct RendererGlResources* resources);

void RendererVariantImages_unload(struct RendererGlApi* graphics, struct RendererGlResources* resources) {  // deleting texture 0 is a no-op, so a first load passes through
		if (graphics->delete_textures != NULL) {
			graphics->delete_textures(4, resources->bezel_textures);
			graphics->delete_textures(4, resources->background_textures);
			graphics->delete_textures(8, resources->glass_textures);
			graphics->delete_textures(32, resources->layer_textures);
		}
		memset(resources->bezel_textures, 0, sizeof(resources->bezel_textures));
		memset(resources->background_textures, 0, sizeof(resources->background_textures));
		memset(resources->glass_textures, 0, sizeof(resources->glass_textures));
		memset(resources->layer_textures, 0, sizeof(resources->layer_textures));
		memset(resources->art_loaded, 0, sizeof(resources->art_loaded));
		memset(resources->art_width, 0, sizeof(resources->art_width));
		memset(resources->art_height, 0, sizeof(resources->art_height));
		memset(resources->layer_loaded, 0, sizeof(resources->layer_loaded));
		memset(resources->layer_width, 0, sizeof(resources->layer_width));
		memset(resources->layer_height, 0, sizeof(resources->layer_height));
		memset(resources->background_loaded, 0, sizeof(resources->background_loaded));
		memset(resources->background_width, 0, sizeof(resources->background_width));
		memset(resources->background_height, 0, sizeof(resources->background_height));
		memset(resources->glass_loaded, 0, sizeof(resources->glass_loaded));
		memset(resources->variant_loaded, 0, sizeof(resources->variant_loaded));
	}


bool RendererVariantImages_loadVariant(struct RendererGlApi* graphics, struct RendererGlResources* resources, struct RendererConfig* config, int variantIndex) {  // lazy-load one active bezel variant instead of decoding all 48 textures at boot
		if (variantIndex < 0 || variantIndex >= 4) { return true; }
		if (resources->variant_loaded[variantIndex] != 0) { return true; }
		struct RendererVariantConfig* variant = &config->variants[variantIndex];
		resources->underlay_key = 0ULL;  // new images may reuse an old texture's name
		graphics->active_texture((unsigned int)(RGL_TEXTURE0 + 1));
		resources->art_loaded[variantIndex] = RendererResources_loadImage(graphics, variant->art.value, &resources->bezel_textures[variantIndex], &resources->art_width[variantIndex], &resources->art_height[variantIndex]) ? 1 : 0;
		for (int layerIndex = 0; layerIndex < 8; layerIndex++) {
			int slot = variantIndex * 8 + layerIndex;
			resources->layer_loaded[slot] = 0;
			if (layerIndex >= variant->layer_count) { continue; }
			graphics->active_texture((unsigned int)(RGL_TEXTURE0 + 1));
			resources->layer_loaded[slot] = RendererResources_loadImage(graphics, variant->layers[layerIndex].file.value, &resources->layer_textures[slot], &resources->layer_width[slot], &resources->layer_height[slot]) ? 1 : 0;
			if (resources->layer_loaded[slot] == 0) { RendererAssetContract_layerFailed(&variant->layers[layerIndex], slot); }
		}
		graphics->active_texture((unsigned int)(RGL_TEXTURE0 + 6));
		resources->background_loaded[variantIndex] = RendererResources_loadImage(graphics, variant->background.value, &resources->background_textures[variantIndex], &resources->background_width[variantIndex], &resources->background_height[variantIndex]) ? 1 : 0;
		for (int lane = 0; lane < 2; lane++) {
			int glassWidth = 0;
			int glassHeight = 0;
			int slot = variantIndex * 2 + lane;
			graphics->active_texture((unsigned int)(RGL_TEXTURE0 + (lane == 0 ? 2 : 5)));
			resources->glass_loaded[slot] = RendererResources_loadImage(graphics, variant->screens[lane].glass.value, &resources->glass_textures[slot], &glassWidth, &glassHeight) ? 1 : 0;
		}
		graphics->active_texture((unsigned int)RGL_TEXTURE0);
		resources->variant_loaded[variantIndex] = 1;
		return RendererGlErrors_none(graphics);
	}


bool RendererVariantImages_load(struct RendererGlApi* graphics, struct RendererGlResources* resources, struct RendererConfig* config) {  // unload stale textures, then lazy-load only the active variant when bezels are enabled
		if (resources->variant_images_stale != 0) {  // a new variant reports its own missing assets
			RendererAssetReported = 0u;
			RendererLayerReported = 0u;
		}
		RendererVariantImages_unload(graphics, resources);
		resources->variant_images = 1;
		resources->variant_images_stale = 0;
		if (config->bezels_enabled == 0) { return true; }
		return RendererVariantImages_loadVariant(graphics, resources, config, config->active_variant);
	}


bool RendererVariantImages_ensureActive(struct RendererGlApi* graphics, struct RendererGlResources* resources, struct RendererConfig* config) {  // load the active variant on demand when switching variants or re-enabling bezels
		if (config->bezels_enabled == 0) { return true; }
		return RendererVariantImages_loadVariant(graphics, resources, config, config->active_variant);
	}


bool RendererVariantImages_due(struct RendererGlResources* resources) {  // a fresh context, or a live choice since the last load
		return RendererLiveSwitch_imagesDue(resources->ready, resources->variant_images, resources->variant_images_stale);
	}


