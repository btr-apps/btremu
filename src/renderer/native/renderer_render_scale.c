#ifdef BTREMU_USE_BTRC_MATH
#include "BtrEmuRenderer.h"
#endif
// The render scale as the renderer sees it: how many times its native size the emulator renders
// (BTREMU_RENDER_SCALE, 1 when unset) and whether its frames report the scaled picture's size
// (BTREMU_RENDER_SURFACE_SCALED=1: RetroArch's single-screen cores, PCSX2's hook). A scaled frame's
// reported size is brought back to the game's own before anything crops or places it, so the whole
// steps stay steps of the native picture. Above native the lane keeps the picture as the emulator
// drew it (its scaled size) beside the native one: every shader reads native lines (scanlines, masks
// and LCD cells are drawn per game pixel), now a box average of the larger render, and with no
// shader the game pass draws the larger picture itself. No GL, so the contracts check the arithmetic.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct RendererRenderScale {
	int scale;  // 1 native, 2, 3: what the emulator renders at now
	int frames_scaled;  // 1 when the producer reports the scaled picture's size as the native one
};


/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererLaneGeometry;
struct RendererRenderScale;
/* BTREMU_PROTOS */
int RendererRenderScaling_clamped(int value);
void RendererRenderScaling_load(struct RendererRenderScale* scale);
int RendererRenderScaling_divided(int size, int scale);
void RendererRenderScaling_normalize(struct BtrEmuRenderFrameGl* frame, struct RendererRenderScale* scale);
void RendererRenderScaling_apply(struct BtrEmuRenderFrameGl* frame, struct RendererRenderScale* scale, int live);
bool RendererRenderScaling_keeps(struct RendererLaneGeometry* lane);
unsigned int RendererRenderScaling_picture(struct RendererLaneGeometry* lane, unsigned int kept, unsigned int native);
float RendererRenderScaling_factor(int sourceWidth, int sourceHeight, int nativeWidth, int nativeHeight, int scale);
void RendererRenderScaling_scaled(struct RendererLaneGeometry* lane, int scale);
int RendererRenderScaling_level(struct RendererLaneGeometry* lane);
int RendererRenderScaling_levelSize(int size, int level);

int RendererRenderScaling_clamped(int value) {
#ifdef BTREMU_USE_BTRC_MATH
	return btremu_render_scale_clamped(value);
#else
	return value < 1 ? 1 : (value > 8 ? 8 : value);
#endif
}


void RendererRenderScaling_load(struct RendererRenderScale* scale) {  // from the launch's environment
		if (scale == NULL) { return; }
		char* value = getenv("BTREMU_RENDER_SCALE");
		scale->scale = RendererRenderScaling_clamped(value == NULL ? 1 : atoi(value));
		char* scaled = getenv("BTREMU_RENDER_SURFACE_SCALED");
		scale->frames_scaled = scaled != NULL && strcmp(scaled, "1") == 0 ? 1 : 0;
	}


int RendererRenderScaling_divided(int size, int scale) {
#ifdef BTREMU_USE_BTRC_MATH
	return btremu_render_scale_divided(size, scale);
#else
	int native = (size + scale / 2) / scale;
	return native < 1 ? 1 : native;
#endif
}


void RendererRenderScaling_normalize(struct BtrEmuRenderFrameGl* frame, struct RendererRenderScale* scale) {  // once per frame, before the crop: a scaled frame's size back to the game's
		if (frame == NULL || scale == NULL || scale->frames_scaled == 0 || scale->scale < 2) { return; }
		for (int index = 0; index < frame->surface_count && index < 2; index++) {
			struct BtrEmuRenderSurfaceGl* surface = &frame->surfaces[index];
			surface->native_width = RendererRenderScaling_divided(surface->native_width, scale->scale);
			surface->native_height = RendererRenderScaling_divided(surface->native_height, scale->scale);
		}
	}


void RendererRenderScaling_apply(struct BtrEmuRenderFrameGl* frame, struct RendererRenderScale* scale, int live) {  // the game phase, before the crop: a scale the emulator switched to live (LIVE, Dolphin's own Increase IR and Decrease IR) replaces the launch's, then a scaled frame's size goes back to the game's
		if (scale == NULL) { return; }
		if (live > 0) { scale->scale = RendererRenderScaling_clamped(live); }
		RendererRenderScaling_normalize(frame, scale);
	}


bool RendererRenderScaling_keeps(struct RendererLaneGeometry* lane) { return lane != NULL && lane->scaled_width > 0; }
  // the lane carries a picture above native beside the native one

unsigned int RendererRenderScaling_picture(struct RendererLaneGeometry* lane, unsigned int kept, unsigned int native) {  // what an unshaded lane draws and mirrors: the picture kept above native, else the native one
		return RendererRenderScaling_keeps(lane) ? kept : native;
	}


float RendererRenderScaling_factor(int sourceWidth, int sourceHeight, int nativeWidth, int nativeHeight, int scale) {  // game pixels' worth of picture per game pixel kept: the scale, never more than the frame carries
		if (scale < 2 || nativeWidth < 1 || nativeHeight < 1) { return 1.0f; }
		float across = (float)sourceWidth / (float)nativeWidth;
		float down = (float)sourceHeight / (float)nativeHeight;
		float carried = across < down ? across : down;
		float kept = carried < (float)scale ? carried : (float)scale;
		return kept > 1.0f ? kept : 1.0f;
	}


void RendererRenderScaling_scaled(struct RendererLaneGeometry* lane, int scale) {  // the lane's kept picture; zero where native is all there is
		if (lane == NULL) { return; }
		lane->scaled_width = 0;
		lane->scaled_height = 0;
		if (lane->rotation != 0) { return; }  // no rotated screen renders above native
		float kept = RendererRenderScaling_factor(lane->source_width, lane->source_height, lane->native_width, lane->native_height, scale);
		if (kept < 1.05f) { return; }  // within a twentieth of native: the native picture holds it
		lane->scaled_width = (int)((float)lane->native_width * kept + 0.5f);
		lane->scaled_height = (int)((float)lane->native_height * kept + 0.5f);
	}


int RendererRenderScaling_level(struct RendererLaneGeometry* lane) {  // the kept picture's last mip still at least native: each level a 2x2 box average
		if (lane == NULL) { return 0; }
		int level = 0;
		int width = lane->scaled_width;
		int height = lane->scaled_height;
		while (width / 2 >= lane->native_width && height / 2 >= lane->native_height && level < 8) {
			width = width / 2;
			height = height / 2;
			level++;
		}
		return level;
	}


int RendererRenderScaling_levelSize(int size, int level) {  // a mip level's size, as GL allocates it
		int result = size >> level;
		return result < 1 ? 1 : result;
	}


