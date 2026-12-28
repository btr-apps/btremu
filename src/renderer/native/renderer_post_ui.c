// Matched post-UI phase: the BTREmu menu or a toast drawn from the journal's state (renderer_menu), the
// evidence receipts, the final-frame capture, then the touch cursor (renderer_cursor), which no capture
// holds. It reads only the supervisor journal and the frame's pointer sample; it never polls input.

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererCompositionGeometry;
struct RendererConfig;
struct RendererCursorState;
struct RendererGlApi;
struct RendererGlResources;
struct RendererPostUiState;
/* BTREMU_PROTOS */
void RendererStateFiles_writeValue(FILE* file, char* value);
char* RendererStateFiles_originName(unsigned int origin);
void RendererStateFiles_appendReceipt(char* phase, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration, int matched, int status, int actions, unsigned long long hash, int nonblank, struct RendererConfig* config, struct RendererGlResources* resources, struct RendererCompositionGeometry* geometry, struct RendererPostUiState* evidence);
void RendererStateFiles_appendReceiptWith(char* phase, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration, int matched, int status, int actions, unsigned long long hash, int nonblank, struct RendererConfig* config, struct RendererGlResources* resources, struct RendererCompositionGeometry* geometry, struct RendererPostUiState* evidence, char* extra);
int RendererPostUiCompositor_toastHeight(void);
void RendererPostUiCompositor_menuSize(int screenWidth, int screenHeight, int textureHeight, int* width, int* height);
bool RendererPostUiCompositor_current(struct RendererGlApi* gl, struct RendererGlResources* resources, int width, int height, unsigned long long contentKey);
bool RendererPostUiCompositor_upload(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned char* pixels, int width, int height, unsigned long long contentKey);
void RendererPostUiCompositor_quad(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, int x, int y, int width, int height);
bool RendererPostUiCompositor_warm(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state);
bool RendererPostUiCompositor_draw(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state);
bool RendererPostUiCompositor_drawCursor(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererCursorState* cursor);
void RendererFinalEvidence_retry(struct RendererPostUiState* state, int outcome);
bool RendererFinalEvidence_finish(RendererCapture* capture, struct RendererPostUiState* state, unsigned long long* hash, int* nonblank);
bool RendererFinalEvidence_capture(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state, struct RendererCompositionGeometry* geometry, unsigned long long* hash, int* nonblank);
bool RendererPostUiPhase_prepare(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame, int* consumed);
bool RendererPostUiPhase_apply(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state, struct RendererCompositionGeometry* geometry, struct RendererCursorState* cursor, unsigned long long* hash, int* nonblank);

void RendererStateFiles_writeValue(FILE* file, char* value) {
		if (value == NULL || value[0] == 0) {
			fputs("none", file);
			return;
		}
		const char* digits = "0123456789ABCDEF";
		for (size_t index = 0; value[index] != 0; index++) {
			unsigned char byte = (unsigned char)value[index];
			if (byte <= 32u || byte == (unsigned char)'%' || byte == (unsigned char)'=') {
				fputc('%', file);
				fputc(digits[byte >> 4], file);
				fputc(digits[byte & 15u], file);
			} else {
				fputc((int)byte, file);
			}
		}
	}


char* RendererStateFiles_originName(unsigned int origin) {
		if (origin == (unsigned int)BTREMU_RENDER_ORIGIN_TOP_LEFT) {
			return "top_left";
		}
		return "bottom_left";
	}


void RendererStateFiles_appendReceipt(char* phase, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration, int matched, int status, int actions, unsigned long long hash, int nonblank, struct RendererConfig* config, struct RendererGlResources* resources, struct RendererCompositionGeometry* geometry, struct RendererPostUiState* evidence) { RendererStateFiles_appendReceiptWith(phase, frame, contextGeneration, matched, status, actions, hash, nonblank, config, resources, geometry, evidence, NULL); }


void RendererStateFiles_appendReceiptWith(char* phase, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration, int matched, int status, int actions, unsigned long long hash, int nonblank, struct RendererConfig* config, struct RendererGlResources* resources, struct RendererCompositionGeometry* geometry, struct RendererPostUiState* evidence, char* extra) {  // EXTRA: more key=value fields, a switch's timings
		char path[8192];
		if (!RendererStatePaths_path(path, sizeof(path), "btremu-render-evidence.log")) { return; }
		FILE* file = fopen(path, "a");
		if (file == NULL) { return; }
		fprintf(file, "schema=3 phase=%s frame_id=%llu context_generation=%llu framebuffer=%u color_buffer=%u matched=%d status=%d actions=%d frame_hash=%016llx nonblank=%d", phase == NULL ? "unknown" : phase, frame == NULL ? 0ULL : frame->frame_id, contextGeneration, frame == NULL ? 0u : frame->framebuffer, frame == NULL ? 0u : frame->color_buffer, matched, status, actions, hash, nonblank);
		if (frame != NULL) {
			fprintf(file, " framebuffer_size=%dx%d presentation_aspect=%.6f layout_variant=%u surface_count=%d", frame->framebuffer_width, frame->framebuffer_height, frame->presentation_aspect, frame->layout_variant, frame->surface_count);
		}
		if (evidence != NULL) {
			fprintf(file, " capture_target=%d capture_attempts=%d capture_count=%d capture_exhausted=%d capture_frame_id=%llu capture_result=%s", evidence->capture_target, evidence->capture_attempts, evidence->capture_count, evidence->capture_exhausted, evidence->capture_frame_id, RendererEvidencePolicy_outcomeName(evidence->capture_outcome));
		}
		if (config != NULL && resources != NULL) {
			struct RendererVariantConfig* variant = RendererConfiguration_active(config);
			fprintf(file, " system_id=");
			RendererStateFiles_writeValue(file, config->system_id.value);
			fprintf(file, " emulator_id=");
			RendererStateFiles_writeValue(file, config->emulator_id.value);
			fprintf(file, " selected_variant=%d integer_policy=%s aspect_policy=%s shader_preset=", config->active_variant + 1, RendererConfiguration_wholeSteps(config->placement) ? "integer" : "fractional", frame != NULL && frame->presentation_aspect > 0.01f ? "live" : (config->display_aspect > 0.01f ? "configured" : "native"));
			RendererStateFiles_writeValue(file, RendererConfiguration_shaderPreset(config));
			fprintf(file, " bezel_art=");
			RendererStateFiles_writeValue(file, variant->art.value);
			fprintf(file, " background_art=");
			RendererStateFiles_writeValue(file, variant->background.value);
			fprintf(file, " glass_art=");
			RendererStateFiles_writeValue(file, variant->screens[0].glass.value);
			fprintf(file, " layout=%d framed=%d", variant->layout, variant->frame_set);
			fprintf(file, " shader_actual=%d bezel_actual=%d", resources->shader_actual, resources->bezel_actual);
			fprintf(file, " failure_reason=");
			RendererStateFiles_writeValue(file, resources->failure_reason);
		}
		if (geometry != NULL) {
			fprintf(file, " bezel_rect=%.3f,%.3f,%.3f,%.3f", geometry->bezel_x, geometry->bezel_y, geometry->bezel_width, geometry->bezel_height);
			for (int index = 0; index < geometry->lane_count; index++) {
				struct RendererLaneGeometry* lane = &geometry->lanes[index];
				unsigned int origin = frame == NULL ? 0u : (unsigned int)frame->surfaces[index].origin;
				fprintf(file, " surface%d_origin=%s surface%d_rotation=%d surface%d_native=%dx%d surface%d_source=%d,%d,%d,%d surface%d_content=%d,%d,%d,%d", index, RendererStateFiles_originName(origin), index, lane->rotation, index, lane->native_width, lane->native_height, index, lane->source_x, lane->source_y, lane->source_width, lane->source_height, index, lane->output_x, lane->output_y, lane->output_width, lane->output_height);
				fprintf(file, " surface%d_scaled=%dx%d", index, lane->scaled_width, lane->scaled_height);  // the picture kept above native under a render scale, 0x0 when native is all
			}
			if (config != NULL) { fprintf(file, " render_scale=%d frames_scaled=%d", config->render_scale.scale, config->render_scale.frames_scaled); }
		}
		if (extra != NULL) { fputs(extra, file); }
		fputc('\n', file);
		fclose(file);
	}




int RendererPostUiCompositor_toastHeight(void) { return 72 + 8 * 43 + 52; }
  // a toast sits in the eight-row menu's frame, at that menu's scale

void RendererPostUiCompositor_menuSize(int screenWidth, int screenHeight, int textureHeight, int* width, int* height) {  // the largest whole multiple of the drawn menu texture that fits
		int across = screenWidth / BTREMU_RENDER_MENU_WIDTH;
		int down = screenHeight / textureHeight;
		int scale = across < down ? across : down;
		if (scale >= 1) {
			*width = scale * BTREMU_RENDER_MENU_WIDTH;
			*height = scale * textureHeight;
			return;
		}
		float horizontal = (float)screenWidth / (float)BTREMU_RENDER_MENU_WIDTH;  // a screen smaller than the texture: shrink to fit
		float vertical = (float)screenHeight / (float)textureHeight;
		float shrink = horizontal < vertical ? horizontal : vertical;
		*width = (int)((float)BTREMU_RENDER_MENU_WIDTH * shrink);
		*height = (int)((float)textureHeight * shrink);
	}


bool RendererPostUiCompositor_current(struct RendererGlApi* gl, struct RendererGlResources* resources, int width, int height, unsigned long long contentKey) {  // the texture already holds this content: bound, nothing rastered or uploaded
		if (resources->menu_tex_configured == 0 || resources->menu_tex_width != width || resources->menu_tex_height != height || resources->menu_tex_hash != contentKey) { return false; }
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 3));
		gl->bind_sampler(3, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->menu_texture);
		return true;
	}


bool RendererPostUiCompositor_upload(struct RendererGlApi* gl, struct RendererGlResources* resources, unsigned char* pixels, int width, int height, unsigned long long contentKey) {  // the menu texture holds the menu or a toast; the cursor has its own
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 3));
		gl->bind_sampler(3, 0);
		if (resources->menu_tex_configured == 0) {
			RendererResources_configureTexture(gl, resources->menu_texture, RGL_NEAREST);  // whole-number scale: crisp glyph pixels
			resources->menu_tex_configured = 1;
		} else {
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->menu_texture);
		}
		if (resources->menu_tex_width == width && resources->menu_tex_height == height && resources->menu_tex_hash == contentKey) {
			return true;  // the same menu or toast: no upload and no reallocation
		}
		RendererResources_normalizeUnpack(gl);
		RendererGlErrors_clear(gl);
		if (resources->menu_tex_width == width && resources->menu_tex_height == height && gl->texture_sub_image_2d != NULL) {
			gl->texture_sub_image_2d((unsigned int)RGL_TEXTURE_2D, 0, 0, 0, width, height, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, pixels);
		} else {
			gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, width, height, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, pixels);
			resources->menu_tex_width = width;
			resources->menu_tex_height = height;
		}
		bool uploaded = RendererGlErrors_none(gl);
		if (uploaded) { resources->menu_tex_hash = contentKey; }
		return uploaded;
	}


void RendererPostUiCompositor_quad(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, int x, int y, int width, int height) {  // the menu pass over the emulator's framebuffer at one rectangle
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, frame->framebuffer);
		gl->draw_buffer(frame->color_buffer);
		gl->disable((unsigned int)RGL_DEPTH_TEST);
		gl->disable((unsigned int)RGL_SCISSOR_TEST);
		gl->disable((unsigned int)RGL_CULL_FACE);
		gl->disable((unsigned int)RGL_STENCIL_TEST);
		gl->disable((unsigned int)RGL_MULTISAMPLE);
		gl->disable((unsigned int)RGL_FRAMEBUFFER_SRGB);
		gl->color_mask(1, 1, 1, 1);
		gl->depth_mask(0);
		gl->viewport(0, 0, frame->framebuffer_width, frame->framebuffer_height);
		gl->use_program(resources->program);
		gl->bind_vertex_array(resources->vertex_array);
		if (resources->uniform_menu_rect >= 0) {
			gl->uniform_4f(resources->uniform_menu_rect, (float)x, (float)y, (float)width, (float)height);
		}
		if (resources->uniform_menu_on >= 0) {
			gl->uniform_1f(resources->uniform_menu_on, 1.0f);
		}
		RendererCompositor_drawPass(gl, resources, BTREMU_RENDER_PASS_MENU, true);
	}


	// The menu pass once, fully transparent, at the context's first composed frame: the driver builds
	// the blended program variant and the menu texture's storage then, not at the first press. On
	// llvmpipe that first build stalled the press's frame 0.7 s (M14 item 5, Next Bezel on Wii U).
	// The texture has the toast's own size, as a driver may key the variant on it; the quad is one
	// pixel at alpha 0, so the picture stays as it was.
bool RendererPostUiCompositor_warm(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state) {
		if (state->menu_warmed != 0) { return true; }
		state->menu_warmed = 1;
		if (!RendererMenuRaster_buffer(state)) { return false; }
		if (!RendererPostUiCompositor_upload(gl, resources, state->menu_pixels, BTREMU_RENDER_MENU_WIDTH, RendererPostUiCompositor_toastHeight(), 1ULL)) { return false; }  // whatever the buffer holds, drawn at alpha 0
		RendererPostUiCompositor_quad(gl, resources, frame, 0, 0, 1, 1);
		return true;
	}


bool RendererPostUiCompositor_draw(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state) {  // the open menu, else a toast in the same texture and pass, at the top
		long long now = RendererClock_milliseconds();
		int mode = RendererToast_mode(state, now);
		if (mode == BTREMU_RENDER_POST_NOTHING) { return RendererPostUiCompositor_warm(gl, resources, frame, state); }
		state->menu_warmed = 1;
		bool toastOnly = mode == BTREMU_RENDER_POST_TOAST;
		int toastActive = RendererToast_active(state, now) ? 1 : 0;
		int drawn = toastOnly ? RendererPostUiCompositor_toastHeight() : RendererMenuRaster_height(state);  // the texture's top rows: a longer menu grows downward
		unsigned long long contentKey = 0ULL;
		if (state->model_generation != 0ULL && state->cached_generation == state->model_generation && state->cached_toast_only == (toastOnly ? 1 : 0) && state->cached_toast_active == toastActive && state->cached_content_key >= 2ULL) {
			contentKey = state->cached_content_key;  // G6: O(1) dirty generation match — zero snprintf, zero hashing, zero raster
		} else {
			contentKey = RendererMenuRaster_contentKey(state, toastOnly, now);
			if (state->model_generation == 0ULL) { state->model_generation = 1ULL; }
			state->cached_generation = state->model_generation;
			state->cached_toast_only = toastOnly ? 1 : 0;
			state->cached_toast_active = toastActive;
			state->cached_content_key = contentKey;
		}
		if (!RendererPostUiCompositor_current(gl, resources, BTREMU_RENDER_MENU_WIDTH, drawn, contentKey)) {
			if (toastOnly ? !RendererMenuRaster_renderToast(state) : !RendererMenuRaster_render(state, now)) { return false; }
			if (!RendererPostUiCompositor_upload(gl, resources, state->menu_pixels, BTREMU_RENDER_MENU_WIDTH, drawn, contentKey)) { return false; }
		}
		int width = 0;
		int height = 0;
		RendererPostUiCompositor_menuSize(frame->framebuffer_width, frame->framebuffer_height, drawn, &width, &height);
		int x = (frame->framebuffer_width - width) / 2;
		int y = toastOnly ? frame->framebuffer_height - height : (frame->framebuffer_height - height) / 2;  // GL rows start at the bottom: the texture's top row at the screen's
		RendererPostUiCompositor_quad(gl, resources, frame, x, y, width, height);
		return true;
	}


bool RendererPostUiCompositor_drawCursor(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererCursorState* cursor) {  // last, so it sits above the bezel, the menu and the toast
		if (cursor == NULL) { return true; }
		gl->active_texture((unsigned int)(RGL_TEXTURE0 + 3));
		gl->bind_sampler(3, 0);
		if (resources->cursor_uploaded == 0) {  // the arrow never changes: rastered and uploaded once per context
			RendererCursor_raster(cursor->pixels);
			RendererResources_configureTexture(gl, resources->cursor_texture, RGL_NEAREST);
			RendererResources_normalizeUnpack(gl);
			RendererGlErrors_clear(gl);
			gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, BTREMU_RENDER_CURSOR_WIDTH, BTREMU_RENDER_CURSOR_HEIGHT, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, cursor->pixels);
			if (!RendererGlErrors_none(gl)) { return false; }
			resources->cursor_uploaded = 1;
		} else {
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, resources->cursor_texture);
		}
		struct RendererPixelRect rectangle;
		RendererCursor_placement(cursor, frame->framebuffer_height, &rectangle);
		RendererPostUiCompositor_quad(gl, resources, frame, rectangle.x, rectangle.y, rectangle.width, rectangle.height);
		return true;
	}




void RendererFinalEvidence_retry(struct RendererPostUiState* state, int outcome) {  // a failed capture, tried again next frame until the attempts run out
		state->capture_outcome = outcome;
		if (state->capture_attempts >= BTREMU_RENDER_MAX_CAPTURE_ATTEMPTS) {
			state->capture_exhausted = 1;
			state->screenshot_requested = 0;
		}
	}


bool RendererFinalEvidence_finish(RendererCapture* capture, struct RendererPostUiState* state, unsigned long long* hash, int* nonblank) {  // the capture's result, a few frames after its copy was queued
		state->capture_attempts = state->capture_attempts + 1;
		if (!capture->succeeded) {
			RendererFinalEvidence_retry(state, BTREMU_RENDER_CAPTURE_READBACK_FAILED);
			return false;
		}
		*hash = capture->hash;
		*nonblank = capture->nonblank ? 1 : 0;
		if (*nonblank == 0) {
			RendererFinalEvidence_retry(state, BTREMU_RENDER_CAPTURE_BLANK);
			return false;
		}
		if (!capture->written) {
			RendererFinalEvidence_retry(state, BTREMU_RENDER_CAPTURE_WRITE_FAILED);
			return false;
		}
		state->capture_outcome = BTREMU_RENDER_CAPTURE_WRITTEN;
		state->capture_count = state->capture_count + 1;
		state->capture_frame_id = capture->frame;
		state->screenshot_requested = 0;
		if (getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: capture of frame %llu written off the render thread in %.1f ms\n", state->capture_frame_id, capture->milliseconds); }
		return true;
	}


bool RendererFinalEvidence_capture(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state, struct RendererCompositionGeometry* geometry, unsigned long long* hash, int* nonblank) {  // queues the copy; the hash, check and file come frames later, off this thread
		if (gl == NULL || frame == NULL || state == NULL || geometry == NULL || hash == NULL || nonblank == NULL) {
			return false;
		}
		*hash = 0ULL;
		*nonblank = -1;
		state->capture_outcome = BTREMU_RENDER_CAPTURE_NONE;
		RendererCapture *capture = RendererFrameCapture;
		if (capture != NULL && btremu_capture_completed(capture, frame->context_generation)) { return RendererFinalEvidence_finish(capture, state, hash, nonblank); }
		if ((capture != NULL && capture->pending) || !RendererEvidencePolicy_due(state, frame)) { return true; }
		if (frame->framebuffer_width > 16384 || frame->framebuffer_height > 16384) {
			return false;
		}
		size_t pixels = (size_t)frame->framebuffer_width * (size_t)frame->framebuffer_height;
		if (pixels == (size_t)0 || pixels > (size_t)134217728) { return false; }
		if (capture == NULL) {
			capture = btremu_capture_new();
			RendererFrameCapture = capture;
		}
		if (!btremu_capture_issue(capture, gl, frame, geometry)) {
			state->capture_attempts = state->capture_attempts + 1;
			RendererFinalEvidence_retry(state, BTREMU_RENDER_CAPTURE_READBACK_FAILED);
			return false;
		}
		return true;
	}




bool RendererPostUiPhase_prepare(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame, int* consumed) {
		if (state == NULL || frame == NULL || consumed == NULL) { return false; }
		RendererMenuModel_initialize(state);
		*consumed = 0;
		// Every frame from the supervisor's ring (empty, it costs two atomic loads); without a ring,
		// alternate ordinary frames stay off the filesystem and an open menu remains immediate.
		if (RendererActionConsumer_live() || RendererFrameSchedule_due(frame->frame_id, state->next_action_frame, state->visible)) {
			*consumed = RendererActionConsumer_consume(state);
			state->next_action_frame = RendererFrameSchedule_after(frame->frame_id, (unsigned long long)BTREMU_RENDER_ACTION_POLL_INTERVAL);
		}
		state->capture_outcome = BTREMU_RENDER_CAPTURE_NONE;
		return RendererEvidencePolicy_needsGl(state, frame);
	}


bool RendererPostUiPhase_apply(struct RendererGlApi* gl, struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererPostUiState* state, struct RendererCompositionGeometry* geometry, struct RendererCursorState* cursor, unsigned long long* hash, int* nonblank) {  // CURSOR: null while the crosshair is hidden
		if (!RendererPostUiCompositor_draw(gl, resources, frame, state)) {
			return false;
		}
		bool captured = RendererFinalEvidence_capture(gl, frame, state, geometry, hash, nonblank);
		return RendererPostUiCompositor_drawCursor(gl, resources, frame, cursor) && captured;
	}


