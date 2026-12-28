// Where a fixed bezel's canvas lands on the screen: contained, covered when the scene asks for it and its
// openings stay on screen, then sized by the Fit state (M16 item 5). Game: the picture at the largest whole step
// the screen holds, the bezel round it cropped. Bezel: the whole bezel on screen (a device's or a TV's own
// silhouette, never the plate's transparent margin or the room behind the TV; up to 1% of it may leave the screen,
// the owner's bezel rule of 2026-07-07) with the picture at the largest whole step that allows it. Their two
// non-integer states take the same rule without the whole step: the picture as large as the display holds at its
// aspect, or the whole bezel as large as the display holds. A TV room's picture is centred down the screen in every
// state, the room carried on past its edges, so a 448-line PS2 stands as centred as a 240-line PS1. The set is sized
// for the system's nominal lines, never the frame's own height, so it holds still when a game changes resolution
// (RendererNominalFrame places that picture inside it). Integer pictures
// land on whole pixels, every native pixel k by k. Pure arithmetic over the renderer's records, no GL, so the
// contracts place a package exactly as the compositor does.

/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererCanvasRect;
struct RendererNormalizedHole;
struct RendererVariantConfig;
/* BTREMU_PROTOS */
void RendererPlacement_canvas(struct BtrEmuRenderFrameGl* frame, struct RendererVariantConfig* variant, int placement, float aspect, int areaWidth, int areaHeight, int sourceWidth, int sourceHeight, struct RendererCanvasRect* canvas);
bool RendererPlacement_carried(struct RendererVariantConfig* variant);
void RendererPlacement_place(struct BtrEmuRenderFrameGl* frame, struct RendererVariantConfig* variant, int placement, float aspect, int areaWidth, int areaHeight, struct RendererCanvasRect* canvas);
float RendererPlacement_wholeStep(bool whole, float most, float fits);
void RendererPlacement_wholeCorner(struct RendererNormalizedHole* image, float height, float shown, struct RendererCanvasRect* canvas);
float RendererPlacement_room(struct RendererVariantConfig* variant, struct RendererNormalizedHole* image, struct RendererCanvasRect* canvas, int areaWidth, int areaHeight, float slack);
float RendererPlacement_shellRoom(struct RendererNormalizedHole* shell, struct RendererCanvasRect* canvas, int areaWidth, int areaHeight);
bool RendererPlacement_bodyStays(struct RendererNormalizedHole* body, struct RendererNormalizedHole* image, struct RendererCanvasRect* canvas, float grow, int areaWidth, int areaHeight, float slack);
float RendererPlacement_wholePixels(float shift);
void RendererPlacement_coverKeepingTubes(struct BtrEmuRenderFrameGl* frame, struct RendererVariantConfig* variant, int areaWidth, int areaHeight, struct RendererCanvasRect* canvas);

void RendererPlacement_canvas(struct BtrEmuRenderFrameGl* frame, struct RendererVariantConfig* variant, int placement, float aspect, int areaWidth, int areaHeight, int sourceWidth, int sourceHeight, struct RendererCanvasRect* canvas) {  // SOURCE: the layered canvas, else the art plate
		RendererCompositionContract_contain(areaWidth, areaHeight, sourceWidth, sourceHeight, canvas);
		bool layered = variant->layer_count > 0 && variant->canvas_width > 0;
		if (layered && variant->canvas_cover != 0) { RendererPlacement_coverKeepingTubes(frame, variant, areaWidth, areaHeight, canvas); }
		bool onePicture = frame->surface_count == 1 && (variant->screens[0].image.set != 0 || variant->screens[0].tube.set != 0);
		if (onePicture) { RendererPlacement_place(frame, variant, placement, aspect, areaWidth, areaHeight, canvas); }
	}


bool RendererPlacement_carried(struct RendererVariantConfig* variant) {  // a scene whose room carries on past its edges (a layer line ending |1)
		for (int index = 0; index < variant->layer_count && index < 8; index++) { if (variant->layers[index].room != 0) { return true; } }
		return false;
	}


void RendererPlacement_place(struct BtrEmuRenderFrameGl* frame, struct RendererVariantConfig* variant, int placement, float aspect, int areaWidth, int areaHeight, struct RendererCanvasRect* canvas) {  // the picture at the Fit state's size, the canvas round it
		struct RendererScreenConfig* screen = &variant->screens[0];
		struct RendererNormalizedHole area = screen->image;  // the calibrated picture rectangle, else the opening less its inset, as placeInTube fits the game
		if (area.set == 0) {
			float tubeWidth = screen->tube.width * canvas->width;
			float tubeHeight = screen->tube.height * canvas->height;
			float inset = screen->inset * (tubeWidth < tubeHeight ? tubeWidth : tubeHeight);
			area.x = screen->tube.x + inset / canvas->width;
			area.y = screen->tube.y + inset / canvas->height;
			area.width = screen->tube.width - 2.0f * inset / canvas->width;
			area.height = screen->tube.height - 2.0f * inset / canvas->height;
		}
		struct RendererNormalizedHole* image = &area;
		if (image->width <= 0.0f || image->height <= 0.0f) { return; }
		float pictureWidth = image->width * canvas->width;
		float pictureHeight = image->height * canvas->height;
		float shown = aspect > 0.01f ? aspect : pictureWidth / pictureHeight;
		if (pictureWidth / pictureHeight > shown) { pictureWidth = pictureHeight * shown; } else { pictureHeight = pictureWidth / shown; }  // the game inside its rectangle
		float native = variant->nominal_lines > 0 ? (float)variant->nominal_lines : (float)frame->surfaces[0].native_height;  // the system's nominal lines (RendererNominalFrame): a set never moves when the game's own height changes; undeclared, the height the emulator reports
		if (native < 1.0f || pictureHeight < 1.0f) { return; }
		bool carried = RendererPlacement_carried(variant);
		bool game = RendererConfiguration_pictureFirst(placement);
		bool whole = RendererConfiguration_wholeSteps(placement);
		struct RendererNormalizedHole* shell = &variant->canvas_shell;
		float down = (float)areaHeight / native;
		float across = (float)areaWidth / (native * shown);
		float fits = down < across ? down : across;  // the largest the screen holds the picture at
		float most = fits;  // game: the largest the screen holds
		if (!game) { most = pictureHeight * RendererPlacement_room(variant, image, canvas, areaWidth, areaHeight, 0.01f) / native; }  // bezel: the largest that keeps the whole bezel on screen, 1% of it allowed past the edges, whole step or not
		float steps = RendererPlacement_wholeStep(whole, most, fits);
		float grow = steps * native / pictureHeight;
		float centerX = canvas->x + (image->x + image->width * 0.5f) * canvas->width;
		float centerY = canvas->y + (1.0f - image->y - image->height * 0.5f) * canvas->height;  // pixel rows count up from the bottom
		float anchorX = game ? (float)areaWidth * 0.5f : canvas->x + canvas->width * 0.5f + (centerX - canvas->x - canvas->width * 0.5f) * grow;
		float anchorY = game || carried ? (float)areaHeight * 0.5f : canvas->y + canvas->height * 0.5f + (centerY - canvas->y - canvas->height * 0.5f) * grow;
		canvas->x = anchorX - (centerX - canvas->x) * grow;  // game centres the picture, bezel keeps the canvas centred; a TV room centres its picture down the screen, its wall and table carried on past the canvas (roomPlate), never a black bar
		canvas->y = anchorY - (centerY - canvas->y) * grow;
		canvas->width = canvas->width * grow;
		canvas->height = canvas->height * grow;
		if (!game && !carried && shell->set != 0) {  // bezel on a device: its silhouette centred on the screen, whatever margin its plate carries
			canvas->x = (float)areaWidth * 0.5f - (shell->x + shell->width * 0.5f) * canvas->width;
			canvas->y = (float)areaHeight * 0.5f - (1.0f - shell->y - shell->height * 0.5f) * canvas->height;
		}
		if (game && !carried) {  // on an axis a device's whole shell fits, the shell is centred so the backdrop shows evenly (a device whose screen sits above its middle); a whole-pixel shift keeps the picture on the grid; a TV room keeps its picture centred, the room carried on
			if (canvas->width <= (float)areaWidth) { canvas->x = canvas->x + RendererPlacement_wholePixels(((float)areaWidth - canvas->width) * 0.5f - canvas->x); }
			if (canvas->height <= (float)areaHeight) { canvas->y = canvas->y + RendererPlacement_wholePixels(((float)areaHeight - canvas->height) * 0.5f - canvas->y); }
		}
		RendererPlacement_wholeCorner(image, steps * native, shown, canvas);
	}


float RendererPlacement_wholeStep(bool whole, float most, float fits) {  // a Fit state's step: the non-integer states take MOST as it is; an integer state the largest whole step under it, and where the whole bezel needs less than 1x (a 16:9 picture on a 4:3 TV) 1x with the bezel cut by the screen while the picture itself fits (FITS, as the retired fit drew it), never a downscaled whole state; only a picture larger than the screen at 1x (PPSSPP's internal resolution set for a bigger display) falls back to MOST, never an overflow
		if (!whole) { return most; }
		if (most >= 1.0f) { return (float)(int)most; }
		return fits >= 1.0f ? 1.0f : most;
	}


void RendererPlacement_wholeCorner(struct RendererNormalizedHole* image, float height, float shown, struct RendererCanvasRect* canvas) {  // the picture's corner on a whole pixel: a device's rounded rectangle, or a TV's picture, is then exactly the step, every native pixel k by k on any screen
		float left = canvas->x + (image->x + image->width * 0.5f) * canvas->width - height * shown * 0.5f;
		float bottom = canvas->y + (1.0f - image->y - image->height * 0.5f) * canvas->height - height * 0.5f;
		canvas->x = canvas->x + RendererPlacement_wholePixels(left) - left;
		canvas->y = canvas->y + RendererPlacement_wholePixels(bottom) - bottom;
	}


float RendererPlacement_room(struct RendererVariantConfig* variant, struct RendererNormalizedHole* image, struct RendererCanvasRect* canvas, int areaWidth, int areaHeight, float slack) {  // how far the contained canvas may grow keeping its bezel on screen, SLACK of it allowed past the edges
		struct RendererNormalizedHole* shell = &variant->canvas_shell;
		if (!RendererPlacement_carried(variant) || shell->set == 0) { return RendererPlacement_shellRoom(shell, canvas, areaWidth, areaHeight) * (1.0f + slack); }  // a device's silhouette centred, else the whole plate
		float low = 0.0f;
		float high = 64.0f;
		for (int pass = 0; pass < 40; pass++) {  // a TV's body round a picture centred down the screen: the largest growth it stays on screen for
			float middle = (low + high) * 0.5f;
			if (RendererPlacement_bodyStays(shell, image, canvas, middle, areaWidth, areaHeight, slack)) { low = middle; } else { high = middle; }
		}
		return low;
	}


float RendererPlacement_shellRoom(struct RendererNormalizedHole* shell, struct RendererCanvasRect* canvas, int areaWidth, int areaHeight) {  // how far the contained canvas may grow before its shell meets the screen's edge; 1 when the canvas is all plate
		if (shell->set == 0 || canvas->width <= 0.0f || canvas->height <= 0.0f) { return 1.0f; }
		float across = (float)areaWidth / (shell->width * canvas->width);
		float down = (float)areaHeight / (shell->height * canvas->height);
		return across < down ? across : down;
	}


bool RendererPlacement_bodyStays(struct RendererNormalizedHole* body, struct RendererNormalizedHole* image, struct RendererCanvasRect* canvas, float grow, int areaWidth, int areaHeight, float slack) {  // a TV room grown by GROW, the canvas centred across and its picture (IMAGE) centred down the screen: the TV's body on screen, SLACK of it allowed past the edges
		float width = canvas->width * grow;
		float height = canvas->height * grow;
		float left = canvas->x + canvas->width * 0.5f + (body->x - 0.5f) * width;
		float right = left + body->width * width;
		float top = (float)areaHeight * 0.5f - (image->y + image->height * 0.5f - body->y) * height;  // rows from the top, the picture centre on the screen centre
		float bottom = top + body->height * height;
		float overAcross = (left < 0.0f ? -left : 0.0f) + (right > (float)areaWidth ? right - (float)areaWidth : 0.0f);
		float overDown = (top < 0.0f ? -top : 0.0f) + (bottom > (float)areaHeight ? bottom - (float)areaHeight : 0.0f);
		return overAcross <= slack * body->width * width + 0.5f && overDown <= slack * body->height * height + 0.5f;
	}


float RendererPlacement_wholePixels(float shift) {  // rounded half away from zero
		return shift >= 0.0f ? (float)(int)(shift + 0.5f) : -(float)(int)(0.5f - shift);
	}


void RendererPlacement_coverKeepingTubes(struct BtrEmuRenderFrameGl* frame, struct RendererVariantConfig* variant, int areaWidth, int areaHeight, struct RendererCanvasRect* canvas) {  // scale the canvas to fill the area; keep contain if a tube would leave it
		if (canvas->width <= 0.0f || canvas->height <= 0.0f) { return; }
		float horizontal = (float)areaWidth / canvas->width;
		float vertical = (float)areaHeight / canvas->height;
		float grow = horizontal > vertical ? horizontal : vertical;
		float width = canvas->width * grow;
		float height = canvas->height * grow;
		float coveredX = ((float)areaWidth - width) * 0.5f;
		float coveredY = ((float)areaHeight - height) * 0.5f;
		for (int index = 0; index < frame->surface_count && index < 2; index++) {
			struct RendererNormalizedHole* tube = &variant->screens[index].tube;
			float left = coveredX + tube->x * width;
			float top = coveredY + tube->y * height;
			if (left < 0.0f || top < 0.0f || left + tube->width * width > (float)areaWidth || top + tube->height * height > (float)areaHeight) { return; }
		}
		canvas->x = coveredX;
		canvas->y = coveredY;
		canvas->width = width;
		canvas->height = height;
	}


