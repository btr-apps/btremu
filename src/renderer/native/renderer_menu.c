// The post-UI phase's state without GL: the supervisor's journal applied to the BTREmu menu, the toasts
// and the live bezel and shader requests, and when the phase needs GL at all. The renderer only
// reflects what the supervisor executed; replaying the journal after a context reset never re-toasts.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "shm_record_ring.h"
int BTREMU_RENDER_MENU_WIDTH = 384;
int BTREMU_RENDER_MENU_HEIGHT = 726;  // the texture: header, up to fourteen rows, slot line; RendererMenuRaster.height draws what a menu needs
int BTREMU_RENDER_MENU_ROWS = 14;  // the Wii menu: every value row (SCALE among them), CONTROLLER, PLAYERS and RESTART GAME
int BTREMU_RENDER_MAX_CAPTURE_FRAME = 900;
int BTREMU_RENDER_MAX_CAPTURE_ATTEMPTS = 8;
int BTREMU_RENDER_ACTION_POLL_INTERVAL = 2;
int BTREMU_RENDER_CAPTURE_NONE = 0;
int BTREMU_RENDER_CAPTURE_READBACK_FAILED = 1;
int BTREMU_RENDER_CAPTURE_BLANK = 2;
int BTREMU_RENDER_CAPTURE_WRITTEN = 3;
int BTREMU_RENDER_CAPTURE_WRITE_FAILED = 4;
int BTREMU_RENDER_POST_NOTHING = 0;  // what the post phase draws: nothing,
int BTREMU_RENDER_POST_MENU = 1;  // the open menu, a toast taking its header,
int BTREMU_RENDER_POST_TOAST = 2;  // or the toast alone at the top of the screen

struct RendererPostUiState {
	int initialized;
	int visible;
	int selected;
	int slot;
	int slot_count;  // BTREMU_MENU_SLOTS: under two, no slot to choose
	int first_slot;  // BTREMU_MENU_FIRST_SLOT: how the emulator numbers BTREmu's first slot
	int screenshot_requested;
	int capture_count;
	int capture_target;
	int capture_attempts;
	int capture_exhausted;
	int capture_outcome;
	unsigned long long capture_frame_id;
	unsigned long long next_action_frame;
	long journal_offset;
	int item_count;
	char labels[14 * 24];  // fourteen 24-byte labels
	char actions[14 * 32];  // BTREMU_MENU_ACTIONS: each row's action, so a value row (BEZEL, SHADER, FIT, ASPECT, SCALE) shows its value
	int bezels_toggles;  // requests the renderer applies to its config after consuming the journal
	int shaders_toggles;
	int bezel_request;  // a select's index for the game phase to apply; -1 while none waits
	int shader_request;
	int placement_request;
	int apply_countdown;  // game frames before the requests apply, so the toast is on screen first
	int bezel_shown;  // the choice the menu row names: the latest select's, else the launch's
	int shader_shown;
	int placement_shown;
	int output_shown;  // the chosen output: a new one takes effect at Restart Game
	int scale_shown;  // the chosen render scale, applied or waiting for Restart Game
	int scale_live;  // a render scale the emulator now draws at (a live switch); 0 while none waits for the game phase
	int page;  // 1 while the players page replaces the menu's rows
	int layout_shown;  // player 1's layout, the CONTROLLER row's value; -1 without layouts
	int layout_count;
	char layouts[8 * 24];  // BTREMU_MENU_LAYOUTS: each layout's label
	char toast[48];
	long long toast_until_ms;  // 0 with no toast
	int toast_pending;  // a LOADING toast waits for its shader chain to build
	int placement_noticed;  // a fresh Fit toast is up: FIT: INTEGER BEZEL (SAME) replaces it once the geometry shows nothing moved
	char toasts[2048];  // BTREMU_MENU_TOASTS, the input.json templates
	struct RendererVariantCatalog catalog;
	unsigned long long last_sequence;
	unsigned char* menu_pixels;
	int menu_warmed;  // the menu pass has drawn once in this context, so a press never waits for its program (RendererPostUiCompositor.warm)
	long long rewind_until_ms;  // active rewind window for shader frame direction (-1 while rewinding, 1 forward)
	unsigned long long model_generation;  // G6 dirty counter: bumped only when menu/toast model mutates
	unsigned long long cached_generation;  // generation corresponding to cached_content_key
	unsigned long long cached_content_key;  // cached RendererMenuRaster.contentKey for O(1) steady-frame skip
	int cached_toast_active;
	int cached_toast_only;
};


/* BTREMU_STRUCT_FWDS */
struct BtrEmuActionRecord;
struct BtrEmuRenderFrameGl;
struct RendererPostUiState;
/* BTREMU_PROTOS */
int RendererToast_characters(void);
long long RendererToast_durationMs(void);
bool RendererToast_fresh(struct BtrEmuActionRecord* record, long long now);
void RendererToast_show(struct RendererPostUiState* state, const char* actionId, char* slot, char* label, long long now);
bool RendererToast_active(struct RendererPostUiState* state, long long now);
int RendererToast_frameDirection(struct RendererPostUiState* state, long long now);
int RendererToast_mode(struct RendererPostUiState* state, long long now);
void RendererToast_shader(struct RendererPostUiState* state, int index, long long now);
void RendererToast_finish(struct RendererPostUiState* state, long long started, long long now);
int RendererEvidencePolicy_configuredFrame(void);
void RendererEvidencePolicy_request(struct RendererPostUiState* state);
bool RendererEvidencePolicy_due(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame);
bool RendererEvidencePolicy_needsGlAt(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame, long long now);
bool RendererEvidencePolicy_needsGl(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame);
char* RendererEvidencePolicy_outcomeName(int outcome);
int RendererMenuModel_itemCount(struct RendererPostUiState* state);
int RendererMenuModel_split(char* value, char* output, int width, int capacity);
void RendererMenuModel_loadItems(struct RendererPostUiState* state);
void RendererMenuModel_loadCatalog(struct RendererPostUiState* state);
void RendererMenuModel_initialize(struct RendererPostUiState* state);
void RendererMenuModel_observeSavestate(struct RendererPostUiState* state, int requestedSlot);
void RendererMenuModel_notice(struct RendererPostUiState* state, int action, char* suffix, char* label, long long now);
void RendererMenuModel_select(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
void RendererMenuModel_reset(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
void RendererMenuModel_restart(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
int RendererMenuModel_rowOf(struct RendererPostUiState* state, char* action);
void RendererMenuModel_mainPage(struct RendererPostUiState* state);
void RendererMenuModel_playersPage(struct RendererPostUiState* state);
void RendererMenuModel_page(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
void RendererMenuModel_layout(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
void RendererMenuModel_apply(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
bool RendererVariantRequests_due(struct RendererPostUiState* state, int liveBezel, int liveShader, int* bezel, int* shader);
bool RendererActionConsumer_live(void);
int RendererActionConsumer_consume(struct RendererPostUiState* state);
int RendererActionConsumer_apply(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now);
int RendererActionConsumer_file(struct RendererPostUiState* state, long long now);

int RendererToast_characters(void) { return 31; }
  // scale-2 glyphs across the 384-pixel texture

long long RendererToast_durationMs(void) { return 1500LL; }


bool RendererToast_fresh(struct BtrEmuActionRecord* record, long long now) {  // older records are a replay: they set state, never a toast
		long long age = now - record->monotonic_ms;
		return age > -2000LL && age < 2000LL;
	}


void RendererToast_show(struct RendererPostUiState* state, const char* actionId, char* slot, char* label, long long now) {  // the action's template filled in; none declared, no toast
		char pattern[128];
		if (!BtrEmuToastText_find(state->toasts, actionId, pattern, (int)sizeof(pattern))) { return; }
		BtrEmuToastText_compose(state->toast, RendererToast_characters() + 1, pattern, slot, label);
		state->toast_until_ms = state->toast[0] != 0 ? now + RendererToast_durationMs() : 0LL;
		state->toast_pending = 0;
		state->model_generation = state->model_generation + 1ULL;
	}


bool RendererToast_active(struct RendererPostUiState* state, long long now) { return state != NULL && state->toast[0] != 0 && now < state->toast_until_ms; }


int RendererToast_frameDirection(struct RendererPostUiState* state, long long now) { return state != NULL && now < state->rewind_until_ms ? -1 : 1; }


int RendererToast_mode(struct RendererPostUiState* state, long long now) {  // BTREMU_RENDER_POST_*: a closed menu still shows a live toast
		if (state == NULL) { return BTREMU_RENDER_POST_NOTHING; }
		if (state->visible != 0) { return BTREMU_RENDER_POST_MENU; }
		return RendererToast_active(state, now) ? BTREMU_RENDER_POST_TOAST : BTREMU_RENDER_POST_NOTHING;
	}


void RendererToast_shader(struct RendererPostUiState* state, int index, long long now) {  // LOADING while a new chain will compile, else the plain toast
		char* label = RendererVariantFile_label(&state->catalog, false, index);
		bool compiles = index != state->shader_shown && index != state->catalog.shader_none;
		char pattern[128];
		if (compiles && BtrEmuToastText_find(state->toasts, "visual.shader.next:loading", pattern, (int)sizeof(pattern))) {
			RendererToast_show(state, "visual.shader.next:loading", "", label, now);
			state->toast_pending = 1;
			return;
		}
		RendererToast_show(state, "visual.shader.next", "", label, now);
	}


void RendererToast_finish(struct RendererPostUiState* state, long long started, long long now) {  // a switch that began at STARTED is drawn: its toast gets its full time back
		if (state == NULL) { return; }
		if (state->toast_pending != 0) {  // the chain is built: LOADING becomes the plain toast
			RendererToast_show(state, "visual.shader.next", "", RendererVariantFile_label(&state->catalog, false, state->shader_shown), now);
			return;
		}
		if (state->toast[0] != 0 && state->toast_until_ms > started) { state->toast_until_ms = now + RendererToast_durationMs(); }  // a decode stall never eats the toast
	}




int RendererEvidencePolicy_configuredFrame(void) {
		char* configured = getenv("BTREMU_RENDER_CAPTURE_FRAME");
		if (configured == NULL || configured[0] == 0) { return 0; }
		char* end = NULL;
		long target = strtol(configured, &end, 10);
		return end != NULL && *end == 0 && target >= 1L && target <= (long)BTREMU_RENDER_MAX_CAPTURE_FRAME ? (int)target : 0;
	}


void RendererEvidencePolicy_request(struct RendererPostUiState* state) {
		if (state == NULL) { return; }
		state->screenshot_requested = 1;
		state->capture_attempts = 0;
		state->capture_exhausted = 0;
		state->capture_outcome = BTREMU_RENDER_CAPTURE_NONE;
	}


bool RendererEvidencePolicy_due(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame) { return state != NULL && frame != NULL && RendererEvidenceContract_due(state->capture_target, state->capture_count, state->screenshot_requested, state->capture_exhausted, frame->frame_id); }


bool RendererEvidencePolicy_needsGlAt(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame, long long now) {  // the menu, a toast or a capture
		return state != NULL && frame != NULL && (RendererToast_active(state, now) || RendererEvidenceContract_needsGl(state->visible, state->capture_target, state->capture_count, state->screenshot_requested, state->capture_exhausted, frame->frame_id));
	}


bool RendererEvidencePolicy_needsGl(struct RendererPostUiState* state, struct BtrEmuRenderFrameGl* frame) { return RendererEvidencePolicy_needsGlAt(state, frame, RendererClock_milliseconds()); }


char* RendererEvidencePolicy_outcomeName(int outcome) {
		if (outcome == BTREMU_RENDER_CAPTURE_READBACK_FAILED) {
			return "readback_failed";
		}
		if (outcome == BTREMU_RENDER_CAPTURE_BLANK) { return "blank"; }
		if (outcome == BTREMU_RENDER_CAPTURE_WRITTEN) { return "written"; }
		if (outcome == BTREMU_RENDER_CAPTURE_WRITE_FAILED) {
			return "write_failed";
		}
		return "none";
	}




int RendererMenuModel_itemCount(struct RendererPostUiState* state) { return state == NULL || state->item_count < 1 ? 1 : state->item_count; }


int RendererMenuModel_split(char* value, char* output, int width, int capacity) {  // '|'-joined fields into WIDTH-byte slots; the count
		int count = 0;
		int column = 0;
		for (int index = 0; value != NULL && value[index] != 0 && count < capacity; index++) {
			char character = value[index];
			if (character == '|') {
				output[count * width + column] = 0;
				count++;
				column = 0;
			} else if (column < width - 1) {
				output[count * width + column] = character;
				column++;
			}
		}
		if (column > 0 && count < capacity) {
			output[count * width + column] = 0;
			count++;
		}
		return count;
	}


void RendererMenuModel_loadItems(struct RendererPostUiState* state) {  // BTREMU_MENU_ITEMS and BTREMU_MENU_ACTIONS: the supervisor mirrors the order
		char* value = getenv("BTREMU_MENU_ITEMS");
		state->item_count = RendererMenuModel_split(value == NULL ? "RESUME|QUIT GAME" : value, state->labels, 24, BTREMU_RENDER_MENU_ROWS);
		memset(state->actions, 0, sizeof(state->actions));
		RendererMenuModel_split(getenv("BTREMU_MENU_ACTIONS"), state->actions, 32, BTREMU_RENDER_MENU_ROWS);
		char* toasts = getenv("BTREMU_MENU_TOASTS");
		snprintf(state->toasts, sizeof(state->toasts), "%s", toasts == NULL ? "" : toasts);
		state->layout_count = RendererMenuModel_split(getenv("BTREMU_MENU_LAYOUTS"), state->layouts, 24, 8);
	}


void RendererMenuModel_loadCatalog(struct RendererPostUiState* state) {  // this launch's variants file, or none: then selects change nothing
		char path[8192];
		bool found = RendererStatePaths_path(path, sizeof(path), RendererActionJournal_variantsFileName()) && RendererVariantFile_catalog(path, getenv("BTREMU_RENDER_SYSTEM_ID"), getenv(RendererVariantKeys_tokenVariable()), &state->catalog);
		state->bezel_shown = found ? state->catalog.current_bezel : -1;
		state->shader_shown = found ? state->catalog.current_shader : -1;
		state->placement_shown = found ? state->catalog.current_placement : -1;
		state->output_shown = found ? state->catalog.current_output : -1;
		state->scale_shown = found ? state->catalog.current_scale : -1;
	}


void RendererMenuModel_initialize(struct RendererPostUiState* state) {
		if (state == NULL || state->initialized != 0) { return; }
		state->initialized = 1;
		state->visible = 0;
		state->selected = 0;
		state->slot = 0;
		state->slot_count = BtrEmuSlotLabel_configured("BTREMU_MENU_SLOTS", 10, 99);
		state->first_slot = BtrEmuSlotLabel_configured("BTREMU_MENU_FIRST_SLOT", 0, 99);
		state->capture_target = RendererEvidencePolicy_configuredFrame();
		state->next_action_frame = 0ULL;
		state->journal_offset = 0;
		state->bezels_toggles = 0;
		state->shaders_toggles = 0;
		state->bezel_request = -1;
		state->shader_request = -1;
		state->placement_request = -1;
		state->apply_countdown = 0;
		state->toast[0] = 0;
		state->toast_until_ms = 0LL;
		char* startupToast = getenv("BTREMU_MENU_STARTUP_TOAST");
		if (startupToast != NULL && startupToast[0] != 0) {
			snprintf(state->toast, (size_t)(RendererToast_characters() + 1), "%s", startupToast);
			state->toast_until_ms = RendererClock_milliseconds() + 3500LL;
		}
		RendererMenuModel_loadItems(state);
		state->page = 0;
		char* layout = getenv("BTREMU_MENU_LAYOUT");
		state->layout_shown = layout == NULL || layout[0] == 0 ? -1 : atoi(layout);
		RendererMenuModel_loadCatalog(state);
	}


void RendererMenuModel_observeSavestate(struct RendererPostUiState* state, int requestedSlot) {
		int slot = requestedSlot >= 0 && requestedSlot < state->slot_count ? requestedSlot : state->slot;  // BTREmu's index; the emulator shows first_slot + index
		state->slot = slot;
	}


void RendererMenuModel_notice(struct RendererPostUiState* state, int action, char* suffix, char* label, long long now) {  // the action's NAME_toast, e.g. visual.placement.next:unavailable
		char actionId[96];
		snprintf(actionId, sizeof(actionId), "%s:%s", BtrEmuActions_toastAction(action), suffix);
		RendererToast_show(state, actionId, "", label, now);
	}


void RendererMenuModel_select(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {  // an absolute choice: replaying it twice asks for the same section
		int action = record->action;
		bool fresh = RendererToast_fresh(record, now);
		if (record->slot < 0) {  // nothing to choose on this system: say so, change nothing
			if (fresh) { RendererMenuModel_notice(state, action, "unavailable", "", now); }
			return;
		}
		if (state->catalog.loaded == 0 || record->slot >= RendererVariantFile_count(&state->catalog, action)) { return; }
		char* label = RendererVariantFile_choiceLabel(&state->catalog, action, record->slot);
		if (action == BtrEmuActions_outputSelect() || action == BtrEmuActions_scaleSelect()) {  // drawn from boot (or switched live): the row names the choice, the toast says when it waits for Restart Game
			if (action == BtrEmuActions_outputSelect()) { state->output_shown = record->slot; }
			if (action == BtrEmuActions_scaleSelect()) { state->scale_shown = record->slot; }
			if (action == BtrEmuActions_scaleSelect() && record->reserved == 0) { state->scale_live = RendererVariantFile_scaleFactor(&state->catalog, record->slot); }  // the emulator draws at it now: the game phase follows
			if (fresh && record->reserved != 0) { RendererMenuModel_notice(state, action, "pending", label, now); }
			if (fresh && record->reserved == 0) { RendererToast_show(state, BtrEmuActions_toastAction(action), "", label, now); }
			return;
		}
		if (action == BtrEmuActions_bezelSelect()) {
			state->bezel_request = record->slot;
			state->bezels_toggles = 0;  // a choice overrides the On/Off toggles before it
			state->bezel_shown = record->slot;
		} else if (action == BtrEmuActions_shaderSelect()) {
			state->shader_request = record->slot;
			state->shaders_toggles = 0;
		} else {
			state->placement_request = record->slot;  // geometry only: nothing reloads
			state->placement_shown = record->slot;
			state->placement_noticed = fresh ? 1 : 0;
		}
		state->apply_countdown = 2;
		if (fresh && action == BtrEmuActions_shaderSelect()) { RendererToast_shader(state, record->slot, now); }
		else if (fresh) { RendererToast_show(state, BtrEmuActions_toastAction(action), "", label, now); }
		if (action == BtrEmuActions_shaderSelect()) { state->shader_shown = record->slot; }
	}


void RendererMenuModel_reset(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {  // slot 0 asks for the confirming press, 1 is done (reserved 1: something waits for Restart Game)
		if (!RendererToast_fresh(record, now)) { return; }
		if (record->slot == 1 && record->reserved == 1) { RendererMenuModel_notice(state, record->action, "pending", "", now); }
		else if (record->slot == 1) { RendererMenuModel_notice(state, record->action, "done", "", now); }
		else { RendererMenuModel_notice(state, record->action, "confirm", "", now); }
	}


void RendererMenuModel_restart(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {  // 87: slot 1 restarting, 0 nothing to apply
		if (!RendererToast_fresh(record, now)) { return; }
		if (record->slot == 1) { RendererMenuModel_notice(state, record->action, "done", "", now); }
		else { RendererMenuModel_notice(state, record->action, "unchanged", "", now); }
	}


int RendererMenuModel_rowOf(struct RendererPostUiState* state, char* action) {  // the menu row running ACTION, else 0
		for (int item = 0; item < state->item_count; item++) { if (strcmp(state->actions + item * 32, action) == 0) { return item; } }
		return 0;
	}


void RendererMenuModel_mainPage(struct RendererPostUiState* state) {  // the menu's own rows again
		state->page = 0;
		RendererMenuModel_loadItems(state);
	}


void RendererMenuModel_playersPage(struct RendererPostUiState* state) {  // the rows the supervisor wrote; the menu's stay when there are none
		char rows[14 * 24];
		int count = RendererPlayersPage_load(rows, 24, BTREMU_RENDER_MENU_ROWS);
		if (count < 1) { return; }
		memcpy(state->labels, rows, sizeof(rows));
		memset(state->actions, 0, sizeof(state->actions));
		state->item_count = count;
		state->page = 1;
		if (state->selected >= count) { state->selected = 0; }
	}


void RendererMenuModel_page(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {  // 86: open, rows rewritten, back, or one player only
		bool fresh = RendererToast_fresh(record, now);
		if (record->slot < 0) {
			if (fresh) { RendererMenuModel_notice(state, record->action, "unavailable", "", now); }
		} else if (record->slot == 0) {
			RendererMenuModel_mainPage(state);
			state->selected = RendererMenuModel_rowOf(state, "ui.players");
		} else if (record->reserved == 3) {
			if (state->page != 0) { RendererMenuModel_playersPage(state); }
		} else {
			state->visible = 1;
			state->selected = 0;
			RendererMenuModel_playersPage(state);
		}
	}


void RendererMenuModel_layout(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {  // 83: a player's layout applied, or saved and waiting for Restart Game
		bool fresh = RendererToast_fresh(record, now);
		int player0 = RendererPlayersPage_player(record->reserved);
		int kind = RendererPlayersPage_kind(record->reserved);
		if (record->slot < 0) {
			if (fresh) { RendererMenuModel_notice(state, record->action, "unavailable", "", now); }
			return;
		}
		char* label = record->slot < state->layout_count ? state->layouts + record->slot * 24 : "";
		char seat[8];
		RendererPlayersPage_seat(seat, (int)sizeof(seat), player0);
		if (player0 == 0) { state->layout_shown = record->slot; }  // the CONTROLLER row names the choice, applied or waiting
		if (!fresh) { return; }
		if (kind == 1) { RendererToast_show(state, "controller.layout.next:pending", seat, label, now); }
		else { RendererToast_show(state, "controller.layout.next", seat, label, now); }
	}


void RendererMenuModel_apply(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {  // the supervisor executes; the renderer only reflects
		if (state == NULL || record == NULL) { return; }
		int action = record->action;
		int count = RendererMenuModel_itemCount(state);
		if (action == BtrEmuActions_menuToggle()) {
			state->visible = state->visible == 0 ? 1 : 0;
			if (state->visible != 0) { state->selected = 0; }
			if (state->page != 0) { RendererMenuModel_mainPage(state); }  // the menu opens on its own rows next time
		} else if (action == BtrEmuActions_menuBack()) {
			state->visible = 0;
			if (state->page != 0) { RendererMenuModel_mainPage(state); }
		} else if (action == BtrEmuActions_menuUp() && state->visible != 0) {
			state->selected = (state->selected + count - 1) % count;
		} else if (action == BtrEmuActions_menuDown() && state->visible != 0) {
			state->selected = (state->selected + 1) % count;
		} else if (action == BtrEmuActions_stateSave() || action == BtrEmuActions_stateLoad() || action == BtrEmuActions_stateNext() || action == BtrEmuActions_statePrev()) {  // each record carries the slot now selected
			bool written = action == BtrEmuActions_stateSave() && record->reserved == BtrEmuActions_stateWritten();
			if (!written) { RendererMenuModel_observeSavestate(state, record->slot); }
			char slotText[16];
			BtrEmuSlotLabel_text(slotText, (int)sizeof(slotText), state->first_slot, state->slot_count, written ? record->slot : state->slot);
			if (RendererToast_fresh(record, now)) {
				if (written) { RendererToast_show(state, "state.save:written", slotText, "", now); }
				else if (record->reserved == BtrEmuActions_stateRequested() && action == BtrEmuActions_stateSave()) { RendererToast_show(state, "state.save:requested", slotText, "", now); }
				else if (record->reserved == BtrEmuActions_stateRequested() && action == BtrEmuActions_stateLoad()) { RendererToast_show(state, "state.load:requested", slotText, "", now); }
				else { RendererToast_show(state, BtrEmuActions_id(action), slotText, "", now); }
			}
		} else if (action == BtrEmuActions_screenshot()) {
			RendererEvidencePolicy_request(state);
			if (RendererToast_fresh(record, now)) { RendererToast_show(state, BtrEmuActions_id(action), "", "", now); }
		} else if (action == BtrEmuActions_bezelsToggle()) {
			state->bezels_toggles++;
		} else if (action == BtrEmuActions_shadersToggle()) {
			state->shaders_toggles++;
		} else if (action == BtrEmuActions_bezelSelect() || action == BtrEmuActions_shaderSelect() || action == BtrEmuActions_placementSelect() || action == BtrEmuActions_outputSelect() || action == BtrEmuActions_scaleSelect()) {
			RendererMenuModel_select(state, record, now);
		} else if (action == BtrEmuActions_resetNotice()) {
			RendererMenuModel_reset(state, record, now);
		} else if (action == BtrEmuActions_layoutSelect()) {
			RendererMenuModel_layout(state, record, now);
		} else if (action == BtrEmuActions_playerAssign()) {
			if (state->page != 0) { RendererMenuModel_playersPage(state); }  // the rows name the new pad
		} else if (action == BtrEmuActions_menuPage()) {
			RendererMenuModel_page(state, record, now);
		} else if (action == BtrEmuActions_restartNotice()) {
			RendererMenuModel_restart(state, record, now);
		} else if (action == BtrEmuActions_speedRewind()) {
			if (RendererToast_fresh(record, now)) { state->rewind_until_ms = now + 250LL; }
		}
		state->model_generation = state->model_generation + 1ULL;
	}



  // when the game phase applies a select, and which section
bool RendererVariantRequests_due(struct RendererPostUiState* state, int liveBezel, int liveShader, int* bezel, int* shader) {  // true once per change, after the countdown
		if (state == NULL || state->initialized == 0 || state->catalog.loaded == 0 || (state->bezel_request < 0 && state->shader_request < 0 && state->placement_request < 0)) { return false; }
		if (state->apply_countdown > 0) {
			state->apply_countdown--;
			if (state->apply_countdown > 0) { return false; }
		}
		if (state->bezel_request < 0 && state->shader_request < 0) { return false; }  // only a placement waits: RendererLiveSwitch.applyPlacement takes it
		int fromBezel = liveBezel >= 0 ? liveBezel : state->catalog.current_bezel;  // never switched: the launch's own section
		int fromShader = liveShader >= 0 ? liveShader : state->catalog.current_shader;
		*bezel = state->bezel_request >= 0 ? state->bezel_request : fromBezel;
		*shader = state->shader_request >= 0 ? state->shader_request : fromShader;
		state->bezel_request = -1;
		state->shader_request = -1;
		return *bezel != fromBezel || *shader != fromShader;
	}



struct BtrEmuShmRecordRing RendererActionRing;  // the supervisor's ring, once mapped: the frame path's only reader of actions
long long RendererActionRingProbeMs = -1000000LL;  // when the renderer last looked for the ring
long long RendererActionFileScanMs = 0LL;  // when the ring is mapped, the journal file is read once a second for outside injectors


bool RendererActionConsumer_live(void) { return RendererActionRing.base != NULL; }
  // an empty ring costs two atomic loads, so it is read every frame

int RendererActionConsumer_consume(struct RendererPostUiState* state) {
		if (state == NULL) { return 0; }
		long long now = RendererClock_milliseconds();
		if (RendererActionRing.base == NULL && now - RendererActionRingProbeMs >= 250LL) {  // four looks a second until the supervisor has made it
			RendererActionRingProbeMs = now;
			char ringPath[8192];
			if (RendererStatePaths_path(ringPath, sizeof(ringPath), RendererActionJournal_ringFileName())) { btremu_shm_record_ring_open(&RendererActionRing, ringPath, (unsigned int)sizeof(struct BtrEmuActionRecord)); }
		}
		int consumed = 0;
		if (RendererActionRing.base != NULL) {
			struct BtrEmuActionRecord record;
			unsigned long long epoch = RendererActionRing.epoch;
			while (btremu_shm_record_ring_read(&RendererActionRing, &record) != 0) {
				if (RendererActionRing.epoch != epoch) {  // a new session reset the ring: its sequences start over
					epoch = RendererActionRing.epoch;
					state->last_sequence = 0ULL;
				}
				consumed = consumed + RendererActionConsumer_apply(state, &record, now);
			}
			if (now - RendererActionFileScanMs < 1000LL) { return consumed; }
			RendererActionFileScanMs = now;
		}
		return consumed + RendererActionConsumer_file(state, now);
	}


int RendererActionConsumer_apply(struct RendererPostUiState* state, struct BtrEmuActionRecord* record, long long now) {
		bool valid = record->abi == (unsigned int)RendererActionJournal_abi() && record->size == (unsigned int)sizeof(struct BtrEmuActionRecord) && record->sequence > state->last_sequence && BtrEmuActions_rendererOwned(record->action);
		if (!valid) { return 0; }
		state->last_sequence = record->sequence;
		RendererMenuModel_apply(state, record, now);
		return 1;
	}


int RendererActionConsumer_file(struct RendererPostUiState* state, long long now) {  // the journal file: the supervisor's evidence, and what a renderer reads with no ring
		char path[8192];
		if (!RendererStatePaths_path(path, sizeof(path), RendererActionJournal_fileName())) { return 0; }
		FILE* file = fopen(path, "rb");
		if (file == NULL) { return 0; }

		if (fseek(file, 0L, SEEK_END) != 0) { fclose(file); return 0; }
		long length = ftell(file);
		if (length < 0L) { fclose(file); return 0; }
		if (state->journal_offset > length) {
			state->journal_offset = 0L;
			if (RendererActionRing.base == NULL) { state->last_sequence = 0ULL; }  // with a ring, the ring's epoch says when a session starts over
		}
		if (fseek(file, state->journal_offset, SEEK_SET) != 0) {
			fclose(file);
			return 0;
		}

		int consumed = 0;
		struct BtrEmuActionRecord record;
		long recordOffset = ftell(file);
		size_t count = fread(&record, sizeof(struct BtrEmuActionRecord), 1, file);
		while (count == (size_t)1) {
			state->journal_offset = ftell(file);
			consumed = consumed + RendererActionConsumer_apply(state, &record, now);
			recordOffset = ftell(file);
			count = fread(&record, sizeof(struct BtrEmuActionRecord), 1, file);
		}
		if (!feof(file) && recordOffset >= 0L) {
			state->journal_offset = recordOffset;
		}
		fclose(file);
		return consumed;
	}


