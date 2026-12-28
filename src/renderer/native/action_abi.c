// Stable native action journal ABI shared by the input supervisor and renderer.
// Controller composition, chords, icons, and evidence markers are declarative
// Steam Deck target data and do not belong in this wire contract.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct BtrEmuActionRecord {
	unsigned int abi;
	unsigned int size;
	unsigned long long sequence;
	long long monotonic_ms;
	int action;
	int radial;
	int slot;
	int reserved;
	char source[16];
};

#define BTREMU_ACTION_EXTENSION_CAPACITY 64
#define BTREMU_ACTION_EXTENSION_ID_CAPACITY 128

struct BtrEmuActionExtensionIdentity {
	char value[BTREMU_ACTION_EXTENSION_ID_CAPACITY];
};

struct BtrEmuActionExtensionIdentity BtrEmuActionExtensionIds[BTREMU_ACTION_EXTENSION_CAPACITY];
int BtrEmuActionExtensionCount = 0;


/* BTREMU_PROTOS */
int BtrEmuActions_none(void);
int BtrEmuActions_menuToggle(void);
int BtrEmuActions_menuUp(void);
int BtrEmuActions_menuDown(void);
int BtrEmuActions_menuConfirm(void);
int BtrEmuActions_menuBack(void);
int BtrEmuActions_stateSave(void);
int BtrEmuActions_stateLoad(void);
int BtrEmuActions_stateRequested(void);
int BtrEmuActions_stateWritten(void);
int BtrEmuActions_appQuit(void);
int BtrEmuActions_screenshot(void);
int BtrEmuActions_escape(void);
int BtrEmuActions_bezelsToggle(void);
int BtrEmuActions_shadersToggle(void);
int BtrEmuActions_extensionBase(void);
int BtrEmuActions_extensionCapacity(void);
int BtrEmuActions_stateNext(void);
int BtrEmuActions_statePrev(void);
int BtrEmuActions_bezelSelect(void);
int BtrEmuActions_shaderSelect(void);
int BtrEmuActions_placementSelect(void);
int BtrEmuActions_outputSelect(void);
int BtrEmuActions_layoutSelect(void);
int BtrEmuActions_playerAssign(void);
int BtrEmuActions_resetNotice(void);
int BtrEmuActions_menuPage(void);
int BtrEmuActions_restartNotice(void);
int BtrEmuActions_scaleSelect(void);
int BtrEmuActions_speedRewind(void);
void BtrEmuActions_resetExtensions(void);
bool BtrEmuActions_extensionId(const char* actionId);
int BtrEmuActions_extensionCode(const char* actionId);
const char* BtrEmuActions_extensionIdentity(int action);
int BtrEmuActions_code(const char* actionId);
const char* BtrEmuActions_id(int action);
const char* BtrEmuActions_toastAction(int action);
bool BtrEmuActions_controllerMode(int action);
int BtrEmuActions_controllerModeSlot(int action);
bool BtrEmuActions_rendererOwned(int action);
int RendererActionJournal_abi(void);
const char* RendererActionJournal_fileName(void);
const char* RendererActionJournal_ringFileName(void);
int RendererActionJournal_ringCapacity(void);
const char* RendererActionJournal_evidenceFileName(void);
const char* RendererActionJournal_variantsFileName(void);
int RendererActionJournal_direct(void);
int RendererActionJournal_quickRadial(void);
int RendererActionJournal_menuRadial(void);
int RendererActionJournal_systemRadial(void);
int BtrEmuSlotLabel_configured(char* name, int fallback, int largest);
bool BtrEmuSlotLabel_text(char* buffer, int capacity, int firstSlot, int slotCount, int index);
bool BtrEmuToastText_find(char* toasts, const char* actionId, char* buffer, int capacity);
int BtrEmuToastText_append(char* buffer, int written, int capacity, char* text);
void BtrEmuToastText_compose(char* buffer, int capacity, char* pattern, char* slot, char* label);

int BtrEmuActions_none(void) { return 0; }


int BtrEmuActions_menuToggle(void) { return 1; }


int BtrEmuActions_menuUp(void) { return 2; }


int BtrEmuActions_menuDown(void) { return 3; }


int BtrEmuActions_menuConfirm(void) { return 4; }


int BtrEmuActions_menuBack(void) { return 5; }


int BtrEmuActions_stateSave(void) { return 6; }


int BtrEmuActions_stateLoad(void) { return 7; }


int BtrEmuActions_stateRequested(void) { return 1; }
  // reserved on unacknowledged save and load requests

int BtrEmuActions_stateWritten(void) { return 2; }
  // reserved after observing a completed file write

int BtrEmuActions_appQuit(void) { return 8; }


int BtrEmuActions_screenshot(void) { return 9; }


int BtrEmuActions_escape(void) { return 10; }


int BtrEmuActions_bezelsToggle(void) { return 11; }


int BtrEmuActions_shadersToggle(void) { return 12; }


int BtrEmuActions_extensionBase(void) { return 13; }


int BtrEmuActions_extensionCapacity(void) { return BTREMU_ACTION_EXTENSION_CAPACITY; }


int BtrEmuActions_stateNext(void) { return BtrEmuActions_extensionBase() + BtrEmuActions_extensionCapacity(); }
  // past the extension range: every older code stays

int BtrEmuActions_statePrev(void) { return BtrEmuActions_stateNext() + 1; }


int BtrEmuActions_bezelSelect(void) { return BtrEmuActions_statePrev() + 1; }
  // slot carries the absolute index into the variants file's bezels

int BtrEmuActions_shaderSelect(void) { return BtrEmuActions_bezelSelect() + 1; }

	// Past 80 the slot is still an absolute index into the variants file's lists, and -1 means this
	// system has nothing to choose (the action's unavailable toast). No record restarts the game but
	// 87: an output select carries 1 in reserved when the chosen output waits for Restart Game (0: it
	// is the one running); a reset notice's slot 0 asks for the confirming press and slot 1 is done
	// (reserved 1: something waits for Restart Game). 83 carries the player in reserved plus 16
	// times its kind (0 applied, 1 saved and waiting for Restart Game); 84 the player in reserved;
	// 86 slot 1 the players page (reserved 3 rows rewritten), 0 back to the menu; 87 slot 1
	// restarting, 0 nothing to apply. 88 is the render scale's absolute index, reserved 1 while the
	// chosen scale waits for Restart Game (0: the emulator renders at it).
int BtrEmuActions_placementSelect(void) { return BtrEmuActions_shaderSelect() + 1; }
  // 81: the Fit state, an index into the variants file's four placements (integer game, integer bezel, non-integer game, non-integer bezel; the two game states where there is no bezel to place)

int BtrEmuActions_outputSelect(void) { return BtrEmuActions_shaderSelect() + 2; }
  // 82: the system's outputs, 4:3 or 16:9

int BtrEmuActions_layoutSelect(void) { return BtrEmuActions_shaderSelect() + 3; }
  // 83: a player's controller layout

int BtrEmuActions_playerAssign(void) { return BtrEmuActions_shaderSelect() + 4; }
  // 84: the pad a player holds on the players page

int BtrEmuActions_resetNotice(void) { return BtrEmuActions_shaderSelect() + 5; }
  // 85: slot 0 armed, 1 done

int BtrEmuActions_menuPage(void) { return BtrEmuActions_shaderSelect() + 6; }
  // 86: the players page

int BtrEmuActions_restartNotice(void) { return BtrEmuActions_shaderSelect() + 7; }
  // 87: Restart Game

int BtrEmuActions_scaleSelect(void) { return BtrEmuActions_shaderSelect() + 8; }
  // 88: the render scale, 1x native, 2x, 3x

int BtrEmuActions_speedRewind(void) { return BtrEmuActions_shaderSelect() + 9; }
  // 89: active rewind signal for librashader frame_direction

void BtrEmuActions_resetExtensions(void) {
		memset(BtrEmuActionExtensionIds, 0, sizeof(BtrEmuActionExtensionIds));
		BtrEmuActionExtensionCount = 0;
	}


bool BtrEmuActions_extensionId(const char* actionId) { return actionId != NULL && strstr(actionId, ".controller.") != NULL; }


int BtrEmuActions_extensionCode(const char* actionId) {
		if (!BtrEmuActions_extensionId(actionId)) { return BtrEmuActions_none(); }
		for (int index = 0; index < BtrEmuActionExtensionCount; index++) {
			if (strcmp(actionId, BtrEmuActionExtensionIds[index].value) == 0) {
				return BtrEmuActions_extensionBase() + index;
			}
		}
		if (BtrEmuActionExtensionCount >= BtrEmuActions_extensionCapacity() || strlen(actionId) >= (size_t)BTREMU_ACTION_EXTENSION_ID_CAPACITY) {
			return BtrEmuActions_none();
		}
		snprintf(BtrEmuActionExtensionIds[BtrEmuActionExtensionCount].value, BTREMU_ACTION_EXTENSION_ID_CAPACITY, "%s", actionId);
		BtrEmuActionExtensionCount++;
		return BtrEmuActions_extensionBase() + BtrEmuActionExtensionCount - 1;
	}


const char* BtrEmuActions_extensionIdentity(int action) {
		int slot = action - BtrEmuActions_extensionBase();
		if (slot < 0 || slot >= BtrEmuActionExtensionCount) { return ""; }
		return BtrEmuActionExtensionIds[slot].value;
	}


int BtrEmuActions_code(const char* actionId) {
		if (actionId != NULL && strcmp(actionId, "ui.menu") == 0) { return BtrEmuActions_menuToggle(); }
		if (actionId != NULL && strcmp(actionId, "visual.bezels.toggle") == 0) { return BtrEmuActions_bezelsToggle(); }
		if (actionId != NULL && strcmp(actionId, "visual.shaders.toggle") == 0) { return BtrEmuActions_shadersToggle(); }
		if (actionId != NULL && strcmp(actionId, "ui.menu.up") == 0) { return BtrEmuActions_menuUp(); }
		if (actionId != NULL && strcmp(actionId, "ui.menu.down") == 0) { return BtrEmuActions_menuDown(); }
		if (actionId != NULL && strcmp(actionId, "ui.menu.confirm") == 0) { return BtrEmuActions_menuConfirm(); }
		if (actionId != NULL && strcmp(actionId, "ui.menu.back") == 0) { return BtrEmuActions_menuBack(); }
		if (actionId != NULL && strcmp(actionId, "state.save") == 0) { return BtrEmuActions_stateSave(); }
		if (actionId != NULL && strcmp(actionId, "state.load") == 0) { return BtrEmuActions_stateLoad(); }
		if (actionId != NULL && strcmp(actionId, "state.next") == 0) { return BtrEmuActions_stateNext(); }
		if (actionId != NULL && strcmp(actionId, "state.prev") == 0) { return BtrEmuActions_statePrev(); }
		if (actionId != NULL && strcmp(actionId, "visual.bezel.select") == 0) { return BtrEmuActions_bezelSelect(); }
		if (actionId != NULL && strcmp(actionId, "visual.shader.select") == 0) { return BtrEmuActions_shaderSelect(); }
		if (actionId != NULL && strcmp(actionId, "visual.placement.select") == 0) { return BtrEmuActions_placementSelect(); }
		if (actionId != NULL && strcmp(actionId, "visual.output.select") == 0) { return BtrEmuActions_outputSelect(); }
		if (actionId != NULL && strcmp(actionId, "system.reset.notice") == 0) { return BtrEmuActions_resetNotice(); }
		if (actionId != NULL && strcmp(actionId, "controller.layout.select") == 0) { return BtrEmuActions_layoutSelect(); }
		if (actionId != NULL && strcmp(actionId, "player.assign") == 0) { return BtrEmuActions_playerAssign(); }
		if (actionId != NULL && strcmp(actionId, "ui.players.page") == 0) { return BtrEmuActions_menuPage(); }
		if (actionId != NULL && strcmp(actionId, "system.restart.notice") == 0) { return BtrEmuActions_restartNotice(); }
		if (actionId != NULL && strcmp(actionId, "visual.scale.select") == 0) { return BtrEmuActions_scaleSelect(); }
		if (actionId != NULL && strcmp(actionId, "speed.rewind") == 0) { return BtrEmuActions_speedRewind(); }
		if (actionId != NULL && strcmp(actionId, "app.quit") == 0) { return BtrEmuActions_appQuit(); }
		if (actionId != NULL && strcmp(actionId, "ui.screenshot") == 0) { return BtrEmuActions_screenshot(); }
		if (actionId != NULL && strcmp(actionId, "ui.escape") == 0) { return BtrEmuActions_escape(); }
		return BtrEmuActions_extensionCode(actionId);
	}


const char* BtrEmuActions_id(int action) {
		if (action == BtrEmuActions_menuToggle()) { return "ui.menu"; }
		if (action == BtrEmuActions_bezelsToggle()) { return "visual.bezels.toggle"; }
		if (action == BtrEmuActions_shadersToggle()) { return "visual.shaders.toggle"; }
		if (action == BtrEmuActions_menuUp()) { return "ui.menu.up"; }
		if (action == BtrEmuActions_menuDown()) { return "ui.menu.down"; }
		if (action == BtrEmuActions_menuConfirm()) { return "ui.menu.confirm"; }
		if (action == BtrEmuActions_menuBack()) { return "ui.menu.back"; }
		if (action == BtrEmuActions_stateSave()) { return "state.save"; }
		if (action == BtrEmuActions_stateLoad()) { return "state.load"; }
		if (action == BtrEmuActions_stateNext()) { return "state.next"; }
		if (action == BtrEmuActions_statePrev()) { return "state.prev"; }
		if (action == BtrEmuActions_bezelSelect()) { return "visual.bezel.select"; }
		if (action == BtrEmuActions_shaderSelect()) { return "visual.shader.select"; }
		if (action == BtrEmuActions_placementSelect()) { return "visual.placement.select"; }
		if (action == BtrEmuActions_outputSelect()) { return "visual.output.select"; }
		if (action == BtrEmuActions_resetNotice()) { return "system.reset.notice"; }
		if (action == BtrEmuActions_layoutSelect()) { return "controller.layout.select"; }
		if (action == BtrEmuActions_playerAssign()) { return "player.assign"; }
		if (action == BtrEmuActions_menuPage()) { return "ui.players.page"; }
		if (action == BtrEmuActions_restartNotice()) { return "system.restart.notice"; }
		if (action == BtrEmuActions_scaleSelect()) { return "visual.scale.select"; }
		if (action == BtrEmuActions_speedRewind()) { return "speed.rewind"; }
		if (action == BtrEmuActions_appQuit()) { return "app.quit"; }
		if (action == BtrEmuActions_screenshot()) { return "ui.screenshot"; }
		if (action == BtrEmuActions_escape()) { return "ui.escape"; }
		return BtrEmuActions_extensionIdentity(action);
	}


const char* BtrEmuActions_toastAction(int action) {  // whose input.json toast a record shows: a select is the cycle's outcome
		if (action == BtrEmuActions_bezelSelect()) { return "visual.bezel.next"; }
		if (action == BtrEmuActions_shaderSelect()) { return "visual.shader.next"; }
		if (action == BtrEmuActions_placementSelect()) { return "visual.placement.next"; }
		if (action == BtrEmuActions_outputSelect()) { return "visual.output.next"; }
		if (action == BtrEmuActions_resetNotice()) { return "system.reset"; }
		if (action == BtrEmuActions_layoutSelect()) { return "controller.layout.next"; }
		if (action == BtrEmuActions_playerAssign() || action == BtrEmuActions_menuPage()) { return "ui.players"; }
		if (action == BtrEmuActions_restartNotice()) { return "system.restart"; }
		if (action == BtrEmuActions_scaleSelect()) { return "visual.scale.next"; }
		return BtrEmuActions_id(action);
	}


bool BtrEmuActions_controllerMode(int action) { return action >= BtrEmuActions_extensionBase() && action < BtrEmuActions_extensionBase() + BtrEmuActionExtensionCount; }


int BtrEmuActions_controllerModeSlot(int action) { return BtrEmuActions_controllerMode(action) ? action - BtrEmuActions_extensionBase() : -1; }


bool BtrEmuActions_rendererOwned(int action) { return action == BtrEmuActions_menuToggle() || action == BtrEmuActions_menuUp() || action == BtrEmuActions_menuDown() || action == BtrEmuActions_menuConfirm() || action == BtrEmuActions_menuBack() || action == BtrEmuActions_stateSave() || action == BtrEmuActions_stateLoad() || action == BtrEmuActions_stateNext() || action == BtrEmuActions_statePrev() || action == BtrEmuActions_screenshot() || action == BtrEmuActions_bezelsToggle() || action == BtrEmuActions_shadersToggle() || action == BtrEmuActions_bezelSelect() || action == BtrEmuActions_shaderSelect() || action == BtrEmuActions_placementSelect() || action == BtrEmuActions_outputSelect() || action == BtrEmuActions_resetNotice() || action == BtrEmuActions_layoutSelect() || action == BtrEmuActions_playerAssign() || action == BtrEmuActions_menuPage() || action == BtrEmuActions_restartNotice() || action == BtrEmuActions_scaleSelect() || action == BtrEmuActions_speedRewind(); }




int RendererActionJournal_abi(void) { return 1; }


const char* RendererActionJournal_fileName(void) { return "btremu-render-actions.bin"; }


const char* RendererActionJournal_ringFileName(void) { return "btremu-render-actions.ring"; }
  // the shared-memory ring of the same records (shm_record_ring.h)

int RendererActionJournal_ringCapacity(void) { return 256; }


const char* RendererActionJournal_evidenceFileName(void) { return "btremu-input-evidence.log"; }


const char* RendererActionJournal_variantsFileName(void) { return "btremu-render-variants.env"; }
  // every bezel x shader combination, written at launch

int RendererActionJournal_direct(void) { return 0; }


int RendererActionJournal_quickRadial(void) { return 1; }


int RendererActionJournal_menuRadial(void) { return 2; }


int RendererActionJournal_systemRadial(void) { return 3; }



  // records carry BTREmu's index; emulators show first_slot + index
int BtrEmuSlotLabel_configured(char* name, int fallback, int largest) {  // BTREMU_MENU_SLOTS or BTREMU_MENU_FIRST_SLOT, the launcher's numbers
		char* value = getenv(name);
		if (value == NULL || value[0] == 0) { return fallback; }
		char* end = NULL;
		long number = strtol(value, &end, 10);
		return end != NULL && *end == 0 && number >= 0L && number <= (long)largest ? (int)number : fallback;
	}


bool BtrEmuSlotLabel_text(char* buffer, int capacity, int firstSlot, int slotCount, int index) {  // "SLOT 10"; empty and false without a slot to choose
		if (buffer == NULL || capacity < 1) { return false; }
		buffer[0] = 0;
		if (slotCount < 2 || index < 0 || index >= slotCount || capacity < 12) { return false; }
		snprintf(buffer, (size_t)capacity, "SLOT %d", firstSlot + index);
		return true;
	}



  // BTREMU_MENU_TOASTS "action=template|...", the input.json toasts; {slot} and {label} filled in
bool BtrEmuToastText_find(char* toasts, const char* actionId, char* buffer, int capacity) {  // ACTION_ID's template; false when it declares none
		if (buffer == NULL || capacity < 1) { return false; }
		buffer[0] = 0;
		if (toasts == NULL || actionId == NULL || actionId[0] == 0) { return false; }
		size_t length = strlen(actionId);
		char* entry = toasts;
		while (*entry != 0) {
			char* end = strchr(entry, (int)'|');
			if (end == NULL) { end = entry + strlen(entry); }
			if ((size_t)(end - entry) > length && strncmp(entry, actionId, length) == 0 && entry[length] == '=') {
				int copied = (int)(end - entry - (long)length - 1L);
				if (copied > capacity - 1) { copied = capacity - 1; }
				memcpy(buffer, entry + length + 1, (size_t)copied);
				buffer[copied] = 0;
				return copied > 0;
			}
			entry = *end == '|' ? end + 1 : end;
		}
		return false;
	}


int BtrEmuToastText_append(char* buffer, int written, int capacity, char* text) {  // copies TEXT while room is left; the new length
		for (int index = 0; text != NULL && text[index] != 0 && written < capacity - 1; index++) {
			buffer[written] = text[index];
			written++;
		}
		return written;
	}


void BtrEmuToastText_compose(char* buffer, int capacity, char* pattern, char* slot, char* label) {  // cut to CAPACITY-1; an empty slot drops its trailing ": "
		if (buffer == NULL || capacity < 1) { return; }
		int written = 0;
		int index = 0;
		while (pattern != NULL && pattern[index] != 0 && written < capacity - 1) {
			if (strncmp(pattern + index, "{slot}", 6) == 0) {
				written = BtrEmuToastText_append(buffer, written, capacity, slot);
				index += 6;
			} else if (strncmp(pattern + index, "{label}", 7) == 0) {
				written = BtrEmuToastText_append(buffer, written, capacity, label);
				index += 7;
			} else {
				buffer[written] = pattern[index];
				written++;
				index++;
			}
		}
		while (written > 0 && (buffer[written - 1] == ' ' || buffer[written - 1] == ':')) { written--; }
		buffer[written] = 0;
	}


