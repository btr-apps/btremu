// A live bezel or shader select loads in the background while the old look keeps drawing: its images decode
// on a worker thread and upload a slice a frame, its shader chains build on a worker's shared GL context.
// Once everything the new look draws is resident, one frame swaps it in and the old look fades out over it.
// A newer select drops an older one still loading. Without a shared context a chain builds on the frame
// path as before; the images still never decode there.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int BTREMU_STAGED_IMAGES = 12;  // one variant: art, eight layers, background, two glass panes
int BTREMU_STAGED_LAYER = 1;
int BTREMU_STAGED_BACKGROUND = 9;
int BTREMU_STAGED_GLASS = 10;
long long BTREMU_UPLOAD_BYTES_PER_FRAME = 8388608LL;  // 8 MB: about a millisecond of copying on the render thread

struct RendererStagedImage {
	int job;  // the worker's slot while it decodes, -1 otherwise
	unsigned int texture;
	int width;
	int height;
	int rows;  // rows uploaded so far
	int state;  // 0 waiting, 1 resident (or nothing to load), -1 would not load
};

struct RendererStagedSwitch {
	int active;  // a select is loading
	unsigned long long generation;  // one per select: a newer one drops this one's work
	unsigned long long context_generation;
	struct RendererConfig next;  // the config the select wrote: drawn once everything below is resident
	int images;  // the select changes images: the staged ones replace the variant's
	int variant;  // the variant they are for
	struct RendererStagedImage slots[12];
	int chain_jobs[2];  // the worker's slot while a lane's chain builds, -1 otherwise
	int chain_state[2];  // 0 building, 1 built and adopted (RendererStagedChain0/1), 2 nothing to build, -1 build here at the swap, 3 waiting for the lane's sizes
	struct RendererPath chain_presets[2];
	long long started_ms;
	double decode_ms;  // worker time, for the receipt and the debug line
	double build_ms;
};

struct RendererStagedSwitch RendererStaged;
BtrEmuLibrashaderOpenGLChain* RendererStagedChain0;  // a lane's chain, built and adopted, until the swap hands it over
BtrEmuLibrashaderOpenGLChain* RendererStagedChain1;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererCompositionGeometry;
struct RendererConfig;
struct RendererGlApi;
struct RendererGlResources;
struct RendererStagedImage;
struct RendererVariantConfig;
/* BTREMU_PROTOS */
BtrEmuLibrashaderOpenGLChain* RendererStagedChains_lane(int index);
void RendererStagedChains_setLane(int index, BtrEmuLibrashaderOpenGLChain* chain);
char* RendererStagedImages_path(struct RendererVariantConfig* variant, int slot);
bool RendererStagedImages_upload(struct RendererGlApi* gl, struct RendererStagedImage* image, long long* budget);
void RendererStagedImages_install(struct RendererGlResources* resources, int variantIndex);
void RendererAsyncSwitch_dropImages(struct RendererGlApi* gl, bool contextIsCurrent);
void RendererAsyncSwitch_cancel(struct RendererGlApi* gl, bool contextIsCurrent);
void RendererAsyncSwitch_begin(struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, int imagesChanged, unsigned long long contextGeneration);
void RendererAsyncSwitch_submitChain(struct RendererCompositionGeometry* geometry, int lane);
void RendererAsyncSwitch_sized(struct RendererCompositionGeometry* geometry);
bool RendererAsyncSwitch_poll(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame);
void RendererAsyncSwitch_swap(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererConfig* config, unsigned long long contextGeneration);
void RendererAsyncSwitch_fresh(struct RendererGlResources* resources, struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, unsigned long long contextGeneration);
bool RendererEarlyProgram_waiting(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration);

BtrEmuLibrashaderOpenGLChain* RendererStagedChains_lane(int index) { return index == 0 ? RendererStagedChain0 : RendererStagedChain1; }


void RendererStagedChains_setLane(int index, BtrEmuLibrashaderOpenGLChain* chain) {
		if (index == 0) { RendererStagedChain0 = chain; }
		else { RendererStagedChain1 = chain; }
	}




char* RendererStagedImages_path(struct RendererVariantConfig* variant, int slot) {  // the file a staged slot holds, "" when the variant names none
		if (slot == 0) { return variant->art.value; }
		if (slot < BTREMU_STAGED_BACKGROUND) { return slot - BTREMU_STAGED_LAYER < variant->layer_count ? variant->layers[slot - BTREMU_STAGED_LAYER].file.value : ""; }
		if (slot == BTREMU_STAGED_BACKGROUND) { return variant->background.value; }
		return variant->screens[slot - BTREMU_STAGED_GLASS].glass.value;
	}


bool RendererStagedImages_upload(struct RendererGlApi* gl, struct RendererStagedImage* image, long long* budget) {  // a slice of rows within this frame's budget; true once the whole image is resident
		RendererDecodedImage *decoded = &btremu_workers_job(image->job)->image;
		int width = decoded->width;
		int height = decoded->height;
		if (image->texture == 0u) {
			RendererGlErrors_clear(gl);
			gl->gen_textures(1, &image->texture);
			if (image->texture == 0u) { return false; }
			RendererResources_configureTexture(gl, image->texture, RGL_LINEAR);
			RendererResources_normalizeUnpack(gl);
			gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, width, height, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, NULL);
			image->width = width;
			image->height = height;
			image->rows = 0;
		}
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, image->texture);
		RendererResources_normalizeUnpack(gl);
		int rows = btremu_image_upload_band(decoded, gl, image->rows, *budget);
		image->rows += rows;
		*budget = *budget - (long long)rows * width * 4LL;
		if (image->rows < height) { return false; }
		RendererResources_mipmap(gl);  // plates up to 4400 px shrink onto 1280x800 without aliasing
		return true;
	}


void RendererStagedImages_install(struct RendererGlResources* resources, int variantIndex) {  // the staged textures become the variant's; the old ones are already deleted
		struct RendererStagedImage* slots = RendererStaged.slots;
		resources->underlay_key = 0ULL;  // new images may reuse an old texture's name
		resources->bezel_textures[variantIndex] = slots[0].texture;
		resources->art_loaded[variantIndex] = slots[0].state == 1 && slots[0].texture != 0u ? 1 : 0;
		resources->art_width[variantIndex] = slots[0].width;
		resources->art_height[variantIndex] = slots[0].height;
		for (int layerIndex = 0; layerIndex < 8; layerIndex++) {
			struct RendererStagedImage* layer = &slots[BTREMU_STAGED_LAYER + layerIndex];
			int slot = variantIndex * 8 + layerIndex;
			resources->layer_textures[slot] = layer->texture;
			resources->layer_loaded[slot] = layer->state == 1 && layer->texture != 0u ? 1 : 0;
			resources->layer_width[slot] = layer->width;
			resources->layer_height[slot] = layer->height;
			if (layer->state == -1) { RendererAssetContract_layerFailed(&RendererStaged.next.variants[variantIndex].layers[layerIndex], slot); }
		}
		struct RendererStagedImage* background = &slots[BTREMU_STAGED_BACKGROUND];
		resources->background_textures[variantIndex] = background->texture;
		resources->background_loaded[variantIndex] = background->state == 1 && background->texture != 0u ? 1 : 0;
		resources->background_width[variantIndex] = background->width;
		resources->background_height[variantIndex] = background->height;
		for (int lane = 0; lane < 2; lane++) {
			struct RendererStagedImage* glass = &slots[BTREMU_STAGED_GLASS + lane];
			resources->glass_textures[variantIndex * 2 + lane] = glass->texture;
			resources->glass_loaded[variantIndex * 2 + lane] = glass->state == 1 && glass->texture != 0u ? 1 : 0;
		}
		resources->variant_loaded[variantIndex] = 1;
		memset(RendererStaged.slots, 0, sizeof(RendererStaged.slots));  // the textures are the resources' now
	}




void RendererAsyncSwitch_dropImages(struct RendererGlApi* gl, bool contextIsCurrent) {  // the staged images: their jobs dropped, their textures deleted
		for (int slot = 0; slot < BTREMU_STAGED_IMAGES; slot++) {
			struct RendererStagedImage* image = &RendererStaged.slots[slot];
			btremu_workers_recycle(image->job, contextIsCurrent);
			if (contextIsCurrent && image->texture != 0u && gl != NULL && gl->delete_textures != NULL) { gl->delete_textures(1, &image->texture); }
		}
		memset(RendererStaged.slots, 0, sizeof(RendererStaged.slots));
	}


void RendererAsyncSwitch_cancel(struct RendererGlApi* gl, bool contextIsCurrent) {  // drop a select still loading: its jobs, its textures, its built chains
		if (RendererStaged.active == 0) { return; }
		RendererAsyncSwitch_dropImages(gl, contextIsCurrent);
		for (int lane = 0; lane < 2; lane++) {
			btremu_workers_recycle(RendererStaged.chain_jobs[lane], contextIsCurrent);
			RendererStaged.chain_jobs[lane] = -1;
			BtrEmuLibrashaderOpenGLChain* chain = RendererStagedChains_lane(lane);
			if (chain != NULL) {
				if (!contextIsCurrent || !btremu_libra_chain_close(chain, RendererStaged.context_generation)) { btremu_libra_chain_abandon(chain); }
				chain = NULL;  // ARC releases the last reference
			}
			RendererStagedChains_setLane(lane, NULL);
		}
		RendererStaged.active = 0;
	}


void RendererAsyncSwitch_begin(struct RendererGlResources* resources, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, int imagesChanged, unsigned long long contextGeneration) {  // the select just written into RendererStaged.next: queue what it needs
		RendererStaged.generation = RendererStaged.generation + 1ULL;
		RendererStaged.context_generation = contextGeneration;
		RendererStaged.active = 1;
		RendererStaged.started_ms = RendererClock_milliseconds();
		RendererStaged.decode_ms = 0.0;
		RendererStaged.build_ms = 0.0;
		struct RendererConfig* next = &RendererStaged.next;
		RendererConfiguration_select(next, frame);
		RendererStaged.variant = next->active_variant;
		RendererStaged.images = resources->variant_images == 0 ? 1 : imagesChanged;  // a select may replace the first load
		int laneCount = geometry->lane_count > 0 ? geometry->lane_count : (frame->surface_count > 1 ? 2 : 1);
		struct RendererVariantConfig* variant = &next->variants[RendererStaged.variant];
		for (int slot = 0; slot < BTREMU_STAGED_IMAGES; slot++) {
			struct RendererStagedImage* image = &RendererStaged.slots[slot];
			memset(image, 0, sizeof(struct RendererStagedImage));
			image->job = -1;
			image->state = 1;
			char* path = RendererStagedImages_path(variant, slot);
			if (RendererStaged.images == 0 || next->bezels_enabled == 0 || path == NULL || path[0] == 0) { continue; }
			image->job = btremu_workers_request(RENDER_DECODE, path);
			image->state = image->job >= 0 ? 0 : -2;  // -2: no worker, decoded at the swap like before
		}
		bool shared = btremu_workers_shared();
		for (int lane = 0; lane < 2; lane++) {
			RendererStaged.chain_jobs[lane] = -1;
			RendererStaged.chain_state[lane] = 2;
			RendererStagedChains_setLane(lane, NULL);
			RendererStaged.chain_presets[lane].value[0] = 0;
			char* preset = RendererConfiguration_lanePreset(next, lane);
			if (lane >= laneCount || next->shaders_enabled == 0 || !RendererConfiguration_shaderAvailable(next) || preset == NULL || preset[0] == 0) { continue; }
			if (strcmp(resources->lane_shader_presets[lane].value, preset) == 0 && RendererShaderPasses_lane(lane) != NULL) { continue; }  // the chain drawing now is the one wanted
			if (strcmp(resources->lane_shader_failed[lane].value, preset) == 0) { continue; }
			snprintf(RendererStaged.chain_presets[lane].value, 4096, "%s", preset);
			RendererStaged.chain_state[lane] = 3;
			if (shared) { RendererAsyncSwitch_submitChain(geometry, lane); }
			else { RendererStaged.chain_state[lane] = -1; }
		}
		btremu_workers_pump();
	}


void RendererAsyncSwitch_submitChain(struct RendererCompositionGeometry* geometry, int lane) {  // prewarm the chain at the resolved lane size
		struct RendererLaneGeometry* sized = &geometry->lanes[lane];
		if (lane >= geometry->lane_count || sized->native_width < 1 || sized->native_height < 1 || sized->output_width < 1 || sized->output_height < 1) { return; }  // a new context's first frame: after its geometry resolves
		RendererStaged.chain_jobs[lane] = btremu_workers_request_chain(RendererStaged.chain_presets[lane].value, lane, sized);
		RendererStaged.chain_state[lane] = RendererStaged.chain_jobs[lane] >= 0 ? 0 : -1;
	}


void RendererAsyncSwitch_sized(struct RendererCompositionGeometry* geometry) {  // submit lanes that needed their first geometry
		if (RendererStaged.active == 0) { return; }
		for (int lane = 0; lane < 2; lane++) {
			if (RendererStaged.chain_state[lane] != 3) { continue; }
			RendererAsyncSwitch_submitChain(geometry, lane);
			if (RendererStaged.chain_state[lane] == 3) {  // a resolved frame with no sizes for it: the frame path builds it, as before
				if (getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: lane %d has no sizes (lanes %d, native %dx%d, output %dx%d); its chain builds on the frame path\n", lane, geometry->lane_count, geometry->lanes[lane].native_width, geometry->lanes[lane].native_height, geometry->lanes[lane].output_width, geometry->lanes[lane].output_height); }
				RendererStaged.chain_state[lane] = lane < geometry->lane_count ? -1 : 2;
			}
		}
	}


bool RendererAsyncSwitch_poll(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame) {  // ready only when all lanes and images finish
		bool ready = true;
		long long budget = BTREMU_UPLOAD_BYTES_PER_FRAME;
		bool bound = false;
		for (int slot = 0; slot < BTREMU_STAGED_IMAGES; slot++) {
			struct RendererStagedImage* image = &RendererStaged.slots[slot];
			if (image->state != 0) { continue; }
			RendererWork *work = btremu_workers_job(image->job);
			if (work->stage == RENDER_FAILED) {
				btremu_workers_recycle(image->job, true);
				image->job = -1;
				image->state = -1;
				continue;
			}
			if (work->stage != RENDER_READY) {
				ready = false;
				continue;
			}
			unsigned int uploaded = btremu_work_take_texture(work);
			if (uploaded != 0u) {  // the worker uploaded and mipmapped it on its own shared context
				image->texture = uploaded;
				image->width = work->image.width;
				image->height = work->image.height;
				RendererStaged.decode_ms = RendererStaged.decode_ms + work->elapsed;
				btremu_workers_recycle(image->job, true);
				image->job = -1;
				image->state = 1;
				continue;
			}
			if (budget <= 0LL) {
				ready = false;
				continue;
			}
			if (!bound) {
				gl->active_texture((unsigned int)(RGL_TEXTURE0 + 1));
				bound = true;
			}
			if (!RendererStagedImages_upload(gl, image, &budget)) {
				ready = false;
				continue;
			}
			RendererStaged.decode_ms = RendererStaged.decode_ms + work->elapsed;
			btremu_workers_recycle(image->job, true);
			image->job = -1;
			image->state = 1;
		}
		if (bound) { gl->active_texture((unsigned int)RGL_TEXTURE0); }
		bool imagesReady = ready;
		for (int lane = 0; lane < 2; lane++) {
			if (RendererStaged.chain_state[lane] == 3) { ready = false; }
			if (RendererStaged.chain_state[lane] != 0) { continue; }
			int job = RendererStaged.chain_jobs[lane];
			RendererWork *work = btremu_workers_job(job);
			if (btremu_work_pending(work)) {
				ready = false;
				continue;
			}
			RendererStaged.build_ms = RendererStaged.build_ms + work->elapsed;
			RendererStaged.chain_state[lane] = -1;  // a failed build falls back to the frame path, which reports it
			if (work->stage != RENDER_READY && getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: the worker's chain for lane %d failed (state %d); it builds on the frame path\n", lane, (int)work->stage); }
			if (work->stage == RENDER_READY) {
				BtrEmuLibrashaderOpenGLChain *chain = btremu_work_take_chain(work);
				if (chain != NULL) {
					RendererStagedChains_setLane(lane, chain);
					RendererStaged.chain_state[lane] = 1;
					if (getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: frame %llu adopted worker chain for lane %d, images_ready=%d\n", frame->frame_id, lane, imagesReady ? 1 : 0); }
				}
				chain = NULL;
			}
			btremu_workers_recycle(job, true);
			RendererStaged.chain_jobs[lane] = -1;
		}
		return ready;
	}


void RendererAsyncSwitch_swap(struct RendererGlApi* gl, struct RendererGlResources* resources, struct RendererConfig* config, unsigned long long contextGeneration) {  // the new look in one frame: images, chains and the variant keys
		RendererCrossFade_hold(gl, &resources->fade, &resources->composition);  // the old look's last frame, to fade out over the new one
		if (RendererStaged.images != 0) {
			RendererAssetReported = 0u;  // a new variant reports its own missing assets
			RendererLayerReported = 0u;
			RendererVariantImages_unload(gl, resources);
			resources->variant_images = 1;
			resources->variant_images_stale = 0;
			bool decodeHere = false;
			for (int slot = 0; slot < BTREMU_STAGED_IMAGES; slot++) { decodeHere = decodeHere || RendererStaged.slots[slot].state == -2; }
			if (decodeHere) {  // no worker took them: RendererVariantImages loads the variant on the frame path, as before
				RendererAsyncSwitch_dropImages(gl, true);
				resources->variant_images_stale = 1;
			} else if (RendererStaged.next.bezels_enabled != 0) {
				RendererStagedImages_install(resources, RendererStaged.variant);
			}
		}
		memcpy(config->variants, RendererStaged.next.variants, sizeof(config->variants));  // only what a select writes: placement and toggles stay
		config->shaders_enabled = RendererStaged.next.shaders_enabled;
		config->bezels_enabled = RendererStaged.next.bezels_enabled;
		for (int lane = 0; lane < 2; lane++) {
			BtrEmuLibrashaderOpenGLChain* chain = RendererStagedChains_lane(lane);
			if (RendererStaged.chain_state[lane] != 1 || chain == NULL) { continue; }
			RendererShaderPasses_resetLane(lane, resources, contextGeneration);
			RendererShaderPasses_setLane(lane, chain);
			snprintf(resources->lane_shader_presets[lane].value, 4096, "%s", RendererStaged.chain_presets[lane].value);
			RendererStagedChains_setLane(lane, NULL);  // the lane holds it now
		}
		RendererStaged.active = 0;
	}


void RendererAsyncSwitch_fresh(struct RendererGlResources* resources, struct RendererConfig* config, struct BtrEmuRenderFrameGl* frame, struct RendererCompositionGeometry* geometry, unsigned long long contextGeneration) {  // the first look loads like a select
		memcpy(&RendererStaged.next, config, sizeof(struct RendererConfig));
		RendererAsyncSwitch_begin(resources, frame, geometry, 1, contextGeneration);
	}



int RendererEarlyJob = -1;
bool RendererEarlyStarted = false;


bool RendererEarlyProgram_waiting(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame, unsigned long long contextGeneration) {
		if (!RendererEarlyStarted) {
			RendererEarlyStarted = true;
			btremu_workers_open(gl, frame, contextGeneration);
			
			if (!btremu_workers_shared() || RendererEarlyProgramId != 0u) { return false; }
			RendererEarlyJob = btremu_workers_request(RENDER_PROGRAM, "");
			btremu_workers_pump();
			return RendererEarlyJob >= 0;
		}
		if (RendererEarlyJob < 0) { return false; }
		
		btremu_workers_pump();
		RendererWork *work = btremu_workers_job(RendererEarlyJob);
		if (btremu_work_pending(work)) { return true; }
		if (work->stage == RENDER_READY) { RendererEarlyProgramId = btremu_work_take_program(work); }
		if (getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: compositor program %s on the worker in %.1f ms\n", work->stage == RENDER_READY ? "linked" : "failed", work->elapsed); }
		btremu_workers_recycle(RendererEarlyJob, true);
		RendererEarlyJob = -1;
		return false;
	}


