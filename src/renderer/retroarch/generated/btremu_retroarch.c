/* BTREmu RetroArch gl3 bridge (ISO C11). */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "btremu_render_abi.h"
#include "video_driver.h"

/* === retroarch/surface_math.btrc === */
// Header-free arithmetic of the RetroArch bridge, imported by surface_contract.btrc and the contracts:
// the declared surfaces and their stacked composite, and where a mapped touch lands in the core's
// whole frame. The cursor the bridge hands the renderer follows cursor_policy.btrc.

struct BtrEmuRetroArchSurface {
	char id[64];
	unsigned int native_width;
	unsigned int native_height;
};

struct BtrEmuRetroArchSurfaceContract {
	int loaded;
	int valid;
	int count;
	int layout;
	int native_width_policy;
	int geometry_policy;
	int touch_index;
	struct BtrEmuRetroArchSurface surfaces[2];
};

  // the core's whole frame: the surfaces stacked top to bottom, as wide as the widest
static unsigned int BtrEmuRetroArchComposite_width(struct BtrEmuRetroArchSurfaceContract* contract) {
		if (contract == NULL || contract->count < 1) { return 0u; }
		if (contract->count == 1 || contract->surfaces[0].native_width >= contract->surfaces[1].native_width) {
			return contract->surfaces[0].native_width;
		}
		return contract->surfaces[1].native_width;
	}


static unsigned int BtrEmuRetroArchComposite_height(struct BtrEmuRetroArchSurfaceContract* contract) {
		if (contract == NULL || contract->count < 1) { return 0u; }
		if (contract->count == 1) { return contract->surfaces[0].native_height; }
		return contract->surfaces[0].native_height + contract->surfaces[1].native_height;
	}




static float BtrEmuRetroArchCoreAxis_x(float compositeWidth, float surfaceWidth, float normalized) {  // the narrower screen sits centred, as partition() cuts it
		if (compositeWidth <= 0.0f || surfaceWidth <= 0.0f) { return 0.0f; }
		return ((compositeWidth - surfaceWidth) * 0.5f + normalized * surfaceWidth) / compositeWidth;
	}


static float BtrEmuRetroArchCoreAxis_y(float rowsBefore, float surfaceHeight, float compositeHeight, float normalized) {  // the screens stack top to bottom
		if (compositeHeight <= 0.0f) { return 0.0f; }
		return (rowsBefore + normalized * surfaceHeight) / compositeHeight;
	}


static bool BtrEmuRetroArchCoreAxis_declared(struct BtrEmuRetroArchSurfaceContract* contract, int surface) { return contract != NULL && surface >= 0 && surface < contract->count; }


static float BtrEmuRetroArchCoreAxis_column(struct BtrEmuRetroArchSurfaceContract* contract, int surface, float normalized) {  // the core's x for a tap NORMALIZED across SURFACE; 0 for an undeclared surface
		if (!BtrEmuRetroArchCoreAxis_declared(contract, surface)) { return 0.0f; }
		return BtrEmuRetroArchCoreAxis_x((float)BtrEmuRetroArchComposite_width(contract), (float)contract->surfaces[surface].native_width, normalized);
	}


static float BtrEmuRetroArchCoreAxis_row(struct BtrEmuRetroArchSurfaceContract* contract, int surface, float normalized) {  // the core's y: the surfaces above it come first
		if (!BtrEmuRetroArchCoreAxis_declared(contract, surface)) { return 0.0f; }
		unsigned int before = 0u;
		for (int index = 0; index < surface; index++) { before = before + contract->surfaces[index].native_height; }
		return BtrEmuRetroArchCoreAxis_y((float)before, (float)contract->surfaces[surface].native_height, (float)BtrEmuRetroArchComposite_height(contract), normalized);
	}



/* === retroarch/cursor_policy.btrc === */
// When a frame carries BTREmu's touch cursor, header-free and shared by every route that reports a
// pointer: RetroArch's bridge (runtime_bridge.btrc, from its window pointer) and the standalone
// compositor (preload/btremu_compose.btrc, from Azahar's btremu_pointer_sample). It lives beside the
// RetroArch bridge because only this directory reaches RetroArch's build. The renderer then shows
// its crosshair on motion or a press and hides it when idle (renderer_cursor.btrc). RetroArch's bridge
// polls the pointer every frame, so its first sample is only a position; Azahar reports a sample only
// on a mouse event, so a sample new since the last frame is motion: visible 2 says so.


static bool BtrEmuCursorPolicy_shown(int touchIndex, bool allowed, int screenX, int screenY, int framebufferWidth, int framebufferHeight) {  // a touch system, a pointer the game may read, in the window
		return touchIndex >= 0 && allowed && screenX >= 0 && screenY >= 0 && screenX < framebufferWidth && screenY < framebufferHeight;
	}


static void BtrEmuCursorPolicy_fill(int touchIndex, bool allowed, int screenX, int screenY, bool pressed, bool fresh, int framebufferWidth, int framebufferHeight, int* visible, int* cursorX, int* cursorY, int* cursorPressed) {  // the frame's cursor fields: the pointer where it shows, zeros elsewhere
		bool shown = BtrEmuCursorPolicy_shown(touchIndex, allowed, screenX, screenY, framebufferWidth, framebufferHeight);
		*visible = shown ? (fresh ? 2 : 1) : 0;  // 2: an event the emulator reported since the last frame
		*cursorX = shown ? screenX : 0;
		*cursorY = shown ? screenY : 0;
		*cursorPressed = shown && pressed ? 1 : 0;
	}


static inline bool BtrEmuCursorPolicy_fresh(int serial, int* consumed) {  // true once per new event-driven sample: the frame that first carries it
		bool result = serial != *consumed;
		*consumed = serial;
		return result;
	}


static inline int BtrEmuCursorPolicy_touchIndex(const char* value) {  // BTREMU_RENDER_TOUCH_SURFACE_INDEX: the touch screen's index, -1 when unset or not a number
		if (value == NULL || value[0] == '\0') { return -1; }
		int index = 0;
		for (int position = 0; value[position] != '\0'; position++) {
			if (value[position] < '0' || value[position] > '9' || position >= 4) { return -1; }
			index = index * 10 + (int)(value[position] - '0');
		}
		return index;
	}



/* === retroarch/surface_contract.btrc === */
// Declarative game-surface contract compiled into RetroArch.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <libretro.h>
#include <btremu_renderer.h>
int BTREMU_RETROARCH_LAYOUT_SINGLE = 1;
int BTREMU_RETROARCH_LAYOUT_VERTICAL = 2;
int BTREMU_RETROARCH_WIDTHS_INDEPENDENT = 1;
int BTREMU_RETROARCH_WIDTHS_EQUAL = 2;
int BTREMU_RETROARCH_GEOMETRY_POSITIVE = 1;
int BTREMU_RETROARCH_GEOMETRY_UNIFORM_INTEGER_SCALE = 2;
int BTREMU_RETROARCH_GEOMETRY_EXACT_NATIVE = 3;


static bool BtrEmuRetroArchSurfaceModel_parseNative(char* value, unsigned int* width, unsigned int* height) {
		char trailing = 0;
		if (value == NULL || width == NULL || height == NULL || sscanf(value, "%ux%u%c", width, height, &trailing) != 2) {
			return false;
		}
		return *width > 0u && *height > 0u && *width <= 16384u && *height <= 16384u;
	}


static bool BtrEmuRetroArchSurfaceModel_copyId(char* output, size_t capacity, char* value) {
		if (output == NULL || capacity < (size_t)2 || value == NULL || value[0] == 0 || strlen(value) >= capacity) { return false; }
		snprintf(output, capacity, "%s", value);
		return true;
	}


static bool BtrEmuRetroArchSurfaceModel_load(struct BtrEmuRetroArchSurfaceContract* contract) {
		if (contract == NULL) { return false; }
		if (contract->loaded != 0) { return contract->valid != 0; }

		memset(contract, 0, sizeof(struct BtrEmuRetroArchSurfaceContract));
		contract->loaded = 1;
		contract->touch_index = -1;
		char* count = getenv("BTREMU_RENDER_SURFACE_COUNT");
		char* layout = getenv("BTREMU_RENDER_SURFACE_LAYOUT");
		char* widths = getenv("BTREMU_RENDER_SURFACE_NATIVE_WIDTH_POLICY");
		char* geometry = getenv("BTREMU_RENDER_SURFACE_GEOMETRY_POLICY");
		if (count == NULL || layout == NULL || widths == NULL || geometry == NULL) { return false; }
		if (strcmp(count, "1") == 0 && strcmp(layout, "single") == 0) {
			contract->count = 1;
			contract->layout = BTREMU_RETROARCH_LAYOUT_SINGLE;
		} else if (strcmp(count, "2") == 0 && strcmp(layout, "vertical") == 0) {
			contract->count = 2;
			contract->layout = BTREMU_RETROARCH_LAYOUT_VERTICAL;
		} else {
			return false;
		}
		contract->native_width_policy = strcmp(widths, "independent") == 0 ? BTREMU_RETROARCH_WIDTHS_INDEPENDENT : (strcmp(widths, "equal") == 0 ? BTREMU_RETROARCH_WIDTHS_EQUAL : 0);
		contract->geometry_policy = strcmp(geometry, "positive") == 0 ? BTREMU_RETROARCH_GEOMETRY_POSITIVE : (strcmp(geometry, "uniform_integer_scale") == 0 ? BTREMU_RETROARCH_GEOMETRY_UNIFORM_INTEGER_SCALE : (strcmp(geometry, "exact_native") == 0 ? BTREMU_RETROARCH_GEOMETRY_EXACT_NATIVE : 0));
		if (contract->native_width_policy == 0 || contract->geometry_policy == 0) { return false; }

		for (int index = 0; index < contract->count; index++) {
			char idName[64];
			char nativeName[64];
			snprintf(idName, sizeof(idName), "BTREMU_RENDER_SURFACE_%d_ID", index);
			snprintf(nativeName, sizeof(nativeName), "BTREMU_RENDER_SURFACE_%d_NATIVE", index);
			if (!BtrEmuRetroArchSurfaceModel_copyId(contract->surfaces[index].id, sizeof(contract->surfaces[index].id), getenv(idName)) || !BtrEmuRetroArchSurfaceModel_parseNative(getenv(nativeName), &contract->surfaces[index].native_width, &contract->surfaces[index].native_height)) {
				return false;
			}
		}
		if (contract->count == 2 && (strcmp(contract->surfaces[0].id, contract->surfaces[1].id) == 0 || (contract->native_width_policy == BTREMU_RETROARCH_WIDTHS_EQUAL && contract->surfaces[0].native_width != contract->surfaces[1].native_width))) {
			return false;
		}

		char* touchId = getenv("BTREMU_RENDER_TOUCH_SURFACE_ID");
		char* touchIndex = getenv("BTREMU_RENDER_TOUCH_SURFACE_INDEX");
		if ((touchId == NULL) != (touchIndex == NULL)) { return false; }
		if (touchId != NULL) {
			int index = strcmp(touchIndex, "0") == 0 ? 0 : (strcmp(touchIndex, "1") == 0 ? 1 : -1);
			if (index < 0 || index >= contract->count || strcmp(touchId, contract->surfaces[index].id) != 0) {
				return false;
			}
			contract->touch_index = index;
		}

		contract->valid = 1;
		return true;
	}


static bool BtrEmuRetroArchSurfaceModel_scaledPair(unsigned int width, unsigned int height, unsigned int nativeWidth, unsigned int nativeHeight) { return nativeWidth > 0u && nativeHeight > 0u && width >= nativeWidth && height >= nativeHeight && width % nativeWidth == 0u && height % nativeHeight == 0u && width / nativeWidth == height / nativeHeight; }


static bool BtrEmuRetroArchSurfaceModel_validatesDual(struct BtrEmuRetroArchSurfaceContract* contract, struct retro_game_geometry* geometry, unsigned int frameWidth, unsigned int frameHeight) {
		if (contract == NULL || geometry == NULL || contract->count != 2 || contract->layout != BTREMU_RETROARCH_LAYOUT_VERTICAL) {
			return false;
		}
		unsigned int width = BtrEmuRetroArchComposite_width(contract);
		unsigned int height = BtrEmuRetroArchComposite_height(contract);
		if (contract->geometry_policy == BTREMU_RETROARCH_GEOMETRY_POSITIVE) {
			return geometry->base_width > 0u && geometry->base_height > 0u && frameWidth > 0u && frameHeight > 0u;
		}
		if (contract->geometry_policy != BTREMU_RETROARCH_GEOMETRY_UNIFORM_INTEGER_SCALE) {
			return false;
		}
		return BtrEmuRetroArchSurfaceModel_scaledPair(geometry->base_width, geometry->base_height, width, height) && BtrEmuRetroArchSurfaceModel_scaledPair(frameWidth, frameHeight, width, height);
	}


static void BtrEmuRetroArchSurfaceModel_fill(struct BtrEmuRenderSurfaceGl* surface, int x, int y, int width, int height, int nativeWidth, int nativeHeight, int origin) {
		surface->x = x;
		surface->y = y;
		surface->width = width;
		surface->height = height;
		surface->native_width = nativeWidth;
		surface->native_height = nativeHeight;
		surface->rotation = 0;
		surface->origin = origin;
	}


static bool BtrEmuRetroArchSurfaceModel_partition(struct BtrEmuRetroArchSurfaceContract* contract, struct BtrEmuRenderFrameGl* frame, struct retro_game_geometry* geometry, int viewportX, int viewportY, int viewportWidth, int viewportHeight, unsigned int frameWidth, unsigned int frameHeight) {
		if (contract == NULL || frame == NULL || geometry == NULL) {
			return false;
		}
		if (contract->count == 1) {
			if (contract->geometry_policy == BTREMU_RETROARCH_GEOMETRY_EXACT_NATIVE && (frameWidth != contract->surfaces[0].native_width || frameHeight != contract->surfaces[0].native_height || geometry->base_width != contract->surfaces[0].native_width || geometry->base_height != contract->surfaces[0].native_height)) {
				return false;
			}
			frame->surface_count = 1;
			int nativeWidth = contract->geometry_policy == BTREMU_RETROARCH_GEOMETRY_EXACT_NATIVE ? (int)contract->surfaces[0].native_width : (int)frameWidth;
			int nativeHeight = contract->geometry_policy == BTREMU_RETROARCH_GEOMETRY_EXACT_NATIVE ? (int)contract->surfaces[0].native_height : (int)frameHeight;
			BtrEmuRetroArchSurfaceModel_fill(&frame->surfaces[0], viewportX, viewportY, viewportWidth, viewportHeight, nativeWidth, nativeHeight, BTREMU_RENDER_ORIGIN_BOTTOM_LEFT);
			return true;
		}
		if (!BtrEmuRetroArchSurfaceModel_validatesDual(contract, geometry, frameWidth, frameHeight)) { return false; }

		unsigned int totalHeight = BtrEmuRetroArchComposite_height(contract);
		int firstHeight = (int)((unsigned long long)viewportHeight * (unsigned long long)contract->surfaces[0].native_height / (unsigned long long)totalHeight);
		int secondHeight = viewportHeight - firstHeight;
		if (firstHeight < 1 || secondHeight < 1) { return false; }

		int top = frame->framebuffer_height - viewportY - viewportHeight;
		unsigned int compositeWidth = BtrEmuRetroArchComposite_width(contract);
		frame->surface_count = 2;
		for (int index = 0; index < 2; index++) {  // a narrower screen sits centered in the composite row: take only its columns
			int width = (int)((unsigned long long)viewportWidth * (unsigned long long)contract->surfaces[index].native_width / (unsigned long long)compositeWidth);
			if (width < 1) { return false; }
			int x = viewportX + (viewportWidth - width) / 2;
			BtrEmuRetroArchSurfaceModel_fill(&frame->surfaces[index], x, index == 0 ? top : top + firstHeight, width, index == 0 ? firstHeight : secondHeight, (int)contract->surfaces[index].native_width, (int)contract->surfaces[index].native_height, BTREMU_RENDER_ORIGIN_TOP_LEFT);
		}
		return true;
	}


static bool BtrEmuRetroArchSurfaceModel_mappedSurface(struct BtrEmuRetroArchSurfaceContract* contract, struct BtrEmuRenderPointerResult* result) { return contract != NULL && result != NULL && contract->count >= 1 && result->surface_index >= 0 && result->surface_index < contract->count; }


static float BtrEmuRetroArchSurfaceModel_coreX(struct BtrEmuRetroArchSurfaceContract* contract, struct BtrEmuRenderPointerResult* result) {  // the core reads x across its whole composite row
		if (!BtrEmuRetroArchSurfaceModel_mappedSurface(contract, result)) {
			return 0.0f;
		}
		return BtrEmuRetroArchCoreAxis_column(contract, result->surface_index, result->normalized_x);
	}


static float BtrEmuRetroArchSurfaceModel_coreY(struct BtrEmuRetroArchSurfaceContract* contract, struct BtrEmuRenderPointerResult* result) {
		if (!BtrEmuRetroArchSurfaceModel_mappedSurface(contract, result)) {
			return 0.0f;
		}
		return BtrEmuRetroArchCoreAxis_row(contract, result->surface_index, result->normalized_y);
	}



/* === retroarch/runtime_bridge.btrc === */
// RetroArch bridge emitted into the source-built renderer integration.

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video_driver.h"
#define btremuRetroArchGeometry() (&video_state_get_ptr()->av_info.geometry)

void btremuRetroArchDisplayLock(video_driver_state_t* video) {
	if (video != NULL && video->display_lock != NULL) {
		slock_lock(video->display_lock);
	}
}

void btremuRetroArchDisplayUnlock(video_driver_state_t* video) {
	if (video != NULL && video->display_lock != NULL) {
		slock_unlock(video->display_lock);
	}
}

void btremuRetroArchContextLock(video_driver_state_t* video) {
	if (video != NULL && video->context_lock != NULL) {
		slock_lock(video->context_lock);
	}
}

void btremuRetroArchContextUnlock(video_driver_state_t* video) {
	if (video != NULL && video->context_lock != NULL) {
		slock_unlock(video->context_lock);
	}
}

struct BtrEmuRetroArchPointerRuntime {
	struct BtrEmuRenderPointerMap map;
	int (*map_pointer)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*);
	unsigned long long map_generation;
	unsigned long long context_generation;
	int touch_index;
	int snapshot_valid;
	unsigned long long snapshot_generation;
	int captured;
	int down;
	int release_required;
	int16_t x;
	int16_t y;
	int16_t pressed;
	int16_t count;
	int16_t offscreen;
	int hover_allowed;  // the last poll's raw window pointer, for the renderer's cursor
	int16_t hover_x;
	int16_t hover_y;
	int hover_pressed;
};

struct BtrEmuRetroArchSurfaceContract BtrEmuRetroArchSurfaces;
struct BtrEmuRetroArchPointerRuntime BtrEmuRetroArchPointer;
int BtrEmuRetroArchDebug = -1;  // BTREMU_RENDER_DEBUG, read on the first press
unsigned long long BtrEmuRetroArchNextContextGeneration;
unsigned long long BtrEmuRetroArchActiveContextGeneration;


static unsigned long long BtrEmuRetroArchGeneration_next(unsigned long long generation) {
		generation = generation + 1ULL;
		return generation == 0ULL ? 1ULL : generation;
	}


static uint64_t BtrEmuRetroArchGeneration_create(void) {
		BtrEmuRetroArchSurfaceModel_load(&BtrEmuRetroArchSurfaces);
		btremuRetroArchContextLock(video_state_get_ptr());
		BtrEmuRetroArchNextContextGeneration = BtrEmuRetroArchGeneration_next(BtrEmuRetroArchNextContextGeneration);
		BtrEmuRetroArchActiveContextGeneration = BtrEmuRetroArchNextContextGeneration;
		uint64_t generation = (uint64_t)BtrEmuRetroArchActiveContextGeneration;
		btremuRetroArchContextUnlock(video_state_get_ptr());
		return generation;
	}


static bool BtrEmuRetroArchGeneration_lockActive(uint64_t generation) {
		btremuRetroArchContextLock(video_state_get_ptr());
		bool active = generation != 0u && BtrEmuRetroArchActiveContextGeneration == (unsigned long long)generation;
		if (!active) { btremuRetroArchContextUnlock(video_state_get_ptr()); }
		return active;
	}


static void BtrEmuRetroArchGeneration_unlockActive(void) { btremuRetroArchContextUnlock(video_state_get_ptr()); }


static bool BtrEmuRetroArchGeneration_active(uint64_t generation) {
		if (!BtrEmuRetroArchGeneration_lockActive(generation)) { return false; }
		BtrEmuRetroArchGeneration_unlockActive();
		return true;
	}


static void BtrEmuRetroArchGeneration_retire(uint64_t generation) {
		btremuRetroArchContextLock(video_state_get_ptr());
		if (BtrEmuRetroArchActiveContextGeneration == (unsigned long long)generation) {
			BtrEmuRetroArchActiveContextGeneration = 0ULL;
		}
		btremuRetroArchContextUnlock(video_state_get_ptr());
	}




static void BtrEmuRetroArchFrameBridge_cursor(struct BtrEmuRenderFrameGl* frame) {  // the window pointer for BTREmu's cursor, on touch systems only
		btremuRetroArchDisplayLock(video_state_get_ptr());
		BtrEmuCursorPolicy_fill(BtrEmuRetroArchSurfaces.touch_index,
			BtrEmuRetroArchPointer.hover_allowed != 0,
			(int)BtrEmuRetroArchPointer.hover_x, (int)BtrEmuRetroArchPointer.hover_y,
			BtrEmuRetroArchPointer.hover_pressed != 0, false,  // polled every frame: a first sample is only a position
			frame->framebuffer_width, frame->framebuffer_height,
			&frame->cursor.visible, &frame->cursor.x, &frame->cursor.y, &frame->cursor.pressed);
		btremuRetroArchDisplayUnlock(video_state_get_ptr());
	}


bool BtrEmuRetroArchFrameBridge_build(struct BtrEmuRenderFrameGl* frame, uint64_t frameId, unsigned int framebuffer, unsigned int colorBuffer, int framebufferWidth, int framebufferHeight, int viewportX, int viewportY, int viewportWidth, int viewportHeight, unsigned int frameWidth, unsigned int frameHeight, bool libretroRunning, bool menuAlive, void* (*getProc)(const char*), uint64_t contextGeneration) {
		if (frame == NULL) { return false; }
		memset(frame, 0, sizeof(struct BtrEmuRenderFrameGl));
		(void)menuAlive;
		if (!libretroRunning || frameId == 0u || framebufferWidth < 1 || framebufferHeight < 1 || viewportX < 0 || viewportY < 0 || viewportWidth < 1 || viewportHeight < 1 || viewportWidth > framebufferWidth || viewportHeight > framebufferHeight || viewportX > framebufferWidth - viewportWidth || viewportY > framebufferHeight - viewportHeight || frameWidth < 1u || frameHeight < 1u || getProc == NULL || !BtrEmuRetroArchGeneration_active(contextGeneration) || !BtrEmuRetroArchSurfaceModel_load(&BtrEmuRetroArchSurfaces)) { return false; }

		frame->abi = BTREMU_RENDER_ABI_GL;
		frame->struct_size = sizeof(struct BtrEmuRenderFrameGl);
		frame->frame_id = frameId;
		frame->framebuffer = framebuffer;
		frame->color_buffer = colorBuffer;
		frame->framebuffer_width = framebufferWidth;
		frame->framebuffer_height = framebufferHeight;
		frame->presentation_aspect = (float)viewportWidth / (float)viewportHeight;
		frame->layout_variant = BTREMU_RENDER_LAYOUT_AUTO;
		frame->get_proc = getProc;
		frame->context_generation = contextGeneration;
		BtrEmuRetroArchFrameBridge_cursor(frame);
		return BtrEmuRetroArchSurfaceModel_partition(&BtrEmuRetroArchSurfaces, frame, btremuRetroArchGeometry(), viewportX, viewportY, viewportWidth, viewportHeight, frameWidth, frameHeight);
	}



static bool BtrEmuRetroArchPointerBridge_sameSurface(struct BtrEmuRenderPointerSurface* first, struct BtrEmuRenderPointerSurface* second) { return first != NULL && second != NULL && first->x == second->x && first->y == second->y && first->width == second->width && first->height == second->height && first->native_width == second->native_width && first->native_height == second->native_height && first->rotation == second->rotation && first->origin == second->origin; }


static bool BtrEmuRetroArchPointerBridge_sameMap(struct BtrEmuRenderPointerMap* first, struct BtrEmuRenderPointerMap* second) {
		if (first == NULL || second == NULL || first->abi != second->abi || first->struct_size != second->struct_size || first->framebuffer_width != second->framebuffer_width || first->framebuffer_height != second->framebuffer_height || first->surface_count != second->surface_count) {
			return false;
		}
		for (int index = 0; index < first->surface_count; index++) {
			if (!BtrEmuRetroArchPointerBridge_sameSurface(&first->surfaces[index], &second->surfaces[index])) { return false; }
		}
		return true;
	}


static void BtrEmuRetroArchPointerBridge_clear(bool requireRelease) {
		btremuRetroArchDisplayLock(video_state_get_ptr());
		if (BtrEmuRetroArchPointer.map_pointer != NULL || BtrEmuRetroArchPointer.captured != 0 || BtrEmuRetroArchPointer.down != 0 || (BtrEmuRetroArchPointer.release_required == 0 && requireRelease)) {
			BtrEmuRetroArchPointer.map_generation = BtrEmuRetroArchGeneration_next(BtrEmuRetroArchPointer.map_generation);
		}
		memset(&BtrEmuRetroArchPointer.map, 0, sizeof(struct BtrEmuRenderPointerMap));
		BtrEmuRetroArchPointer.map_pointer =
			(int (*)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*))0;
		BtrEmuRetroArchPointer.context_generation = 0ULL;
		BtrEmuRetroArchPointer.touch_index = -1;
		BtrEmuRetroArchPointer.captured = 0;
		BtrEmuRetroArchPointer.release_required = (BtrEmuRetroArchPointer.release_required != 0 || requireRelease || BtrEmuRetroArchPointer.down != 0) ? 1 : 0;
		BtrEmuRetroArchPointer.down = 0;
		btremuRetroArchDisplayUnlock(video_state_get_ptr());
	}


static bool BtrEmuRetroArchPointerBridge_valid(struct BtrEmuRenderFrameGl* frame, bool applied) {
		if (!applied || frame == NULL || (void*)frame->map_pointer == NULL || !BtrEmuRetroArchSurfaceModel_load(&BtrEmuRetroArchSurfaces) || BtrEmuRetroArchSurfaces.touch_index < 0 || (unsigned int)frame->pointer_map.abi != (unsigned int)BTREMU_RENDER_ABI_GL || frame->pointer_map.frame_id != frame->frame_id || frame->pointer_map.surface_count != BtrEmuRetroArchSurfaces.count) { return false; }
		for (int index = 0; index < BtrEmuRetroArchSurfaces.count; index++) {
			if (frame->pointer_map.surfaces[index].native_width != (int)BtrEmuRetroArchSurfaces.surfaces[index].native_width || frame->pointer_map.surfaces[index].native_height != (int)BtrEmuRetroArchSurfaces.surfaces[index].native_height) {
				return false;
			}
		}
		return true;
	}


static void BtrEmuRetroArchPointerBridge_publish(struct BtrEmuRenderFrameGl* frame, bool applied) {
		if (!BtrEmuRetroArchPointerBridge_valid(frame, applied)) {
			BtrEmuRetroArchPointerBridge_clear(false);
			return;
		}
		if (!BtrEmuRetroArchGeneration_lockActive(frame->context_generation)) {
			BtrEmuRetroArchPointerBridge_clear(false);
			return;
		}

		btremuRetroArchDisplayLock(video_state_get_ptr());
		bool changed = BtrEmuRetroArchPointer.map_pointer != frame->map_pointer || BtrEmuRetroArchPointer.context_generation != frame->context_generation || BtrEmuRetroArchPointer.touch_index != BtrEmuRetroArchSurfaces.touch_index || !BtrEmuRetroArchPointerBridge_sameMap(&BtrEmuRetroArchPointer.map, &frame->pointer_map);
		if (changed) {
			BtrEmuRetroArchPointer.map_generation = BtrEmuRetroArchGeneration_next(BtrEmuRetroArchPointer.map_generation);
			if (BtrEmuRetroArchPointer.down != 0) {
				BtrEmuRetroArchPointer.release_required = 1;
			}
			BtrEmuRetroArchPointer.captured = 0;
			BtrEmuRetroArchPointer.down = 0;
		}
		memcpy(&BtrEmuRetroArchPointer.map, &frame->pointer_map, sizeof(struct BtrEmuRenderPointerMap));
		BtrEmuRetroArchPointer.map_pointer = frame->map_pointer;
		BtrEmuRetroArchPointer.context_generation = frame->context_generation;
		BtrEmuRetroArchPointer.touch_index = BtrEmuRetroArchSurfaces.touch_index;
		btremuRetroArchDisplayUnlock(video_state_get_ptr());
		BtrEmuRetroArchGeneration_unlockActive();
	}


static bool BtrEmuRetroArchPointerBridge_screenPixel(int16_t coordinate, int extent, float* pixel) {
		if (pixel == NULL || extent < 1 || coordinate < 0 || coordinate >= extent) {
			return false;
		}
		*pixel = (float)coordinate;
		return true;
	}


static void BtrEmuRetroArchPointerBridge_logPress(int16_t screenX, int16_t screenY, bool mapped, struct BtrEmuRenderPointerResult* result, int16_t coreX, int16_t coreY) {  // BTREMU_RENDER_DEBUG: each press edge and where it went
		if (BtrEmuRetroArchDebug < 0) {
			BtrEmuRetroArchDebug = getenv("BTREMU_RENDER_DEBUG") != NULL ? 1 : 0;
		}
		if (BtrEmuRetroArchDebug == 0) { return; }
		if (!mapped) {
			fprintf(stderr, "btremu-retroarch: touch %d,%d -> no surface\n", (int)screenX, (int)screenY);
			return;
		}
		fprintf(stderr, "btremu-retroarch: touch %d,%d -> surface %d native %.1f,%.1f core %d,%d\n", (int)screenX, (int)screenY, result->surface_index, result->native_x, result->native_y, (int)coreX, (int)coreY);
	}


static int16_t BtrEmuRetroArchPointerBridge_libretroCoordinate(float normalized) {
		if (normalized < 0.0f) { normalized = 0.0f; }
		else if (normalized > 1.0f) { normalized = 1.0f; }
		return (int16_t)lroundf(normalized * 65534.0f - 32767.0f);
	}


static void BtrEmuRetroArchPointerBridge_sample(int16_t screenX, int16_t screenY, bool pressed, bool allowed) {
		if (!allowed) {
			BtrEmuRetroArchPointerBridge_clear(true);
			pressed = false;
		}

		struct BtrEmuRenderPointerMap map;
		memset(&map, 0, sizeof(struct BtrEmuRenderPointerMap));
		int (*mapPointer)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*) =
			(int (*)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*))0;
		unsigned long long mapGeneration = 0ULL;
		unsigned long long contextGeneration = 0ULL;
		int touchIndex = -1;
		int wasCaptured = 0;
		int wasDown = 0;
		int releaseRequired = 0;

		btremuRetroArchDisplayLock(video_state_get_ptr());
		mapPointer = BtrEmuRetroArchPointer.map_pointer;
		memcpy(&map, &BtrEmuRetroArchPointer.map, sizeof(struct BtrEmuRenderPointerMap));
		mapGeneration = BtrEmuRetroArchPointer.map_generation;
		contextGeneration = BtrEmuRetroArchPointer.context_generation;
		touchIndex = BtrEmuRetroArchPointer.touch_index;
		wasCaptured = BtrEmuRetroArchPointer.captured;
		wasDown = BtrEmuRetroArchPointer.down;
		releaseRequired = BtrEmuRetroArchPointer.release_required;
		btremuRetroArchDisplayUnlock(video_state_get_ptr());

		struct BtrEmuRenderPointerResult result;
		memset(&result, 0, sizeof(struct BtrEmuRenderPointerResult));
		bool mapped = false;
		bool mapAvailable = allowed && mapPointer != NULL && touchIndex >= 0 && touchIndex < map.surface_count && BtrEmuRetroArchGeneration_active(contextGeneration);
		if (mapAvailable && pressed && releaseRequired == 0) {
			struct BtrEmuRenderPointerQuery query;
			memset(&query, 0, sizeof(struct BtrEmuRenderPointerQuery));
			query.abi = BTREMU_RENDER_ABI_GL;
			query.struct_size = sizeof(struct BtrEmuRenderPointerQuery);
			query.frame_id = map.frame_id;
			query.viewport_width = map.framebuffer_width;
			query.viewport_height = map.framebuffer_height;
			query.origin = BTREMU_RENDER_ORIGIN_TOP_LEFT;
			query.surface_index = touchIndex;
			query.clamp = wasCaptured != 0 ? 1 : 0;
			mapped = BtrEmuRetroArchPointerBridge_screenPixel(screenX, query.viewport_width, &query.x) && BtrEmuRetroArchPointerBridge_screenPixel(screenY, query.viewport_height, &query.y) && mapPointer(&map, &query, &result) == BTREMU_RENDER_POINTER_MAPPED && result.surface_index == touchIndex && result.native_width == map.surfaces[touchIndex].native_width && result.native_height == map.surfaces[touchIndex].native_height;
		}

		int nextCaptured = wasCaptured;
		int nextDown = wasDown;
		int nextReleaseRequired = releaseRequired;
		if (releaseRequired != 0) {
			if (!pressed) {
				nextReleaseRequired = 0;
				nextCaptured = 0;
				nextDown = 0;
			}
		} else if (!pressed) {
			nextCaptured = 0;
			nextDown = 0;
		} else if (wasDown == 0) {
			nextDown = 1;
			nextCaptured = mapped ? 1 : 0;
		} else if (wasCaptured != 0 && !mapped) {
			nextCaptured = 0;
		}

		int16_t x = 0;
		int16_t y = 0;
		int16_t isPressed = 0;
		int16_t count = 0;
		int16_t offscreen = 1;
		if (pressed && nextCaptured != 0 && mapped) {
			x = BtrEmuRetroArchPointerBridge_libretroCoordinate(BtrEmuRetroArchSurfaceModel_coreX(&BtrEmuRetroArchSurfaces, &result));
			y = BtrEmuRetroArchPointerBridge_libretroCoordinate(BtrEmuRetroArchSurfaceModel_coreY(&BtrEmuRetroArchSurfaces, &result));
			isPressed = 1;
			count = 1;
			offscreen = 0;
		}
		if (nextDown != 0 && wasDown == 0) {
			BtrEmuRetroArchPointerBridge_logPress(screenX, screenY, isPressed != 0, &result, x, y);
		}

		bool contextLocked = contextGeneration != 0ULL && BtrEmuRetroArchGeneration_lockActive(contextGeneration);
		btremuRetroArchDisplayLock(video_state_get_ptr());
		bool stable = contextLocked && BtrEmuRetroArchPointer.map_generation == mapGeneration && BtrEmuRetroArchPointer.map_pointer == mapPointer && BtrEmuRetroArchPointer.context_generation == contextGeneration;
		BtrEmuRetroArchPointer.snapshot_generation = BtrEmuRetroArchGeneration_next(BtrEmuRetroArchPointer.snapshot_generation);
		BtrEmuRetroArchPointer.snapshot_valid = BtrEmuRetroArchSurfaces.loaded != 0 && BtrEmuRetroArchSurfaces.valid != 0 && BtrEmuRetroArchSurfaces.touch_index >= 0 ? 1 : 0;
		BtrEmuRetroArchPointer.x = 0;
		BtrEmuRetroArchPointer.y = 0;
		BtrEmuRetroArchPointer.pressed = 0;
		BtrEmuRetroArchPointer.count = 0;
		BtrEmuRetroArchPointer.offscreen = 1;
		BtrEmuRetroArchPointer.hover_allowed = allowed ? 1 : 0;
		BtrEmuRetroArchPointer.hover_x = screenX;
		BtrEmuRetroArchPointer.hover_y = screenY;
		BtrEmuRetroArchPointer.hover_pressed = pressed ? 1 : 0;
		if (stable) {
			BtrEmuRetroArchPointer.captured = nextCaptured;
			BtrEmuRetroArchPointer.down = nextDown;
			BtrEmuRetroArchPointer.release_required = nextReleaseRequired;
			BtrEmuRetroArchPointer.x = x;
			BtrEmuRetroArchPointer.y = y;
			BtrEmuRetroArchPointer.pressed = isPressed;
			BtrEmuRetroArchPointer.count = count;
			BtrEmuRetroArchPointer.offscreen = offscreen;
		} else {
			BtrEmuRetroArchPointer.captured = 0;
			BtrEmuRetroArchPointer.down = 0;
		}
		btremuRetroArchDisplayUnlock(video_state_get_ptr());
		if (contextLocked) { BtrEmuRetroArchGeneration_unlockActive(); }
	}


static bool BtrEmuRetroArchPointerBridge_snapshot(unsigned int id, int16_t* value) {
		if (value == NULL) { return false; }
		btremuRetroArchDisplayLock(video_state_get_ptr());
		bool available = BtrEmuRetroArchPointer.snapshot_valid != 0;
		if (available) {
			if (id == RETRO_DEVICE_ID_POINTER_X) {
				*value = BtrEmuRetroArchPointer.x;
			} else if (id == RETRO_DEVICE_ID_POINTER_Y) {
				*value = BtrEmuRetroArchPointer.y;
			} else if (id == RETRO_DEVICE_ID_POINTER_PRESSED) {
				*value = BtrEmuRetroArchPointer.pressed;
			} else if (id == RETRO_DEVICE_ID_POINTER_COUNT) {
				*value = BtrEmuRetroArchPointer.count;
			} else if (id == RETRO_DEVICE_ID_POINTER_IS_OFFSCREEN) {
				*value = BtrEmuRetroArchPointer.offscreen;
			} else {
				available = false;
			}
		}
		btremuRetroArchDisplayUnlock(video_state_get_ptr());
		return available;
	}



uint64_t video_driver_btremu_context_created(void) { return BtrEmuRetroArchGeneration_create(); }

void video_driver_btremu_context_destroying(uint64_t contextGeneration) {
	if (contextGeneration == 0u) { return; }
	BtrEmuRetroArchGeneration_retire(contextGeneration);
	btremu_render_context_invalidate_gl(contextGeneration);
	BtrEmuRetroArchPointerBridge_clear(true);
}

bool video_driver_btremu_build_frame_gl(struct BtrEmuRenderFrameGl* frame, uint64_t frameId, unsigned int framebuffer, unsigned int colorBuffer, int framebufferWidth, int framebufferHeight, int viewportX, int viewportY, int viewportWidth, int viewportHeight, unsigned int frameWidth, unsigned int frameHeight, bool libretroRunning, bool menuAlive, void* (*getProc)(const char*), uint64_t contextGeneration) { return BtrEmuRetroArchFrameBridge_build(frame, frameId, framebuffer, colorBuffer, framebufferWidth, framebufferHeight, viewportX, viewportY, viewportWidth, viewportHeight, frameWidth, frameHeight, libretroRunning, menuAlive, getProc, contextGeneration); }

void video_driver_btremu_publish_pointer(struct BtrEmuRenderFrameGl* frame, bool applied) { BtrEmuRetroArchPointerBridge_publish(frame, applied); }

void video_driver_btremu_pointer_clear(bool requireRelease) { BtrEmuRetroArchPointerBridge_clear(requireRelease); }

void video_driver_btremu_pointer_sample(int16_t screenX, int16_t screenY, bool pressed, bool allowed) { BtrEmuRetroArchPointerBridge_sample(screenX, screenY, pressed, allowed); }

bool video_driver_btremu_pointer_snapshot(unsigned int id, int16_t* value) { return BtrEmuRetroArchPointerBridge_snapshot(id, value); }

