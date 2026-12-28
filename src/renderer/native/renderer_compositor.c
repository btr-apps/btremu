// Semantic surface extraction, librashader lanes, and bezel composition.
// A bezel package (resources/bezels/<id>/bezel.json) arrives as BTREMU_RENDER_* env:
// per-screen tubes, shapes, looks, glass plates and shader presets, plus an
// optional art plate, background plate, drawn frame and computed dual layout.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
int BTREMU_FIT_ASPECT = 0;
int BTREMU_FIT_FILL = 1;
int BTREMU_FIT_INTEGER = 2;

struct RendererCompositorSource {
	char* vertex;  // the two GLSL files under $BTREMU_RENDER_COMPOSITOR_DIR, as last read
	char* fragment;
};

int RendererCompositorMissingReported = 0;  // survives resets, so a retried launch logs once
unsigned int RendererEarlyProgramId = 0u;  // the compositor program the worker linked for this context (RendererEarlyProgram), taken by initialize

  // the plain picture and the menu, when resources/render cannot be read or compiled at launch
/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererCompositionGeometry;
struct RendererCompositorSource;
struct RendererConfig;
struct RendererGlApi;
struct RendererGlResources;
struct RendererLaneGeometry;
struct RendererLayerConfig;
struct RendererPixelRect;
struct RendererScreenConfig;
struct RendererVariantConfig;
/* BTREMU_PROTOS */
char* RendererFallbackCompositor_vertex(void);
char* RendererFallbackCompositor_fragment(void);
void RendererFallbackCompositor_use(struct RendererCompositorSource* source);
char* RendererCompositorFiles_path(char* name);
char* RendererCompositorFiles_read(char* name);
bool RendererCompositorFiles_load(struct RendererCompositorSource* source);
void RendererCompositorFiles_discard(struct RendererCompositorSource* source);
void RendererGeometry_fit(int areaX, int areaY, int areaWidth, int areaHeight, int nativeWidth, int nativeHeight, float declaredAspect, int integerScaling, struct RendererLaneGeometry* lane);
void RendererGeometry_nominal(int areaX, int areaY, int areaWidth, int areaHeight, float declaredAspect, int integerScaling, int nominalLines, struct RendererLaneGeometry* lane);
void RendererGeometry_placeInTube(struct RendererLaneGeometry* lane, struct RendererScreenConfig* screen, struct RendererPixelRect* tube, struct RendererPixelRect* image, float declaredAspect, int integerScaling);
void RendererGeometry_background(struct RendererCompositionGeometry* geometry, int areaWidth, int areaHeight, int imageWidth, int imageHeight);
bool RendererGeometry_resolve(struct BtrEmuRenderFrameGl* frame, struct RendererConfig* config, struct RendererGlResources* resources, struct RendererCompositionGeometry* geometry);
void RendererResourceFailure_clear(struct RendererGlResources* resources);
int RendererResourceFailure_set(struct RendererGlResources* resources, int status, char* reason);
bool RendererResources_releaseCurrentContext(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned long long contextGeneration);
void RendererResources_abandonDestroyedContext(struct RendererGlResources* resources);
bool RendererResources_current(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned long long contextGeneration);
void RendererResources_normalizeUnpack(struct RendererGlApi* gl);
void RendererResources_configureTexture(struct RendererGlApi* gl, unsigned int texture, int filter);
void RendererResources_mipmap(struct RendererGlApi* gl);
bool RendererResources_loadImage(struct RendererGlApi* gl, char* path, unsigned int* texture, int* width, int* height);
void RendererResources_bindSamplers(struct RendererGlApi* gl, struct RendererGlResources* resources);
void RendererResources_lookupUniforms(struct RendererGlApi* gl, struct RendererGlResources* resources);
unsigned int RendererResources_link(struct RendererGlApi* gl, struct RendererCompositorSource* source);
void RendererResources_relinkIfChanged(struct RendererGlApi* gl, struct RendererGlResources* resources);
int RendererResources_uniform(struct RendererGlApi* gl, struct RendererGlResources* resources, char* name);
bool RendererResources_initialize(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererConfig* config, unsigned long long contextGeneration);
bool RendererResources_finish(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned long long contextGeneration);
BtrEmuLibrashaderOpenGLChain* RendererShaderPasses_lane(int index);
void RendererShaderPasses_setLane(int index, BtrEmuLibrashaderOpenGLChain* lane);
void RendererShaderPasses_resetLane(int index, struct RendererGlResources* resources, unsigned long long contextGeneration);
bool RendererShaderPasses_presetAvailable(struct RendererConfig* config);
bool RendererShaderPasses_prepareTexture(struct RendererGlApi* gl, unsigned int texture, int width, int height, bool resize, int filter, int* configured);
bool RendererShaderPasses_needsReflectionMipmaps(struct RendererConfig* config, struct RendererVariantConfig* variant, int laneIndex, int framed);
bool RendererShaderPasses_extract(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererLaneGeometry* lane, int index, bool reflectionMips);
void RendererShaderPasses_scanlines(BtrEmuLibrashaderOpenGLChain *chain, struct RendererLaneGeometry* lane);
bool RendererShaderPasses_render(struct RendererGlApi* gl, struct RendererConfig* config, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererLaneGeometry* lane, int index, bool reflectionMips, bool staging);
void RendererAssetContract_missing(struct RendererGlResources* resources, int bit, char* reason);
void RendererAssetContract_report(struct RendererConfig* config, struct RendererGlResources* resources, int surfaceCount);
void RendererAssetContract_layerFailed(struct RendererLayerConfig* layer, int slot);
void RendererCompositor_setRect(struct RendererGlApi* gl, int location, int x, int y, int width, int height);
void RendererCompositor_set4(struct RendererGlApi* gl, int location, float a, float b, float c, float d);
void RendererCompositor_drawLayers(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool above);
void RendererCompositor_roomLight(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool layered);
bool RendererCompositor_paintedLens(struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry);
void RendererCompositor_drawLensMirror(struct RendererGlApi* gl, struct RendererGlResources* resources);
void RendererCompositor_drawPass(struct RendererGlApi* gl, struct RendererGlResources* resources, int pass, bool blend);
void RendererCompositor_laneUniforms(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererScreenConfig* screen, struct RendererLaneGeometry* lane, struct RendererCompositionGeometry* geometry, bool bezel, int index);
unsigned long long RendererCompositor_lookKey(struct RendererGlResources* resources, struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, bool staging);
int RendererCompositor_game(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, bool staging);
bool RendererUnderlay_prepare(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame);
bool RendererUnderlay_worth(struct RendererGlResources* resources, struct RendererVariantConfig* variant, int variantIndex);
unsigned long long RendererUnderlay_mix(unsigned long long hash, void* data, int size);
unsigned long long RendererUnderlay_key(struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool background);
bool RendererUnderlay_draw(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool background);

char* RendererFallbackCompositor_vertex(void) { return "#version 330 core\nvoid main(){vec2 p=vec2((gl_VertexID==1)?3.0:-1.0,(gl_VertexID==2)?3.0:-1.0);gl_Position=vec4(p,0.0,1.0);}\n"; }


char* RendererFallbackCompositor_fragment(void) { return "#version 330 core\nout vec4 frag;\nuniform sampler2D uGame;uniform sampler2D uGame2;uniform sampler2D uMenu;\nuniform vec4 uRect;uniform vec4 uRect2;uniform vec4 uFlags;uniform vec4 uRotation;uniform vec4 uMenuRect;uniform float uPass;uniform float uMenuOn;\nbool inside(vec2 p,vec4 r){return p.x>=r.x&&p.x<=r.x+r.z&&p.y>=r.y&&p.y<=r.y+r.w;}\nvec2 uv(vec2 p,vec4 r){return(p-r.xy)/r.zw;}\nvec2 rotatedUv(vec2 q,float r){if(r<0.5)return q;if(r<1.5)return vec2(1.0-q.y,q.x);if(r<2.5)return vec2(1.0-q.x,1.0-q.y);return vec2(q.y,1.0-q.x);}\nvoid main(){vec2 p=gl_FragCoord.xy;\n if(uPass>3.5)discard;\n if(uPass<0.5){frag=vec4(0.0,0.0,0.0,1.0);return;}\n if(uPass<1.5){if(inside(p,uRect)){frag=vec4(texture(uGame,rotatedUv(uv(p,uRect),uRotation.x)).rgb,1.0);return;}\n  if(uFlags.x>0.5&&inside(p,uRect2)){frag=vec4(texture(uGame2,rotatedUv(uv(p,uRect2),uRotation.y)).rgb,1.0);return;}discard;}\n if(uPass<2.5)discard;\n if(uMenuOn<0.5||!inside(p,uMenuRect))discard;vec2 q=uv(p,uMenuRect);q.y=1.0-q.y;frag=texture(uMenu,q);\n}\n"; }


void RendererFallbackCompositor_use(struct RendererCompositorSource* source) {  // becomes the current text, so a fixed file reloads over it
		RendererCompositorFiles_discard(source);
		source->vertex = strdup(RendererFallbackCompositor_vertex());
		source->fragment = strdup(RendererFallbackCompositor_fragment());
		fprintf(stderr, "btremu-renderer: resources/render is missing or does not compile; drawing the plain fallback until it is fixed\n");
	}




char* RendererCompositorFiles_path(char* name) {  // $BTREMU_RENDER_COMPOSITOR_DIR/<name>, malloc'd, or null without the directory
		char* dir = getenv("BTREMU_RENDER_COMPOSITOR_DIR");
		if (dir == NULL || dir[0] == 0) { return NULL; }
		int length = (int)strlen(dir) + (int)strlen(name) + 2;
		char* full = (char*)malloc((size_t)length);
		if (full == NULL) { return NULL; }
		snprintf(full, (size_t)length, "%s/%s", dir, name);
		return full;
	}


char* RendererCompositorFiles_read(char* name) {  // the whole file as text, malloc'd, or null
		char* full = RendererCompositorFiles_path(name);
		if (full == NULL) { return NULL; }
		FILE* file = fopen(full, "rb");
		free((void*)full);
		if (file == NULL) { return NULL; }
		if (fseek(file, 0L, SEEK_END) != 0) { fclose(file); return NULL; }
		int size = (int)ftell(file);
		if (size < 0 || size > 4000000 || fseek(file, 0L, SEEK_SET) != 0) { fclose(file); return NULL; }
		char* text = (char*)malloc((size_t)(size + 1));
		if (text == NULL) { fclose(file); return NULL; }
		int got = (int)fread(text, 1, (size_t)size, file);
		fclose(file);
		if (got != size) { free((void*)text); return NULL; }
		text[got] = 0;
		return text;
	}


bool RendererCompositorFiles_load(struct RendererCompositorSource* source) {  // both files; true when something new was read
		char* vertex = RendererCompositorFiles_read("compositor.vert");
		char* fragment = RendererCompositorFiles_read("compositor.frag");
		if (vertex == NULL || fragment == NULL) {
			if (vertex != NULL) { free((void*)vertex); }
			if (fragment != NULL) { free((void*)fragment); }
			if (RendererCompositorMissingReported == 0) {
				char* dir = getenv("BTREMU_RENDER_COMPOSITOR_DIR");
				fprintf(stderr, "btremu-renderer: no compositor.vert/compositor.frag under %s\n", dir == NULL ? "(BTREMU_RENDER_COMPOSITOR_DIR unset)" : dir);
				RendererCompositorMissingReported = 1;
			}
			return false;
		}
		bool changed = source->vertex == NULL || source->fragment == NULL || strcmp(source->vertex, vertex) != 0 || strcmp(source->fragment, fragment) != 0;
		if (!changed) { free((void*)vertex); free((void*)fragment); return false; }
		if (source->vertex != NULL) { free((void*)source->vertex); }
		if (source->fragment != NULL) { free((void*)source->fragment); }
		source->vertex = vertex;
		source->fragment = fragment;
		return true;
	}


void RendererCompositorFiles_discard(struct RendererCompositorSource* source) {  // the last-read text, before the resources are cleared
		if (source->vertex != NULL) { free((void*)source->vertex); }
		if (source->fragment != NULL) { free((void*)source->fragment); }
		source->vertex = NULL;
		source->fragment = NULL;
	}



unsigned int RendererAssetReported = 0u;  // one bit per missing-asset reason, logged once per process
unsigned int RendererLayerReported = 0u;  // one bit per variant layer slot that would not load

struct RendererGlResources {
	long long compositor_checked_ms;  // last look at the compositor files for an edit
	int hot_reload_shaders;  // gated behind BTREMU_HOT_RELOAD_SHADERS=1 so gameplay never polls disk
	int ready;
	unsigned long long owner_context_generation;
	unsigned int program;
	unsigned int vertex_array;
	unsigned int extraction_framebuffer;
	unsigned int extraction_attached_texture;
	int extraction_complete[2];
	struct RendererGlAtomicTarget composition;
	unsigned int raw_textures[2];
	unsigned int shader_textures[2];
	unsigned int bezel_textures[4];
	unsigned int background_textures[4];
	unsigned int glass_textures[8];
	unsigned int menu_texture;
	int menu_tex_width;
	int menu_tex_height;
	int menu_tex_configured;
	unsigned long long menu_tex_hash;
	unsigned int cursor_texture;  // the cursor's own: drawn from it, the menu texture is never re-specified for it
	int cursor_uploaded;  // its arrow, once per context
	int variant_loaded[4];  // lazy-loaded bezel texture flag per variant (0..3)
	int lane_native_width[2];
	int lane_native_height[2];
	int lane_output_width[2];
	int lane_output_height[2];
	int lane_shader_native_width[2];
	int lane_shader_native_height[2];
	int lane_shader_output_width[2];
	int lane_shader_output_height[2];
	unsigned long long lane_history[2];
	struct RendererPath lane_shader_presets[2];
	int lane_shader_frames[2];  // frames the lane's chain has drawn: its first ones are checked for GL errors
	struct RendererPath lane_shader_failed[2];  // a preset that would not build or run here: logged once, never retried
	int art_width[4];
	int art_height[4];
	int art_loaded[4];
	unsigned int layer_textures[32];  // 4 variants x 8 layers
	int layer_loaded[32];
	int layer_width[32];
	int layer_height[32];
	int background_width[4];
	int background_height[4];
	int background_loaded[4];
	int glass_loaded[8];
	int shader_actual;
	int bezel_actual;
	char failure_reason[64];
	int uniform_game;
	int uniform_game2;
	int uniform_raw;   // the unshaded frames: their size is the source-pixel grid reflections average the shaded picture over
	int uniform_raw2;
	int uniform_bezel;
	int uniform_glass;
	int uniform_glass2;
	int uniform_background;
	int uniform_menu;
	int uniform_rect;
	int uniform_rect2;
	int uniform_tube;
	int uniform_tube2;
	int uniform_shape;
	int uniform_shape2;
	int uniform_fx;
	int uniform_fx2;
	int uniform_surround;
	int uniform_surround2;
	int uniform_reflect;
	int uniform_bezel_rect;
	int uniform_background_rect;
	int uniform_menu_rect;
	int uniform_flags;
	int uniform_frame;
	int uniform_frame_color;
	int uniform_ring_inner;
	int uniform_ring_inner2;
	int uniform_ring_outer;
	int uniform_ring_outer2;
	int uniform_ring_look;
	int uniform_ring_look2;
	int uniform_ring_reflect;
	int uniform_ring_reflect2;
	struct RendererCompositorSource compositor;  // the GLSL as files, re-read while running
	int uniform_ring_color;
	int uniform_ring_color2;
	int uniform_layer;
	int uniform_layer_tint;
	int uniform_bulge;
	int uniform_light;       // the room's multiplied light, on unit 9 for the screen pass: the lip stands in it
	int uniform_light_rect;
	int uniform_light_look;  // lift, on, opacity
	int uniform_rotation;
	int uniform_pass;
	int uniform_menu_on;
	int variant_images;  // 1 once this context holds the config's bezel, layer, background and glass images
	int variant_images_stale;  // a live choice changed the config: reload those images, nothing else
	struct RendererScaledTextures scaled;  // each lane's picture above native, under a render scale
	struct RendererFadeFrame fade;  // the old look over the new one for a moment after a live switch
	struct RendererGlAtomicTarget underlay;  // the background and the layers under the screens, drawn once per look
	unsigned long long underlay_key;  // what the underlay was drawn from (RendererUnderlay.key), 0 when never
	int underlay_draws;  // times it was drawn, for BTREMU_RENDER_DEBUG
	int raw_configured[2];  // 1 once raw_textures[i] has had its sampler parameters configured in this context
	int shader_configured[2];  // 1 once shader_textures[i] has had its sampler parameters configured in this context
	unsigned long long last_composed_frame_id;  // G4 damage gate: last frame_id held in composition
	unsigned long long last_composed_look_key;  // G4 damage gate: look/geometry key matching last_composed_frame_id
	int duplicate_frame_skips;  // G4 counter: duplicate frames committed directly via single blit
};

BtrEmuLibrashaderOpenGLChain* RendererShaderLane0;
BtrEmuLibrashaderOpenGLChain* RendererShaderLane1;




void RendererGeometry_fit(int areaX, int areaY, int areaWidth, int areaHeight, int nativeWidth, int nativeHeight, float declaredAspect, int integerScaling, struct RendererLaneGeometry* lane) {
		struct RendererPixelRect area;
		area.x = areaX;
		area.y = areaY;
		area.width = areaWidth;
		area.height = areaHeight;
		struct RendererPixelRect output;
		RendererCompositionContract_fit(&area, nativeWidth, nativeHeight, lane->rotation, declaredAspect, integerScaling, &output);
		lane->output_x = output.x;
		lane->output_y = output.y;
		lane->output_width = output.width;
		lane->output_height = output.height;
	}


void RendererGeometry_nominal(int areaX, int areaY, int areaWidth, int areaHeight, float declaredAspect, int integerScaling, int nominalLines, struct RendererLaneGeometry* lane) {  // one bare screen: RendererNominalFrame.bare
		struct RendererPixelRect area;
		area.x = areaX;
		area.y = areaY;
		area.width = areaWidth;
		area.height = areaHeight;
		struct RendererPixelRect output;
		RendererNominalFrame_bare(&area, lane->native_width, lane->native_height, lane->rotation, declaredAspect, nominalLines, integerScaling, &output);
		lane->output_x = output.x;
		lane->output_y = output.y;
		lane->output_width = output.width;
		lane->output_height = output.height;
	}


void RendererGeometry_placeInTube(struct RendererLaneGeometry* lane, struct RendererScreenConfig* screen, struct RendererPixelRect* tube, struct RendererPixelRect* image, float declaredAspect, int integerScaling) {  // the game inside the calibrated image rectangle, else inside the inset opening
		RendererLayout_setTube(lane, tube->x, tube->y, tube->width, tube->height);
		int insetX = (int)(screen->inset * (float)(tube->width < tube->height ? tube->width : tube->height) + 0.5f);
		int areaX = tube->x + insetX;
		int areaY = tube->y + insetX;
		int areaWidth = tube->width - 2 * insetX;
		int areaHeight = tube->height - 2 * insetX;
		if (image != NULL && image->width > 0 && image->height > 0) {
			areaX = image->x;
			areaY = image->y;
			areaWidth = image->width;
			areaHeight = image->height;
		}
		if (areaWidth < 1 || areaHeight < 1) {
			areaX = tube->x;
			areaY = tube->y;
			areaWidth = tube->width;
			areaHeight = tube->height;
		}
		if (screen->fit == BTREMU_FIT_FILL) {
			lane->output_x = areaX;
			lane->output_y = areaY;
			lane->output_width = areaWidth;
			lane->output_height = areaHeight;
			return;
		}
		int integer = screen->fit == BTREMU_FIT_INTEGER ? 1 : 0;
		RendererGeometry_fit(areaX, areaY, areaWidth, areaHeight, lane->native_width, lane->native_height, declaredAspect, integer != 0 ? 1 : integerScaling, lane);
	}


void RendererGeometry_background(struct RendererCompositionGeometry* geometry, int areaWidth, int areaHeight, int imageWidth, int imageHeight) {  // cover fit: the plate always fills the viewport
		if (imageWidth < 1 || imageHeight < 1) { return; }
		float horizontal = (float)areaWidth / (float)imageWidth;
		float vertical = (float)areaHeight / (float)imageHeight;
		float scale = horizontal > vertical ? horizontal : vertical;
		geometry->background_width = scale * (float)imageWidth;
		geometry->background_height = scale * (float)imageHeight;
		geometry->background_x = ((float)areaWidth - geometry->background_width) * 0.5f;
		geometry->background_y = ((float)areaHeight - geometry->background_height) * 0.5f;
	}


bool RendererGeometry_resolve(struct BtrEmuRenderFrameGl* frame, struct RendererConfig* config, struct RendererGlResources* resources, struct RendererCompositionGeometry* geometry) {
		if (frame == NULL || config == NULL || resources == NULL || geometry == NULL) { return false; }
		memset(geometry, 0, sizeof(struct RendererCompositionGeometry));
		geometry->lane_count = frame->surface_count;
		for (int index = 0; index < frame->surface_count; index++) {
			struct BtrEmuRenderSurfaceGl* surface = &frame->surfaces[index];
			struct RendererLaneGeometry* lane = &geometry->lanes[index];
			lane->source_x = surface->x;
			lane->source_y = RendererFrameContract_sourceY(frame, surface);
			lane->source_width = surface->width;
			lane->source_height = surface->height;
			lane->native_width = surface->native_width;
			lane->native_height = surface->native_height;
			lane->rotation = surface->rotation;
			lane->origin = surface->origin;
			RendererRenderScaling_scaled(lane, config->render_scale.scale);  // above native, the picture the emulator drew is kept beside the native one
		}

		int areaWidth = frame->framebuffer_width;
		int areaHeight = frame->framebuffer_height;
		int variantIndex = config->active_variant;
		struct RendererVariantConfig* variant = RendererConfiguration_active(config);
		float singleAspect = frame->presentation_aspect > 0.01f ? frame->presentation_aspect : config->display_aspect;
		bool bezel = config->bezels_enabled != 0;
		bool whole = RendererConfiguration_wholeSteps(config->placement);  // with no bezel the Fit state still says whole steps or not, so turning the bezel off never shrinks the picture
		bool fixed = variant->layout == BTREMU_LAYOUT_FIXED;
		bool layered = variant->layer_count > 0 && variant->canvas_width > 0;
		if (bezel && fixed) {
			bool tubes = variant->screens[0].tube.set != 0 && (frame->surface_count < 2 || variant->screens[1].tube.set != 0);
			if ((resources->art_loaded[variantIndex] == 0 && !layered) || !tubes) { bezel = false; }  // a fixed bezel needs its plate or its layers, and its openings
		}
		if (bezel && resources->background_loaded[variantIndex] != 0) {
			RendererGeometry_background(geometry, areaWidth, areaHeight, resources->background_width[variantIndex], resources->background_height[variantIndex]);
		}
		int frameWidth = 0;
		if (bezel && variant->frame_set != 0) {
			frameWidth = (int)(variant->frame_width * (float)areaHeight + 0.5f);
			geometry->frame_width = (float)frameWidth;
			geometry->framed = 1;
		}
		if (bezel && fixed) {
			struct RendererCanvasRect canvas;
			int sourceWidth = layered ? variant->canvas_width : resources->art_width[variantIndex];
			int sourceHeight = layered ? variant->canvas_height : resources->art_height[variantIndex];
			bool dual = frame->surface_count == 2 && RendererDualShell_place(variant, geometry, config->placement, sourceWidth, sourceHeight, areaWidth, areaHeight, &canvas);  // DS and 3DS shells: the shell always drawn, both screens at whole steps or, in the non-integer states, the whole shell scaled
			if (!dual) { RendererPlacement_canvas(frame, variant, config->placement, singleAspect, areaWidth, areaHeight, sourceWidth, sourceHeight, &canvas); }  // contained, covered, then sized by the Fit state
			geometry->bezel_x = canvas.x;
			geometry->bezel_y = canvas.y;
			geometry->bezel_width = canvas.width;
			geometry->bezel_height = canvas.height;
			for (int index = 0; index < frame->surface_count && !dual; index++) {
				struct RendererScreenConfig* screen = &variant->screens[index];
				struct RendererPixelRect tube;
				RendererCompositionContract_aperture(&canvas, screen->tube.x, screen->tube.y, screen->tube.width, screen->tube.height, &tube);
				struct RendererPixelRect image;
				memset(&image, 0, sizeof(struct RendererPixelRect));
				if (screen->image.set != 0) {
					RendererCompositionContract_aperture(&canvas, screen->image.x, screen->image.y, screen->image.width, screen->image.height, &image);
				}
				RendererGeometry_placeInTube(&geometry->lanes[index], screen, &tube, &image, frame->surface_count == 1 ? singleAspect : 0.0f, 0);  // a framed screen fills its picture rectangle; integer steps only without a bezel
				if (screen->image.set != 0 && screen->fit == BTREMU_FIT_ASPECT) {  // the game at its aspect in the picture rectangle, on the canvas, its edges rounded once; one screen's in the nominal frame its set was sized for
					struct RendererPixelRect picture;
					RendererNominalFrame_framed(&canvas, &screen->image, geometry->lanes[index].native_width, geometry->lanes[index].native_height, geometry->lanes[index].rotation, frame->surface_count == 1 ? singleAspect : 0.0f, frame->surface_count == 1 ? variant->nominal_lines : 0, whole, &picture);
					if (picture.width > 0 && picture.height > 0) {
						geometry->lanes[index].output_x = picture.x;
						geometry->lanes[index].output_y = picture.y;
						geometry->lanes[index].output_width = picture.width;
						geometry->lanes[index].output_height = picture.height;
					}
				}
			}
			return true;
		}
		if (frame->surface_count == 1) {
			RendererGeometry_nominal(0, 0, areaWidth, areaHeight, singleAspect, whole ? 1 : 0, variant->nominal_lines, &geometry->lanes[0]);  // the nominal frame at the Fit state's step, the picture in it, as with a set round it
			if (bezel && variant->frame_set != 0) {  // a computed single screen keeps room for its drawn frame
				RendererGeometry_nominal(frameWidth, frameWidth, areaWidth - 2 * frameWidth, areaHeight - 2 * frameWidth, singleAspect, whole ? 1 : 0, variant->nominal_lines, &geometry->lanes[0]);
			}
			RendererLayout_tubeFromOutput(&geometry->lanes[0]);
			return true;
		}
		int layout = bezel ? variant->layout : (variant->layout == BTREMU_LAYOUT_FIXED ? BTREMU_LAYOUT_STACKED : variant->layout);
		if (layout == BTREMU_LAYOUT_FIXED) { layout = BTREMU_LAYOUT_STACKED; }
		int drawn = RendererLayout_computedAt(geometry, layout, areaWidth, areaHeight, bezel ? frameWidth : 0, config->dual_screen_gap, !whole);  // whole steps, or in the non-integer Fit states the same layout as large as the display holds
		if (bezel && frameWidth > 0) { geometry->frame_width = (float)drawn; }  // the frame shrinks to the room the screens leave
		return true;
	}




void RendererResourceFailure_clear(struct RendererGlResources* resources) {
		if (resources == NULL) { return; }
		resources->failure_reason[0] = 0;
	}


int RendererResourceFailure_set(struct RendererGlResources* resources, int status, char* reason) {
		if (resources != NULL) {
			snprintf(resources->failure_reason, sizeof(resources->failure_reason), "%s", reason == NULL ? "unknown" : reason);
		}
		return status;
	}




bool RendererResources_releaseCurrentContext(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned long long contextGeneration) {
		if (gl == NULL || resources == NULL || contextGeneration == 0ULL || (resources->owner_context_generation != 0ULL && resources->owner_context_generation != contextGeneration)) { return false; }
		for (int index = 0; index < 2; index++) {
			BtrEmuLibrashaderOpenGLChain* chain = index == 0 ? RendererShaderLane0 : RendererShaderLane1;
			if (chain != NULL) {
				if (!btremu_libra_chain_close(chain, contextGeneration)) {
					btremu_libra_chain_abandon(chain); btremu_libra_chain_free(chain);
				}
				btremu_libra_chain_free(chain); chain = NULL;
			}
			if (index == 0) { RendererShaderLane0 = NULL; }
			else { RendererShaderLane1 = NULL; }
		}
		if (gl->delete_textures != NULL) {
			gl->delete_textures(2, resources->raw_textures);
			gl->delete_textures(2, resources->shader_textures);
			gl->delete_textures(4, resources->bezel_textures);
			gl->delete_textures(4, resources->background_textures);
			gl->delete_textures(8, resources->glass_textures);
			gl->delete_textures(32, resources->layer_textures);
			gl->delete_textures(1, &resources->menu_texture);
			gl->delete_textures(1, &resources->cursor_texture);
			gl->delete_textures(1, &resources->composition.texture);
			if (resources->underlay.texture != 0u) { gl->delete_textures(1, &resources->underlay.texture); }
			RendererScaledLane_discard(gl, &resources->scaled);
			RendererCrossFade_discard(gl, &resources->fade);
		}
		if (gl->delete_framebuffers != NULL) {
			gl->delete_framebuffers(1, &resources->extraction_framebuffer);
			gl->delete_framebuffers(1, &resources->composition.framebuffer);
			if (resources->underlay.framebuffer != 0u) { gl->delete_framebuffers(1, &resources->underlay.framebuffer); }
		}
		if (gl->delete_vertex_arrays != NULL) {
			gl->delete_vertex_arrays(1, &resources->vertex_array);
		}
		if (gl->delete_program != NULL && resources->program != 0u) {
			gl->delete_program(resources->program);
		}
		RendererCompositorFiles_discard(&resources->compositor);
		memset(resources, 0, sizeof(struct RendererGlResources));
		return true;
	}


void RendererResources_abandonDestroyedContext(struct RendererGlResources* resources) {
		if (resources == NULL) { return; }
		for (int index = 0; index < 2; index++) {
			BtrEmuLibrashaderOpenGLChain* chain = index == 0 ? RendererShaderLane0 : RendererShaderLane1;
			if (chain != NULL) {
				btremu_libra_chain_abandon(chain); btremu_libra_chain_free(chain);
				btremu_libra_chain_free(chain); chain = NULL;
			}
			if (index == 0) { RendererShaderLane0 = NULL; }
			else { RendererShaderLane1 = NULL; }
		}
		RendererCompositorFiles_discard(&resources->compositor);  // the GL objects died with the context; the text did not
		memset(resources, 0, sizeof(struct RendererGlResources));
	}


bool RendererResources_current(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned long long contextGeneration) {
		if (gl == NULL || gl->is_program == NULL || resources == NULL) {
			return false;
		}
		bool programAlive = resources->program != 0u && gl->is_program(resources->program) != 0;
		return RendererContextContract_resourcesCurrent(resources->owner_context_generation, contextGeneration, resources->ready, resources->program, programAlive);
	}


void RendererResources_normalizeUnpack(struct RendererGlApi* gl) {
		RendererGlStateGuard_saveUnpack(gl);
		gl->bind_buffer((unsigned int)RGL_PIXEL_UNPACK_BUFFER, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_SWAP_BYTES, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_LSB_FIRST, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_ROW_LENGTH, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_IMAGE_HEIGHT, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_SKIP_PIXELS, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_SKIP_ROWS, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_SKIP_IMAGES, 0);
		gl->pixel_store((unsigned int)RGL_UNPACK_ALIGNMENT, 1);
	}


void RendererResources_configureTexture(struct RendererGlApi* gl, unsigned int texture, int filter) {
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, texture);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_BASE_LEVEL, 0);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAX_LEVEL, 0);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MIN_FILTER, filter);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAG_FILTER, filter);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_WRAP_S, RGL_CLAMP_TO_EDGE);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_WRAP_T, RGL_CLAMP_TO_EDGE);
	}


void RendererResources_mipmap(struct RendererGlApi* gl) {  // the bound 2D texture: full chain, trilinear when minified
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAX_LEVEL, 1000);
		gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MIN_FILTER, RGL_LINEAR_MIPMAP_LINEAR);
		gl->generate_mipmap((unsigned int)RGL_TEXTURE_2D);
	}


bool RendererResources_loadImage(struct RendererGlApi* gl, char* path, unsigned int* texture, int* width, int* height) {
		if (path == NULL || path[0] == 0) { return false; }
		RendererDecodedImage image; btremu_image_init(&image);
		if (!btremu_image_decode_file(&image, path)) { return false; }
		*width = image.width;
		*height = image.height;
		*texture = 0u;
		RendererGlErrors_clear(gl);
		gl->gen_textures(1, texture);
		bool textureAllocated = *texture != 0u;
		bool textureAllocationErrorFree = RendererGlErrors_none(gl);
		if (!textureAllocated || !textureAllocationErrorFree) {
			if (*texture != 0u) { gl->delete_textures(1, texture); }
			*texture = 0u;
			return false;
		}
		RendererGlErrors_clear(gl);
		RendererResources_configureTexture(gl, *texture, RGL_LINEAR);
		RendererResources_normalizeUnpack(gl);
		btremu_image_upload_base(&image, gl); btremu_image_clear(&image);
		RendererResources_mipmap(gl);  // plates up to 4400 px shrink onto 1280x800 without aliasing
		bool uploaded = RendererGlErrors_none(gl);
		if (!uploaded) {
			gl->delete_textures(1, texture);
			*texture = 0u;
		}
		return uploaded;
	}


void RendererResources_bindSamplers(struct RendererGlApi* gl, struct RendererGlResources* resources) {  // a program starts with every sampler on unit 0; every link needs this
		gl->use_program(resources->program);
		if (resources->uniform_game >= 0) { gl->uniform_1i(resources->uniform_game, 0); }
		if (resources->uniform_bezel >= 0) { gl->uniform_1i(resources->uniform_bezel, 1); }
		if (resources->uniform_glass >= 0) { gl->uniform_1i(resources->uniform_glass, 2); }
		if (resources->uniform_menu >= 0) { gl->uniform_1i(resources->uniform_menu, 3); }
		if (resources->uniform_game2 >= 0) { gl->uniform_1i(resources->uniform_game2, 4); }
		if (resources->uniform_glass2 >= 0) { gl->uniform_1i(resources->uniform_glass2, 5); }
		if (resources->uniform_background >= 0) { gl->uniform_1i(resources->uniform_background, 6); }
		if (resources->uniform_raw >= 0) { gl->uniform_1i(resources->uniform_raw, 7); }
		if (resources->uniform_raw2 >= 0) { gl->uniform_1i(resources->uniform_raw2, 8); }
		if (resources->uniform_light >= 0) { gl->uniform_1i(resources->uniform_light, 9); }
	}


void RendererResources_lookupUniforms(struct RendererGlApi* gl, struct RendererGlResources* resources) {
		resources->uniform_game = RendererResources_uniform(gl, resources, "uGame");
		resources->uniform_game2 = RendererResources_uniform(gl, resources, "uGame2");
		resources->uniform_raw = RendererResources_uniform(gl, resources, "uRaw");
		resources->uniform_raw2 = RendererResources_uniform(gl, resources, "uRaw2");
		resources->uniform_bezel = RendererResources_uniform(gl, resources, "uBezel");
		resources->uniform_glass = RendererResources_uniform(gl, resources, "uGlass");
		resources->uniform_glass2 = RendererResources_uniform(gl, resources, "uGlass2");
		resources->uniform_background = RendererResources_uniform(gl, resources, "uBackground");
		resources->uniform_menu = RendererResources_uniform(gl, resources, "uMenu");
		resources->uniform_rect = RendererResources_uniform(gl, resources, "uRect");
		resources->uniform_rect2 = RendererResources_uniform(gl, resources, "uRect2");
		resources->uniform_tube = RendererResources_uniform(gl, resources, "uTube");
		resources->uniform_tube2 = RendererResources_uniform(gl, resources, "uTube2");
		resources->uniform_shape = RendererResources_uniform(gl, resources, "uShape");
		resources->uniform_shape2 = RendererResources_uniform(gl, resources, "uShape2");
		resources->uniform_fx = RendererResources_uniform(gl, resources, "uFx");
		resources->uniform_fx2 = RendererResources_uniform(gl, resources, "uFx2");
		resources->uniform_surround = RendererResources_uniform(gl, resources, "uSurround");
		resources->uniform_surround2 = RendererResources_uniform(gl, resources, "uSurround2");
		resources->uniform_reflect = RendererResources_uniform(gl, resources, "uReflect");
		resources->uniform_bezel_rect = RendererResources_uniform(gl, resources, "uBezelRect");
		resources->uniform_background_rect = RendererResources_uniform(gl, resources, "uBackgroundRect");
		resources->uniform_menu_rect = RendererResources_uniform(gl, resources, "uMenuRect");
		resources->uniform_flags = RendererResources_uniform(gl, resources, "uFlags");
		resources->uniform_frame = RendererResources_uniform(gl, resources, "uFrame");
		resources->uniform_frame_color = RendererResources_uniform(gl, resources, "uFrameColor");
		resources->uniform_ring_inner = RendererResources_uniform(gl, resources, "uRingIn");
		resources->uniform_ring_inner2 = RendererResources_uniform(gl, resources, "uRingIn2");
		resources->uniform_ring_outer = RendererResources_uniform(gl, resources, "uRingOut");
		resources->uniform_ring_outer2 = RendererResources_uniform(gl, resources, "uRingOut2");
		resources->uniform_ring_look = RendererResources_uniform(gl, resources, "uRingLook");
		resources->uniform_ring_look2 = RendererResources_uniform(gl, resources, "uRingLook2");
		resources->uniform_ring_reflect = RendererResources_uniform(gl, resources, "uRingReflect");
		resources->uniform_ring_reflect2 = RendererResources_uniform(gl, resources, "uRingReflect2");
		resources->uniform_ring_color = RendererResources_uniform(gl, resources, "uRingColor");
		resources->uniform_ring_color2 = RendererResources_uniform(gl, resources, "uRingColor2");
		resources->uniform_layer = RendererResources_uniform(gl, resources, "uLayer");
		resources->uniform_layer_tint = RendererResources_uniform(gl, resources, "uLayerTint");
		resources->uniform_bulge = RendererResources_uniform(gl, resources, "uBulge");
		resources->uniform_light = RendererResources_uniform(gl, resources, "uLight");
		resources->uniform_light_rect = RendererResources_uniform(gl, resources, "uLightRect");
		resources->uniform_light_look = RendererResources_uniform(gl, resources, "uLightLook");
		resources->uniform_rotation = RendererResources_uniform(gl, resources, "uRotation");
		resources->uniform_pass = RendererResources_uniform(gl, resources, "uPass");
		resources->uniform_menu_on = RendererResources_uniform(gl, resources, "uMenuOn");
	}


unsigned int RendererResources_link(struct RendererGlApi* gl, struct RendererCompositorSource* source) {
		unsigned int vertex = RendererGlShader_compile(gl, (unsigned int)RGL_VERTEX_SHADER, source->vertex);
		unsigned int fragment = vertex == 0u ? 0u : RendererGlShader_compile(gl, (unsigned int)RGL_FRAGMENT_SHADER, source->fragment);
		if (vertex == 0u || fragment == 0u) {
			if (vertex != 0u) { gl->delete_shader(vertex); }
			return 0u;
		}
		unsigned int program = gl->create_program();
		if (program == 0u) { gl->delete_shader(vertex); gl->delete_shader(fragment); return 0u; }
		gl->attach_shader(program, vertex);
		gl->attach_shader(program, fragment);
		gl->link_program(program);
		gl->delete_shader(vertex);
		gl->delete_shader(fragment);
		int linked = 0;
		gl->get_program_integer(program, (unsigned int)RGL_LINK_STATUS, &linked);
		if (linked == 0 || !RendererGlErrors_none(gl)) {
			RendererGlErrors_clear(gl);
			if (gl->delete_program != NULL) { gl->delete_program(program); }
			return 0u;
		}
		return program;
	}


void RendererResources_relinkIfChanged(struct RendererGlApi* gl, struct RendererGlResources* resources) {  // an edited compositor file replaces the program mid-game; a broken edit keeps the last good one
		if (!RendererCompositorFiles_load(&resources->compositor)) { return; }
		unsigned int program = RendererResources_link(gl, &resources->compositor);
		if (program == 0u) {
			fprintf(stderr, "btremu-renderer: compositor shader edit failed, keeping the previous one\n");
			return;
		}
		if (gl->delete_program != NULL && resources->program != 0u) { gl->delete_program(resources->program); }
		resources->program = program;
		RendererResources_lookupUniforms(gl, resources);
		RendererResources_bindSamplers(gl, resources);
		fprintf(stderr, "btremu-renderer: compositor shader reloaded\n");
	}


int RendererResources_uniform(struct RendererGlApi* gl, struct RendererGlResources* resources, char* name) { return gl->uniform_location(resources->program, name); }


bool RendererResources_initialize(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererConfig* config, unsigned long long contextGeneration) {
		if (gl == NULL || resources == NULL || config == NULL || contextGeneration == 0ULL) {
			return false;
		}
		if (resources->ready != 0 && RendererResources_current(gl, resources, contextGeneration)) { return true; }
		if (!RendererGlCapabilities_supported(gl)) { return false; }
		if (resources->ready != 0) {
			bool released = resources->owner_context_generation == contextGeneration && RendererResources_releaseCurrentContext(gl, resources, contextGeneration);
			if (!released) {
				RendererResources_abandonDestroyedContext(resources);
			}
		}
		resources->owner_context_generation = contextGeneration;
		RendererGlErrors_clear(gl);
		gl->gen_textures(2, resources->raw_textures);
		gl->gen_textures(2, resources->shader_textures);
		gl->gen_textures(1, &resources->menu_texture);
		gl->gen_textures(1, &resources->cursor_texture);
		gl->gen_textures(1, &resources->composition.texture);
		gl->gen_framebuffers(1, &resources->extraction_framebuffer);
		gl->gen_framebuffers(1, &resources->composition.framebuffer);
		gl->gen_vertex_arrays(1, &resources->vertex_array);
		bool allocated = resources->raw_textures[0] != 0u && resources->raw_textures[1] != 0u && resources->shader_textures[0] != 0u && resources->shader_textures[1] != 0u && resources->menu_texture != 0u && resources->cursor_texture != 0u && RendererGlAtomicComposition_allocated(&resources->composition) && resources->extraction_framebuffer != 0u && resources->vertex_array != 0u;
		bool allocationErrorFree = RendererGlErrors_none(gl);
		if (!allocated || !allocationErrorFree) {
			RendererResources_releaseCurrentContext(gl, resources, contextGeneration);
			return false;
		}
		RendererCompositorFiles_load(&resources->compositor);
		if (resources->compositor.vertex == NULL || resources->compositor.fragment == NULL) { RendererFallbackCompositor_use(&resources->compositor); }
		unsigned int early = RendererEarlyProgramId;
		RendererEarlyProgramId = 0u;
		if (early != 0u && gl->is_program(early) != 0) {  // linked on the worker from the same files while the first frames passed through
			resources->program = early;
			return RendererResources_finish(gl, resources, contextGeneration);
		}
		unsigned int vertex = RendererGlShader_compile(gl, (unsigned int)RGL_VERTEX_SHADER, resources->compositor.vertex);
		unsigned int fragment = vertex == 0u ? 0u : RendererGlShader_compile(gl, (unsigned int)RGL_FRAGMENT_SHADER, resources->compositor.fragment);
		if (vertex == 0u || fragment == 0u) {  // the files read but do not compile: the fallback still draws the game and the menu
			if (vertex != 0u) { gl->delete_shader(vertex); }
			RendererGlErrors_clear(gl);
			RendererFallbackCompositor_use(&resources->compositor);
			vertex = RendererGlShader_compile(gl, (unsigned int)RGL_VERTEX_SHADER, resources->compositor.vertex);
			fragment = vertex == 0u ? 0u : RendererGlShader_compile(gl, (unsigned int)RGL_FRAGMENT_SHADER, resources->compositor.fragment);
		}
		if (vertex == 0u || fragment == 0u) {
			if (vertex != 0u) { gl->delete_shader(vertex); }
			RendererResources_releaseCurrentContext(gl, resources, contextGeneration);
			return false;
		}
		resources->program = gl->create_program();
		bool programAllocated = resources->program != 0u;
		bool programAllocationErrorFree = RendererGlErrors_none(gl);
		if (!programAllocated || !programAllocationErrorFree) {
			gl->delete_shader(vertex);
			gl->delete_shader(fragment);
			RendererResources_releaseCurrentContext(gl, resources, contextGeneration);
			return false;
		}
		RendererGlErrors_clear(gl);
		gl->attach_shader(resources->program, vertex);
		gl->attach_shader(resources->program, fragment);
		gl->link_program(resources->program);
		gl->delete_shader(vertex);
		gl->delete_shader(fragment);
		int linked = 0;
		gl->get_program_integer(resources->program, (unsigned int)RGL_LINK_STATUS, &linked);
		if (linked == 0 || !RendererGlErrors_none(gl)) {
			RendererResources_releaseCurrentContext(gl, resources, contextGeneration);
			return false;
		}

		return RendererResources_finish(gl, resources, contextGeneration);
	}


bool RendererResources_finish(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned long long contextGeneration) {  // a linked program: its uniforms, samplers and the cross-fade
		RendererResources_lookupUniforms(gl, resources);
		RendererResources_bindSamplers(gl, resources);
		if (!RendererGlErrors_none(gl)) {
			RendererResources_releaseCurrentContext(gl, resources, contextGeneration);
			return false;
		}
		char* hotReloadEnv = getenv("BTREMU_HOT_RELOAD_SHADERS");
		resources->hot_reload_shaders = (hotReloadEnv != NULL && strcmp(hotReloadEnv, "1") == 0) ? 1 : 0;
		RendererCrossFade_create(gl, &resources->fade);  // compiled with the rest, so the first switch fades without a compile
		resources->ready = 1;
		return true;
	}




BtrEmuLibrashaderOpenGLChain* RendererShaderPasses_lane(int index) { return index == 0 ? RendererShaderLane0 : RendererShaderLane1; }


void RendererShaderPasses_setLane(int index, BtrEmuLibrashaderOpenGLChain* lane) {
		if (index == 0) { RendererShaderLane0 = lane; }
		else { RendererShaderLane1 = lane; }
	}


void RendererShaderPasses_resetLane(int index, struct RendererGlResources* resources, unsigned long long contextGeneration) {
		BtrEmuLibrashaderOpenGLChain* chain = RendererShaderPasses_lane(index);
		if (chain != NULL) {
			if (!btremu_libra_chain_close(chain, contextGeneration)) {
				btremu_libra_chain_abandon(chain); btremu_libra_chain_free(chain);
			}
			btremu_libra_chain_free(chain); chain = NULL;
		}
		RendererShaderPasses_setLane(index, NULL);
		resources->lane_shader_frames[index] = 0;
		resources->lane_history[index] = 0;
		resources->lane_shader_presets[index].value[0] = 0;
		resources->lane_shader_native_width[index] = 0;
		resources->lane_shader_native_height[index] = 0;
		resources->lane_shader_output_width[index] = 0;
		resources->lane_shader_output_height[index] = 0;
	}


bool RendererShaderPasses_presetAvailable(struct RendererConfig* config) { return RendererConfiguration_shaderAvailable(config); }


bool RendererShaderPasses_prepareTexture(struct RendererGlApi* gl, unsigned int texture, int width, int height, bool resize, int filter, int* configured) {
		if (resize) { RendererGlErrors_clear(gl); } else { RendererGlErrors_mark(gl); }
		if (resize || configured == NULL || *configured == 0) {
			RendererResources_configureTexture(gl, texture, filter);
			if (configured != NULL) { *configured = 1; }
		} else {
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, texture);
		}
		if (resize) {
			RendererResources_normalizeUnpack(gl);
			gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, width, height, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, NULL);
		}
		return resize ? RendererGlErrors_none(gl) : RendererGlErrors_step(gl);  // an allocation is checked; a rebind is not
	}


bool RendererShaderPasses_needsReflectionMipmaps(struct RendererConfig* config, struct RendererVariantConfig* variant, int laneIndex, int framed) {
		if (config == NULL || config->bezels_enabled == 0 || variant == NULL) { return false; }
		int safeLane = laneIndex == 0 ? 0 : 1;
		return variant->screens[safeLane].ring_reflect > 0.0f || variant->screens[safeLane].reflect > 0.0f || framed == 1;
	}


bool RendererShaderPasses_extract(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererLaneGeometry* lane, int index, bool reflectionMips) {
		bool nativeChanged = resources->lane_native_width[index] != lane->native_width || resources->lane_native_height[index] != lane->native_height;
		bool outputChanged = resources->lane_output_width[index] != lane->output_width || resources->lane_output_height[index] != lane->output_height;
		gl->active_texture((unsigned int)RGL_TEXTURE0);
		gl->bind_sampler(0, 0);
		if (!RendererShaderPasses_prepareTexture(gl,
			resources->raw_textures[index], lane->native_width,
			lane->native_height, nativeChanged, RGL_NEAREST, &resources->raw_configured[index])  // the core's pixels: the unfiltered picture and the reflections' source-pixel grid
			|| !RendererShaderPasses_prepareTexture(gl,
			resources->shader_textures[index], lane->output_width,
			lane->output_height, outputChanged, RGL_LINEAR, &resources->shader_configured[index])) {  // already screen-sized: only the curvature resamples it, and point sampling bends its scanlines into rings
			return false;
		}
		resources->lane_native_width[index] = lane->native_width;
		resources->lane_native_height[index] = lane->native_height;
		resources->lane_output_width[index] = lane->output_width;
		resources->lane_output_height[index] = lane->output_height;
		if (nativeChanged) { resources->extraction_complete[index] = 0; }

		gl->bind_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER, frame->framebuffer);
		gl->read_buffer(frame->color_buffer);
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, resources->extraction_framebuffer);
		if (resources->extraction_attached_texture != resources->raw_textures[index] || resources->extraction_complete[index] == 0) {
			gl->framebuffer_texture_2d((unsigned int)RGL_DRAW_FRAMEBUFFER, (unsigned int)RGL_COLOR_ATTACHMENT0, (unsigned int)RGL_TEXTURE_2D, resources->raw_textures[index], 0);
			resources->extraction_attached_texture = resources->raw_textures[index];
		}
		gl->draw_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
		if (resources->extraction_complete[index] == 0) {
			if (gl->check_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER) != (unsigned int)RGL_FRAMEBUFFER_COMPLETE) {
				return false;
			}
			resources->extraction_complete[index] = 1;
		}
		gl->disable((unsigned int)RGL_SCISSOR_TEST);
		RendererGlErrors_mark(gl);
		bool minified = lane->output_width < lane->native_width || lane->output_height < lane->native_height;
		if (RendererRenderScaling_keeps(lane)) {  // a render scale: the picture kept at its own size, the native one its box average
			if (!RendererScaledLane_capture(gl, &resources->scaled, resources->extraction_framebuffer, frame, lane, index) || !RendererScaledLane_native(gl, &resources->scaled, resources->extraction_framebuffer, resources->raw_textures[index], lane, index)) { return false; }
			if (reflectionMips || minified) {
				gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->raw_textures[index]);
				RendererResources_mipmap(gl);
			}
			return RendererGlErrors_step(gl);
		}
		bool downscale = lane->source_width > lane->native_width || lane->source_height > lane->native_height;  // high-resolution emulators: average, never decimate
		gl->blit_framebuffer(lane->source_x, lane->source_y, lane->source_x + lane->source_width, lane->source_y + lane->source_height, 0, 0, lane->native_width, lane->native_height, (unsigned int)RGL_COLOR_BUFFER_BIT, (unsigned int)(downscale ? RGL_LINEAR : RGL_NEAREST));
		if (!RendererGlErrors_step(gl)) { return false; }
		if (reflectionMips || minified) {
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->raw_textures[index]);
			RendererResources_mipmap(gl);  // magnified stays point-sampled; minified or reflected, the mips average
		}
		return RendererGlErrors_step(gl);
	}


void RendererShaderPasses_scanlines(BtrEmuLibrashaderOpenGLChain *chain, struct RendererLaneGeometry* lane) {  // whole-pixel CRT scanlines at this lane's size
		if (lane->rotation == 90 || lane->rotation == 270) { return; }  // a turned picture's scanlines run across its own rows
		float divider = RendererScanlinePitch_divider(lane->native_height, lane->output_height);
		if (btremu_libra_chain_set_parameter(chain, "intres", divider) && getenv("BTREMU_RENDER_DEBUG") != NULL) {
			fprintf(stderr, "btremu-renderer: scanlines %d rows each, intres %.3f (%d lines drawn %d tall)\n", RendererScanlinePitch_rows(lane->native_height, lane->output_height), (double)divider, lane->native_height, lane->output_height);
		}
	}


bool RendererShaderPasses_render(struct RendererGlApi* gl, struct RendererConfig* config, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererLaneGeometry* lane, int index, bool reflectionMips, bool staging) {
		if (config->shaders_enabled == 0 || !RendererShaderPasses_presetAvailable(config)) { return false; }
		char* preset = RendererConfiguration_lanePreset(config, index);
		if (preset == NULL || preset[0] == 0) { return false; }
		if (strcmp(resources->lane_shader_failed[index].value, preset) == 0) { return false; }
		BtrEmuLibrashaderOpenGLChain* active = RendererShaderPasses_lane(index);
		bool presetChanged = resources->lane_shader_presets[index].value[0] != 0 && strcmp(resources->lane_shader_presets[index].value, preset) != 0;
		if (staging && (active == NULL || presetChanged)) { return false; }  // only swap publishes the worker's chain
		bool dimensionsChanged = active != NULL && (resources->lane_shader_native_width[index] != lane->native_width || resources->lane_shader_native_height[index] != lane->native_height || resources->lane_shader_output_width[index] != lane->output_width || resources->lane_shader_output_height[index] != lane->output_height);
		if (presetChanged) {  // keep the compiled chain across harmless viewport/aspect ticks when the preset is unchanged
			RendererShaderPasses_resetLane(index, resources, frame->context_generation);
			active = NULL;
		}
		if (active == NULL) {
			void* loader = NULL;
			memcpy(&loader, &frame->get_proc, sizeof(loader));  // C11 forbids casting a function pointer to void*
			BtrEmuLibrashaderOpenGLChain* chain = btremu_libra_chain_new(loader, frame->context_generation);
			if (chain == NULL) { return false; }
			long long compileStarted = RendererClock_milliseconds();
			bool created = btremu_libra_chain_create(chain, preset, 330, false, false, false, true, true);  // librashader's disk cache on: a preset compiled once builds fast at the next switch or launch
			if (created && getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: shader chain for %s built in %lld ms on frame %llu lane %d\n", preset, RendererClock_milliseconds() - compileStarted, frame->frame_id, index); }
			if (!created) {
				fprintf(stderr, "btremu-renderer: shader chain failed for %s (failure %d, library %d); the game runs unfiltered\n", preset, btremu_libra_chain_last_failure(chain), btremu_libra_chain_last_error_code(chain));
				btremu_libra_chain_print_error(chain);
				snprintf(resources->lane_shader_failed[index].value, 4096, "%s", preset);
				btremu_libra_chain_free(chain); chain = NULL;
				return false;
			}
			RendererShaderPasses_setLane(index, chain);
			snprintf(resources->lane_shader_presets[index].value, 4096, "%s", preset);
			RendererShaderPasses_scanlines(chain, lane);
			active = chain;
		} else if (dimensionsChanged) {
			RendererShaderPasses_scanlines(active, lane);  // update scanline pitch without destroying/recompiling the filter chain
		}
		if (active == NULL) { return false; }
		unsigned int rotation = lane->rotation == 90 ? 1 : (lane->rotation == 180 ? 2 : (lane->rotation == 270 ? 3 : 0));
		float aspect = (float)lane->native_width / (float)lane->native_height;
		int frameDirection = config->frame_direction < 0 ? -1 : 1;
		int result = btremu_libra_chain_render(active, resources->raw_textures[index], RGL_RGBA8, (unsigned int)lane->native_width, (unsigned int)lane->native_height, resources->shader_textures[index], RGL_RGBA8, (unsigned int)lane->output_width, (unsigned int)lane->output_height, (size_t)resources->lane_history[index], false, frameDirection, rotation, aspect, config->frames_per_second, config->frame_delta_ms, frame->context_generation);
		if (result == BTREMU_LIBRASHADER_RENDERED && reflectionMips) {  // only generate 4K mip chain when bezel reflections actually sample it
			gl->active_texture((unsigned int)RGL_TEXTURE0);
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->shader_textures[index]);
			RendererResources_mipmap(gl);
		}
		bool checked = resources->lane_shader_frames[index] < 4;  // a chain fails in its first frames: those are checked here, the rest once per frame
		resources->lane_shader_frames[index] = checked ? resources->lane_shader_frames[index] + 1 : 4;
		if (result != BTREMU_LIBRASHADER_RENDERED || !(checked ? RendererGlErrors_none(gl) : RendererGlErrors_step(gl))) {
			fprintf(stderr, "btremu-renderer: shader chain for %s stopped rendering; the game runs unfiltered\n", preset);
			snprintf(resources->lane_shader_failed[index].value, 4096, "%s", preset);
			RendererShaderPasses_resetLane(index, resources, frame->context_generation);
			return false;
		}
		resources->lane_shader_native_width[index] = lane->native_width;
		resources->lane_shader_native_height[index] = lane->native_height;
		resources->lane_shader_output_width[index] = lane->output_width;
		resources->lane_shader_output_height[index] = lane->output_height;
		resources->lane_history[index] = resources->lane_history[index] + 1;
		return true;
	}



  // a missing asset degrades the frame and is logged once; it never fails the phase
void RendererAssetContract_missing(struct RendererGlResources* resources, int bit, char* reason) {
		RendererResourceFailure_set(resources, BTREMU_RENDER_ASSET_MISSING, reason);
		if ((RendererAssetReported & (1u << bit)) != 0u) { return; }
		RendererAssetReported = RendererAssetReported | (1u << bit);
		fprintf(stderr, "btremu-renderer: %s; drawing without it\n", reason);
	}


void RendererAssetContract_report(struct RendererConfig* config, struct RendererGlResources* resources, int surfaceCount) {
		RendererResourceFailure_clear(resources);
		struct RendererVariantConfig* variant = RendererConfiguration_active(config);
		int selected = config->active_variant;
		if (config->shaders_enabled != 0 && !RendererShaderPasses_presetAvailable(config)) {
			RendererAssetContract_missing(resources, 0, "shader_preset_missing");
		}
		if (resources->variant_images == 0) { return; }  // the initial images have yet to arrive
		if (config->bezels_enabled != 0 && variant->layout == BTREMU_LAYOUT_FIXED) {
			bool layered = variant->layer_count > 0 && variant->canvas_width > 0;
			if (!layered && (variant->art.value[0] == 0 || resources->art_loaded[selected] == 0)) {
				RendererAssetContract_missing(resources, 1, "bezel_art_missing");
			}
			bool tubes = variant->screens[0].tube.set != 0 && (surfaceCount < 2 || variant->screens[1].tube.set != 0);
			if (!tubes) {
				RendererAssetContract_missing(resources, 2, "bezel_aperture_missing");
			}
			for (int lane = 0; lane < surfaceCount; lane++) {
				if (variant->screens[lane].glass.value[0] != 0 && resources->glass_loaded[selected * 2 + lane] == 0) {
					RendererAssetContract_missing(resources, 3, "bezel_glass_missing");
				}
			}
		}
		if (config->bezels_enabled != 0 && variant->background.value[0] != 0 && resources->background_loaded[selected] == 0) {
			RendererAssetContract_missing(resources, 4, "bezel_background_missing");
		}
	}


void RendererAssetContract_layerFailed(struct RendererLayerConfig* layer, int slot) {  // an unreadable layer is skipped; the rest of the stack draws
		if ((RendererLayerReported & (1u << slot)) != 0u) { return; }
		RendererLayerReported = RendererLayerReported | (1u << slot);
		fprintf(stderr, "btremu-renderer: layer %s did not load; it is skipped\n", layer->file.value);
	}




void RendererCompositor_setRect(struct RendererGlApi* gl, int location, int x, int y, int width, int height) {
		if (location >= 0) {
			gl->uniform_4f(location, (float)x, (float)y, (float)width, (float)height);
		}
	}


void RendererCompositor_set4(struct RendererGlApi* gl, int location, float a, float b, float c, float d) {
		if (location >= 0) { gl->uniform_4f(location, a, b, c, d); }
	}


void RendererCompositor_drawLayers(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool above) {  // each layer as one textured quad through the layer pass
		struct RendererCanvasRect canvas;
		canvas.x = geometry->bezel_x;
		canvas.y = geometry->bezel_y;
		canvas.width = geometry->bezel_width;
		canvas.height = geometry->bezel_height;
		for (int index = 0; index < variant->layer_count; index++) {
			struct RendererLayerConfig* layer = &variant->layers[index];
			int slot = variantIndex * 8 + index;
			if ((layer->above != 0) != above || resources->layer_loaded[slot] == 0 || layer->opacity <= 0.0f) { continue; }
			float placed[4] = {0.0f, 0.0f, 0.0f, 0.0f};
			if (!RendererLayerPlacement_rect(layer, &canvas, frame->framebuffer_width, frame->framebuffer_height, resources->layer_width[slot], resources->layer_height[slot], placed)) { continue; }
			gl->active_texture((unsigned int)(RGL_TEXTURE0 + 1));
			gl->bind_sampler(1, 0);
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->layer_textures[slot]);
			gl->active_texture((unsigned int)RGL_TEXTURE0);
			if (resources->uniform_bezel_rect >= 0) { gl->uniform_4f(resources->uniform_bezel_rect, placed[0], placed[1], placed[2], placed[3]); }
			RendererCompositor_set4(gl, resources->uniform_layer, layer->opacity, (float)layer->blend, layer->lift, layer->room != 0 ? 1.0f : 0.0f);  // w: the room carries on past its rectangle
			RendererCompositor_set4(gl, resources->uniform_layer_tint, layer->tint[0], layer->tint[1], layer->tint[2], layer->tint[3]);
			gl->enable((unsigned int)RGL_BLEND);
			if (layer->blend == 1) {
				gl->blend_function_separate((unsigned int)RGL_SRC_ALPHA, (unsigned int)RGL_ONE, (unsigned int)RGL_ZERO, (unsigned int)RGL_ONE);  // add: black adds nothing
			} else if (layer->blend == 2) {
				gl->blend_function_separate((unsigned int)RGL_DST_COLOR, (unsigned int)RGL_ONE_MINUS_SRC_ALPHA, (unsigned int)RGL_ZERO, (unsigned int)RGL_ONE);  // multiply
			} else {
				gl->blend_function_separate((unsigned int)RGL_SRC_ALPHA, (unsigned int)RGL_ONE_MINUS_SRC_ALPHA, (unsigned int)RGL_SRC_ALPHA, (unsigned int)RGL_ONE_MINUS_SRC_ALPHA);
			}
			gl->blend_equation_separate((unsigned int)RGL_FUNC_ADD, (unsigned int)RGL_FUNC_ADD);
			if (resources->uniform_pass >= 0) { gl->uniform_1f(resources->uniform_pass, (float)BTREMU_RENDER_PASS_LAYER); }
			gl->draw_arrays((unsigned int)RGL_TRIANGLES, 0, 3);
		}
		if (resources->uniform_bezel_rect >= 0) {
			gl->uniform_4f(resources->uniform_bezel_rect, geometry->bezel_x, geometry->bezel_y, geometry->bezel_width, geometry->bezel_height);
		}
	}


void RendererCompositor_roomLight(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool layered) {  // the scene's multiplied light on unit 9, so the screen pass lights the lip as the layer pass lit the plastic round it
		int index = layered ? RendererRoomLight_layer(variant->layers, variant->layer_count, &resources->layer_loaded[variantIndex * 8]) : -1;
		float placed[4] = {0.0f, 0.0f, 0.0f, 0.0f};
		struct RendererCanvasRect canvas;
		canvas.x = geometry->bezel_x;
		canvas.y = geometry->bezel_y;
		canvas.width = geometry->bezel_width;
		canvas.height = geometry->bezel_height;
		int slot = variantIndex * 8 + (index < 0 ? 0 : index);
		bool lit = index >= 0 && RendererLayerPlacement_rect(&variant->layers[index], &canvas, frame->framebuffer_width, frame->framebuffer_height, resources->layer_width[slot], resources->layer_height[slot], placed);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 9));
		gl->bind_sampler(9, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, lit ? resources->layer_textures[slot] : 0u);
		gl->active_texture((unsigned int)RGL_TEXTURE0);
		RendererCompositor_set4(gl, resources->uniform_light_rect, placed[0], placed[1], placed[2], placed[3]);
		RendererCompositor_set4(gl, resources->uniform_light_look, lit ? variant->layers[index].lift : 0.0f, lit ? 1.0f : 0.0f, lit ? variant->layers[index].opacity : 0.0f, 0.0f);
	}


bool RendererCompositor_paintedLens(struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry) {  // a screen whose ring only marks a painted lens and reflects
		for (int index = 0; index < geometry->lane_count && index < 2; index++) {
			struct RendererScreenConfig* screen = &variant->screens[index];
			if (screen->look_set != 0 && screen->ring_set != 0 && screen->ring_opacity <= 0.0f && screen->ring_reflect > 0.0f) { return true; }
		}
		return false;
	}


void RendererCompositor_drawLensMirror(struct RendererGlApi* gl, struct RendererGlResources* resources) {  // screen blend: the plate stays, the mirror lightens it
		gl->enable((unsigned int)RGL_BLEND);
		gl->blend_function_separate((unsigned int)RGL_ONE, (unsigned int)RGL_ONE_MINUS_SRC_COLOR, (unsigned int)RGL_ZERO, (unsigned int)RGL_ONE);
		gl->blend_equation_separate((unsigned int)RGL_FUNC_ADD, (unsigned int)RGL_FUNC_ADD);
		if (resources->uniform_pass >= 0) { gl->uniform_1f(resources->uniform_pass, (float)BTREMU_RENDER_PASS_LENS); }
		gl->draw_arrays((unsigned int)RGL_TRIANGLES, 0, 3);
	}


void RendererCompositor_drawPass(struct RendererGlApi* gl, struct RendererGlResources* resources, int pass, bool blend) {
		if (blend) {
			gl->enable((unsigned int)RGL_BLEND);
			gl->blend_function_separate((unsigned int)RGL_SRC_ALPHA, (unsigned int)RGL_ONE_MINUS_SRC_ALPHA, (unsigned int)RGL_SRC_ALPHA, (unsigned int)RGL_ONE_MINUS_SRC_ALPHA);
			gl->blend_equation_separate((unsigned int)RGL_FUNC_ADD, (unsigned int)RGL_FUNC_ADD);
		} else {
			gl->disable((unsigned int)RGL_BLEND);
		}
		if (resources->uniform_pass >= 0) {
			gl->uniform_1f(resources->uniform_pass, (float)pass);
		}
		gl->draw_arrays((unsigned int)RGL_TRIANGLES, 0, 3);
	}


void RendererCompositor_laneUniforms(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererScreenConfig* screen, struct RendererLaneGeometry* lane, struct RendererCompositionGeometry* geometry, bool bezel, int index) {  // without a bezel the screen is a plain rectangle: the look belongs to the bezel
		bool look = bezel && screen->look_set != 0;
		struct RendererPixelRect inner;
		struct RendererPixelRect outer;
		memset(&inner, 0, sizeof(struct RendererPixelRect));
		memset(&outer, 0, sizeof(struct RendererPixelRect));
		if (look && screen->ring_set != 0 && geometry->bezel_width > 0.0f) {
			struct RendererCanvasRect canvas;
			canvas.x = geometry->bezel_x;
			canvas.y = geometry->bezel_y;
			canvas.width = geometry->bezel_width;
			canvas.height = geometry->bezel_height;
			RendererMirror_ring(screen, &canvas, lane, &inner, &outer);  // a whole-step screen past its picture rectangle (the 3DS touch screen on the Deck) carries its lip out with it: the declared width round the picture drawn, never a pixel masked
		}
		bool ring = RendererMirror_ringShown(screen, bezel, &outer, geometry->bezel_width);
		RendererCompositor_setRect(gl, index == 0 ? resources->uniform_ring_inner : resources->uniform_ring_inner2, inner.x, inner.y, inner.width, inner.height);
		RendererCompositor_setRect(gl, index == 0 ? resources->uniform_ring_outer : resources->uniform_ring_outer2, outer.x, outer.y, outer.width, outer.height);
		RendererCompositor_set4(gl, index == 0 ? resources->uniform_ring_look : resources->uniform_ring_look2, screen->ring_inner_radius, screen->ring_outer_radius, ring ? 1.0f : 0.0f, screen->ring_bevel);
		RendererCompositor_set4(gl, index == 0 ? resources->uniform_ring_color : resources->uniform_ring_color2, screen->ring_r, screen->ring_g, screen->ring_b, screen->ring_opacity);
		RendererCompositor_set4(gl, index == 0 ? resources->uniform_ring_reflect : resources->uniform_ring_reflect2, RendererMirror_strength(screen, bezel, ring, geometry->framed), screen->ring_reflect_blur, screen->ring_reflect_fade, 0.0f);  // the reflection lands on a ring band or a drawn frame
		RendererCompositor_setRect(gl, index == 0 ? resources->uniform_rect : resources->uniform_rect2, lane->output_x, lane->output_y, lane->output_width, lane->output_height);
		RendererCompositor_setRect(gl, index == 0 ? resources->uniform_tube : resources->uniform_tube2, lane->tube_x, lane->tube_y, lane->tube_width, lane->tube_height);
		RendererCompositor_set4(gl, index == 0 ? resources->uniform_shape : resources->uniform_shape2, look ? (float)screen->shape : 0.0f, look ? screen->radius : 0.0f, look ? screen->exponent : 2.0f, 0.0f);
		RendererCompositor_set4(gl, index == 0 ? resources->uniform_fx : resources->uniform_fx2, look ? screen->curvature : 0.0f, look ? screen->vignette : 0.0f, look ? screen->bloom : 0.0f, 0.0f);
		RendererCompositor_set4(gl, index == 0 ? resources->uniform_surround : resources->uniform_surround2, look ? screen->surround_r : 0.0f, look ? screen->surround_g : 0.0f, look ? screen->surround_b : 0.0f, 1.0f);
	}


unsigned long long RendererCompositor_lookKey(struct RendererGlResources* resources, struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, bool staging) {
		unsigned long long hash = 14695981039346656037ULL;
		int header[11] = {config->active_variant, config->bezels_enabled, config->shaders_enabled, config->placement, config->frame_direction, frame->framebuffer_width, frame->framebuffer_height, geometry->framed, geometry->lane_count, (int)resources->program, staging ? 1 : 0};
		hash = RendererUnderlay_mix(hash, header, (int)sizeof(header));
		float rects[8] = {geometry->bezel_x, geometry->bezel_y, geometry->bezel_width, geometry->bezel_height, geometry->background_x, geometry->background_y, geometry->background_width, geometry->background_height};
		hash = RendererUnderlay_mix(hash, rects, (int)sizeof(rects));
		for (int index = 0; index < geometry->lane_count && index < 2; index++) {
			struct RendererLaneGeometry* lane = &geometry->lanes[index];
			int laneData[11] = {lane->source_x, lane->source_y, lane->source_width, lane->source_height, lane->output_x, lane->output_y, lane->output_width, lane->output_height, lane->native_width, lane->native_height, lane->rotation};
			hash = RendererUnderlay_mix(hash, laneData, (int)sizeof(laneData));
		}
		hash = RendererUnderlay_mix(hash, &resources->underlay_key, (int)sizeof(resources->underlay_key));
		return hash == 0ULL ? 1ULL : hash;
	}


int RendererCompositor_game(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, bool staging) {
		int filtered[2] = {0, 0};
		RendererGlErrors_clear(gl);  // the frame's errors start here: one more check at the end covers every step
		unsigned long long currentLook = RendererCompositor_lookKey(resources, config, frame, geometry, staging);
		if (!staging && frame->frame_id != 0ULL && frame->frame_id == resources->last_composed_frame_id && currentLook == resources->last_composed_look_key && !RendererCrossFade_fading(&resources->fade) && resources->composition.complete != 0 && resources->composition.width == frame->framebuffer_width && resources->composition.height == frame->framebuffer_height) {
			if (RendererGlAtomicComposition_commit(gl, &resources->composition, frame->framebuffer, frame->color_buffer, frame->framebuffer_width, frame->framebuffer_height)) {
				resources->duplicate_frame_skips = resources->duplicate_frame_skips + 1;
				return BTREMU_RENDER_APPLIED;
			}
			resources->last_composed_frame_id = 0ULL;
		}
		resources->shader_actual = 0;
		resources->bezel_actual = 0;
		RendererAssetContract_report(config, resources, geometry->lane_count);
		int variantIndex = config->active_variant;
		struct RendererVariantConfig* variant = RendererConfiguration_active(config);
		bool shaderRequested = config->shaders_enabled != 0;
		for (int index = 0; index < geometry->lane_count; index++) {
			bool reflectionMips = RendererShaderPasses_needsReflectionMipmaps(config, variant, index, geometry->framed);
			if (!RendererShaderPasses_extract(gl, resources, frame, &geometry->lanes[index], index, reflectionMips)) {
				return RendererResourceFailure_set(resources, BTREMU_RENDER_PIPELINE_FAILED, "surface_extract_failed");
			}
			RendererPhases_mark(2);
			if (shaderRequested && RendererShaderPasses_render(gl, config, resources, frame, &geometry->lanes[index], index, reflectionMips, staging)) { filtered[index] = 1; }  // a failed chain leaves this lane unfiltered, never the frame bare
		}
		resources->shader_actual = filtered[0] != 0 ? 1 : 0;
		RendererPhases_mark(3);

		if (!RendererGlAtomicComposition_prepare(gl, &resources->composition, frame->framebuffer_width, frame->framebuffer_height)) {
			resources->shader_actual = 0;
			return RendererResourceFailure_set(resources, BTREMU_RENDER_PIPELINE_FAILED, "composition_target_failed");
		}

		bool underlay = config->bezels_enabled != 0 && variant->layout == BTREMU_LAYOUT_FIXED && RendererUnderlay_worth(resources, variant, variantIndex) && RendererUnderlay_prepare(gl, resources, frame);  // allocated only for a deep stack, before the texture units are set: sizing it binds unit 0
		int second = geometry->lane_count > 1 ? 1 : 0;
		unsigned int pictures[2];  // what an unshaded lane draws and mirrors: the picture above native when one is kept, else the native one
		for (int index = 0; index < 2; index++) {
			int lane = index < geometry->lane_count ? index : second;
			pictures[index] = RendererRenderScaling_picture(&geometry->lanes[lane], resources->scaled.textures[lane], resources->raw_textures[lane]);
		}
		RendererGlErrors_mark(gl);
		gl->active_texture((unsigned int)RGL_TEXTURE0);
		gl->bind_sampler(0, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, filtered[0] != 0 ? resources->shader_textures[0] : pictures[0]);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 4));
		gl->bind_sampler(4, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, filtered[second] != 0 ? resources->shader_textures[second] : pictures[1]);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 1));
		gl->bind_sampler(1, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->bezel_textures[variantIndex]);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 2));
		gl->bind_sampler(2, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->glass_textures[variantIndex * 2]);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 5));
		gl->bind_sampler(5, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->glass_textures[variantIndex * 2 + 1]);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 6));
		gl->bind_sampler(6, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->background_textures[variantIndex]);
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 7));  // the raw frames give the source-pixel size: reflections mirror the shaded picture one source pixel wide, its colour without the mask and scanlines
		gl->bind_sampler(7, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, filtered[0] != 0 ? resources->raw_textures[0] : pictures[0]);  // an unshaded picture above native mirrors from its own pixels
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 8));
		gl->bind_sampler(8, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, filtered[second] != 0 ? resources->raw_textures[second] : pictures[1]);
		gl->disable((unsigned int)RGL_DEPTH_TEST);
		gl->disable((unsigned int)RGL_SCISSOR_TEST);
		gl->disable((unsigned int)RGL_CULL_FACE);
		gl->disable((unsigned int)RGL_STENCIL_TEST);
		gl->disable((unsigned int)RGL_MULTISAMPLE);
		gl->disable((unsigned int)RGL_FRAMEBUFFER_SRGB);
		gl->color_mask(1, 1, 1, 1);
		gl->depth_mask(0);
		gl->stencil_mask_separate((unsigned int)RGL_FRONT, 0xffffffffu);
		gl->stencil_mask_separate((unsigned int)RGL_BACK, 0xffffffffu);
		gl->viewport(0, 0, frame->framebuffer_width, frame->framebuffer_height);  // set, never read back: a query syncs the driver thread
		if (resources->hot_reload_shaders != 0) {  // dev-only hot reload (BTREMU_HOT_RELOAD_SHADERS=1); production never polls disk
			long long nowMs = RendererClock_milliseconds();
			if (nowMs - resources->compositor_checked_ms >= 1000LL) { resources->compositor_checked_ms = nowMs; RendererResources_relinkIfChanged(gl, resources); }
		}
		gl->use_program(resources->program);
		gl->bind_vertex_array(resources->vertex_array);
		bool bezel = config->bezels_enabled != 0;
		bool layered = bezel && variant->layout == BTREMU_LAYOUT_FIXED && variant->layer_count > 0 && variant->canvas_width > 0 && geometry->bezel_width > 0.0f && geometry->bezel_height > 0.0f;
		bool art = bezel && variant->layout == BTREMU_LAYOUT_FIXED && !layered && resources->art_loaded[variantIndex] != 0 && geometry->bezel_width > 0.0f && geometry->bezel_height > 0.0f;
		bool background = bezel && resources->background_loaded[variantIndex] != 0 && geometry->background_width > 0.0f;
		bool framed = bezel && geometry->framed != 0;
		resources->bezel_actual = (art || framed) ? 1 : 0;
		for (int index = 0; index < 2; index++) {
			int lane = index < geometry->lane_count ? index : second;
			RendererCompositor_laneUniforms(gl, resources, &variant->screens[lane], &geometry->lanes[lane], geometry, bezel, index);
		}
		float rotation0 = filtered[0] != 0 ? 0.0f : (float)geometry->lanes[0].rotation / 90.0f;
		float rotation1 = filtered[second] != 0 ? 0.0f : (float)geometry->lanes[second].rotation / 90.0f;
		RendererCompositor_set4(gl, resources->uniform_rotation, rotation0, rotation1, 0.0f, 0.0f);
		bool glass0 = bezel && resources->glass_loaded[variantIndex * 2] != 0 && variant->screens[0].look_set != 0;
		bool glass1 = bezel && geometry->lane_count > 1 && resources->glass_loaded[variantIndex * 2 + 1] != 0 && variant->screens[1].look_set != 0;
		RendererCompositor_set4(gl, resources->uniform_reflect, glass0 ? variant->screens[0].reflect : 0.0f, glass1 ? variant->screens[1].reflect : 0.0f, glass0 ? 1.0f : 0.0f, glass1 ? 1.0f : 0.0f);
		if (resources->uniform_bezel_rect >= 0) {
			gl->uniform_4f(resources->uniform_bezel_rect, geometry->bezel_x, geometry->bezel_y, geometry->bezel_width, geometry->bezel_height);
		}
		if (resources->uniform_background_rect >= 0) {
			gl->uniform_4f(resources->uniform_background_rect, geometry->background_x, geometry->background_y, geometry->background_width, geometry->background_height);
		}
		RendererCompositor_set4(gl, resources->uniform_flags, geometry->lane_count > 1 ? 1.0f : 0.0f, art ? 1.0f : 0.0f, background ? 1.0f : 0.0f, layered ? 1.0f : 0.0f);
		RendererCompositor_set4(gl, resources->uniform_frame, geometry->frame_width, framed ? (float)geometry->framed : 0.0f, 0.0f, 0.0f);  // width, then whether a frame is drawn
		RendererCompositor_set4(gl, resources->uniform_frame_color, variant->frame_r, variant->frame_g, variant->frame_b, 1.0f);
		RendererCompositor_set4(gl, resources->uniform_bulge, bezel ? variant->screens[0].bulge_x : 0.0f, bezel ? variant->screens[0].bulge_y : 0.0f, bezel ? variant->screens[second].bulge_x : 0.0f, bezel ? variant->screens[second].bulge_y : 0.0f);
		if (resources->uniform_menu_on >= 0) {
			gl->uniform_1f(resources->uniform_menu_on, 0.0f);
		}
		if (!(layered && underlay && RendererUnderlay_draw(gl, resources, variant, geometry, variantIndex, frame, background))) {
			RendererCompositor_drawPass(gl, resources, BTREMU_RENDER_PASS_BACKGROUND, false);
			if (layered) { RendererCompositor_drawLayers(gl, resources, variant, geometry, variantIndex, frame, false); }  // the stack under the screens, in its own order
		}
		if (layered && RendererCompositor_paintedLens(variant, geometry)) { RendererCompositor_drawLensMirror(gl, resources); }  // an unfilled ring marks a lens painted on the plate
		if (art || framed) {
			RendererCompositor_drawPass(gl, resources, BTREMU_RENDER_PASS_CHROME, true);  // plate and frames first, so the screen edge blends over them
		}
		RendererCompositor_roomLight(gl, resources, variant, geometry, variantIndex, frame, layered);
		RendererCompositor_drawPass(gl, resources, BTREMU_RENDER_PASS_GAME, true);  // alpha carries the screen shape mask
		if (layered) {
			RendererCompositor_drawLayers(gl, resources, variant, geometry, variantIndex, frame, true);  // glass, top plates and lights over the screens
			gl->active_texture((unsigned int)(RGL_TEXTURE0 + 1));
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->bezel_textures[variantIndex]);
			gl->active_texture((unsigned int)RGL_TEXTURE0);
		}
		bool drew = RendererGlErrors_none(gl);
		if (getenv("BTREMU_RENDER_DEBUG") != NULL && (frame->frame_id % 120ULL) == 1ULL) {
			struct RendererLaneGeometry* lane0 = &geometry->lanes[0];
			fprintf(stderr, "btremu-renderer: frame %llu bezel %s fb %dx%d lane0 out %d,%d %dx%d tube %d,%d %dx%d native %dx%d scaled %dx%d source %dx%d art=%d bg=%d framed=%d bezelrect %.0f,%.0f %.0fx%.0f shaders=%d drew=%d underlays=%d\n", frame->frame_id, variant->bezel_id.value[0] != 0 ? variant->bezel_id.value : "none", frame->framebuffer_width, frame->framebuffer_height, lane0->output_x, lane0->output_y, lane0->output_width, lane0->output_height, lane0->tube_x, lane0->tube_y, lane0->tube_width, lane0->tube_height, lane0->native_width, lane0->native_height, lane0->scaled_width, lane0->scaled_height, lane0->source_width, lane0->source_height, art ? 1 : 0, background ? 1 : 0, framed ? 1 : 0, geometry->bezel_x, geometry->bezel_y, geometry->bezel_width, geometry->bezel_height, resources->shader_actual, drew ? 1 : 0, resources->underlay_draws);
			if (geometry->lane_count == 2) {  // the second screen: tests/visual/reflection-audit.sh measures each screen's mirror against its own picture
				struct RendererLaneGeometry* lane1 = &geometry->lanes[1];
				fprintf(stderr, "btremu-renderer: frame %llu lane1 out %d,%d %dx%d tube %d,%d %dx%d native %dx%d\n", frame->frame_id, lane1->output_x, lane1->output_y, lane1->output_width, lane1->output_height, lane1->tube_x, lane1->tube_y, lane1->tube_width, lane1->tube_height, lane1->native_width, lane1->native_height);
			}
		}
		if (!drew) {
			resources->shader_actual = 0;
			resources->bezel_actual = 0;
			return RendererResourceFailure_set(resources, BTREMU_RENDER_PIPELINE_FAILED, "composition_draw_failed");
		}
		RendererPhases_mark(4);
		RendererCrossFade_draw(gl, &resources->fade, frame->framebuffer_width, frame->framebuffer_height);  // a switch's old look, fading out over the new one
		RendererPhases_mark(5);
		if (!RendererGlAtomicComposition_commit(gl, &resources->composition, frame->framebuffer, frame->color_buffer, frame->framebuffer_width, frame->framebuffer_height)) {
			resources->shader_actual = 0;
			resources->bezel_actual = 0;
			resources->last_composed_frame_id = 0ULL;
			return RendererResourceFailure_set(resources, BTREMU_RENDER_PIPELINE_FAILED, "composition_commit_failed");
		}
		if (!staging && !RendererCrossFade_fading(&resources->fade)) {
			resources->last_composed_frame_id = frame->frame_id;
			resources->last_composed_look_key = currentLook;
		} else {
			resources->last_composed_frame_id = 0ULL;
		}
		RendererPhases_mark(6);
		return BTREMU_RENDER_APPLIED;
	}



  // the background and the layers under the screens never read the game: drawn once per look, then one copy a frame
bool RendererUnderlay_prepare(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame) {  // sized with the composition; leaves the composition bound for drawing
		if (resources->underlay.texture == 0u) { gl->gen_textures(1, &resources->underlay.texture); }
		if (resources->underlay.framebuffer == 0u) { gl->gen_framebuffers(1, &resources->underlay.framebuffer); }
		bool resized = resources->underlay.width != frame->framebuffer_width || resources->underlay.height != frame->framebuffer_height;
		bool ready = RendererGlAtomicComposition_prepare(gl, &resources->underlay, frame->framebuffer_width, frame->framebuffer_height);
		if (resized || !ready) { resources->underlay_key = 0ULL; }
		return RendererGlAtomicComposition_prepare(gl, &resources->composition, frame->framebuffer_width, frame->framebuffer_height) && ready;
	}


bool RendererUnderlay_worth(struct RendererGlResources* resources, struct RendererVariantConfig* variant, int variantIndex) {  // a copy costs about one full pass: it pays from three layers under the screens (measured: gba-shell's 7 gain, nds-shell's 2 lose)
		int under = 0;
		for (int index = 0; index < variant->layer_count; index++) {
			struct RendererLayerConfig* layer = &variant->layers[index];
			if (layer->above == 0 && resources->layer_loaded[variantIndex * 8 + index] != 0 && layer->opacity > 0.0f) { under++; }
		}
		return under >= 3;
	}


unsigned long long RendererUnderlay_mix(unsigned long long hash, void* data, int size) {  // FNV-1a over the bytes the passes read
		unsigned char* bytes = (unsigned char*)data;
		for (int index = 0; index < size; index++) {
			hash = hash ^ (unsigned long long)bytes[index];
			hash = hash * 1099511628211ULL;
		}
		return hash;
	}


unsigned long long RendererUnderlay_key(struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool background) {
		unsigned long long hash = 14695981039346656037ULL;
		int header[6] = {variantIndex, frame->framebuffer_width, frame->framebuffer_height, background ? 1 : 0, (int)resources->program, (int)resources->background_textures[variantIndex]};
		hash = RendererUnderlay_mix(hash, header, (int)sizeof(header));
		float rects[8] = {geometry->bezel_x, geometry->bezel_y, geometry->bezel_width, geometry->bezel_height, geometry->background_x, geometry->background_y, geometry->background_width, geometry->background_height};
		hash = RendererUnderlay_mix(hash, rects, (int)sizeof(rects));
		for (int index = 0; index < variant->layer_count; index++) {
			struct RendererLayerConfig* layer = &variant->layers[index];
			int slot = variantIndex * 8 + index;
			int identity[7] = {layer->above, layer->blend, layer->room, layer->cover, resources->layer_loaded[slot], (int)resources->layer_textures[slot], resources->layer_width[slot] * 65536 + resources->layer_height[slot]};
			float look[7] = {layer->opacity, layer->lift, layer->tint[0], layer->tint[1], layer->tint[2], layer->tint[3], 0.0f};
			hash = RendererUnderlay_mix(hash, identity, (int)sizeof(identity));
			hash = RendererUnderlay_mix(hash, look, (int)sizeof(look));
			hash = RendererUnderlay_mix(hash, &layer->rect, (int)sizeof(layer->rect));
		}
		return hash == 0ULL ? 1ULL : hash;
	}


bool RendererUnderlay_draw(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererVariantConfig* variant, struct RendererCompositionGeometry* geometry, int variantIndex, struct BtrEmuRenderFrameGl* frame, bool background) {  // into the composition; redrawn only when what it shows changed
		unsigned long long current = RendererUnderlay_key(resources, variant, geometry, variantIndex, frame, background);
		if (current != resources->underlay_key) {
			gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, resources->underlay.framebuffer);
			RendererCompositor_drawPass(gl, resources, BTREMU_RENDER_PASS_BACKGROUND, false);
			RendererCompositor_drawLayers(gl, resources, variant, geometry, variantIndex, frame, false);
			resources->underlay_key = current;
			resources->underlay_draws = resources->underlay_draws + 1;
		}
		gl->bind_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER, resources->underlay.framebuffer);
		gl->read_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, resources->composition.framebuffer);
		gl->blit_framebuffer(0, 0, frame->framebuffer_width, frame->framebuffer_height, 0, 0, frame->framebuffer_width, frame->framebuffer_height, (unsigned int)RGL_COLOR_BUFFER_BIT, (unsigned int)RGL_NEAREST);
		return true;
	}


