/* ISO C11 contract tests for libbtremurenderer's GL-free core and pure-BTRC BtrEmuRenderer math. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "btremu_cursor_cache.h"
#include "btremu_snapshot.h"
#include "shm_record_ring.h"

#include "action_abi.c"
#include "variant_keys.c"
#include "renderer_abi.c"
#include "renderer_layout.c"
#include "renderer_variants.c"
#include "renderer_surface_crop.c"
#include "renderer_config_screen.c"
#include "renderer_nominal_frame.c"
#include "renderer_render_scale.c"
#include "renderer_config.c"
#include "renderer_placement.c"
#include "renderer_mirror.c"
#include "renderer_dual_shell.c"
#include "renderer_room_light.c"
#include "renderer_scanline_pitch.c"
#include "renderer_cursor.c"
#include "renderer_frame_timing.c"
#include "renderer_players.c"
#include "renderer_menu.c"
#include "renderer_menu_raster.c"
#include "renderer_live_switch.c"
#include "renderer_passthrough.c"
#include "cursor_policy.c"
#include "preload/btremu_frame_layout.c"

static int g_checks = 0;
static int g_failures = 0;

static void check(bool condition, const char *label) {
	g_checks += 1;
	if (!condition) {
		g_failures += 1;
		fprintf(stderr, "FAIL: %s\n", label);
	}
}

static bool near_f(float a, float b, float eps) {
	return fabsf(a - b) <= eps;
}

static void test_btrc_math_and_cursor(void) {
	check(RendererCursor_scale(400) == 1 && RendererCursor_scale(800) == 2 && RendererCursor_scale(2160) == 5 && RendererCursor_scale(9999) == 8,
		"cursor scale matches BtrEmuRenderer.CursorShape across resolutions");
	check(RendererCursor_hotspot(1) == 7 && RendererCursor_hotspot(2) == 15 && RendererCursor_hotspot(3) == 22,
		"cursor hotspot matches hotspot * scale + scale / 2");

	unsigned char pixels[15 * 15 * 4];
	memset(pixels, 0, sizeof(pixels));
	RendererCursor_raster(pixels);
	const unsigned char *center = pixels + (7 * 15 + 7) * 4;
	const unsigned char *arm = pixels + (7 * 15 + 2) * 4;
	const unsigned char *outline = pixels + (0 * 15 + 7) * 4;
	check(center[3] == 0 && arm[0] == 255 && arm[3] == 255 && outline[0] == 0 && outline[3] == 255,
		"cursor raster leaves center clear, arms white opaque, outline black opaque");

	struct RendererCursorState state;
	memset(&state, 0, sizeof(state));
	struct BtrEmuRenderCursorGl sample;
	memset(&sample, 0, sizeof(sample));
	sample.visible = 1;
	sample.x = 100;
	sample.y = 200;
	check(!RendererCursor_update(&state, &sample, 1000LL), "first polled non-pressed pointer sample stays hidden");
	sample.x = 105;
	check(RendererCursor_update(&state, &sample, 1100LL), "pointer motion reveals cursor");
	check(RendererCursor_changed(&state, true) && !RendererCursor_changed(&state, true), "cursor changed fires once per visibility edge");
	check(!RendererCursor_update(&state, &sample, 1100LL + BTREMU_RENDER_CURSOR_IDLE_MS + 1LL), "cursor hides after idle timeout");
	sample.visible = 2;
	memset(&state, 0, sizeof(state));
	check(RendererCursor_update(&state, &sample, 5000LL), "event-driven sample (visible=2) shows on first event");

	check(RendererRenderScaling_clamped(0) == 1 && RendererRenderScaling_clamped(3) == 3 && RendererRenderScaling_clamped(99) == 8,
		"render scale clamps to 1..8");
	check(RendererRenderScaling_divided(640, 2) == 320 && RendererRenderScaling_divided(480, 2) == 240 && RendererRenderScaling_divided(1, 4) == 1,
		"render scale divided rounds back to native pixels with minimum 1");
	check(near_f(RendererRenderScaling_factor(1280, 960, 640, 480, 3), 2.0f, 0.001f)
		&& near_f(RendererRenderScaling_factor(1920, 1440, 640, 480, 2), 2.0f, 0.001f)
		&& near_f(RendererRenderScaling_factor(640, 480, 640, 480, 2), 1.0f, 0.001f),
		"render scale factor bounds kept factor by both source and requested scale");
	check(RendererRenderScaling_levelSize(1024, 0) == 1024 && RendererRenderScaling_levelSize(1024, 2) == 256 && RendererRenderScaling_levelSize(4, 10) == 1,
		"render scale mip level size computes max(1, size >> level)");

	check(RendererScanlinePitch_divider(240, 720) == 0.0f && RendererScanlinePitch_rows(240, 720) == 3,
		"scanline pitch divider is 0 at exact 3x integer multiple");
	check(RendererScanlinePitch_divider(240, 800) > 0.0f && RendererScanlinePitch_rows(240, 800) == 3,
		"scanline pitch divider is non-zero at fractional 800/240 scale");
	check(RendererScanlinePitch_rows(240, 100) == 1, "scanline pitch rows floors at 1");
}

static void test_lock_free_primitives(void) {
	/* G13: lock-free atomic cursor cache */
	struct BtrEmuCursorCache cache;
	btremu_cursor_cache_reset(&cache);
	int dummyA = 1;
	int dummyB = 2;
	void *resolved = NULL;
	check(btremu_cursor_symbol_resolved(&cache, 0, &resolved) == 0, "G13: unresolved symbol slot reports 0");
	btremu_cursor_symbol_publish(&cache, 0, NULL);
	check(btremu_cursor_symbol_resolved(&cache, 0, &resolved) == 1 && resolved == NULL, "G13: absent symbol sentinel caches NULL");
	btremu_cursor_symbol_publish(&cache, 1, &dummyA);
	check(btremu_cursor_symbol_resolved(&cache, 1, &resolved) == 1 && resolved == &dummyA, "G13: published symbol returns via acquire load");
	check(btremu_cursor_cache_lookup(&cache, &dummyA) == 0UL, "G13: uncached display returns 0");
	check(btremu_cursor_cache_store(&cache, &dummyA, 101UL) == 101UL && btremu_cursor_cache_store(&cache, &dummyB, 202UL) == 202UL,
		"G13: CAS store inserts two Display entries");
	check(btremu_cursor_cache_lookup(&cache, &dummyA) == 101UL && btremu_cursor_cache_lookup(&cache, &dummyB) == 202UL,
		"G13: wait-free lookup returns both cached cursors");
	check(btremu_cursor_cache_store(&cache, &dummyA, 999UL) == 101UL, "G13: duplicate store keeps first published cursor");

	/* Lock-free double-buffered snapshot */
	struct BtrEmuSnapshot snap;
	memset(&snap, 0, sizeof(snap));
	struct { uint64_t a; uint64_t b; int tag; } in = { 0x1122334455667788ULL, 0xAABBCCDDEEFF0011ULL, 42 }, out;
	memset(&out, 0, sizeof(out));
	check(btremu_snapshot_read(&snap, &out, sizeof(out)) == 0, "empty snapshot read returns 0");
	btremu_snapshot_publish(&snap, &in, sizeof(in));
	check(btremu_snapshot_read(&snap, &out, sizeof(out)) == 1 && out.a == in.a && out.b == in.b && out.tag == 42,
		"snapshot publish/read round-trips payload");
	in.tag = 99;
	btremu_snapshot_publish(&snap, &in, sizeof(in));
	check(btremu_snapshot_read(&snap, &out, sizeof(out)) == 1 && out.tag == 99, "second snapshot publish updates readers");

	/* Shared-memory action record ring (writer create/write, reader open/read, lap overflow, epoch reset) */
	char ringPath[] = "/tmp/btremu-ring-test-XXXXXX";
	int ringFd = mkstemp(ringPath);
	check(ringFd >= 0, "created temp path for action ring test");
	if (ringFd >= 0) {
		close(ringFd);
		struct BtrEmuShmRecordRing writer, reader;
		check(btremu_shm_record_ring_create(&writer, ringPath, 4u, (uint32_t)sizeof(struct BtrEmuActionRecord)) == 1,
			"action ring create maps writer");
		check(btremu_shm_record_ring_open(&reader, ringPath, (uint32_t)sizeof(struct BtrEmuActionRecord)) == 1,
			"action ring open maps reader");
		struct BtrEmuActionRecord rec;
		memset(&rec, 0, sizeof(rec));
		for (uint64_t seq = 1u; seq <= 6u; seq++) {
			rec.abi = (unsigned int)RendererActionJournal_abi();
			rec.size = (unsigned int)sizeof(rec);
			rec.sequence = seq;
			rec.action = BtrEmuActions_bezelSelect();
			rec.slot = (int)seq;
			btremu_shm_record_ring_write(&writer, &rec);
		}
		struct BtrEmuActionRecord popped;
		int count = 0;
		uint64_t firstSeq = 0u;
		while (btremu_shm_record_ring_read(&reader, &popped) == 1) {
			if (count == 0) { firstSeq = popped.sequence; }
			count += 1;
		}
		check(count == 4 && firstSeq == 3u && reader.lost == 2u,
			"action ring reads latest 4 records in FIFO order and counts 2 lapped records");
		/* Epoch reset in place: reader automatically resets cursor to 0 on new session */
		check(btremu_shm_record_ring_create(&writer, ringPath, 4u, (uint32_t)sizeof(struct BtrEmuActionRecord)) == 1,
			"action ring reset bumps epoch");
		rec.sequence = 1u;
		rec.slot = 7;
		btremu_shm_record_ring_write(&writer, &rec);
		check(btremu_shm_record_ring_read(&reader, &popped) == 1 && popped.sequence == 1u && popped.slot == 7,
			"action ring reader detects epoch bump and reads new session from start");
		btremu_shm_record_ring_close(&reader);
		btremu_shm_record_ring_close(&writer);
		unlink(ringPath);
	}
}

static void test_action_abi_and_frame_layout(void) {
	int codes[7] = { 83, 84, 85, 86, 87, 88, 89 };
	bool roundTrip = true;
	for (int i = 0; i < 7; i++) {
		const char *id = BtrEmuActions_id(codes[i]);
		if (id == NULL || BtrEmuActions_code(id) != codes[i]) { roundTrip = false; }
	}
	check(roundTrip && BtrEmuActions_rendererOwned(83) && BtrEmuActions_rendererOwned(86) && BtrEmuActions_rendererOwned(88),
		"action ABI codes 83..89 round-trip and mark rendererOwned");

	char label[32];
	BtrEmuSlotLabel_text(label, (int)sizeof(label), 1, 5, 0);
	check(strcmp(label, "SLOT 1") == 0, "slot label formats firstSlot=1 slot 0 as SLOT 1");
	check(BtrEmuCursorPolicy_touchIndex("1") == 1 && BtrEmuCursorPolicy_touchIndex("-1") == -1 && BtrEmuCursorPolicy_touchIndex(NULL) == -1,
		"cursor policy parses non-negative touch index and rejects invalid");
	int vis = 0, cx = 0, cy = 0, cp = 0;
	BtrEmuCursorPolicy_fill(1, true, 120, 240, true, true, 1280, 800, &vis, &cx, &cy, &cp);
	check(vis == 2 && cx == 120 && cy == 240 && cp == 1, "cursor policy fills visible=2 for fresh in-bounds sample");
	BtrEmuCursorPolicy_fill(-1, true, 120, 240, true, true, 1280, 800, &vis, &cx, &cy, &cp);
	check(vis == 0, "cursor policy hides cursor when system has no touch screen");

	struct BtrEmuComposeRect top, bottom;
	BtrEmuFrameLayout_stacked(1280, 800, 400, 240, 320, 240, true, &top, &bottom);
	check(top.x == 440 && top.y == 160 && top.width == 400 && top.height == 240
		&& bottom.x == 480 && bottom.y == 400 && bottom.width == 320 && bottom.height == 240,
		"stacked 1280x800 integer layout centers 3DS screens at 1x");
	BtrEmuFrameLayout_stacked(1280, 800, 400, 240, 320, 240, false, &top, &bottom);
	check(top.x == 307 && top.y == 0 && top.width == 666 && top.height == 400
		&& bottom.x == 374 && bottom.y == 400 && bottom.width == 533 && bottom.height == 400,
		"stacked 1280x800 fitted layout matches Azahar arithmetic");
	BtrEmuFrameLayout_stacked(3024, 1964, 400, 240, 320, 240, true, &top, &bottom);
	check(top.x == 712 && top.y == 22 && top.width == 1600 && top.height == 960
		&& bottom.x == 872 && bottom.y == 982 && bottom.width == 1280 && bottom.height == 960,
		"stacked 3024x1964 integer layout centers 3DS screens at 4x");

	struct BtrEmuComposeRect pspCut;
	float pspAspect = 480.0f / 272.0f;
	BtrEmuFrameLayout_letterboxed(1280, 800, pspAspect, &pspCut);
	int laneWidth = (int)(544.0f * BtrEmuFrameLayout_presentationAspect(pspAspect, &pspCut) + 0.5f);
	check(laneWidth == 960, "PSP 2x lane width stays exact 960 from declared aspect");

	float ex = 0.0f, ey = 0.0f;
	BtrEmuFrameLayout_drawnPoint(&bottom, 0.5f, 0.25f, true, &ex, &ey);
	check(near_f(ex, bottom.x + bottom.width * 0.5f, 0.01f) && near_f(ey, bottom.y + bottom.height * 0.75f, 0.01f),
		"drawnPoint flips bottom-up normalized Y cleanly");

	struct BtrEmuRenderPointerMap map;
	memset(&map, 0, sizeof(map));
	map.abi = BTREMU_RENDER_ABI_GL;
	map.struct_size = (unsigned int)sizeof(map);
	map.frame_id = 7ULL;
	map.framebuffer_width = 1280;
	map.framebuffer_height = 800;
	map.surface_count = 1;
	map.surfaces[0].x = 200;
	map.surfaces[0].y = 100;
	map.surfaces[0].width = 400;
	map.surfaces[0].height = 300;
	map.surfaces[0].native_width = 256;
	map.surfaces[0].native_height = 192;
	map.surfaces[0].origin = BTREMU_RENDER_ORIGIN_BOTTOM_LEFT;
	struct BtrEmuRenderPointerQuery query;
	memset(&query, 0, sizeof(query));
	query.abi = BTREMU_RENDER_ABI_GL;
	query.struct_size = (unsigned int)sizeof(query);
	query.frame_id = 7ULL;
	query.x = 400.0f;
	query.y = 550.0f; /* top-left Y=550 -> bottom-left Y=250 -> middle of [100, 400] */
	query.viewport_width = 1280;
	query.viewport_height = 800;
	query.origin = BTREMU_RENDER_ORIGIN_TOP_LEFT;
	query.surface_index = 0;
	struct BtrEmuRenderPointerResult result;
	memset(&result, 0, sizeof(result));
	result.abi = BTREMU_RENDER_ABI_GL;
	result.struct_size = (unsigned int)sizeof(result);
	check(RendererPointerContract_map(&map, &query, &result) == 1 && near_f(result.normalized_x, 0.5f, 0.01f) && near_f(result.normalized_y, 0.5f, 0.01f),
		"pointer map converts top-left viewport point into surface normalized coordinates");
}

static void test_fit_nominal_crop_and_dual_layout(void) {
	check(RendererConfiguration_placementCode("game") == BTREMU_PLACEMENT_GAME
		&& RendererConfiguration_placementCode("bezel") == BTREMU_PLACEMENT_BEZEL
		&& RendererConfiguration_placementCode("game_fractional") == BTREMU_PLACEMENT_GAME_FRACTIONAL
		&& RendererConfiguration_placementCode("bezel_fractional") == BTREMU_PLACEMENT_BEZEL_FRACTIONAL
		&& RendererConfiguration_placementCode("fit") == BTREMU_PLACEMENT_BEZEL
		&& RendererConfiguration_placementCode(NULL) == BTREMU_PLACEMENT_BEZEL,
		"placementCode maps all 4 Fit states plus legacy fit and NULL");
	check(RendererConfiguration_wholeSteps(BTREMU_PLACEMENT_GAME) && RendererConfiguration_wholeSteps(BTREMU_PLACEMENT_BEZEL)
		&& !RendererConfiguration_wholeSteps(BTREMU_PLACEMENT_GAME_FRACTIONAL) && !RendererConfiguration_wholeSteps(BTREMU_PLACEMENT_BEZEL_FRACTIONAL),
		"wholeSteps distinguishes integer vs fractional Fit states");
	check(RendererConfiguration_pictureFirst(BTREMU_PLACEMENT_GAME) && RendererConfiguration_pictureFirst(BTREMU_PLACEMENT_GAME_FRACTIONAL)
		&& !RendererConfiguration_pictureFirst(BTREMU_PLACEMENT_BEZEL) && !RendererConfiguration_pictureFirst(BTREMU_PLACEMENT_BEZEL_FRACTIONAL),
		"pictureFirst distinguishes game vs bezel Fit states");

	struct RendererSurfaceCrop crop;
	RendererSurfaceCropping_parse(&crop, "4,0,3,3");
	struct RendererSurfaceCrop none;
	RendererSurfaceCropping_parse(&none, NULL);
	check(crop.set == 1 && crop.left == 4 && crop.top == 0 && crop.right == 3 && crop.bottom == 3 && none.set == 0,
		"surface cropping parses N64 4,0,3,3 and ignores NULL");
	check(RendererNominalFrame_lines("320x240", &none) == 240 && RendererNominalFrame_lines("320x240", &crop) == 237
		&& RendererNominalFrame_lines("640x448", &none) == 448,
		"nominal lines deduct declared crop from native height");
	check(RendererNominalFrame_multiple(240, 240) == 1.0f && RendererNominalFrame_multiple(472, 240) == 2.0f
		&& RendererNominalFrame_multiple(478, 240) == 2.0f && RendererNominalFrame_multiple(224, 448) == 0.5f,
		"nominal multiple handles progressive, interlaced, and single-field frames");

	struct RendererPixelRect area = { 0, 0, 1280, 800 }, out;
	RendererNominalFrame_bare(&area, 640, 480, 0, 4.0f / 3.0f, 480, 1, &out);
	check(out.height == 480, "bare Wii on 1280x800 integer Fit stays 480 rows");
	RendererNominalFrame_bare(&area, 640, 480, 0, 4.0f / 3.0f, 480, 0, &out);
	check(out.height == 800, "bare Wii on 1280x800 non-integer Fit fills 800 rows");
	struct RendererPixelRect area1080 = { 0, 0, 1920, 1080 };
	RendererNominalFrame_bare(&area1080, 1280, 720, 0, 16.0f / 9.0f, 720, 1, &out);
	check(out.height == 720, "bare Wii U/Switch docked 1080p integer Fit stays 720 rows");
	RendererNominalFrame_bare(&area1080, 1280, 720, 0, 16.0f / 9.0f, 720, 0, &out);
	check(out.height == 1080, "bare Wii U/Switch docked 1080p non-integer Fit fills 1080 rows");

	int layouts[4] = { BTREMU_LAYOUT_MAIN_RIGHT, BTREMU_LAYOUT_MAIN_LEFT, BTREMU_LAYOUT_SIDE_BY_SIDE, BTREMU_LAYOUT_STACKED };
	bool dualOk = true;
	for (int i = 0; i < 4; i++) {
		struct RendererCompositionGeometry whole, grown;
		memset(&whole, 0, sizeof(whole));
		whole.lane_count = 2;
		whole.lanes[0].native_width = 256;
		whole.lanes[0].native_height = 192;
		whole.lanes[1].native_width = 256;
		whole.lanes[1].native_height = 192;
		grown = whole;
		RendererLayout_computedAt(&whole, layouts[i], 1280, 800, 0, 0.015625f, false);
		RendererLayout_computedAt(&grown, layouts[i], 1280, 800, 0, 0.015625f, true);
		float r0 = (float)grown.lanes[0].output_height / (float)whole.lanes[0].output_height;
		float r1 = (float)grown.lanes[1].output_height / (float)whole.lanes[1].output_height;
		if (r0 < 1.0f || !near_f(r0, r1, 0.02f)) { dualOk = false; }
	}
	check(dualOk, "computed dual layouts grow uniformly from whole-step to display edge");

	struct RendererLayerConfig layers[3];
	int loaded[3] = { 1, 1, 1 };
	memset(layers, 0, sizeof(layers));
	layers[0].blend = 0; layers[0].above = 0; layers[0].opacity = 1.0f;
	layers[1].blend = 2; layers[1].above = 0; layers[1].opacity = 0.8f;
	layers[2].blend = 2; layers[2].above = 1; layers[2].opacity = 0.8f;
	check(RendererRoomLight_layer(layers, 3, loaded) == 1, "room light selects first multiply layer under screens");
}

static void test_menu_rewind_and_live_switch(void) {
	/* G15 startup toast + rewind frameDirection */
	setenv("BTREMU_MENU_STARTUP_TOAST", "SET 60 HZ IN STEAM QAM (90 HZ)", 1);
	struct RendererPostUiState ui;
	memset(&ui, 0, sizeof(ui));
	RendererMenuModel_initialize(&ui);
	unsetenv("BTREMU_MENU_STARTUP_TOAST");
	check(strcmp(ui.toast, "SET 60 HZ IN STEAM QAM (90 HZ)") == 0 && RendererToast_active(&ui, RendererClock_milliseconds()),
		"G15: RendererMenuModel activates BTREMU_MENU_STARTUP_TOAST on startup");

	struct RendererPostUiState post;
	memset(&post, 0, sizeof(post));
	check(RendererToast_frameDirection(&post, 5000LL) == 1, "default librashader frameDirection is +1");
	struct BtrEmuActionRecord rewindRec;
	memset(&rewindRec, 0, sizeof(rewindRec));
	rewindRec.action = BtrEmuActions_speedRewind();
	rewindRec.monotonic_ms = 5000LL;
	RendererMenuModel_apply(&post, &rewindRec, 5000LL);
	check(RendererToast_frameDirection(&post, 5100LL) == -1 && RendererToast_frameDirection(&post, 5300LL) == 1,
		"speed.rewind drives frameDirection to -1 during rewind window then +1");
	free(post.menu_pixels);

	/* Live variant catalog from RAM + staged switch */
	char path[] = "/tmp/btremu-renderer-variants-XXXXXX";
	int fd = mkstemp(path);
	check(fd >= 0, "created temporary variants file for live switch contract");
	if (fd >= 0) {
		const char *content =
			"schema=2\n"
			"system=nds\n"
			"token=tok-123\n"
			"bezels=shell|main_right\n"
			"bezel_labels=SHELL|MAIN RIGHT\n"
			"shaders=lcd|none\n"
			"shader_labels=LCD|NONE\n"
			"placements=game|bezel|game_fractional|bezel_fractional\n"
			"placement_labels=INTEGER GAME|INTEGER BEZEL|NON-INTEGER GAME|NON-INTEGER BEZEL\n"
			"current=0,0,1,0,0\n"
			"[0,0]\n"
			"BTREMU_RENDER_BEZELS=1\n"
			"BTREMU_RENDER_LAYOUT=fixed\n"
			"BTREMU_RENDER_ART=/shell.png\n"
			"[1,0]\n"
			"BTREMU_RENDER_BEZELS=1\n"
			"BTREMU_RENDER_LAYOUT=main_right\n"
			"[1,1]\n"
			"BTREMU_RENDER_BEZELS=1\n"
			"BTREMU_RENDER_LAYOUT=main_right\n"
			"BTREMU_RENDER_SHADERS=0\n";
		ssize_t written = write(fd, content, strlen(content));
		close(fd);
		check(written == (ssize_t)strlen(content), "wrote variants fixture");

		struct RendererVariantCatalog catalog;
		memset(&catalog, 0, sizeof(catalog));
		check(RendererVariantFile_catalog(path, "nds", "tok-123", &catalog) && catalog.cached_text != NULL,
			"variant catalog parses schema=2 and caches full text in RAM");
		unlink(path); /* prove subsequent section switches read strictly from RAM! */

		struct RendererVariantOverlay overlay;
		memset(&overlay, 0, sizeof(overlay));
		check(RendererVariantFile_sectionCached(&catalog, path, 1, 0, &overlay),
			"sectionCached slices [1,0] from cached RAM after disk file removal");
		const char *layoutVal = RendererVariantFile_value(&overlay, "BTREMU_RENDER_LAYOUT");
		check(layoutVal != NULL && strcmp(layoutVal, "main_right") == 0,
			"sectionCached exposes BTREMU_RENDER_LAYOUT=main_right");
		RendererVariantFile_discard(&overlay);
		RendererVariantFile_discardCatalog(&catalog);
	}

	/* Toast modes & menu raster dirty key */
	ui.visible = 0;
	snprintf(ui.toast, sizeof(ui.toast), "%s", "BEZEL: ARCTIC");
	long long now = RendererClock_milliseconds();
	ui.toast_until_ms = now + 1000LL;
	bool toastMode = RendererToast_mode(&ui, now) == BTREMU_RENDER_POST_TOAST;
	ui.toast_until_ms = now - 1LL;
	bool nothingMode = RendererToast_mode(&ui, now) == BTREMU_RENDER_POST_NOTHING;
	ui.visible = 1;
	bool menuMode = RendererToast_mode(&ui, now) == BTREMU_RENDER_POST_MENU;
	check(toastMode && nothingMode && menuMode && RendererToast_mode(NULL, now) == BTREMU_RENDER_POST_NOTHING,
		"RendererToast_mode selects TOAST, NOTHING, MENU accurately");
	check(RendererMenuRaster_render(&ui, now) && RendererMenuRaster_renderToast(&ui),
		"RendererMenuRaster renders full menu and toast band into RGBA buffer");
	check(RendererLiveSwitch_imagesDue(1, 0, 0) && RendererLiveSwitch_imagesDue(1, 1, 1)
		&& !RendererLiveSwitch_imagesDue(1, 1, 0) && !RendererLiveSwitch_imagesDue(0, 0, 1),
		"RendererLiveSwitch_imagesDue reloads only on ready contexts with absent or stale images");
	free(ui.menu_pixels);
}

static void setup_passthrough(struct BtrEmuRenderFrameGl *frame, struct RendererConfig *config,
	struct RendererPostUiState *postUi, struct RendererLiveChoice *live,
	int fbW, int fbH, int drawX, int drawY, int drawW, int drawH, int nativeW, int nativeH, float aspect, int placement) {
	memset(frame, 0, sizeof(*frame));
	frame->abi = BTREMU_RENDER_ABI_GL;
	frame->struct_size = (unsigned int)sizeof(*frame);
	frame->frame_id = 10ULL;
	frame->framebuffer_width = fbW;
	frame->framebuffer_height = fbH;
	frame->presentation_aspect = aspect;
	frame->surface_count = 1;
	frame->surfaces[0].x = drawX;
	frame->surfaces[0].y = drawY;
	frame->surfaces[0].width = drawW;
	frame->surfaces[0].height = drawH;
	frame->surfaces[0].native_width = nativeW;
	frame->surfaces[0].native_height = nativeH;
	frame->surfaces[0].origin = BTREMU_RENDER_ORIGIN_BOTTOM_LEFT;
	memset(config, 0, sizeof(*config));
	config->loaded = 1;
	config->placement = placement;
	config->display_aspect = aspect;
	config->variants[0].nominal_lines = nativeH;
	memset(postUi, 0, sizeof(*postUi));
	postUi->initialized = 1;
	postUi->bezel_request = -1;
	postUi->shader_request = -1;
	postUi->placement_request = -1;
	RendererLiveSwitch_reset(live);
}

static void test_vulkan_passthrough(void) {
	struct BtrEmuRenderFrameGl frame;
	struct RendererConfig config;
	struct RendererPostUiState postUi;
	struct RendererLiveChoice live;
	long long now = 10000LL;

	setup_passthrough(&frame, &config, &postUi, &live, 1280, 800, 0, 40, 1280, 720, 1280, 720, 16.0f / 9.0f, BTREMU_PLACEMENT_BEZEL);
	check(RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now),
		"passthrough: Deck Wii U/Switch 1280x720 in 1280x800 bypasses under integer Fit");
	config.placement = BTREMU_PLACEMENT_GAME_FRACTIONAL;
	check(RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now),
		"passthrough: Deck Wii U/Switch bypasses under non-integer Fit");

	setup_passthrough(&frame, &config, &postUi, &live, 1920, 1080, 0, 0, 1920, 1080, 1280, 720, 16.0f / 9.0f, BTREMU_PLACEMENT_GAME);
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now),
		"passthrough: docked 1080p Wii U in integer Fit composes (1x 1280x720)");
	config.placement = BTREMU_PLACEMENT_GAME_FRACTIONAL;
	check(RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now),
		"passthrough: docked 1080p Wii U in non-integer Fit bypasses");

	setup_passthrough(&frame, &config, &postUi, &live, 1280, 800, 0, 40, 1280, 720, 1280, 720, 16.0f / 9.0f, BTREMU_PLACEMENT_BEZEL);
	frame.surface_count = 2;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now),
		"passthrough: 2-screen 3DS frame never bypasses");
	frame.surface_count = 1;

	postUi.visible = 1;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: open menu composes");
	postUi.visible = 0;

	snprintf(postUi.toast, sizeof(postUi.toast), "%s", "BEZEL: OFF");
	postUi.toast_until_ms = now + 1500LL;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: live toast composes");
	check(RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now + 2000LL), "passthrough: expired toast bypasses");
	postUi.toast[0] = 0;
	postUi.toast_until_ms = 0LL;

	postUi.bezel_request = 1;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: pending bezel composes");
	postUi.bezel_request = -1;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, true, now), "passthrough: visible cursor composes");

	postUi.capture_target = 10;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: due capture composes");
	postUi.capture_count = 1;
	check(RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: completed capture bypasses");
	postUi.capture_target = 0;
	postUi.capture_count = 0;

	config.bezels_enabled = 1;
	snprintf(config.variants[0].art.value, sizeof(config.variants[0].art.value), "%s", "/bezel.png");
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: active bezel art composes");
	config.bezels_enabled = 0;
	config.variants[0].art.value[0] = 0;

	config.shaders_enabled = 1;
	snprintf(config.variants[0].shader_preset.value, sizeof(config.variants[0].shader_preset.value), "%s", "/shader.slangp");
	config.variants[0].shader_available = 1;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: active shader composes");
	config.shaders_enabled = 0;
	config.variants[0].shader_available = 0;

	config.surface_crops[0].set = 1;
	check(!RendererPassthrough_canBypass(&frame, &config, &postUi, &live, false, now), "passthrough: active surface crop composes");
}

int main(void) {
	test_btrc_math_and_cursor();
	test_lock_free_primitives();
	test_action_abi_and_frame_layout();
	test_fit_nominal_crop_and_dual_layout();
	test_menu_rewind_and_live_switch();
	test_vulkan_passthrough();
	if (g_failures > 0) {
		fprintf(stderr, "FAILED: %d of %d renderer C11 checks\n", g_failures, g_checks);
		return 1;
	}
	printf("PASS: %d renderer C11 checks\n", g_checks);
	return 0;
}
