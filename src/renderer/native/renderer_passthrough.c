// Straight-to-present bypass policy for the Vulkan layer and macOS MoltenVK stand-in, without GL:
// when a single upright screen has no bezel, no shader, no crop, no menu, no toast, no touch
// cursor, no capture due, no pending live switch, and the bare placement matches what the emulator
// already drew pixel for pixel, the layer hands the frame straight to vkQueuePresentKHR without a
// Vulkan-to-OpenGL round trip or fence wait. Dual-screen layouts (DS, 3DS) never bypass, so the
// 3DS keeps its whole-step two-screen layout with the bezel off.

#include <string.h>

/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererConfig;
struct RendererLiveChoice;
struct RendererPostUiState;
/* BTREMU_PROTOS */
bool RendererPassthrough_bezelActive(struct RendererConfig* config);
bool RendererPassthrough_pendingAction(struct RendererPostUiState* postUi, struct RendererLiveChoice* live);
bool RendererPassthrough_sameBareGeometry(struct BtrEmuRenderFrameGl* frame, struct RendererConfig* config, int liveScale);
bool RendererPassthrough_canBypass(struct BtrEmuRenderFrameGl* frame, struct RendererConfig* config, struct RendererPostUiState* postUi, struct RendererLiveChoice* live, bool cursorVisible, long long now);

bool RendererPassthrough_bezelActive(struct RendererConfig* config) {
		if (config == NULL || config->bezels_enabled == 0) { return false; }
		struct RendererVariantConfig* variant = RendererConfiguration_active(config);
		return variant->art.value[0] != 0 || variant->background.value[0] != 0 || variant->layer_count > 0 || variant->frame_set != 0 || variant->screens[0].tube.set != 0 || variant->screens[0].glass.value[0] != 0;
	}


bool RendererPassthrough_pendingAction(struct RendererPostUiState* postUi, struct RendererLiveChoice* live) { return postUi->bezels_toggles != 0 || postUi->shaders_toggles != 0 || postUi->bezel_request >= 0 || postUi->shader_request >= 0 || postUi->placement_request >= 0 || live->placement_compare != 0 || live->staging != 0; }


bool RendererPassthrough_sameBareGeometry(struct BtrEmuRenderFrameGl* frame, struct RendererConfig* config, int liveScale) {  // true when bare placement leaves the drawn picture pixel-identical
		struct BtrEmuRenderFrameGl scaled;
		memcpy(&scaled, frame, sizeof(struct BtrEmuRenderFrameGl));
		RendererRenderScaling_apply(&scaled, &config->render_scale, liveScale);
		struct BtrEmuRenderSurfaceGl* surface = &scaled.surfaces[0];
		struct RendererVariantConfig* variant = RendererConfiguration_active(config);
		struct RendererPixelRect area;
		area.x = 0;
		area.y = 0;
		area.width = scaled.framebuffer_width;
		area.height = scaled.framebuffer_height;
		float aspect = scaled.presentation_aspect > 0.01f ? scaled.presentation_aspect : config->display_aspect;
		int integerScaling = RendererConfiguration_wholeSteps(config->placement) ? 1 : 0;
		struct RendererPixelRect output;
		RendererNominalFrame_bare(&area, surface->native_width, surface->native_height, 0, aspect, variant->nominal_lines, integerScaling, &output);
		int sourceY = RendererFrameContract_sourceY(&scaled, surface);
		return output.x == surface->x && output.y == sourceY && output.width == surface->width && output.height == surface->height;
	}


bool RendererPassthrough_canBypass(struct BtrEmuRenderFrameGl* frame, struct RendererConfig* config, struct RendererPostUiState* postUi, struct RendererLiveChoice* live, bool cursorVisible, long long now) {
		if (frame == NULL || config == NULL || postUi == NULL || live == NULL) { return false; }
		if (frame->surface_count != 1) { return false; }  // two-screen layouts (3DS, DS) always compose
		struct BtrEmuRenderSurfaceGl* surface = &frame->surfaces[0];
		if (frame->framebuffer_width < 1 || frame->framebuffer_height < 1 || surface->width < 1 || surface->height < 1 || surface->rotation != 0) { return false; }
		if (cursorVisible || RendererEvidencePolicy_needsGlAt(postUi, frame, now)) { return false; }
		if (RendererPassthrough_pendingAction(postUi, live)) { return false; }
		RendererConfiguration_select(config, frame);
		if (RendererPassthrough_bezelActive(config)) { return false; }
		if (config->shaders_enabled != 0 && RendererConfiguration_shaderAvailable(config)) { return false; }
		if (config->surface_crops[0].set != 0) { return false; }
		return RendererPassthrough_sameBareGeometry(frame, config, postUi->scale_live);
	}


