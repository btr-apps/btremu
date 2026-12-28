// Emulator-facing OpenGL renderer ABI and phase-ownership contract.

#include <stddef.h>

int BTREMU_RENDER_ABI_GL = 3;
int BTREMU_RENDER_MAX_SURFACES = 2;
int BTREMU_RENDER_ORIGIN_BOTTOM_LEFT = 0;
int BTREMU_RENDER_ORIGIN_TOP_LEFT = 1;
int BTREMU_RENDER_LAYOUT_AUTO = 0;
int BTREMU_RENDER_LAYOUT_DEFAULT = 1;
int BTREMU_RENDER_LAYOUT_VARIANT_B = 2;
int BTREMU_RENDER_LAYOUT_VARIANT_C = 3;
int BTREMU_RENDER_LAYOUT_VARIANT_D = 4;

int BTREMU_RENDER_PASSTHROUGH = 0;
int BTREMU_RENDER_APPLIED = 1;
int BTREMU_RENDER_INVALID_FRAME = -1;
int BTREMU_RENDER_NO_CONTEXT = -2;
int BTREMU_RENDER_GL_UNAVAILABLE = -3;
int BTREMU_RENDER_PIPELINE_FAILED = -4;
int BTREMU_RENDER_ASSET_MISSING = -5;

int BTREMU_RENDER_POINTER_OUTSIDE = 0;
int BTREMU_RENDER_POINTER_MAPPED = 1;
int BTREMU_RENDER_POINTER_INVALID = -1;
int BTREMU_RENDER_POINTER_UNAVAILABLE = -2;
int BTREMU_RENDER_POINTER_STALE = -3;

int BTREMU_RENDER_PASS_BACKGROUND = 0;
int BTREMU_RENDER_PASS_GAME = 1;
int BTREMU_RENDER_PASS_CHROME = 2;
int BTREMU_RENDER_PASS_MENU = 3;
int BTREMU_RENDER_PASS_LAYER = 4;
int BTREMU_RENDER_PASS_LENS = 5;  // the mirror screened onto a painted lens

struct RendererCanvasRect {
	float x;
	float y;
	float width;
	float height;
};

struct RendererPixelRect {
	int x;
	int y;
	int width;
	int height;
};

struct BtrEmuRenderSurfaceGl {
	int x;
	int y;
	int width;
	int height;
	int native_width;
	int native_height;
	int rotation;
	int origin;
};

struct BtrEmuRenderPointerSurface {
	int x;
	int y;
	int width;
	int height;
	int native_width;
	int native_height;
	int rotation;
	int origin;
};

struct BtrEmuRenderPointerMap {
	unsigned int abi;
	unsigned int struct_size;
	unsigned long long frame_id;
	int framebuffer_width;
	int framebuffer_height;
	int surface_count;
	struct BtrEmuRenderPointerSurface surfaces[2];
};

struct BtrEmuRenderPointerQuery {
	unsigned int abi;
	unsigned int struct_size;
	unsigned long long frame_id;
	float x;
	float y;
	int viewport_width;
	int viewport_height;
	int origin;
	int surface_index;
	int clamp;
};

struct BtrEmuRenderPointerResult {
	unsigned int abi;
	unsigned int struct_size;
	unsigned long long frame_id;
	int surface_index;
	int native_width;
	int native_height;
	int rotation;
	int origin;
	int clamped;
	float normalized_x;
	float normalized_y;
	float native_x;
	float native_y;
};

struct BtrEmuRenderCursorGl {  // appended to ABI 3, read only when struct_size covers it
	int visible;  // 0 none, 1 a polled pointer, 2 a pointer event reported since the last frame
	int x;  // framebuffer pixels from the top-left
	int y;
	int pressed;
};

struct BtrEmuRenderFrameGl {
	unsigned int abi;
	unsigned int struct_size;
	unsigned long long frame_id;
	unsigned int framebuffer;
	unsigned int color_buffer;
	int framebuffer_width;
	int framebuffer_height;
	float presentation_aspect;
	unsigned int layout_variant;
	int surface_count;
	struct BtrEmuRenderSurfaceGl surfaces[2];
	void* (*get_proc)(const char*);
	unsigned long long context_generation;
	struct BtrEmuRenderPointerMap pointer_map;
	int (*map_pointer)(struct BtrEmuRenderPointerMap*, struct BtrEmuRenderPointerQuery*, struct BtrEmuRenderPointerResult*);
	struct BtrEmuRenderCursorGl cursor;
};

struct RendererLaneGeometry {
	int source_x;
	int source_y;
	int source_width;
	int source_height;
	int native_width;
	int native_height;
	int output_x;
	int output_y;
	int output_width;
	int output_height;
	int tube_x;  // the screen opening the game sits in; equals the output rect without a bezel
	int tube_y;
	int tube_width;
	int tube_height;
	int rotation;
	int origin;
	int scaled_width;  // the picture above native the renderer keeps (a render scale), 0 when native is all
	int scaled_height;
};

struct RendererCompositionGeometry {
	int lane_count;
	struct RendererLaneGeometry lanes[2];
	float bezel_x;
	float bezel_y;
	float bezel_width;
	float bezel_height;
	float background_x;  // cover-fit rectangle of the background plate
	float background_y;
	float background_width;
	float background_height;
	float frame_width;  // drawn frame ring around each tube, in pixels (0 = none)
	int framed;
};

struct BtrEmuRenderPendingFrame {
	int valid;
	unsigned long long frame_id;
	unsigned long long context_generation;
	unsigned int framebuffer;
	unsigned int color_buffer;
	int framebuffer_width;
	int framebuffer_height;
	float presentation_aspect;
	unsigned int layout_variant;
};


/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderCursorGl;
struct BtrEmuRenderFrameGl;
struct BtrEmuRenderPendingFrame;
struct BtrEmuRenderPointerMap;
struct BtrEmuRenderPointerQuery;
struct BtrEmuRenderPointerResult;
struct BtrEmuRenderPointerSurface;
struct BtrEmuRenderSurfaceGl;
struct RendererCanvasRect;
struct RendererCompositionGeometry;
struct RendererPixelRect;
/* BTREMU_PROTOS */
unsigned int RendererFrameContract_baseSize(void);
bool RendererFrameContract_compatible(struct BtrEmuRenderFrameGl* frame);
struct BtrEmuRenderCursorGl* RendererFrameContract_cursor(struct BtrEmuRenderFrameGl* frame);
bool RendererFrameContract_validLayout(unsigned int layout);
bool RendererFrameContract_validRotation(int rotation);
bool RendererFrameContract_validSurface(struct BtrEmuRenderFrameGl* frame, struct BtrEmuRenderSurfaceGl* surface);
bool RendererFrameContract_valid(struct BtrEmuRenderFrameGl* frame);
int RendererFrameContract_sourceY(struct BtrEmuRenderFrameGl* frame, struct BtrEmuRenderSurfaceGl* surface);
int RendererCompositionContract_rounded(float value);
int RendererCompositionContract_edge(float value);
bool RendererCompositionContract_valid(struct RendererPixelRect* rectangle);
void RendererCompositionContract_contain(int viewportWidth, int viewportHeight, int contentWidth, int contentHeight, struct RendererCanvasRect* output);
void RendererCompositionContract_aperture(struct RendererCanvasRect* canvas, float x, float y, float width, float height, struct RendererPixelRect* output);
void RendererCompositionContract_fit(struct RendererPixelRect* area, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, int integerScaling, struct RendererPixelRect* output);
void RendererCompositionContract_fitFrame(struct RendererPixelRect* area, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, int integerScaling, struct RendererCanvasRect* frame);
void RendererCompositionContract_fitInside(struct RendererCanvasRect* canvas, float x, float y, float width, float height, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, struct RendererPixelRect* output);
void RendererCompositionContract_fitInsideFrame(struct RendererCanvasRect* canvas, float x, float y, float width, float height, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, struct RendererCanvasRect* picture);
void RendererCompositionContract_edges(struct RendererCanvasRect* picture, struct RendererPixelRect* output);
bool RendererContextContract_changed(unsigned long long owner, unsigned long long next, unsigned long long previousFrame, unsigned long long nextFrame);
bool RendererContextContract_resourcesCurrent(unsigned long long owner, unsigned long long next, int ready, unsigned int program, bool programAlive);
bool RendererFrameSchedule_due(unsigned long long frameId, unsigned long long nextFrame, int urgent);
unsigned long long RendererFrameSchedule_after(unsigned long long frameId, unsigned long long interval);
bool RendererEvidenceContract_due(int targetFrame, int captureCount, int requested, int exhausted, unsigned long long frameId);
bool RendererEvidenceContract_needsGl(int menuVisible, int targetFrame, int captureCount, int requested, int exhausted, unsigned long long frameId);
float RendererPointerContract_unit(float value);
void RendererPointerContract_clearMap(struct BtrEmuRenderPointerMap* map);
void RendererPointerContract_clearResult(struct BtrEmuRenderPointerResult* result);
void RendererPointerContract_publish(struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, struct BtrEmuRenderPointerMap* map);
bool RendererPointerContract_validMap(struct BtrEmuRenderPointerMap* map);
bool RendererPointerContract_validQuery(struct BtrEmuRenderPointerQuery* query);
bool RendererPointerContract_inside(struct BtrEmuRenderPointerSurface* surface, float x, float y);
int RendererPointerContract_map(struct BtrEmuRenderPointerMap* map, struct BtrEmuRenderPointerQuery* query, struct BtrEmuRenderPointerResult* result);
void RendererPhaseOwnership_clear(struct BtrEmuRenderPendingFrame* pending);
void RendererPhaseOwnership_acceptGame(struct BtrEmuRenderPendingFrame* pending, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration);
bool RendererPhaseOwnership_matchesPost(struct BtrEmuRenderPendingFrame* pending, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration);

unsigned int RendererFrameContract_baseSize(void) {  // ABI 3 before the cursor: emulators built earlier still compose
		return (unsigned int)(sizeof(struct BtrEmuRenderFrameGl) - sizeof(struct BtrEmuRenderCursorGl));
	}


bool RendererFrameContract_compatible(struct BtrEmuRenderFrameGl* frame) { return frame != NULL && frame->abi == (unsigned int)BTREMU_RENDER_ABI_GL && frame->struct_size >= RendererFrameContract_baseSize(); }


struct BtrEmuRenderCursorGl* RendererFrameContract_cursor(struct BtrEmuRenderFrameGl* frame) {  // null unless the emulator's frame carries one
		if (!RendererFrameContract_compatible(frame) || frame->struct_size < (unsigned int)sizeof(struct BtrEmuRenderFrameGl)) {
			return NULL;
		}
		return &frame->cursor;
	}


bool RendererFrameContract_validLayout(unsigned int layout) { return layout == (unsigned int)BTREMU_RENDER_LAYOUT_AUTO || layout == (unsigned int)BTREMU_RENDER_LAYOUT_DEFAULT || layout == (unsigned int)BTREMU_RENDER_LAYOUT_VARIANT_B || layout == (unsigned int)BTREMU_RENDER_LAYOUT_VARIANT_C || layout == (unsigned int)BTREMU_RENDER_LAYOUT_VARIANT_D; }


bool RendererFrameContract_validRotation(int rotation) { return rotation == 0 || rotation == 90 || rotation == 180 || rotation == 270; }


bool RendererFrameContract_validSurface(struct BtrEmuRenderFrameGl* frame, struct BtrEmuRenderSurfaceGl* surface) {
		if (frame == NULL || surface == NULL || surface->x < 0 || surface->y < 0 || surface->width < 1 || surface->height < 1 || surface->native_width < 1 || surface->native_height < 1 || surface->x + surface->width > frame->framebuffer_width || surface->y + surface->height > frame->framebuffer_height || !RendererFrameContract_validRotation(surface->rotation)) {
			return false;
		}
		return surface->origin == BTREMU_RENDER_ORIGIN_BOTTOM_LEFT || surface->origin == BTREMU_RENDER_ORIGIN_TOP_LEFT;
	}


bool RendererFrameContract_valid(struct BtrEmuRenderFrameGl* frame) {
		if (!RendererFrameContract_compatible(frame) || frame->frame_id == 0 || frame->framebuffer_width < 1 || frame->framebuffer_height < 1 || frame->surface_count < 1 || frame->surface_count > BTREMU_RENDER_MAX_SURFACES || frame->presentation_aspect < 0.0f || frame->presentation_aspect > 10.0f || !RendererFrameContract_validLayout(frame->layout_variant) || frame->get_proc == NULL) {
			return false;
		}
		for (int index = 0; index < frame->surface_count; index++) {
			if (!RendererFrameContract_validSurface(frame, &frame->surfaces[index])) {
				return false;
			}
		}
		return true;
	}


int RendererFrameContract_sourceY(struct BtrEmuRenderFrameGl* frame, struct BtrEmuRenderSurfaceGl* surface) {
		if (frame == NULL || surface == NULL) { return -1; }
		return surface->origin == BTREMU_RENDER_ORIGIN_TOP_LEFT ? frame->framebuffer_height - surface->y - surface->height : surface->y;
	}




int RendererCompositionContract_rounded(float value) { return (int)(value + 0.5f); }


int RendererCompositionContract_edge(float value) {  // the nearest pixel edge, below zero too: a canvas cropped off screen keeps its edges
		int truncated = (int)(value + 0.5f);
		return (float)truncated > value + 0.5f ? truncated - 1 : truncated;
	}


bool RendererCompositionContract_valid(struct RendererPixelRect* rectangle) { return rectangle != NULL && rectangle->width > 0 && rectangle->height > 0; }


void RendererCompositionContract_contain(int viewportWidth, int viewportHeight, int contentWidth, int contentHeight, struct RendererCanvasRect* output) {
		if (output == NULL) { return; }
		output->x = 0.0f;
		output->y = 0.0f;
		output->width = 0.0f;
		output->height = 0.0f;
		if (viewportWidth < 1 || viewportHeight < 1 || contentWidth < 1 || contentHeight < 1) { return; }
		float horizontal = (float)viewportWidth / (float)contentWidth;
		float vertical = (float)viewportHeight / (float)contentHeight;
		float scale = horizontal < vertical ? horizontal : vertical;
		output->width = scale * (float)contentWidth;
		output->height = scale * (float)contentHeight;
		output->x = ((float)viewportWidth - output->width) * 0.5f;
		output->y = ((float)viewportHeight - output->height) * 0.5f;
	}


void RendererCompositionContract_aperture(struct RendererCanvasRect* canvas, float x, float y, float width, float height, struct RendererPixelRect* output) {
		if (output == NULL) { return; }
		output->x = 0;
		output->y = 0;
		output->width = 0;
		output->height = 0;
		if (canvas == NULL || canvas->width <= 0.0f || canvas->height <= 0.0f || x < 0.0f || y < 0.0f || width <= 0.0f || height <= 0.0f || x + width > 1.0001f || y + height > 1.0001f) { return; }
		output->x = RendererCompositionContract_edge(canvas->x + x * canvas->width);  // each edge rounded, never origin and size: rectangles that share an edge in the canvas share it on screen
		output->y = RendererCompositionContract_edge(canvas->y + (1.0f - y - height) * canvas->height);
		output->width = RendererCompositionContract_edge(canvas->x + (x + width) * canvas->width) - output->x;
		output->height = RendererCompositionContract_edge(canvas->y + (1.0f - y) * canvas->height) - output->y;
	}


void RendererCompositionContract_fit(struct RendererPixelRect* area, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, int integerScaling, struct RendererPixelRect* output) {
		if (output == NULL) { return; }
		output->x = 0;
		output->y = 0;
		output->width = 0;
		output->height = 0;
		struct RendererCanvasRect frame;
		RendererCompositionContract_fitFrame(area, nativeWidth, nativeHeight, rotation, declaredAspect, integerScaling, &frame);
		if (frame.width <= 0.0f || frame.height <= 0.0f) { return; }
		output->x = (int)frame.x;  // centred, the corner rounded as RendererPlacement.wholeCorner rounds a bezel's picture and the far edges as fitInside does, so the bezel off sits exactly where the bezel on does
		output->y = (int)frame.y;
		output->width = RendererCompositionContract_edge((float)output->x + frame.width) - output->x;
		output->height = RendererCompositionContract_edge((float)output->y + frame.height) - output->y;
		if (output->x + output->width > area->x + area->width) { output->width = area->x + area->width - output->x; }
		if (output->y + output->height > area->y + area->height) { output->height = area->y + area->height - output->y; }
	}


void RendererCompositionContract_fitFrame(struct RendererPixelRect* area, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, int integerScaling, struct RendererCanvasRect* frame) {  // fit's picture before its far edges are rounded: its corner on a whole pixel, its size unrounded
		frame->x = 0.0f;
		frame->y = 0.0f;
		frame->width = 0.0f;
		frame->height = 0.0f;
		if (!RendererCompositionContract_valid(area) || nativeWidth < 1 || nativeHeight < 1) { return; }
		int rotatedWidth = rotation == 90 || rotation == 270 ? nativeHeight : nativeWidth;
		int rotatedHeight = rotation == 90 || rotation == 270 ? nativeWidth : nativeHeight;
		float aspect = declaredAspect > 0.01f ? declaredAspect : (float)rotatedWidth / (float)rotatedHeight;
		float height = (float)area->height;  // the picture's size before any rounding
		float width = height * aspect;
		if (width > (float)area->width) {
			width = (float)area->width;
			height = width / aspect;
		}
		if (integerScaling != 0) {
			float step = (float)rotatedHeight * aspect;  // one whole step's width, scaled before it is rounded: 224 lines at 4:3 are 896 wide at 3x, never 3 x 299
			int scaleWidth = (int)((float)area->width / step + 0.0001f);
			int scaleHeight = area->height / rotatedHeight;
			int scale = scaleWidth < scaleHeight ? scaleWidth : scaleHeight;
			if (scale > 0) {
				width = step * (float)scale;
				height = (float)(rotatedHeight * scale);
			}
		}
		frame->x = (float)(area->x + RendererCompositionContract_edge(((float)area->width - width) * 0.5f));
		frame->y = (float)(area->y + RendererCompositionContract_edge(((float)area->height - height) * 0.5f));
		frame->width = width;
		frame->height = height;
	}


void RendererCompositionContract_fitInside(struct RendererCanvasRect* canvas, float x, float y, float width, float height, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, struct RendererPixelRect* output) {  // the game at its aspect inside a normalized top-left rectangle of a bottom-up canvas, worked out on the canvas and only its edges rounded: a picture that spans the screen covers it exactly (the PSP shell's non-integer game drew 1279 of 1280 columns from a rectangle rounded first)
		struct RendererCanvasRect picture;
		RendererCompositionContract_fitInsideFrame(canvas, x, y, width, height, nativeWidth, nativeHeight, rotation, declaredAspect, &picture);
		RendererCompositionContract_edges(&picture, output);
	}


void RendererCompositionContract_fitInsideFrame(struct RendererCanvasRect* canvas, float x, float y, float width, float height, int nativeWidth, int nativeHeight, int rotation, float declaredAspect, struct RendererCanvasRect* picture) {  // fitInside's picture on the canvas, unrounded
		picture->x = 0.0f;
		picture->y = 0.0f;
		picture->width = 0.0f;
		picture->height = 0.0f;
		if (canvas == NULL || canvas->width <= 0.0f || canvas->height <= 0.0f || width <= 0.0f || height <= 0.0f || nativeWidth < 1 || nativeHeight < 1) { return; }
		int rotatedWidth = rotation == 90 || rotation == 270 ? nativeHeight : nativeWidth;
		int rotatedHeight = rotation == 90 || rotation == 270 ? nativeWidth : nativeHeight;
		float aspect = declaredAspect > 0.01f ? declaredAspect : (float)rotatedWidth / (float)rotatedHeight;
		float left = canvas->x + x * canvas->width;
		float bottom = canvas->y + (1.0f - y - height) * canvas->height;
		float areaWidth = width * canvas->width;
		float areaHeight = height * canvas->height;
		float pictureHeight = areaHeight;
		float pictureWidth = areaHeight * aspect;
		if (pictureWidth > areaWidth) {
			pictureWidth = areaWidth;
			pictureHeight = areaWidth / aspect;
		}
		picture->x = left + (areaWidth - pictureWidth) * 0.5f;
		picture->y = bottom + (areaHeight - pictureHeight) * 0.5f;
		picture->width = pictureWidth;
		picture->height = pictureHeight;
	}


void RendererCompositionContract_edges(struct RendererCanvasRect* picture, struct RendererPixelRect* output) {  // an unrounded picture on whole pixels, each edge rounded once
		if (output == NULL) { return; }
		output->x = 0;
		output->y = 0;
		output->width = 0;
		output->height = 0;
		if (picture == NULL || picture->width <= 0.0f || picture->height <= 0.0f) { return; }
		output->x = RendererCompositionContract_edge(picture->x);
		output->y = RendererCompositionContract_edge(picture->y);
		output->width = RendererCompositionContract_edge(picture->x + picture->width) - output->x;
		output->height = RendererCompositionContract_edge(picture->y + picture->height) - output->y;
	}




bool RendererContextContract_changed(unsigned long long owner, unsigned long long next, unsigned long long previousFrame, unsigned long long nextFrame) { return owner != 0ULL && (owner != next || (nextFrame > 0ULL && previousFrame > 0ULL && nextFrame < previousFrame)); }


bool RendererContextContract_resourcesCurrent(unsigned long long owner, unsigned long long next, int ready, unsigned int program, bool programAlive) { return owner != 0ULL && owner == next && ready != 0 && program != 0u && programAlive; }




bool RendererFrameSchedule_due(unsigned long long frameId, unsigned long long nextFrame, int urgent) { return urgent != 0 || nextFrame == 0ULL || frameId >= nextFrame; }


unsigned long long RendererFrameSchedule_after(unsigned long long frameId, unsigned long long interval) {
		unsigned long long next = frameId + interval;
		return next > frameId ? next : 0ULL;
	}



// glReadPixels has no return value. A deterministic canary rejects callbacks
// that report no GL error while leaving all or nearly all output untouched.

bool RendererEvidenceContract_due(int targetFrame, int captureCount, int requested, int exhausted, unsigned long long frameId) { return exhausted == 0 && (requested != 0 || (targetFrame > 0 && captureCount == 0 && frameId >= (unsigned long long)targetFrame)); }


bool RendererEvidenceContract_needsGl(int menuVisible, int targetFrame, int captureCount, int requested, int exhausted, unsigned long long frameId) { return menuVisible != 0 || RendererEvidenceContract_due(targetFrame, captureCount, requested, exhausted, frameId); }




float RendererPointerContract_unit(float value) {
		if (value < 0.0f) { return 0.0f; }
		return value > 1.0f ? 1.0f : value;
	}


void RendererPointerContract_clearMap(struct BtrEmuRenderPointerMap* map) {
		if (map == NULL) { return; }
		map->abi = (unsigned int)BTREMU_RENDER_ABI_GL;
		map->struct_size = (unsigned int)sizeof(struct BtrEmuRenderPointerMap);
		map->frame_id = 0ULL;
		map->framebuffer_width = 0;
		map->framebuffer_height = 0;
		map->surface_count = 0;
		for (int index = 0; index < BTREMU_RENDER_MAX_SURFACES; index++) {
			map->surfaces[index].x = 0;
			map->surfaces[index].y = 0;
			map->surfaces[index].width = 0;
			map->surfaces[index].height = 0;
			map->surfaces[index].native_width = 0;
			map->surfaces[index].native_height = 0;
			map->surfaces[index].rotation = 0;
			map->surfaces[index].origin = BTREMU_RENDER_ORIGIN_TOP_LEFT;
		}
	}


void RendererPointerContract_clearResult(struct BtrEmuRenderPointerResult* result) {
		if (result == NULL) { return; }
		result->abi = (unsigned int)BTREMU_RENDER_ABI_GL;
		result->struct_size = (unsigned int)sizeof(struct BtrEmuRenderPointerResult);
		result->frame_id = 0ULL;
		result->surface_index = -1;
		result->native_width = 0;
		result->native_height = 0;
		result->rotation = 0;
		result->origin = BTREMU_RENDER_ORIGIN_TOP_LEFT;
		result->clamped = 0;
		result->normalized_x = 0.0f;
		result->normalized_y = 0.0f;
		result->native_x = 0.0f;
		result->native_y = 0.0f;
	}


void RendererPointerContract_publish(struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, struct BtrEmuRenderPointerMap* map) {
		RendererPointerContract_clearMap(map);
		if (frame == NULL || geometry == NULL || map == NULL || geometry->lane_count < 1 || geometry->lane_count > BTREMU_RENDER_MAX_SURFACES) { return; }
		map->frame_id = frame->frame_id;
		map->framebuffer_width = frame->framebuffer_width;
		map->framebuffer_height = frame->framebuffer_height;
		map->surface_count = geometry->lane_count;
		for (int index = 0; index < geometry->lane_count; index++) {
			struct RendererLaneGeometry* lane = &geometry->lanes[index];
			struct BtrEmuRenderPointerSurface* surface = &map->surfaces[index];
			surface->x = lane->output_x;
			surface->y = lane->output_y;
			surface->width = lane->output_width;
			surface->height = lane->output_height;
			surface->native_width = lane->native_width;
			surface->native_height = lane->native_height;
			surface->rotation = lane->rotation;
			surface->origin = lane->origin;
		}
	}


bool RendererPointerContract_validMap(struct BtrEmuRenderPointerMap* map) {
		if (map == NULL || map->abi != (unsigned int)BTREMU_RENDER_ABI_GL || map->struct_size < (unsigned int)sizeof(struct BtrEmuRenderPointerMap) || map->frame_id == 0ULL || map->framebuffer_width < 1 || map->framebuffer_height < 1 || map->surface_count < 1 || map->surface_count > BTREMU_RENDER_MAX_SURFACES) {
			return false;
		}
		for (int index = 0; index < map->surface_count; index++) {
			struct BtrEmuRenderPointerSurface* surface = &map->surfaces[index];
			if (surface->x < 0 || surface->y < 0 || surface->width < 1 || surface->height < 1 || surface->native_width < 1 || surface->native_height < 1 || surface->x + surface->width > map->framebuffer_width || surface->y + surface->height > map->framebuffer_height || !RendererFrameContract_validRotation(surface->rotation) || (surface->origin != BTREMU_RENDER_ORIGIN_BOTTOM_LEFT && surface->origin != BTREMU_RENDER_ORIGIN_TOP_LEFT)) {
				return false;
			}
		}
		return true;
	}


bool RendererPointerContract_validQuery(struct BtrEmuRenderPointerQuery* query) { return query != NULL && query->abi == (unsigned int)BTREMU_RENDER_ABI_GL && query->struct_size >= (unsigned int)sizeof(struct BtrEmuRenderPointerQuery) && query->viewport_width > 0 && query->viewport_height > 0 && query->x >= 0.0f && query->y >= 0.0f && query->x <= (float)query->viewport_width && query->y <= (float)query->viewport_height && query->surface_index >= -1 && query->surface_index < BTREMU_RENDER_MAX_SURFACES && (query->clamp == 0 || query->clamp == 1) && (query->clamp == 0 || query->surface_index >= 0) && (query->origin == BTREMU_RENDER_ORIGIN_BOTTOM_LEFT || query->origin == BTREMU_RENDER_ORIGIN_TOP_LEFT); }


bool RendererPointerContract_inside(struct BtrEmuRenderPointerSurface* surface, float x, float y) { return surface != NULL && x >= (float)surface->x && y >= (float)surface->y && x <= (float)(surface->x + surface->width) && y <= (float)(surface->y + surface->height); }


int RendererPointerContract_map(struct BtrEmuRenderPointerMap* map, struct BtrEmuRenderPointerQuery* query, struct BtrEmuRenderPointerResult* result) {
		RendererPointerContract_clearResult(result);
		if (result == NULL || !RendererPointerContract_validQuery(query)) {
			return BTREMU_RENDER_POINTER_INVALID;
		}
		if (!RendererPointerContract_validMap(map)) {
			return BTREMU_RENDER_POINTER_UNAVAILABLE;
		}
		if (query->frame_id != 0ULL && query->frame_id != map->frame_id) {
			return BTREMU_RENDER_POINTER_STALE;
		}
		if (query->surface_index >= map->surface_count) {
			return BTREMU_RENDER_POINTER_INVALID;
		}

		float framebufferX = query->x * (float)map->framebuffer_width / (float)query->viewport_width;
		float vertical = query->y * (float)map->framebuffer_height / (float)query->viewport_height;
		float framebufferY = query->origin == BTREMU_RENDER_ORIGIN_TOP_LEFT ? (float)map->framebuffer_height - vertical : vertical;
		int first = query->surface_index >= 0 ? query->surface_index : 0;
		int last = query->surface_index >= 0 ? query->surface_index + 1 : map->surface_count;
		for (int index = first; index < last; index++) {
			struct BtrEmuRenderPointerSurface* surface = &map->surfaces[index];
			bool contained = RendererPointerContract_inside(surface, framebufferX, framebufferY);
			if (!contained && query->clamp == 0) { continue; }
			float mappedX = framebufferX;
			float mappedY = framebufferY;
			if (!contained) {
				if (mappedX < (float)surface->x) {
					mappedX = (float)surface->x;
				} else if (mappedX > (float)(surface->x + surface->width)) {
					mappedX = (float)(surface->x + surface->width);
				}
				if (mappedY < (float)surface->y) {
					mappedY = (float)surface->y;
				} else if (mappedY > (float)(surface->y + surface->height)) {
					mappedY = (float)(surface->y + surface->height);
				}
			}
			float displayX = RendererPointerContract_unit((mappedX - (float)surface->x) / (float)surface->width);
			float displayY = RendererPointerContract_unit(1.0f - (mappedY - (float)surface->y) / (float)surface->height);
			float semanticX = displayX;
			float semanticY = displayY;
			if (surface->rotation == 90) {
				semanticX = displayY;
				semanticY = 1.0f - displayX;
			} else if (surface->rotation == 180) {
				semanticX = 1.0f - displayX;
				semanticY = 1.0f - displayY;
			} else if (surface->rotation == 270) {
				semanticX = 1.0f - displayY;
				semanticY = displayX;
			}
			float nativeY = surface->origin == BTREMU_RENDER_ORIGIN_TOP_LEFT ? semanticY : 1.0f - semanticY;
			result->frame_id = map->frame_id;
			result->surface_index = index;
			result->native_width = surface->native_width;
			result->native_height = surface->native_height;
			result->rotation = surface->rotation;
			result->origin = surface->origin;
			result->clamped = contained ? 0 : 1;
			result->normalized_x = RendererPointerContract_unit(semanticX);
			result->normalized_y = RendererPointerContract_unit(nativeY);
			result->native_x = result->normalized_x * (float)(surface->native_width - 1);
			result->native_y = result->normalized_y * (float)(surface->native_height - 1);
			return BTREMU_RENDER_POINTER_MAPPED;
		}
		result->frame_id = map->frame_id;
		return BTREMU_RENDER_POINTER_OUTSIDE;
	}




void RendererPhaseOwnership_clear(struct BtrEmuRenderPendingFrame* pending) {
		if (pending == NULL) { return; }
		pending->valid = 0;
		pending->frame_id = 0;
		pending->context_generation = 0ULL;
		pending->framebuffer = 0;
		pending->color_buffer = 0;
		pending->framebuffer_width = 0;
		pending->framebuffer_height = 0;
		pending->presentation_aspect = 0.0f;
		pending->layout_variant = 0;
	}


void RendererPhaseOwnership_acceptGame(struct BtrEmuRenderPendingFrame* pending, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration) {
		if (pending == NULL || frame == NULL || contextGeneration == 0ULL) {
			RendererPhaseOwnership_clear(pending);
			return;
		}
		pending->valid = 1;
		pending->frame_id = frame->frame_id;
		pending->context_generation = contextGeneration;
		pending->framebuffer = frame->framebuffer;
		pending->color_buffer = frame->color_buffer;
		pending->framebuffer_width = frame->framebuffer_width;
		pending->framebuffer_height = frame->framebuffer_height;
		pending->presentation_aspect = frame->presentation_aspect;
		pending->layout_variant = frame->layout_variant;
	}


bool RendererPhaseOwnership_matchesPost(struct BtrEmuRenderPendingFrame* pending, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration) { return pending != NULL && frame != NULL && pending->valid != 0 && contextGeneration != 0ULL && pending->context_generation == contextGeneration && pending->frame_id == frame->frame_id && pending->framebuffer == frame->framebuffer && pending->color_buffer == frame->color_buffer && pending->framebuffer_width == frame->framebuffer_width && pending->framebuffer_height == frame->framebuffer_height && pending->presentation_aspect == frame->presentation_aspect && pending->layout_variant == frame->layout_variant; }


