// Composition of a standalone emulator's finished frame through libbtremurenderer, shared by every
// hook that reaches one: the LD_PRELOAD shim at a GL swap and the Vulkan layer at present. The
// renderer reads each game screen where the emulator drew it and writes the composed frame back
// into the same framebuffer. Configuration comes from the BTREMU_RENDER_* environment the launcher
// emits. Where the emulator draws its screens:
//   one screen: letterboxed, centered at the system aspect (every single-screen emulator);
//   two screens (BTREMU_RENDER_SURFACE_COUNT=2, vertical): Azahar's default layout (its
//   LargeFrameLayout, small screen below): both screens form one box, scaled to the largest fit
//   (a whole multiple when BTREMU_RENDER_FRAME_INTEGER=1, as Azahar's use_integer_scaling does) and
//   centered; each screen is cut from it at the box's scale.
// The last composition's pointer map is kept, so a touch hook can turn a click on the composed
// picture back into the point the emulator drew there. The map is published at present on the render
// thread and read by the toolkit's input thread (Qt's GUI thread for Azahar) via a lock-free snapshot.
// That thread also publishes the window pointer (btremu_pointer_sample) through its own lock-free
// snapshot so each composed frame carries the touch cursor with zero mutexes.
// The map also turns the window pointer an emulator aims (Dolphin's Wii Remote IR, which it reads with
// XIQueryPointer) into the point it drew under the finger: btremu_preload.btrc, on the declared pointer screen.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "btremu_renderer.h"
#include "btremu_renderer_internal.h"
#include "btremu_snapshot.h"
struct BtrEmuComposeState {
	bool initialized;
	bool enabled;
	bool reported;
	bool stacked;
	bool integer;  // the emulator scales its frame by whole multiples (BTREMU_RENDER_FRAME_INTEGER=1)
	unsigned long long frame_id;
	float aspect;
	int native_width;
	int native_height;
	int second_native_width;
	int second_native_height;
	int framebuffer_width;
	int framebuffer_height;
	struct BtrEmuComposeRect drawn[2];
	bool mapped;
	struct BtrEmuRenderPointerMap pointer_map;
	int (*map_pointer)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*);
	int touch_index;  // BTREMU_RENDER_TOUCH_SURFACE_INDEX, -1 without a touch screen: gates the cursor
	int pointer_index;  // BTREMU_RENDER_POINTER_SURFACE_INDEX, -1 unless the emulator aims its window pointer at a screen (Dolphin's Wii Remote IR)
	int cursor_serial;  // the last sample serial a frame carried, read and written at present only
};

struct BtrEmuComposePointerSample {  // the window pointer the emulator last reported, framebuffer pixels from the top left
	bool known;
	bool inside;
	bool pressed;
	float pointer_x;
	float pointer_y;
	int serial;  // bumped per reported event, so the first frame carrying one counts it as motion
};

struct BtrEmuComposePointerFrame {  // one composed frame's map, its callback, the drawn rects and the size, published together
	int framebuffer_width;
	int framebuffer_height;
	struct BtrEmuComposeRect drawn[2];
	bool mapped;
	struct BtrEmuRenderPointerMap pointer_map;
	int (*map_pointer)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*);
};

struct BtrEmuComposeState BtrEmuComposition;
struct BtrEmuSnapshot BtrEmuComposePointerPublished;  // BtrEmuComposePointerFrame: the render thread publishes, touch input reads, neither waits
struct BtrEmuComposePointerSample BtrEmuComposeSample;  // the input thread's own; readers take BtrEmuComposeSamplePublished
struct BtrEmuSnapshot BtrEmuComposeSamplePublished;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuComposePointerSample;
struct BtrEmuComposeRect;
struct BtrEmuRenderFrameGl;
/* BTREMU_PROTOS */
bool BtrEmuCompose_size(const char* name, int* width, int* height);
void BtrEmuCompose_initialize(void);
void BtrEmuCompose_sample(float pointerX, float pointerY, bool pressed, bool inside);
void BtrEmuCompose_lastSample(struct BtrEmuComposePointerSample* pointer);
void BtrEmuCompose_cursor(struct BtrEmuRenderFrameGl* frame);
bool BtrEmuCompose_enabled(void);
bool BtrEmuCompose_debug(void);
void BtrEmuCompose_stackedLayout(int width, int height, struct BtrEmuComposeRect* top, struct BtrEmuComposeRect* bottom);
void BtrEmuCompose_surface(struct BtrEmuRenderFrameGl* frame, struct BtrEmuComposeRect* drawn, int index, struct BtrEmuComposeRect rect, int nativeWidth, int nativeHeight);
void BtrEmuCompose_cursorPeek(struct BtrEmuRenderFrameGl* frame, int* serial);
bool BtrEmuCompose_passthrough(int width, int height);
int BtrEmuCompose_unmap(float x, float y, bool clamp, float* emulatorX, float* emulatorY);
int BtrEmuCompose_pointerSurface(void);
int BtrEmuCompose_unmapOn(int screen, float x, float y, bool clamp, float* emulatorX, float* emulatorY);

bool BtrEmuCompose_size(const char* name, int* width, int* height) {
		char* value = getenv(name);
		return value != NULL && sscanf(value, "%dx%d", width, height) == 2 && *width > 0 && *height > 0;
	}


void BtrEmuCompose_initialize(void) {
		if (BtrEmuComposition.initialized) { return; }
		BtrEmuComposition.initialized = true;
		int aspectWidth = 0;
		int aspectHeight = 0;
		char* aspect = getenv("BTREMU_RENDER_ASPECT");
		if (aspect != NULL && sscanf(aspect, "%d:%d", &aspectWidth, &aspectHeight) == 2 && aspectWidth > 0 && aspectHeight > 0) {
			BtrEmuComposition.aspect = (float)aspectWidth / (float)aspectHeight;
		}
		BtrEmuCompose_size("BTREMU_RENDER_SURFACE_0_NATIVE", &BtrEmuComposition.native_width, &BtrEmuComposition.native_height);
		char* count = getenv("BTREMU_RENDER_SURFACE_COUNT");
		char* layout = getenv("BTREMU_RENDER_SURFACE_LAYOUT");
		BtrEmuComposition.stacked = count != NULL && strcmp(count, "2") == 0 && layout != NULL && strcmp(layout, "vertical") == 0 && BtrEmuComposition.native_width > 0 && BtrEmuCompose_size("BTREMU_RENDER_SURFACE_1_NATIVE", &BtrEmuComposition.second_native_width, &BtrEmuComposition.second_native_height);
		char* integer = getenv("BTREMU_RENDER_FRAME_INTEGER");
		BtrEmuComposition.integer = integer != NULL && strcmp(integer, "1") == 0;
		BtrEmuComposition.touch_index = BtrEmuCursorPolicy_touchIndex(getenv("BTREMU_RENDER_TOUCH_SURFACE_INDEX"));
		BtrEmuComposition.pointer_index = BtrEmuCursorPolicy_touchIndex(getenv("BTREMU_RENDER_POINTER_SURFACE_INDEX"));  // the same short-number rule
		BtrEmuComposition.enabled = getenv("BTREMU_RENDER_SYSTEM_ID") != NULL;
	}


	// The emulator's window pointer (Azahar's btremu-touch patch, from its render window's mouse
	// events): kept for the next composed frame's cursor.
void BtrEmuCompose_sample(float pointerX, float pointerY, bool pressed, bool inside) {
		BtrEmuComposeSample.known = true;
		BtrEmuComposeSample.inside = inside;
		BtrEmuComposeSample.pressed = pressed;
		BtrEmuComposeSample.pointer_x = pointerX;
		BtrEmuComposeSample.pointer_y = pointerY;
		BtrEmuComposeSample.serial = BtrEmuComposeSample.serial + 1;
		btremu_snapshot_publish(&BtrEmuComposeSamplePublished, &BtrEmuComposeSample, sizeof(struct BtrEmuComposePointerSample));
	}


void BtrEmuCompose_lastSample(struct BtrEmuComposePointerSample* pointer) {  // the input thread's last sample, or none
		memset(pointer, 0, sizeof(struct BtrEmuComposePointerSample));
		btremu_snapshot_read(&BtrEmuComposeSamplePublished, pointer, sizeof(struct BtrEmuComposePointerSample));
	}


void BtrEmuCompose_cursor(struct BtrEmuRenderFrameGl* frame) {  // the frame's cursor from the last sample, through the policy RetroArch's bridge uses
		struct BtrEmuComposePointerSample pointer;
		BtrEmuCompose_lastSample(&pointer);
		BtrEmuCursorPolicy_fill(BtrEmuComposition.touch_index, pointer.known && pointer.inside, (int)pointer.pointer_x, (int)pointer.pointer_y, pointer.pressed, BtrEmuCursorPolicy_fresh(pointer.serial, &BtrEmuComposition.cursor_serial), frame->framebuffer_width, frame->framebuffer_height, &frame->cursor.visible, &frame->cursor.x, &frame->cursor.y, &frame->cursor.pressed);
	}


bool BtrEmuCompose_enabled(void) {
		BtrEmuCompose_initialize();
		return BtrEmuComposition.enabled;
	}


bool BtrEmuCompose_debug(void) { return getenv("BTREMU_RENDER_DEBUG") != NULL; }


void BtrEmuCompose_stackedLayout(int width, int height, struct BtrEmuComposeRect* top, struct BtrEmuComposeRect* bottom) { BtrEmuFrameLayout_stacked(width, height, BtrEmuComposition.native_width, BtrEmuComposition.native_height, BtrEmuComposition.second_native_width, BtrEmuComposition.second_native_height, BtrEmuComposition.integer, top, bottom); }


void BtrEmuCompose_surface(struct BtrEmuRenderFrameGl* frame, struct BtrEmuComposeRect* drawn, int index, struct BtrEmuComposeRect rect, int nativeWidth, int nativeHeight) {
		frame->surfaces[index].x = rect.x;
		frame->surfaces[index].y = frame->framebuffer_height - rect.y - rect.height;  // OpenGL rows start at the bottom
		frame->surfaces[index].width = rect.width;
		frame->surfaces[index].height = rect.height;
		frame->surfaces[index].native_width = nativeWidth > 0 ? nativeWidth : rect.width;
		frame->surfaces[index].native_height = nativeHeight > 0 ? nativeHeight : rect.height;
		frame->surfaces[index].rotation = 0;
		frame->surfaces[index].origin = BTREMU_RENDER_ORIGIN_BOTTOM_LEFT;
		drawn[index] = rect;
	}


void BtrEmuCompose_cursorPeek(struct BtrEmuRenderFrameGl* frame, int* serial) {  // cursor sample without advancing the committed serial until accepted
		struct BtrEmuComposePointerSample pointer;
		BtrEmuCompose_lastSample(&pointer);
		BtrEmuCursorPolicy_fill(BtrEmuComposition.touch_index, pointer.known && pointer.inside, (int)pointer.pointer_x, (int)pointer.pointer_y, pointer.pressed, BtrEmuCursorPolicy_fresh(pointer.serial, serial), frame->framebuffer_width, frame->framebuffer_height, &frame->cursor.visible, &frame->cursor.x, &frame->cursor.y, &frame->cursor.pressed);
	}


	// No-GL check before a Vulkan present round trip: true when nothing needs composing and the
	// frame can go straight to vkQueuePresentKHR without a blit or fence wait.
bool BtrEmuCompose_passthrough(int width, int height) {
		if (!BtrEmuCompose_enabled() || width < 1 || height < 1) { return false; }
		if (BtrEmuComposition.stacked) { return false; }  // two screens always compose (keeps 3DS whole-step layout)
		struct BtrEmuRenderFrameGl frame;
		memset(&frame, 0, sizeof(struct BtrEmuRenderFrameGl));
		frame.abi = BTREMU_RENDER_ABI_GL;
		frame.struct_size = sizeof(struct BtrEmuRenderFrameGl);
		frame.frame_id = BtrEmuComposition.frame_id + 1ULL;
		frame.framebuffer_width = width;
		frame.framebuffer_height = height;
		frame.layout_variant = BTREMU_RENDER_LAYOUT_AUTO;
		frame.context_generation = 1ULL;
		int nextSerial = BtrEmuComposition.cursor_serial;
		BtrEmuCompose_cursorPeek(&frame, &nextSerial);
		struct BtrEmuComposeRect drawn[2];
		memset(drawn, 0, sizeof(drawn));
		struct BtrEmuComposeRect picture;
		BtrEmuFrameLayout_letterboxed(width, height, BtrEmuComposition.aspect, &picture);
		if (picture.width < 1 || picture.height < 1) { return false; }
		frame.surface_count = 1;
		frame.presentation_aspect = BtrEmuFrameLayout_presentationAspect(BtrEmuComposition.aspect, &picture);
		BtrEmuCompose_surface(&frame, drawn, 0, picture, BtrEmuComposition.native_width, BtrEmuComposition.native_height);
		if (btremu_render_passthrough_gl(&frame) == 0) { return false; }
		BtrEmuComposition.frame_id = frame.frame_id;
		BtrEmuComposition.cursor_serial = nextSerial;
		if (!BtrEmuComposition.reported && BtrEmuCompose_debug()) {
			BtrEmuComposition.reported = true;
			fprintf(stderr, "btremu-compose: first frame %dx%d, 1 screen(s), first at %d,%d %dx%d, passthrough\n", width, height, drawn[0].x, drawn[0].y, drawn[0].width, drawn[0].height);
		}
		return true;
	}


	// framebuffer 0 with GL_BACK is a window's back buffer; a hook with its own target passes that
	// framebuffer and GL_COLOR_ATTACHMENT0.
void BtrEmuCompose_compose(int width, int height, void* (*getProc)(const char*), unsigned int framebuffer, unsigned int colorBuffer) {
		if (!BtrEmuCompose_enabled() || width < 1 || height < 1 || getProc == NULL) { return; }
		struct BtrEmuRenderFrameGl frame;
		memset(&frame, 0, sizeof(struct BtrEmuRenderFrameGl));
		frame.abi = BTREMU_RENDER_ABI_GL;
		frame.struct_size = sizeof(struct BtrEmuRenderFrameGl);
		BtrEmuComposition.frame_id = BtrEmuComposition.frame_id + 1ULL;
		frame.frame_id = BtrEmuComposition.frame_id;
		frame.framebuffer = framebuffer;
		frame.color_buffer = colorBuffer;
		frame.framebuffer_width = width;
		frame.framebuffer_height = height;
		frame.layout_variant = BTREMU_RENDER_LAYOUT_AUTO;
		frame.get_proc = getProc;
		frame.context_generation = 1ULL;
		BtrEmuCompose_cursor(&frame);
		struct BtrEmuComposeRect drawn[2];
		memset(drawn, 0, sizeof(drawn));
		if (BtrEmuComposition.stacked) {
			struct BtrEmuComposeRect top;
			struct BtrEmuComposeRect bottom;
			BtrEmuCompose_stackedLayout(width, height, &top, &bottom);
			if (top.width < 1 || bottom.width < 1) { return; }
			frame.surface_count = 2;
			frame.presentation_aspect = (float)top.width / (float)(top.height + bottom.height);
			BtrEmuCompose_surface(&frame, drawn, 0, top, BtrEmuComposition.native_width, BtrEmuComposition.native_height);
			BtrEmuCompose_surface(&frame, drawn, 1, bottom, BtrEmuComposition.second_native_width, BtrEmuComposition.second_native_height);
		} else {
			struct BtrEmuComposeRect picture;
			BtrEmuFrameLayout_letterboxed(width, height, BtrEmuComposition.aspect, &picture);
			if (picture.width < 1 || picture.height < 1) { return; }
			frame.surface_count = 1;
			frame.presentation_aspect = BtrEmuFrameLayout_presentationAspect(BtrEmuComposition.aspect, &picture);
			BtrEmuCompose_surface(&frame, drawn, 0, picture, BtrEmuComposition.native_width, BtrEmuComposition.native_height);
		}
		int status = btremu_render_game_gl(&frame);
		int post = status == BTREMU_RENDER_INVALID_FRAME ? status : btremu_render_post_ui_gl(&frame);
		BtrEmuComposition.framebuffer_width = width;
		BtrEmuComposition.framebuffer_height = height;
		memcpy(BtrEmuComposition.drawn, drawn, sizeof(drawn));
		BtrEmuComposition.mapped = status != BTREMU_RENDER_INVALID_FRAME && frame.map_pointer != NULL;
		if (BtrEmuComposition.mapped) {
			memcpy(&BtrEmuComposition.pointer_map, &frame.pointer_map, sizeof(struct BtrEmuRenderPointerMap));
			BtrEmuComposition.map_pointer = frame.map_pointer;
		}
		struct BtrEmuComposePointerFrame published;  // this frame's map in one step, without a lock
		memset(&published, 0, sizeof(struct BtrEmuComposePointerFrame));
		published.framebuffer_width = width;
		published.framebuffer_height = height;
		memcpy(published.drawn, drawn, sizeof(drawn));
		published.mapped = BtrEmuComposition.mapped;
		memcpy(&published.pointer_map, &BtrEmuComposition.pointer_map, sizeof(struct BtrEmuRenderPointerMap));
		published.map_pointer = BtrEmuComposition.map_pointer;
		btremu_snapshot_publish(&BtrEmuComposePointerPublished, &published, sizeof(struct BtrEmuComposePointerFrame));
		if (!BtrEmuComposition.reported && BtrEmuCompose_debug()) {
			BtrEmuComposition.reported = true;
			fprintf(stderr, "btremu-compose: first frame %dx%d, %d screen(s), first at %d,%d %dx%d, game=%d post=%d\n", width, height, frame.surface_count, drawn[0].x, drawn[0].y, drawn[0].width, drawn[0].height, status, post);
		}
	}

	// A point on the composed picture (top-left origin, framebuffer pixels) back to where the emulator
	// drew that point of its touch screen (the declared one, else the last): 1 mapped, 0 not on that
	// screen, -1 nothing composed yet. Clamped, a point off the screen maps to its nearest edge (a
	// drag that leaves it).
int BtrEmuCompose_unmap(float x, float y, bool clamp, float* emulatorX, float* emulatorY) {
		char* touch = getenv("BTREMU_RENDER_TOUCH_SURFACE_INDEX");
		return BtrEmuCompose_unmapOn(touch != NULL ? atoi(touch) : -1, x, y, clamp, emulatorX, emulatorY);
	}


	// The screen the emulator aims its window pointer at (BTREMU_RENDER_POINTER_SURFACE_INDEX), or -1.
int BtrEmuCompose_pointerSurface(void) {
		BtrEmuCompose_initialize();
		return BtrEmuComposition.pointer_index;
	}


	// unmap on one screen; a negative index is the composed frame's last screen.
int BtrEmuCompose_unmapOn(int screen, float x, float y, bool clamp, float* emulatorX, float* emulatorY) {
		struct BtrEmuComposePointerFrame published;  // one frame's map, rects and size together, read without a lock
		memset(&published, 0, sizeof(struct BtrEmuComposePointerFrame));
		btremu_snapshot_read(&BtrEmuComposePointerPublished, &published, sizeof(struct BtrEmuComposePointerFrame));
		bool mapped = published.mapped;
		struct BtrEmuRenderPointerMap map;
		memcpy(&map, &published.pointer_map, sizeof(struct BtrEmuRenderPointerMap));
		int (*mapPointer)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*) = published.map_pointer;
		struct BtrEmuComposeRect rects[2];
		memcpy(rects, published.drawn, sizeof(rects));
		int framebufferWidth = published.framebuffer_width;
		int framebufferHeight = published.framebuffer_height;
		int surface = screen >= 0 ? screen : map.surface_count - 1;
		if (!mapped || mapPointer == NULL || surface < 0 || surface >= map.surface_count || surface > 1) { return -1; }
		struct BtrEmuRenderPointerQuery query;
		memset(&query, 0, sizeof(struct BtrEmuRenderPointerQuery));
		query.abi = BTREMU_RENDER_ABI_GL;
		query.struct_size = sizeof(struct BtrEmuRenderPointerQuery);
		query.frame_id = map.frame_id;
		query.x = x;
		query.y = y;
		query.viewport_width = framebufferWidth;
		query.viewport_height = framebufferHeight;
		query.origin = BTREMU_RENDER_ORIGIN_TOP_LEFT;
		query.surface_index = surface;
		query.clamp = clamp ? 1 : 0;
		struct BtrEmuRenderPointerResult result;
		memset(&result, 0, sizeof(struct BtrEmuRenderPointerResult));
		result.abi = BTREMU_RENDER_ABI_GL;
		result.struct_size = sizeof(struct BtrEmuRenderPointerResult);
		if (mapPointer(&map, &query, &result) != BTREMU_RENDER_POINTER_MAPPED) { return 0; }
		BtrEmuFrameLayout_drawnPoint(&rects[surface], result.normalized_x, result.normalized_y, (int)result.origin == (int)BTREMU_RENDER_ORIGIN_BOTTOM_LEFT, emulatorX, emulatorY);  // normalized in the surface's row order
		return 1;
	}


