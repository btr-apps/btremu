// Direct emulator-owned OpenGL renderer. Render entrypoints publish an
// immutable pointer-map callback; no display discovery or input polling exists.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct BtrEmuRenderPointerMap;
struct BtrEmuRenderPointerQuery;
struct BtrEmuRenderPointerResult;
/* BTREMU_PROTOS */
int btremu_render_map_pointer_abi3(struct BtrEmuRenderPointerMap* map, struct BtrEmuRenderPointerQuery* query, struct BtrEmuRenderPointerResult* result);
void BtrEmuRendererLifecycle_reset(bool contextIsCurrent, unsigned long long contextGeneration);
void BtrEmuRendererLifecycle_activate(unsigned long long contextGeneration, unsigned long long frameId);
bool BtrEmuRendererReceipts_failureTransition(int status, int* previous);
bool BtrEmuRendererInitialization_resources(struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration);
void BtrEmuRendererLiveVariants_apply(struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration);
void BtrEmuRendererLiveVariants_notice(struct BtrEmuRenderFrameGl* frame);
void BtrEmuRendererLiveVariants_reapply(void);
void BtrEmuRendererLiveVariants_receipt(struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration, int status);
void BtrEmuRendererCalls_initialize(void);
int BtrEmuRendererCalls_prepare(struct BtrEmuRenderFrameGl* frame, unsigned long long* contextGeneration);
void btremu_render_context_invalidate_gl(unsigned long long contextGeneration);
int btremu_render_passthrough_gl(struct BtrEmuRenderFrameGl* frame);
int btremu_render_game_gl(struct BtrEmuRenderFrameGl* frame);
int btremu_render_post_ui_gl(struct BtrEmuRenderFrameGl* frame);

int btremu_render_map_pointer_abi3(struct BtrEmuRenderPointerMap* map, struct BtrEmuRenderPointerQuery* query, struct BtrEmuRenderPointerResult* result) { return RendererPointerContract_map(map, query, result); }

struct BtrEmuRendererRuntime {
	int initialized;
	int gl_loaded;
	unsigned long long owner_context_generation;
	unsigned long long last_frame_id;
	int game_failure_status;
	int post_failure_status;
	long long initialize_retry_ms;  // a failed initialize waits until then before trying again
	long long initialize_backoff_ms;  // doubles per failure from one second to eight
	struct RendererGlApi gl;
	struct RendererGlState game_state;
	struct RendererGlState post_state;
	struct RendererConfig config;
	struct RendererGlResources resources;
	struct RendererCompositionGeometry geometry;
	struct BtrEmuRenderPendingFrame pending;
	struct RendererPostUiState post_ui;
	struct RendererLiveChoice live;  // the variants-file section a select applied; a context reset keeps it
	long long switch_started_ms;  // a switch this frame: when it began, 0 otherwise
	long long switch_images_ms;
	struct RendererCursorState cursor;  // the touch cursor follows the frame's pointer sample
};

struct BtrEmuRendererRuntime BtrEmuRenderer;


void BtrEmuRendererLifecycle_reset(bool contextIsCurrent, unsigned long long contextGeneration) {
		RendererAsyncSwitch_cancel(&BtrEmuRenderer.gl, contextIsCurrent);  // a select still loading starts over on the next context, from the live choice
		btremu_workers_close(contextIsCurrent);
		RendererEarlyStarted = false;
		RendererEarlyJob = -1;
		RendererEarlyProgramId = 0u;
		if (RendererFrameCapture != NULL) { btremu_capture_close(RendererFrameCapture); RendererFrameCapture = NULL; }
		if (contextIsCurrent) {
			RendererResources_releaseCurrentContext(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, contextGeneration);
		} else {
			RendererResources_abandonDestroyedContext(&BtrEmuRenderer.resources);
		}
		BtrEmuRenderer.gl_loaded = 0;
		BtrEmuRenderer.owner_context_generation = 0ULL;
		BtrEmuRenderer.last_frame_id = 0ULL;
		memset(&BtrEmuRenderer.gl, 0, sizeof(struct RendererGlApi));
		memset(&BtrEmuRenderer.game_state, 0, sizeof(struct RendererGlState));
		memset(&BtrEmuRenderer.post_state, 0, sizeof(struct RendererGlState));
		memset(&BtrEmuRenderer.config, 0, sizeof(struct RendererConfig));
		memset(&BtrEmuRenderer.geometry, 0, sizeof(struct RendererCompositionGeometry));
		if (BtrEmuRenderer.post_ui.menu_pixels != NULL) { free(BtrEmuRenderer.post_ui.menu_pixels); }
		RendererVariantFile_discardCatalog(&BtrEmuRenderer.post_ui.catalog);
		memset(&BtrEmuRenderer.post_ui, 0, sizeof(struct RendererPostUiState));
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
		BtrEmuRenderer.game_failure_status = 0;
		BtrEmuRenderer.post_failure_status = 0;
		BtrEmuRenderer.initialize_retry_ms = 0LL;
		BtrEmuRenderer.initialize_backoff_ms = 0LL;
	}


void BtrEmuRendererLifecycle_activate(unsigned long long contextGeneration, unsigned long long frameId) {
		if (RendererContextContract_changed(BtrEmuRenderer.owner_context_generation, contextGeneration, BtrEmuRenderer.last_frame_id, frameId)) {
			BtrEmuRendererLifecycle_reset(false, BtrEmuRenderer.owner_context_generation);
		}
		BtrEmuRenderer.owner_context_generation = contextGeneration;
		BtrEmuRenderer.last_frame_id = frameId;
	}




bool BtrEmuRendererReceipts_failureTransition(int status, int* previous) {
		if (previous == NULL) { return false; }
		if (status >= 0) {
			*previous = 0;
			return false;
		}
		if (*previous == status) { return false; }
		*previous = status;
		return true;
	}



  // a failed initialize backs off instead of rereading files every frame
bool BtrEmuRendererInitialization_resources(struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration) {
		if (BtrEmuRenderer.resources.ready == 0 && BtrEmuRenderer.initialize_retry_ms != 0LL && RendererClock_milliseconds() < BtrEmuRenderer.initialize_retry_ms) { return false; }
		bool ready = RendererResources_initialize(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, &BtrEmuRenderer.config, contextGeneration);
		if (ready && BtrEmuRenderer.resources.variant_images == 0 && RendererStaged.active == 0) {
			RendererAsyncSwitch_fresh(&BtrEmuRenderer.resources, &BtrEmuRenderer.config, frame, &BtrEmuRenderer.geometry, contextGeneration);
		}
		if (ready && RendererStaged.active == 0 && RendererVariantImages_due(&BtrEmuRenderer.resources) && !RendererVariantImages_load(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, &BtrEmuRenderer.config)) {  // a GL error: start the context's resources over
			RendererResources_releaseCurrentContext(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, contextGeneration);
			ready = false;
		}
		if (ready && RendererStaged.active == 0 && !RendererVariantImages_ensureActive(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, &BtrEmuRenderer.config)) {
			RendererResources_releaseCurrentContext(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, contextGeneration);
			ready = false;
		}
		if (BtrEmuRenderer.switch_started_ms != 0LL && BtrEmuRenderer.switch_images_ms == 0LL && RendererStaged.active == 0) { BtrEmuRenderer.switch_images_ms = RendererClock_milliseconds(); }
		if (ready) {
			BtrEmuRenderer.initialize_retry_ms = 0LL;
			BtrEmuRenderer.initialize_backoff_ms = 0LL;
			return true;
		}
		long long backoff = BtrEmuRenderer.initialize_backoff_ms * 2LL;
		if (backoff < 1000LL) { backoff = 1000LL; }
		if (backoff > 8000LL) { backoff = 8000LL; }
		BtrEmuRenderer.initialize_backoff_ms = backoff;
		BtrEmuRenderer.initialize_retry_ms = RendererClock_milliseconds() + backoff;
		return false;
	}



  // a select from the journal: its section replaces the variant keys, then only the images reload
void BtrEmuRendererLiveVariants_apply(struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration) {  // in the game phase, once the toast has been on screen for two frames
		long long started = RendererClock_milliseconds();
		bool ready = BtrEmuRenderer.resources.ready != 0 && BtrEmuRenderer.resources.owner_context_generation == contextGeneration;
		btremu_workers_pump();
		if (RendererStaged.active != 0 && RendererStaged.context_generation != contextGeneration) { RendererAsyncSwitch_cancel(&BtrEmuRenderer.gl, false); }  // loaded for a context that is gone
		int imagesStale = 0;
		int switched = RendererLiveSwitch_stage(&BtrEmuRenderer.post_ui, &BtrEmuRenderer.config, &RendererStaged.next, &BtrEmuRenderer.live, &imagesStale);
		if (switched == BTREMU_RENDER_SWITCH_APPLIED) {
			RendererAsyncSwitch_cancel(&BtrEmuRenderer.gl, ready);  // a newer select drops one still loading
			if (ready) {
				RendererAsyncSwitch_begin(&BtrEmuRenderer.resources, frame, &BtrEmuRenderer.geometry, imagesStale, contextGeneration);
			} else {  // nothing drawn yet to keep: the config takes the select now and loads it with the context
				memcpy(BtrEmuRenderer.config.variants, RendererStaged.next.variants, sizeof(BtrEmuRenderer.config.variants));
				BtrEmuRenderer.config.shaders_enabled = RendererStaged.next.shaders_enabled;
				BtrEmuRenderer.config.bezels_enabled = RendererStaged.next.bezels_enabled;
				if (imagesStale != 0) { BtrEmuRenderer.resources.variant_images_stale = 1; }
			}
		}
		int placed = RendererLiveSwitch_applyPlacement(&BtrEmuRenderer.post_ui, &BtrEmuRenderer.config, &BtrEmuRenderer.live);
		if (placed == BTREMU_RENDER_SWITCH_APPLIED) {
			RendererPlacementNotice_remember(&BtrEmuRenderer.live);  // the geometry follows on this frame, compared with Fit: Bezel's
			if (getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: placement %d\n", BtrEmuRenderer.config.placement); }
		}
		if (switched == BTREMU_RENDER_SWITCH_APPLIED || placed == BTREMU_RENDER_SWITCH_APPLIED) {
			BtrEmuRenderer.switch_started_ms = started;  // the receipt and the toast count the switch from here
			BtrEmuRenderer.switch_images_ms = 0LL;
		}
		if (RendererStaged.active != 0 && ready && RendererAsyncSwitch_poll(&BtrEmuRenderer.gl, frame)) {  // everything the new look draws is resident: it draws from this frame
			RendererAsyncSwitch_swap(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, &BtrEmuRenderer.config, contextGeneration);
		}
		BtrEmuRenderer.live.staging = RendererStaged.active;
	}


void BtrEmuRendererLiveVariants_notice(struct BtrEmuRenderFrameGl* frame) {  // once a placement's geometry resolves: the same frame placed in the state the press left, what the toast compares it with
		bool resolved = BtrEmuRenderer.geometry.lane_count > 0;
		int placement = BtrEmuRenderer.config.placement;
		struct RendererCompositionGeometry before;
		memset(&before, 0, sizeof(struct RendererCompositionGeometry));
		bool placed = false;
		if (BtrEmuRenderer.live.placement_compare != 0 && resolved && placement != BtrEmuRenderer.live.placement_before) {
			BtrEmuRenderer.config.placement = BtrEmuRenderer.live.placement_before;
			placed = RendererGeometry_resolve(frame, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, &before);
			BtrEmuRenderer.config.placement = placement;
		}
		RendererPlacementNotice_after(&BtrEmuRenderer.post_ui, &BtrEmuRenderer.live, resolved ? &BtrEmuRenderer.geometry : NULL, placed ? &before : NULL, RendererClock_milliseconds());
	}


void BtrEmuRendererLiveVariants_reapply(void) {  // a freshly loaded config (a new context) starts on the live choice
		RendererLiveSwitch_reapply(&BtrEmuRenderer.config, &BtrEmuRenderer.live);
	}


void BtrEmuRendererLiveVariants_receipt(struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration, int status) {  // phase=switch with the new art, layout and lanes, and what the switch cost
		if (BtrEmuRenderer.switch_started_ms == 0LL || RendererStaged.active != 0) { return; }  // a select still loading has not switched yet
		long long now = RendererClock_milliseconds();
		long long images = BtrEmuRenderer.switch_images_ms != 0LL ? BtrEmuRenderer.switch_images_ms : now;
		char extra[224];
		snprintf(extra, sizeof(extra), " bezel_index=%d shader_index=%d reload_ms=%lld frame_ms=%lld decode_ms=%.1f build_ms=%.1f", BtrEmuRenderer.live.bezel, BtrEmuRenderer.live.shader, images - BtrEmuRenderer.switch_started_ms, now - BtrEmuRenderer.switch_started_ms, RendererStaged.decode_ms, RendererStaged.build_ms);
		RendererStateFiles_appendReceiptWith("switch", frame, contextGeneration, 1, status, 0, 0ULL, -1, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, &BtrEmuRenderer.geometry, NULL, extra);
		if (getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: switched to [%d,%d]:%s\n", BtrEmuRenderer.live.bezel, BtrEmuRenderer.live.shader, extra); }
		RendererToast_finish(&BtrEmuRenderer.post_ui, BtrEmuRenderer.switch_started_ms, now);  // LOADING becomes the plain toast; a showing toast outlasts the stall
		BtrEmuRenderer.switch_started_ms = 0LL;
		BtrEmuRenderer.switch_images_ms = 0LL;
	}




void BtrEmuRendererCalls_initialize(void) {
		if (BtrEmuRenderer.initialized != 0) { return; }
		memset(&BtrEmuRenderer, 0, sizeof(struct BtrEmuRendererRuntime));
		BtrEmuRenderer.initialized = 1;
		RendererLiveSwitch_reset(&BtrEmuRenderer.live);
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
	}


int BtrEmuRendererCalls_prepare(struct BtrEmuRenderFrameGl* frame, unsigned long long* contextGeneration) {
		BtrEmuRendererCalls_initialize();
		if (!RendererFrameContract_valid(frame)) { return BTREMU_RENDER_INVALID_FRAME; }
		*contextGeneration = frame->context_generation;
		if (*contextGeneration == 0ULL) { return BTREMU_RENDER_NO_CONTEXT; }
		BtrEmuRendererLifecycle_activate(*contextGeneration, frame->frame_id);
		if (BtrEmuRenderer.gl_loaded != 0 && BtrEmuRenderer.resources.ready != 0 && !RendererResources_current(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, *contextGeneration)) {
			// A host can replace its context without changing its generation. Drain
			// the worker before reloading its function table from the replacement.
			BtrEmuRendererLifecycle_reset(false, *contextGeneration);
			BtrEmuRendererLifecycle_activate(*contextGeneration, frame->frame_id);
		}
		if (BtrEmuRenderer.gl_loaded == 0) {
			if (!RendererGlProcedures_load(&BtrEmuRenderer.gl, frame)) {
				return BTREMU_RENDER_GL_UNAVAILABLE;
			}
			BtrEmuRenderer.gl_loaded = 1;
		}
		bool fresh = BtrEmuRenderer.config.loaded == 0;
		RendererConfiguration_load(&BtrEmuRenderer.config);
		if (fresh) { BtrEmuRendererLiveVariants_reapply(); }
		return BTREMU_RENDER_APPLIED;
	}



void btremu_render_context_invalidate_gl(unsigned long long contextGeneration) {
	BtrEmuRendererCalls_initialize();
	if (contextGeneration == 0ULL || BtrEmuRenderer.owner_context_generation != contextGeneration) { return; }
	BtrEmuRendererLifecycle_reset(true, contextGeneration);
}

int btremu_render_passthrough_gl(struct BtrEmuRenderFrameGl* frame) {
	BtrEmuRendererCalls_initialize();
	if (!RendererFrameContract_compatible(frame)) { return 0; }
	bool fresh = BtrEmuRenderer.config.loaded == 0;
	RendererConfiguration_load(&BtrEmuRenderer.config);
	if (fresh) { BtrEmuRendererLiveVariants_reapply(); }
	RendererMenuModel_initialize(&BtrEmuRenderer.post_ui);
	// Poll the journal every frame on bypass so menu, toast, or live switch arrives on the next frame.
	RendererActionConsumer_consume(&BtrEmuRenderer.post_ui);
	long long now = RendererClock_milliseconds();
	bool cursor = RendererCursor_update(&BtrEmuRenderer.cursor, RendererFrameContract_cursor(frame), now);
	if (RendererCursor_changed(&BtrEmuRenderer.cursor, cursor) && getenv("BTREMU_RENDER_DEBUG") != NULL) {
		fprintf(stderr, "btremu-renderer: cursor %s %d,%d ms=%lld\n", cursor ? "shown" : "hidden", BtrEmuRenderer.cursor.x, BtrEmuRenderer.cursor.y, RendererClock_epochMilliseconds());
	}
	if (!RendererPassthrough_canBypass(frame, &BtrEmuRenderer.config, &BtrEmuRenderer.post_ui, &BtrEmuRenderer.live, cursor, now)) { return 0; }
	RendererFrameTiming_bypass(frame);
	return 1;
}

int btremu_render_game_gl(struct BtrEmuRenderFrameGl* frame) {
	BtrEmuRendererCalls_initialize();
	if (!RendererFrameContract_compatible(frame)) {
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
		if (BtrEmuRendererReceipts_failureTransition(BTREMU_RENDER_INVALID_FRAME, &BtrEmuRenderer.game_failure_status)) {
			RendererStateFiles_appendReceipt("game", NULL, 0ULL, 0, BTREMU_RENDER_INVALID_FRAME, 0, 0ULL, -1, NULL, NULL, NULL, NULL);
		}
		return BTREMU_RENDER_INVALID_FRAME;
	}
	RendererPointerContract_clearMap(&frame->pointer_map);
	frame->map_pointer = btremu_render_map_pointer_abi3;
	unsigned long long contextGeneration = 0ULL;
	int prepared = BtrEmuRendererCalls_prepare(frame, &contextGeneration);
	if (prepared != BTREMU_RENDER_APPLIED) {
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
		if (BtrEmuRendererReceipts_failureTransition(prepared, &BtrEmuRenderer.game_failure_status)) {
			RendererStateFiles_appendReceipt("game", frame, contextGeneration, 0, prepared, 0, 0ULL, -1, NULL, NULL, NULL, NULL);
		}
		return prepared;
	}
	if ((BtrEmuRenderer.resources.ready == 0 || BtrEmuRenderer.resources.owner_context_generation != contextGeneration) && RendererEarlyProgram_waiting(&BtrEmuRenderer.gl, frame, contextGeneration)) {  // a new context: the emulator's own picture while the compositor links on the worker
		RendererPhaseOwnership_acceptGame(&BtrEmuRenderer.pending, frame, contextGeneration);
		return BTREMU_RENDER_PASSTHROUGH;
	}
	bool withLibrashader = BtrEmuRenderer.config.shaders_enabled != 0 || RendererStaged.active != 0 || BtrEmuRenderer.post_ui.shader_request >= 0 || BtrEmuRenderer.post_ui.shaders_toggles != 0;
	if (!RendererGlStateGuard_saveGame(&BtrEmuRenderer.gl, &BtrEmuRenderer.game_state, withLibrashader)) {
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
		if (BtrEmuRendererReceipts_failureTransition(BTREMU_RENDER_GL_UNAVAILABLE, &BtrEmuRenderer.game_failure_status)) {
			RendererStateFiles_appendReceipt("game", frame, contextGeneration, 0, BTREMU_RENDER_GL_UNAVAILABLE, 0, 0ULL, -1, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, NULL, NULL);
		}
		return BTREMU_RENDER_GL_UNAVAILABLE;
	}

	RendererFrameTiming_begin(frame);  // BTREMU_RENDER_DEBUG: size changes, frame rate, the game phase's cost
	RendererPhases_begin();
	RendererRenderScaling_apply(frame, &BtrEmuRenderer.config.render_scale, BtrEmuRenderer.post_ui.scale_live);  // a scale the emulator switched to live, then a scaled frame's size back to the game's, before the crop counts game pixels
	RendererSurfaceCropping_apply(frame, BtrEmuRenderer.config.surface_crops, BtrEmuRenderer.config.display_aspect);  // the picture only, before anything places or mirrors it
	BtrEmuRendererLiveVariants_apply(frame, contextGeneration);  // a select loads in the background; once resident it replaces the variant keys before this frame's geometry
	RendererPhases_mark(0);
	RendererConfiguration_select(&BtrEmuRenderer.config, frame);
	int status = BTREMU_RENDER_APPLIED;
	if (!BtrEmuRendererInitialization_resources(frame, contextGeneration)) {
		memset(&BtrEmuRenderer.geometry, 0, sizeof(struct RendererCompositionGeometry));  // no stale rectangles for the post phase
		status = RendererResourceFailure_set(&BtrEmuRenderer.resources, BTREMU_RENDER_PIPELINE_FAILED, "resource_initialization_failed");
	} else if (!RendererGeometry_resolve(frame, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, &BtrEmuRenderer.geometry)) {
		status = RendererResourceFailure_set(&BtrEmuRenderer.resources, BTREMU_RENDER_PIPELINE_FAILED, "geometry_resolution_failed");
	} else {
		RendererAsyncSwitch_sized(&BtrEmuRenderer.geometry);
		BtrEmuRenderer.config.frame_direction = RendererToast_frameDirection(&BtrEmuRenderer.post_ui, RendererClock_milliseconds());
		RendererPhases_mark(1);
		status = RendererCompositor_game(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, &BtrEmuRenderer.config, frame, &BtrEmuRenderer.geometry, RendererStaged.active != 0);
	}
	BtrEmuRendererLiveVariants_notice(frame);  // a Fit choice that draws what Fit: Bezel draws says so
	RendererFrameTiming_end();
	RendererGlStateGuard_restore(&BtrEmuRenderer.gl, &BtrEmuRenderer.game_state);
	RendererPhases_mark(7);
	RendererPhases_report(frame->frame_id);
	BtrEmuRendererLiveVariants_receipt(frame, contextGeneration, status);
	if (status != BTREMU_RENDER_APPLIED) {
		RendererPhaseOwnership_acceptGame(&BtrEmuRenderer.pending, frame, contextGeneration);  // the emulator's own picture stays, and the menu still draws over it
		if (BtrEmuRendererReceipts_failureTransition(status, &BtrEmuRenderer.game_failure_status)) {
			fprintf(stderr, "btremu-renderer: game phase status %d (%s); the emulator's picture shows unframed\n", status, BtrEmuRenderer.resources.failure_reason);
			RendererStateFiles_appendReceipt("game", frame, contextGeneration, 1, status, 0, 0ULL, -1, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, &BtrEmuRenderer.geometry, NULL);
		}
		return status;
	}

	BtrEmuRendererReceipts_failureTransition(BTREMU_RENDER_APPLIED, &BtrEmuRenderer.game_failure_status);
	RendererPointerContract_publish(frame, &BtrEmuRenderer.geometry, &frame->pointer_map);
	RendererPhaseOwnership_acceptGame(&BtrEmuRenderer.pending, frame, contextGeneration);
	return BTREMU_RENDER_APPLIED;
}

int btremu_render_post_ui_gl(struct BtrEmuRenderFrameGl* frame) {
	BtrEmuRendererCalls_initialize();
	if (!RendererFrameContract_valid(frame)) { return BTREMU_RENDER_INVALID_FRAME; }
	unsigned long long contextGeneration = frame->context_generation;
	if (!RendererPhaseOwnership_matchesPost(&BtrEmuRenderer.pending, frame, contextGeneration)) {
		return BTREMU_RENDER_PASSTHROUGH;
	}

	int consumed = 0;
	bool needsGl = RendererPostUiPhase_prepare(&BtrEmuRenderer.post_ui, frame, &consumed);
	bool cursor = RendererCursor_update(&BtrEmuRenderer.cursor, RendererFrameContract_cursor(frame), RendererClock_milliseconds());
	if (RendererCursor_changed(&BtrEmuRenderer.cursor, cursor) && getenv("BTREMU_RENDER_DEBUG") != NULL) {  // epoch ms: a harness lines it up with its own moves
		fprintf(stderr, "btremu-renderer: cursor %s %d,%d ms=%lld\n", cursor ? "shown" : "hidden", BtrEmuRenderer.cursor.x, BtrEmuRenderer.cursor.y, RendererClock_epochMilliseconds());
	}
	bool warm = BtrEmuRenderer.post_ui.menu_warmed == 0 && BtrEmuRenderer.gl_loaded != 0 && RendererResources_current(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, contextGeneration);  // once per context, at its first composed frame
	needsGl = needsGl || cursor || warm;
	if ((BtrEmuRenderer.post_ui.bezels_toggles & 1) != 0) {  // menu toggles flip the live config; odd counts flip
		BtrEmuRenderer.config.bezels_enabled = BtrEmuRenderer.config.bezels_enabled != 0 ? 0 : 1;
	}
	if ((BtrEmuRenderer.post_ui.shaders_toggles & 1) != 0) {
		BtrEmuRenderer.config.shaders_enabled = BtrEmuRenderer.config.shaders_enabled != 0 ? 0 : 1;
	}
	if (RendererStaged.active != 0) {  // a select still loading takes the toggles too, or its swap would undo them
		if ((BtrEmuRenderer.post_ui.bezels_toggles & 1) != 0) { RendererStaged.next.bezels_enabled = RendererStaged.next.bezels_enabled != 0 ? 0 : 1; }
		if ((BtrEmuRenderer.post_ui.shaders_toggles & 1) != 0) { RendererStaged.next.shaders_enabled = RendererStaged.next.shaders_enabled != 0 ? 0 : 1; }
	}
	BtrEmuRenderer.post_ui.bezels_toggles = 0;
	BtrEmuRenderer.post_ui.shaders_toggles = 0;
	if (!needsGl) {
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
		BtrEmuRendererReceipts_failureTransition(BTREMU_RENDER_APPLIED, &BtrEmuRenderer.post_failure_status);
		return BTREMU_RENDER_APPLIED;
	}
	if (BtrEmuRenderer.gl_loaded == 0 || !RendererResources_current(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, contextGeneration) || !RendererGlStateGuard_savePostUi(&BtrEmuRenderer.gl, &BtrEmuRenderer.post_state)) {
		RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
		if (BtrEmuRendererReceipts_failureTransition(BTREMU_RENDER_GL_UNAVAILABLE, &BtrEmuRenderer.post_failure_status)) {
			RendererStateFiles_appendReceipt("post_ui", frame, contextGeneration, 1, BTREMU_RENDER_GL_UNAVAILABLE, consumed, 0ULL, -1, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, &BtrEmuRenderer.geometry, &BtrEmuRenderer.post_ui);
		}
		return BTREMU_RENDER_GL_UNAVAILABLE;
	}

	unsigned long long hash = 0ULL;
	int nonblank = -1;
	bool applied = RendererPostUiPhase_apply(&BtrEmuRenderer.gl, &BtrEmuRenderer.resources, frame, &BtrEmuRenderer.post_ui, &BtrEmuRenderer.geometry, cursor ? &BtrEmuRenderer.cursor : NULL, &hash, &nonblank);
	RendererGlStateGuard_restore(&BtrEmuRenderer.gl, &BtrEmuRenderer.post_state);
	RendererPhaseOwnership_clear(&BtrEmuRenderer.pending);
	int status = applied ? BTREMU_RENDER_APPLIED : BTREMU_RENDER_PIPELINE_FAILED;
	bool failureReceipt = BtrEmuRendererReceipts_failureTransition(status, &BtrEmuRenderer.post_failure_status);
	if (failureReceipt || BtrEmuRenderer.post_ui.capture_outcome != BTREMU_RENDER_CAPTURE_NONE) {
		RendererStateFiles_appendReceipt("post_ui", frame, contextGeneration, 1, status, consumed, hash, nonblank, &BtrEmuRenderer.config, &BtrEmuRenderer.resources, &BtrEmuRenderer.geometry, &BtrEmuRenderer.post_ui);
	}
	return status;
}
