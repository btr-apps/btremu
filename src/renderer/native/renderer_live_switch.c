// A bezel or shader select applied to the renderer's config without GL: the section the request
// names replaces the variant keys, the image signature says whether the bezel images must reload,
// and the live choice is kept, so a context reset starts on it and the next select compares to it.
// A Fit press whose geometry is the one the state before it drew on this frame (integer game and integer bezel on
// a 480-line TV at 1280x800, both 1x) turns its toast into FIT: INTEGER BEZEL (SAME): it is compared with the
// state the press left, resolved again on the same frame, so the notice names exactly what did not move.

#include <stdio.h>
#include <string.h>
int BTREMU_RENDER_SWITCH_NONE = 0;  // nothing due this frame
int BTREMU_RENDER_SWITCH_APPLIED = 1;
int BTREMU_RENDER_SWITCH_MISSING = -1;  // the variants file lacks the requested section: the picture stays

struct RendererLiveChoice {  // the variants-file section a select applied, and the placement
	int bezel;  // -1 before any select
	int shader;
	int placement;  // RendererConfig.placement a placement select set; -1 before any
	int placement_compare;  // a placement applied this frame: once its geometry resolves it is compared with the state before
	int placement_before;  // RendererConfig.placement when that select applied: what the press left
	int staging;  // a select's images and shader chains are loading in the background; the old look still draws
	struct RendererVariantOverlay overlay;  // that section's keys, re-applied over a freshly loaded config
};


/* BTREMU_STRUCT_FWDS */
struct RendererCompositionGeometry;
struct RendererConfig;
struct RendererLiveChoice;
struct RendererPostUiState;
struct RendererVariantCatalog;
/* BTREMU_PROTOS */
void RendererLiveSwitch_reset(struct RendererLiveChoice* live);
int RendererLiveSwitch_apply(struct RendererPostUiState* state, struct RendererConfig* config, struct RendererLiveChoice* live, int* imagesStale);
int RendererLiveSwitch_stage(struct RendererPostUiState* state, struct RendererConfig* current, struct RendererConfig* next, struct RendererLiveChoice* live, int* imagesStale);
int RendererLiveSwitch_section(struct RendererConfig* config, struct RendererLiveChoice* live, int bezel, int shader, int* imagesStale);
int RendererLiveSwitch_sectionWith(struct RendererVariantCatalog* catalog, struct RendererConfig* config, struct RendererLiveChoice* live, int bezel, int shader, int* imagesStale);
int RendererLiveSwitch_applyPlacement(struct RendererPostUiState* state, struct RendererConfig* config, struct RendererLiveChoice* live);
void RendererLiveSwitch_reapply(struct RendererConfig* config, struct RendererLiveChoice* live);
bool RendererLiveSwitch_imagesDue(int ready, int loaded, int stale);
void RendererPlacementNotice_remember(struct RendererLiveChoice* live);
bool RendererPlacementNotice_same(struct RendererCompositionGeometry* before, struct RendererCompositionGeometry* after);
void RendererPlacementNotice_after(struct RendererPostUiState* state, struct RendererLiveChoice* live, struct RendererCompositionGeometry* after, struct RendererCompositionGeometry* before, long long now);

void RendererLiveSwitch_reset(struct RendererLiveChoice* live) {  // no select applied yet: the launch's own section
		memset(live, 0, sizeof(struct RendererLiveChoice));
		live->bezel = -1;
		live->shader = -1;
		live->placement = -1;
	}


int RendererLiveSwitch_apply(struct RendererPostUiState* state, struct RendererConfig* config, struct RendererLiveChoice* live, int* imagesStale) {  // BTREMU_RENDER_SWITCH_*, once the request's countdown ends
		int bezel = -1;
		int shader = -1;
		if (!RendererVariantRequests_due(state, live->bezel, live->shader, &bezel, &shader)) { return BTREMU_RENDER_SWITCH_NONE; }
		return RendererLiveSwitch_sectionWith(state != NULL ? &state->catalog : NULL, config, live, bezel, shader, imagesStale);
	}


int RendererLiveSwitch_stage(struct RendererPostUiState* state, struct RendererConfig* current, struct RendererConfig* next, struct RendererLiveChoice* live, int* imagesStale) {  // the same select written into NEXT, a copy of CURRENT, which keeps drawing until NEXT has loaded
		int bezel = -1;
		int shader = -1;
		if (!RendererVariantRequests_due(state, live->bezel, live->shader, &bezel, &shader)) { return BTREMU_RENDER_SWITCH_NONE; }
		memcpy(next, current, sizeof(struct RendererConfig));
		return RendererLiveSwitch_sectionWith(state != NULL ? &state->catalog : NULL, next, live, bezel, shader, imagesStale);
	}


int RendererLiveSwitch_section(struct RendererConfig* config, struct RendererLiveChoice* live, int bezel, int shader, int* imagesStale) {  // the variants file's section [BEZEL,SHADER] over CONFIG's variant keys
		return RendererLiveSwitch_sectionWith(NULL, config, live, bezel, shader, imagesStale);
	}


int RendererLiveSwitch_sectionWith(struct RendererVariantCatalog* catalog, struct RendererConfig* config, struct RendererLiveChoice* live, int bezel, int shader, int* imagesStale) {  // uses in-memory catalog text when cached so live switches perform zero disk reads
		char path[8192];
		path[0] = 0;
		bool hasCached = catalog != NULL && catalog->cached_text != NULL;
		struct RendererVariantOverlay next;
		if ((!hasCached && !RendererStatePaths_path(path, sizeof(path), RendererActionJournal_variantsFileName())) || !RendererVariantFile_sectionCached(catalog, path, bezel, shader, &next)) {
			fprintf(stderr, "btremu-renderer: the variants file has no section [%d,%d]; the picture stays\n", bezel, shader);
			return BTREMU_RENDER_SWITCH_MISSING;
		}
		RendererVariantFile_discard(&live->overlay);
		memcpy(&live->overlay, &next, sizeof(struct RendererVariantOverlay));  // the live choice owns the text now
		unsigned long long images = RendererConfiguration_imageSignature(config);
		RendererConfiguration_reloadVariants(config, &live->overlay);
		if (RendererConfiguration_imageSignature(config) != images) { *imagesStale = 1; }  // a shader-only change decodes nothing
		live->bezel = bezel;
		live->shader = shader;
		return BTREMU_RENDER_SWITCH_APPLIED;
	}


int RendererLiveSwitch_applyPlacement(struct RendererPostUiState* state, struct RendererConfig* config, struct RendererLiveChoice* live) {  // a placement select, once the countdown ends: the geometry follows next frame, nothing reloads
		if (state == NULL || state->placement_request < 0 || state->apply_countdown > 0) { return BTREMU_RENDER_SWITCH_NONE; }
		char* placement = RendererVariantFile_placementId(&state->catalog, state->placement_request);
		state->placement_request = -1;
		if (placement[0] == 0) { return BTREMU_RENDER_SWITCH_MISSING; }
		live->placement_before = config->placement;
		config->placement = RendererConfiguration_placementCode(placement);
		live->placement = config->placement;
		return BTREMU_RENDER_SWITCH_APPLIED;
	}


void RendererLiveSwitch_reapply(struct RendererConfig* config, struct RendererLiveChoice* live) {  // a freshly loaded config (a new context) starts on the live choice
		if (live->bezel >= 0 && live->overlay.text != NULL) { RendererConfiguration_reloadVariants(config, &live->overlay); }
		if (live->placement >= 0) { config->placement = live->placement; }
	}


bool RendererLiveSwitch_imagesDue(int ready, int loaded, int stale) {  // a fresh context's first load, or a live choice since the last one
		return ready != 0 && (loaded == 0 || stale != 0);
	}



  // a Fit press that draws exactly what the state before it drew on this display says so: FIT: INTEGER BEZEL (SAME)
void RendererPlacementNotice_remember(struct RendererLiveChoice* live) { live->placement_compare = 1; }
  // a placement applied: compare once its geometry resolves

bool RendererPlacementNotice_same(struct RendererCompositionGeometry* before, struct RendererCompositionGeometry* after) {  // the same screens and the same shell, to the pixel
		if (before->lane_count != after->lane_count || before->lane_count < 1) { return false; }
		for (int index = 0; index < after->lane_count && index < 2; index++) {
			struct RendererLaneGeometry* old = &before->lanes[index];
			struct RendererLaneGeometry* now = &after->lanes[index];
			if (old->output_x != now->output_x || old->output_y != now->output_y || old->output_width != now->output_width || old->output_height != now->output_height) { return false; }
		}
		float moved = before->bezel_x - after->bezel_x;
		float grown = before->bezel_width - after->bezel_width;
		float lifted = before->bezel_y - after->bezel_y;
		return moved * moved < 0.25f && grown * grown < 0.25f && lifted * lifted < 0.25f;
	}


void RendererPlacementNotice_after(struct RendererPostUiState* state, struct RendererLiveChoice* live, struct RendererCompositionGeometry* after, struct RendererCompositionGeometry* before, long long now) {  // once the new geometry is resolved (null when it was not); BEFORE: this frame placed in the state the press left (null when it was not)
		if (live->placement_compare == 0) { return; }
		live->placement_compare = 0;
		bool noticed = state != NULL && state->placement_noticed != 0;
		if (state != NULL) { state->placement_noticed = 0; }
		if (!noticed || after == NULL || before == NULL || !RendererPlacementNotice_same(before, after)) { return; }
		char* label = RendererVariantFile_choiceLabel(&state->catalog, BtrEmuActions_placementSelect(), state->placement_shown);
		RendererMenuModel_notice(state, BtrEmuActions_placementSelect(), "same", label, now);
	}


