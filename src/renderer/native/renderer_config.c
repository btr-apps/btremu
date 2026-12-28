// What the launch asked the renderer to draw: BTREMU_RENDER_* parsed into the two variants (A, and B for
// 16:9 pictures) and the global switches. A live bezel or shader choice re-parses the variant keys from
// the variants file's section instead of the environment. No GL, so the contracts parse it directly.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
struct RendererVariantConfig {
	int declared;
	struct RendererPath bezel_id;  // BTREMU_RENDER_BEZEL_ID: the package name, for the debug line
	struct RendererPath shader_preset;
	struct RendererPath art;
	struct RendererPath background;
	int canvas_width;   // BTREMU_RENDER_CANVAS: the pixel grid the layers and screens are addressed in
	int canvas_cover;   // BTREMU_RENDER_CANVAS_FIT=cover: a scene fills the screen instead of letterboxing
	int canvas_height;
	struct RendererNormalizedHole canvas_shell;  // BTREMU_RENDER_CANVAS_SHELL: the device's silhouette on the canvas, unset when it is all plate
	int layer_count;
	struct RendererLayerConfig layers[8];
	int layout;
	int frame_set;
	float frame_width;
	float frame_r;
	float frame_g;
	float frame_b;
	struct RendererScreenConfig screens[2];
	int nominal_lines;  // BTREMU_RENDER_SURFACE_0_NATIVE's lines less its crop: the frame a single screen's set is sized for (RendererNominalFrame), 0 the reported height
	int shader_available;  // the preset file is there to read: a stat, never a read of the file on the frame path
};

struct RendererConfig {
	int loaded;
	int shaders_enabled;
	int bezels_enabled;
	int placement;  // BTREMU_RENDER_PLACEMENT, a BTREMU_PLACEMENT_* Fit state; with no bezel only whole or not counts
	int active_variant;
	float display_aspect;
	float frames_per_second;
	unsigned int frame_delta_ms;
	int frame_direction;  // 1 forward, -1 while rewinding (forwarded to shader chain frame options)
	float dual_screen_gap;  // BTREMU_RENDER_DUAL_GAP: space between two screens, fraction of width
	struct RendererPath system_id;
	struct RendererPath emulator_id;
	struct RendererSurfaceCrop surface_crops[2];  // BTREMU_RENDER_SURFACE_<n>_CROP: what the emulator hands over that is no picture
	struct RendererRenderScale render_scale;  // BTREMU_RENDER_SCALE and BTREMU_RENDER_SURFACE_SCALED
	struct RendererVariantConfig variants[4];  // A and B are emitted; C and D stay undeclared
};

int BTREMU_PLACEMENT_GAME = 1;  // integer game: the picture at the largest whole step, the bezel round it cropped by the display
int BTREMU_PLACEMENT_BEZEL = 2;  // integer bezel: the whole bezel on screen (1% may leave it), the picture at the largest whole step that allows it
int BTREMU_PLACEMENT_GAME_FRACTIONAL = 3;  // non-integer game: the picture as large as the display allows at its aspect
int BTREMU_PLACEMENT_BEZEL_FRACTIONAL = 4;  // non-integer bezel: the whole bezel as large as the display allows, the picture in its opening


/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererConfig;
struct RendererVariantConfig;
struct RendererVariantOverlay;
/* BTREMU_PROTOS */
int RendererConfiguration_placementCode(char* value);
bool RendererConfiguration_wholeSteps(int placement);
bool RendererConfiguration_pictureFirst(int placement);
void RendererConfiguration_reloadVariants(struct RendererConfig* config, struct RendererVariantOverlay* overlay);
unsigned long long RendererConfiguration_mix(unsigned long long value, char* text);
unsigned long long RendererConfiguration_imageSignature(struct RendererConfig* config);
void RendererConfiguration_loadVariant(struct RendererVariantConfig* variant, char* suffix);
struct RendererVariantConfig* RendererConfiguration_active(struct RendererConfig* config);
char* RendererConfiguration_lanePreset(struct RendererConfig* config, int lane);
char* RendererConfiguration_shaderPreset(struct RendererConfig* config);
bool RendererConfiguration_shaderAvailable(struct RendererConfig* config);
float RendererConfiguration_widescreenThreshold(void);
int RendererConfiguration_select(struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame);
void RendererConfiguration_load(struct RendererConfig* config);
long long RendererClock_milliseconds(void);
long long RendererClock_epochMilliseconds(void);

int RendererConfiguration_placementCode(char* value) {  // BTREMU_RENDER_PLACEMENT and the variants file's placement ids; anything else (the retired fit) is integer bezel
		if (value == NULL) { return BTREMU_PLACEMENT_BEZEL; }
		if (strcmp(value, "game") == 0) { return BTREMU_PLACEMENT_GAME; }
		if (strcmp(value, "game_fractional") == 0) { return BTREMU_PLACEMENT_GAME_FRACTIONAL; }
		if (strcmp(value, "bezel_fractional") == 0) { return BTREMU_PLACEMENT_BEZEL_FRACTIONAL; }
		return BTREMU_PLACEMENT_BEZEL;
	}


bool RendererConfiguration_wholeSteps(int placement) { return placement != BTREMU_PLACEMENT_GAME_FRACTIONAL && placement != BTREMU_PLACEMENT_BEZEL_FRACTIONAL; }
  // the integer states: every native pixel k by k

bool RendererConfiguration_pictureFirst(int placement) { return placement == BTREMU_PLACEMENT_GAME || placement == BTREMU_PLACEMENT_GAME_FRACTIONAL; }
  // the game states: the picture sized by the display, the bezel round it

void RendererConfiguration_reloadVariants(struct RendererConfig* config, struct RendererVariantOverlay* overlay) {  // A and B from one section; C and D stay undeclared
		if (config == NULL || overlay == NULL) { return; }
		RendererLookup.overlay = overlay;
		RendererConfiguration_loadVariant(&config->variants[0], "");
		RendererConfiguration_loadVariant(&config->variants[1], "_B");
		memset(&config->variants[2], 0, sizeof(struct RendererVariantConfig) * (size_t)2);
		config->shaders_enabled = RendererConfigKeys_enabled("BTREMU_RENDER_SHADERS") ? 1 : 0;
		config->bezels_enabled = RendererConfigKeys_enabled("BTREMU_RENDER_BEZELS") ? 1 : 0;
		RendererLookup.overlay = NULL;
	}


unsigned long long RendererConfiguration_mix(unsigned long long value, char* text) {  // FNV-1a over TEXT and a separator
		for (int index = 0; text != NULL && text[index] != 0; index++) { value = (value ^ (unsigned long long)(unsigned char)text[index]) * 1099511628211ULL; }
		return (value ^ 124ULL) * 1099511628211ULL;
	}


unsigned long long RendererConfiguration_imageSignature(struct RendererConfig* config) {  // every image file the variants draw: unchanged, no image reloads
		unsigned long long value = 1469598103934665603ULL;
		for (int variantIndex = 0; variantIndex < 4; variantIndex++) {
			struct RendererVariantConfig* variant = &config->variants[variantIndex];
			value = RendererConfiguration_mix(value, variant->art.value);
			value = RendererConfiguration_mix(value, variant->background.value);
			for (int layer = 0; layer < variant->layer_count; layer++) { value = RendererConfiguration_mix(value, variant->layers[layer].file.value); }
			for (int lane = 0; lane < 2; lane++) { value = RendererConfiguration_mix(value, variant->screens[lane].glass.value); }
		}
		return value;
	}


void RendererConfiguration_loadVariant(struct RendererVariantConfig* variant, char* suffix) {
		char name[128];
		memset(variant, 0, sizeof(struct RendererVariantConfig));
		snprintf(name, sizeof(name), "BTREMU_RENDER_BEZEL_ID%s", suffix);
		RendererConfigKeys_copyEnvironment(&variant->bezel_id, name);
		snprintf(name, sizeof(name), "BTREMU_RENDER_SHADER_PRESET%s", suffix);
		RendererConfigKeys_copyEnvironment(&variant->shader_preset, name);
		snprintf(name, sizeof(name), "BTREMU_RENDER_ART%s", suffix);
		RendererConfigKeys_copyEnvironment(&variant->art, name);
		snprintf(name, sizeof(name), "BTREMU_RENDER_BACKGROUND%s", suffix);
		RendererConfigKeys_copyEnvironment(&variant->background, name);
		snprintf(name, sizeof(name), "BTREMU_RENDER_LAYOUT%s", suffix);
		variant->layout = RendererConfigKeys_parseLayout(RendererConfigKeys_lookup(name));
		snprintf(name, sizeof(name), "BTREMU_RENDER_CANVAS%s", suffix);
		char* canvas = RendererConfigKeys_lookup(name);
		if (canvas == NULL || sscanf(canvas, "%d,%d", &variant->canvas_width, &variant->canvas_height) != 2 || variant->canvas_width < 1 || variant->canvas_height < 1) {
			variant->canvas_width = 0;
			variant->canvas_height = 0;
		}
		snprintf(name, sizeof(name), "BTREMU_RENDER_CANVAS_FIT%s", suffix);
		char* canvasFit = RendererConfigKeys_lookup(name);
		variant->canvas_cover = canvasFit != NULL && strcmp(canvasFit, "cover") == 0 ? 1 : 0;
		snprintf(name, sizeof(name), "BTREMU_RENDER_CANVAS_SHELL%s", suffix);
		RendererConfigKeys_parseHole(&variant->canvas_shell, name);
		snprintf(name, sizeof(name), "BTREMU_RENDER_LAYER_COUNT%s", suffix);
		char* countText = RendererConfigKeys_lookup(name);
		int declaredLayers = countText == NULL ? 0 : atoi(countText);
		if (declaredLayers > 8) { declaredLayers = 8; }
		variant->layer_count = 0;
		for (int index = 0; index < declaredLayers; index++) {
			snprintf(name, sizeof(name), "BTREMU_RENDER_LAYER_%d%s", index, suffix);
			if (RendererConfigKeys_parseLayer(&variant->layers[variant->layer_count], RendererConfigKeys_lookup(name))) { variant->layer_count++; }
		}
		snprintf(name, sizeof(name), "BTREMU_RENDER_FRAME%s", suffix);
		char* frame = RendererConfigKeys_lookup(name);
		int parsed = frame == NULL ? 0 : sscanf(frame, "%f,%f,%f,%f", &variant->frame_width, &variant->frame_r, &variant->frame_g, &variant->frame_b);  // width, r, g, b: the frame rounds concentric with its opening
		if (parsed == 4 && variant->frame_width > 0.0f) { variant->frame_set = 1; }
		for (int index = 0; index < 2; index++) {
			RendererConfigKeys_loadScreen(&variant->screens[index], index, suffix);
		}
		variant->nominal_lines = RendererNominalFrame_load();  // the system's, the same in every variant
		variant->shader_available = RendererFileProbe_readable(variant->shader_preset.value) ? 1 : 0;
		variant->declared = (variant->art.value[0] != 0 || variant->layer_count > 0 || variant->shader_preset.value[0] != 0 || variant->layout != BTREMU_LAYOUT_FIXED || variant->screens[0].tube.set != 0) ? 1 : 0;
	}


struct RendererVariantConfig* RendererConfiguration_active(struct RendererConfig* config) { return &config->variants[config->active_variant]; }


char* RendererConfiguration_lanePreset(struct RendererConfig* config, int lane) {  // the screen's own preset, else the variant's, else variant A's
		struct RendererVariantConfig* active = RendererConfiguration_active(config);
		if (lane >= 0 && lane < 2 && active->screens[lane].shader.value[0] != 0 && active->screens[lane].shader_available != 0) {
			return active->screens[lane].shader.value;
		}
		if (active->shader_preset.value[0] != 0) {
			return active->shader_preset.value;
		}
		return config->variants[0].shader_preset.value;
	}


char* RendererConfiguration_shaderPreset(struct RendererConfig* config) { return RendererConfiguration_lanePreset(config, 0); }


bool RendererConfiguration_shaderAvailable(struct RendererConfig* config) {
		if (config == NULL) { return false; }
		char* preset = RendererConfiguration_lanePreset(config, 0);
		if (preset == NULL || preset[0] == 0) { return false; }
		struct RendererVariantConfig* active = RendererConfiguration_active(config);
		if (active->screens[0].shader.value[0] != 0 && active->screens[0].shader_available != 0) { return true; }
		if (active->shader_preset.value[0] != 0) { return active->shader_available != 0; }
		return config->variants[0].shader_available != 0;
	}


float RendererConfiguration_widescreenThreshold(void) {  // halfway between the 4:3 and 16:9 pictures
		float standard = 4.0f / 3.0f;
		float widescreen = 16.0f / 9.0f;
		return (standard + widescreen) * 0.5f;
	}


int RendererConfiguration_select(struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame) {
		int selected = 0;
		if (frame->layout_variant >= (unsigned int)BTREMU_RENDER_LAYOUT_DEFAULT && frame->layout_variant <= (unsigned int)BTREMU_RENDER_LAYOUT_VARIANT_D) {
			int explicitVariant = (int)frame->layout_variant - 1;
			if (config->variants[explicitVariant].declared != 0) {
				selected = explicitVariant;
			}
		} else if (frame->presentation_aspect >= RendererConfiguration_widescreenThreshold() && config->variants[1].declared != 0) {
			selected = 1;
		}
		config->active_variant = selected;
		return selected;
	}


void RendererConfiguration_load(struct RendererConfig* config) {
		if (config == NULL || config->loaded != 0) { return; }
		memset(config, 0, sizeof(struct RendererConfig));
		config->loaded = 1;
		config->shaders_enabled = 1;
		config->bezels_enabled = 1;
		config->frames_per_second = 60.0f;
		config->frame_delta_ms = 17;
		char* value = getenv("BTREMU_RENDER_SHADERS");
		if (value != NULL && value[0] == '0') { config->shaders_enabled = 0; }
		value = getenv("BTREMU_RENDER_BEZELS");
		if (value != NULL && value[0] == '0') { config->bezels_enabled = 0; }
		value = getenv("BTREMU_RENDER_PLACEMENT");
		config->placement = RendererConfiguration_placementCode(value);
		value = getenv("BTREMU_RENDER_ASPECT");
		if (value != NULL) {
			float width = 0.0f;
			float height = 0.0f;
			if (sscanf(value, "%f:%f", &width, &height) == 2 && height > 0.0f) {
				config->display_aspect = width / height;
			} else {
				config->display_aspect = (float)atof(value);
			}
		}
		value = getenv("BTREMU_RENDER_FPS");
		if (value != NULL && atof(value) > 0.0) {
			config->frames_per_second = (float)atof(value);
		}
		value = getenv("BTREMU_RENDER_FRAME_DELTA_MS");
		if (value != NULL && atoi(value) > 0) {
			config->frame_delta_ms = (unsigned int)atoi(value);
		}
		value = getenv("BTREMU_RENDER_DUAL_GAP");
		if (value != NULL) { config->dual_screen_gap = RendererConfigKeys_clamp01((float)atof(value)); }
		RendererConfigKeys_copyEnvironment(&config->system_id, "BTREMU_RENDER_SYSTEM_ID");
		RendererConfigKeys_copyEnvironment(&config->emulator_id, "BTREMU_RENDER_EMULATOR_ID");
		RendererSurfaceCropping_load(config->surface_crops);
		RendererRenderScaling_load(&config->render_scale);
		char* suffixes[2] = {"", "_B"};
		for (int index = 0; index < 2; index++) {
			RendererConfiguration_loadVariant(&config->variants[index], suffixes[index]);
		}
	}




long long RendererClock_milliseconds(void) {  // monotonic, for the reload check and retry backoff
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		return (long long)now.tv_sec * 1000LL + (long long)(now.tv_nsec / 1000000L);
	}


long long RendererClock_epochMilliseconds(void) {  // wall clock, for debug lines a harness lines up with its own date +%s%3N
		struct timespec now;
		clock_gettime(CLOCK_REALTIME, &now);
		return (long long)now.tv_sec * 1000LL + (long long)(now.tv_nsec / 1000000L);
	}


