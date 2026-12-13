/* The renderer's background work, off the emulator's render thread: PNG and JPEG decodes on one thread
 * (via btrc's runtime-free C11 ImageDecode.h), librashader filter-chain builds on another that binds a
 * context sharing the emulator's objects (gl_share.h), coordinated through btrc's lock-free C11
 * AssetResidency.h slot queue and row-band upload slicer.
 *
 * The render thread submits a job with zero locks and zero allocations and polls its state with one
 * acquire load per frame; it never waits for a job. Cancelled or superseded jobs bail out early via
 * btrcAssetResidencyShouldAbort before heavy GL upload or shader compilation. Decoded pixels stay with
 * the slot until the render thread has uploaded them and releases the slot; at most two decoded CPU
 * images wait, so a bezel of twelve 4K layers never holds more than two uncompressed frames in RAM. */
#ifndef BTREMU_RENDER_WORKER_H
#define BTREMU_RENDER_WORKER_H

#define LIBRA_RUNTIME_OPENGL 1
#include <AssetResidency.h>
#include <librashader/librashader.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gl_share.h"
#include "renderer_image_decode.h"

#define BTREMU_WORKER_JOBS 32
#define BTREMU_WORKER_FREE 0
#define BTREMU_WORKER_QUEUED 1
#define BTREMU_WORKER_RUNNING 2
#define BTREMU_WORKER_DONE 3
#define BTREMU_WORKER_FAILED 4
#define BTREMU_WORKER_IMAGE 0
#define BTREMU_WORKER_CHAIN 1
#define BTREMU_WORKER_WAITING_IMAGES 2
#define BTREMU_WORKER_WARM 2    /* bind the shared context once, so the driver sets it up before the first switch */
#define BTREMU_WORKER_PROGRAM 3 /* the compositor's program, compiled and linked on the chain share while the first frames pass through */

#define BTREMU_WORKER_LANE_IMAGE 0u
#define BTREMU_WORKER_LANE_CHAIN 1u

struct BtrEmuWorkerJob {
    int kind;
    int lane;
    int sizes[4]; /* a chain: the lane's picture and output sizes, for the one frame it draws here first */
    char path[4096];
    libra_gl_filter_chain_t chain; /* a chain: built, its unshared objects already released */
    unsigned int program;          /* a program job: the linked program, shared with the render context */
};

struct BtrEmuRenderWorker {
    _Atomic int started; /* 1 running, -1 could not start: everything stays on the render thread */
    _Atomic int stop;
    pthread_t threads[2];
    pthread_mutex_t lock;
    pthread_cond_t wake;
    BtrcAssetResidencyQueue queue;
    BtrcAssetResidencySlot slots[BTREMU_WORKER_JOBS];
    struct BtrEmuWorkerJob jobs[BTREMU_WORKER_JOBS];
    int warm_slot;
    struct BtrEmuGlShare share;
    struct BtrEmuGlShare share_images; /* a second shared context, for the decode thread's uploads */
    unsigned int staging_buffer;       /* the decode thread's pixel buffer on share_images, grown to the largest image */
    size_t staging_bytes;
    _Atomic int share_state; /* 0 not made, 1 made, -1 this context cannot share */
    unsigned long long share_generation; /* the emulator context the share was made from */
    void *get_proc; /* the emulator's GL loader, for librashader on the worker */
    const char *program_sources[2]; /* the program job's vertex and fragment text, kept alive by the render thread until it is done */
};

static inline int btremu_worker_submit(struct BtrEmuRenderWorker *worker, int kind, const char *path, unsigned long long generation, int lane);

static inline double btremu_worker_milliseconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

static inline int btremu_worker_decoded_waiting(struct BtrEmuRenderWorker *worker) {
    int waiting = 0;
    for (int index = 0; index < BTREMU_WORKER_JOBS; index++) {
        uint32_t state = btrcAssetResidencyState(&worker->queue, index);
        if ((state == BTRC_ASSET_SLOT_READY || state == BTRC_ASSET_SLOT_UPLOADING) &&
            worker->slots[index].request.lane == BTREMU_WORKER_LANE_IMAGE &&
            worker->slots[index].result.pixels != NULL) {
            waiting++;
        }
    }
    return waiting;
}

static inline void *btremu_worker_gl(struct BtrEmuRenderWorker *worker, const char *name);

/* The decoded image as a mipmapped texture, made on the image share, so the render thread never copies a byte.
 * Mip levels are generated via btrcAssetResidencyHalveRGBA8 and streamed through a persistent PBO mapped
 * outside any GL driver call: the shared driver lock is held only to queue copies. */
static inline unsigned int btremu_worker_upload(struct BtrEmuRenderWorker *worker, unsigned char *pixels, uint32_t imgWidth, uint32_t imgHeight) {
    if (worker->share_images.kind == BTREMU_GL_SHARE_NONE || !pixels || imgWidth == 0u || imgHeight == 0u) return 0u;
    uint32_t levels = btrcAssetResidencyMipLevels(imgWidth, imgHeight);
    size_t total = btrcAssetResidencyMipChainBytes(imgWidth, imgHeight, 4u);
    size_t baseBytes = (size_t)imgWidth * (size_t)imgHeight * 4u;
    if (levels == 0u || total < baseBytes) return 0u;
    unsigned char *mips = (unsigned char *)malloc((total - baseBytes) + 4u);
    if (!mips) return 0u;
    {
        const uint8_t *above = (const uint8_t *)pixels;
        uint8_t *below = (uint8_t *)mips;
        for (uint32_t width = imgWidth, height = imgHeight; width > 1u || height > 1u;) {
            uint32_t belowWidth = width > 1u ? width >> 1u : 1u;
            uint32_t belowHeight = height > 1u ? height >> 1u : 1u;
            btrcAssetResidencyHalveRGBA8(above, width, height, below, belowWidth, belowHeight);
            above = below;
            below += (size_t)belowWidth * (size_t)belowHeight * 4u;
            width = belowWidth;
            height = belowHeight;
        }
    }
    if (!btremu_gl_share_bind(&worker->share_images)) { free(mips); return 0u; }
    void (*gen)(int, unsigned int *) = (void (*)(int, unsigned int *))btremu_worker_gl(worker, "glGenTextures");
    void (*bind)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_worker_gl(worker, "glBindTexture");
    void (*parameter)(unsigned int, unsigned int, int) = (void (*)(unsigned int, unsigned int, int))btremu_worker_gl(worker, "glTexParameteri");
    void (*store)(unsigned int, int) = (void (*)(unsigned int, int))btremu_worker_gl(worker, "glPixelStorei");
    void (*storage)(unsigned int, int, unsigned int, int, int) = (void (*)(unsigned int, int, unsigned int, int, int))btremu_worker_gl(worker, "glTexStorage2D");
    void (*sub)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *) = (void (*)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *))btremu_worker_gl(worker, "glTexSubImage2D");
    void (*image)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *) = (void (*)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *))btremu_worker_gl(worker, "glTexImage2D");
    void (*genBuffers)(int, unsigned int *) = (void (*)(int, unsigned int *))btremu_worker_gl(worker, "glGenBuffers");
    void (*bindBuffer)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_worker_gl(worker, "glBindBuffer");
    void (*bufferData)(unsigned int, ptrdiff_t, const void *, unsigned int) = (void (*)(unsigned int, ptrdiff_t, const void *, unsigned int))btremu_worker_gl(worker, "glBufferData");
    void *(*map)(unsigned int, ptrdiff_t, ptrdiff_t, unsigned int) = (void *(*)(unsigned int, ptrdiff_t, ptrdiff_t, unsigned int))btremu_worker_gl(worker, "glMapBufferRange");
    unsigned char (*unmap)(unsigned int) = (unsigned char (*)(unsigned int))btremu_worker_gl(worker, "glUnmapBuffer");
    unsigned int (*error)(void) = (unsigned int (*)(void))btremu_worker_gl(worker, "glGetError");
    void (*finish)(void) = (void (*)(void))btremu_worker_gl(worker, "glFinish");
    void (*remove)(int, const unsigned int *) = (void (*)(int, const unsigned int *))btremu_worker_gl(worker, "glDeleteTextures");
    unsigned int uploaded = 0u;
    if (gen && bind && parameter && store && (storage || image) && sub && genBuffers && bindBuffer && bufferData && map && unmap && error && finish && remove) {
        while (error() != 0) {}
        if (!worker->staging_buffer) genBuffers(1, &worker->staging_buffer);
        bindBuffer(0x88EC /* PIXEL_UNPACK_BUFFER */, worker->staging_buffer);
        if (worker->staging_bytes < total) { /* grown once to the largest image; kept for the next */
            bufferData(0x88EC, (ptrdiff_t)total, (const void *)0, 0x88E0 /* STREAM_DRAW */);
            worker->staging_bytes = total;
        }
        unsigned char *staged = (unsigned char *)map(0x88EC, 0, (ptrdiff_t)total, 0x0002 | 0x0008 /* WRITE, INVALIDATE_BUFFER */);
        unsigned int texture = 0u;
        if (staged) {
            memcpy(staged, pixels, baseBytes); /* no GL call: the driver's lock is free */
            if (total > baseBytes) memcpy(staged + baseBytes, mips, total - baseBytes);
            unmap(0x88EC);
            gen(1, &texture);
            bind(0x0DE1, texture);
            if (storage) storage(0x0DE1, (int)levels, 0x8058 /* RGBA8 */, (int)imgWidth, (int)imgHeight); /* GL 4.2; macOS's 4.1 gets each level below */
            parameter(0x0DE1, 0x813C /* BASE_LEVEL */, 0);
            parameter(0x0DE1, 0x813D /* MAX_LEVEL */, (int)levels - 1);
            parameter(0x0DE1, 0x2801 /* MIN_FILTER */, 0x2703 /* LINEAR_MIPMAP_LINEAR: plates up to 4400 px shrink without aliasing */);
            parameter(0x0DE1, 0x2800 /* MAG_FILTER */, 0x2601);
            parameter(0x0DE1, 0x2802, 0x812F); /* clamped at the edges */
            parameter(0x0DE1, 0x2803, 0x812F);
            store(0x0CF5 /* UNPACK_ALIGNMENT */, 1);
            size_t offset = 0;
            for (uint32_t level = 0u, width = imgWidth, height = imgHeight; level < levels; level++) {
                if (storage) sub(0x0DE1, (int)level, 0, 0, (int)width, (int)height, 0x1908, 0x1401, (const void *)(uintptr_t)offset);
                else image(0x0DE1, (int)level, 0x8058, (int)width, (int)height, 0, 0x1908, 0x1401, (const void *)(uintptr_t)offset);
                offset += (size_t)width * (size_t)height * 4u;
                width = width > 1u ? width >> 1u : 1u;
                height = height > 1u ? height >> 1u : 1u;
            }
            bind(0x0DE1, 0);
        }
        bindBuffer(0x88EC, 0);
        finish(); /* whole before the render thread binds it */
        if (texture && error() == 0) uploaded = texture;
        else if (texture) remove(1, &texture);
    }
    btremu_gl_share_unbind(&worker->share_images);
    free(mips);
    return uploaded;
}

static inline void btremu_worker_run_image(struct BtrEmuRenderWorker *worker, int32_t slotIndex) {
    struct BtrEmuWorkerJob *job = &worker->jobs[slotIndex];
    double started = btremu_worker_milliseconds();
    if (btrcAssetResidencyShouldAbort(&worker->queue, slotIndex)) {
        btrcAssetResidencyAbort(&worker->queue, slotIndex);
        return;
    }
    int width = 0;
    int height = 0;
    unsigned char *pixels = btremu_image_decode_rgba8(job->path, &width, &height);
    if (!pixels || width < 1 || height < 1) {
        if (pixels) btremu_image_free_pixels(pixels);
        btrcAssetResidencyFail(&worker->queue, slotIndex, -1, btremu_worker_milliseconds() - started);
        return;
    }
    if (btrcAssetResidencyShouldAbort(&worker->queue, slotIndex)) {
        btremu_image_free_pixels(pixels);
        btrcAssetResidencyAbort(&worker->queue, slotIndex);
        return;
    }
    unsigned int texture = btremu_worker_upload(worker, pixels, (uint32_t)width, (uint32_t)height);
    if (texture != 0u) {
        btremu_image_free_pixels(pixels);
        pixels = NULL;
    }
    BtrcAssetResult res;
    memset(&res, 0, sizeof(res));
    res.pixels = (void *)pixels;
    res.gpuHandle = (uint64_t)texture;
    res.width = (uint32_t)width;
    res.height = (uint32_t)height;
    res.bytesPerPixel = 4u;
    res.stride = (uint32_t)width * 4u;
    res.mipLevels = btrcAssetResidencyMipLevels((uint32_t)width, (uint32_t)height);
    res.elapsedMs = btremu_worker_milliseconds() - started;
    btrcAssetResidencyComplete(&worker->queue, slotIndex, &res);
}

static inline void *btremu_worker_gl(struct BtrEmuRenderWorker *worker, const char *name) { return ((void *(*)(const char *))worker->get_proc)(name); }

/* One frame of the new chain into scratch textures at the lane's sizes: its pass framebuffers and history
 * are allocated, and the driver has used every program once, before the render thread draws with it. */
static inline void btremu_worker_first_frame(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job) {
    if (job->sizes[0] < 1 || job->sizes[1] < 1 || job->sizes[2] < 1 || job->sizes[3] < 1) return;
    void (*gen)(int, unsigned int *) = (void (*)(int, unsigned int *))btremu_worker_gl(worker, "glGenTextures");
    void (*bind)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_worker_gl(worker, "glBindTexture");
    void (*image)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *) = (void (*)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, const void *))btremu_worker_gl(worker, "glTexImage2D");
    void (*parameter)(unsigned int, unsigned int, int) = (void (*)(unsigned int, unsigned int, int))btremu_worker_gl(worker, "glTexParameteri");
    void (*remove)(int, const unsigned int *) = (void (*)(int, const unsigned int *))btremu_worker_gl(worker, "glDeleteTextures");
    if (!gen || !bind || !image || !parameter || !remove) return;
    unsigned int textures[2] = { 0, 0 };
    gen(2, textures);
    for (int index = 0; index < 2; index++) {
        bind(0x0DE1, textures[index]);
        parameter(0x0DE1, 0x813D /* MAX_LEVEL */, 0);
        parameter(0x0DE1, 0x2801, 0x2601);
        parameter(0x0DE1, 0x2800, 0x2601);
        image(0x0DE1, 0, 0x8058 /* RGBA8 */, job->sizes[index * 2], job->sizes[index * 2 + 1], 0, 0x1908, 0x1401, (const void *)0);
    }
    bind(0x0DE1, 0);
    struct libra_image_gl_t input = { textures[0], 0x8058, (uint32_t)job->sizes[0], (uint32_t)job->sizes[1] };
    struct libra_image_gl_t output = { textures[1], 0x8058, (uint32_t)job->sizes[2], (uint32_t)job->sizes[3] };
    struct frame_gl_opt_t options;
    memset(&options, 0, sizeof(options));
    options.version = LIBRASHADER_CURRENT_VERSION;
    options.frame_direction = 1;
    options.total_subframes = 1;
    options.current_subframe = 1;
    options.aspect_ratio = (float)job->sizes[0] / (float)job->sizes[1];
    options.frames_per_second = 60.0f;
    options.frametime_delta = 16;
    libra_error_t error = libra_gl_filter_chain_frame(&job->chain, 0, input, output, (const struct libra_viewport_t *)0, (const float *)0, &options);
    if (getenv("BTREMU_RENDER_DEBUG")) fprintf(stderr, "btremu-renderer: worker prewarm lane %d %dx%d to %dx%d ok=%d\n",
        job->lane, job->sizes[0], job->sizes[1], job->sizes[2], job->sizes[3], !error);
    if (error) libra_error_free(&error); /* the render thread's first frame reports a chain that cannot draw */
    remove(2, textures);
}

static inline void btremu_worker_run_chain(struct BtrEmuRenderWorker *worker, int32_t slotIndex) {
    struct BtrEmuWorkerJob *job = &worker->jobs[slotIndex];
    double started = btremu_worker_milliseconds();
    if (btrcAssetResidencyShouldAbort(&worker->queue, slotIndex)) {
        btrcAssetResidencyAbort(&worker->queue, slotIndex);
        return;
    }
    int built = 0;
    if (btremu_gl_share_bind(&worker->share)) {
        libra_shader_preset_t preset = 0;
        struct libra_preset_opt_t presetOptions;
        memset(&presetOptions, 0, sizeof(presetOptions));
        presetOptions.version = LIBRASHADER_CURRENT_VERSION;
        presetOptions.original_aspect_uniforms = 1; /* the same options BtrEmuLibrashaderOpenGLChain.create passes */
        presetOptions.frametime_uniforms = 1;
        libra_error_t error = libra_preset_create_with_options(job->path, (libra_preset_ctx_t *)0, &presetOptions, &preset);
        if (!error) {
            struct filter_chain_gl_opt_t options;
            memset(&options, 0, sizeof(options));
            options.version = LIBRASHADER_CURRENT_VERSION;
            options.glsl_version = 330;
            libra_gl_loader_t loader;
            memcpy(&loader, &worker->get_proc, sizeof(loader));
            error = libra_gl_filter_chain_create(&preset, loader, &options, &job->chain);
            if (!error) btremu_worker_first_frame(worker, job);
            if (!error) error = libra_gl_filter_chain_release_context_objects(&job->chain);
            void (*finish)(void) = 0;
            void *finishProc = ((void *(*)(const char *))worker->get_proc)("glFinish");
            memcpy(&finish, &finishProc, sizeof(finish));
            if (finish) finish(); /* every object the chain made is whole before another context binds it */
            built = !error;
            if (error) {
                libra_error_print(error);
                libra_error_free(&error);
                if (job->chain) { libra_gl_filter_chain_free(&job->chain); job->chain = 0; }
            }
        } else {
            libra_error_print(error);
            libra_error_free(&error);
        }
        btremu_gl_share_unbind(&worker->share);
    }
    double elapsed = btremu_worker_milliseconds() - started;
    if (built) {
        BtrcAssetResult res;
        memset(&res, 0, sizeof(res));
        res.elapsedMs = elapsed;
        btrcAssetResidencyComplete(&worker->queue, slotIndex, &res);
    } else {
        btrcAssetResidencyFail(&worker->queue, slotIndex, -1, elapsed);
    }
}

static inline void btremu_worker_run_warm(struct BtrEmuRenderWorker *worker, int32_t slotIndex) {
    double started = btremu_worker_milliseconds();
    struct BtrEmuGlShare *shares[2] = { &worker->share, &worker->share_images };
    for (int index = 0; index < 2; index++) { /* each context's first bind, while nothing else waits on this thread */
        if (shares[index]->kind == BTREMU_GL_SHARE_NONE || !btremu_gl_share_bind(shares[index])) continue;
        void (*finish)(void) = (void (*)(void))btremu_worker_gl(worker, "glFinish");
        if (finish) finish();
        btremu_gl_share_unbind(shares[index]);
    }
    BtrcAssetResult res;
    memset(&res, 0, sizeof(res));
    res.elapsedMs = btremu_worker_milliseconds() - started;
    btrcAssetResidencyComplete(&worker->queue, slotIndex, &res);
}

static inline unsigned int btremu_worker_shader(struct BtrEmuRenderWorker *worker, unsigned int stage, const char *text) { /* compiled, or 0 */
    unsigned int (*create)(unsigned int) = (unsigned int (*)(unsigned int))btremu_worker_gl(worker, "glCreateShader");
    void (*source)(unsigned int, int, const char *const *, const int *) = (void (*)(unsigned int, int, const char *const *, const int *))btremu_worker_gl(worker, "glShaderSource");
    void (*compile)(unsigned int) = (void (*)(unsigned int))btremu_worker_gl(worker, "glCompileShader");
    void (*query)(unsigned int, unsigned int, int *) = (void (*)(unsigned int, unsigned int, int *))btremu_worker_gl(worker, "glGetShaderiv");
    void (*remove)(unsigned int) = (void (*)(unsigned int))btremu_worker_gl(worker, "glDeleteShader");
    if (!create || !source || !compile || !query || !remove || !text) return 0;
    unsigned int shader = create(stage);
    if (!shader) return 0;
    source(shader, 1, &text, (const int *)0);
    compile(shader);
    int compiled = 0;
    query(shader, 0x8B81u, &compiled); /* GL_COMPILE_STATUS */
    if (!compiled) { remove(shader); return 0; }
    return shader;
}

static inline void btremu_worker_run_program(struct BtrEmuRenderWorker *worker, int32_t slotIndex) {
    struct BtrEmuWorkerJob *job = &worker->jobs[slotIndex];
    double started = btremu_worker_milliseconds();
    unsigned int program = 0;
    if (worker->share.kind != BTREMU_GL_SHARE_NONE && btremu_gl_share_bind(&worker->share)) {
        unsigned int vertex = btremu_worker_shader(worker, 0x8B31u, worker->program_sources[0]); /* GL_VERTEX_SHADER */
        unsigned int fragment = vertex ? btremu_worker_shader(worker, 0x8B30u, worker->program_sources[1]) : 0; /* GL_FRAGMENT_SHADER */
        unsigned int (*create)(void) = (unsigned int (*)(void))btremu_worker_gl(worker, "glCreateProgram");
        void (*attach)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_worker_gl(worker, "glAttachShader");
        void (*link)(unsigned int) = (void (*)(unsigned int))btremu_worker_gl(worker, "glLinkProgram");
        void (*query)(unsigned int, unsigned int, int *) = (void (*)(unsigned int, unsigned int, int *))btremu_worker_gl(worker, "glGetProgramiv");
        void (*removeProgram)(unsigned int) = (void (*)(unsigned int))btremu_worker_gl(worker, "glDeleteProgram");
        void (*removeShader)(unsigned int) = (void (*)(unsigned int))btremu_worker_gl(worker, "glDeleteShader");
        void (*finish)(void) = (void (*)(void))btremu_worker_gl(worker, "glFinish");
        if (vertex && fragment && create && attach && link && query && removeProgram && removeShader && finish) {
            program = create();
            attach(program, vertex);
            attach(program, fragment);
            link(program);
            int linked = 0;
            query(program, 0x8B82u, &linked); /* GL_LINK_STATUS */
            if (!linked) { removeProgram(program); program = 0; }
        }
        if (vertex && removeShader) removeShader(vertex);
        if (fragment && removeShader) removeShader(fragment);
        if (finish) finish(); /* whole before the render context uses it */
        btremu_gl_share_unbind(&worker->share);
    }
    job->program = program;
    double elapsed = btremu_worker_milliseconds() - started;
    if (program) {
        BtrcAssetResult res;
        memset(&res, 0, sizeof(res));
        res.gpuHandle = (uint64_t)program;
        res.elapsedMs = elapsed;
        btrcAssetResidencyComplete(&worker->queue, slotIndex, &res);
    } else {
        btrcAssetResidencyFail(&worker->queue, slotIndex, -1, elapsed);
    }
}

static inline void *btremu_worker_main(void *argument) {
    struct BtrEmuRenderWorker *worker = (struct BtrEmuRenderWorker *)((uintptr_t)argument & ~(uintptr_t)1);
    int kind = (int)((uintptr_t)argument & (uintptr_t)1); /* thread 0 decodes, thread 1 builds chains */
    uint32_t laneMask = kind == BTREMU_WORKER_IMAGE ? (1u << BTREMU_WORKER_LANE_IMAGE) : (1u << BTREMU_WORKER_LANE_CHAIN);
    while (!atomic_load_explicit(&worker->stop, memory_order_acquire)) {
        int holding = kind == BTREMU_WORKER_IMAGE && btremu_worker_decoded_waiting(worker) >= BTREMU_WORKER_WAITING_IMAGES;
        int32_t slotIndex = holding ? BTRC_ASSET_RESIDENCY_INVALID_SLOT : btrcAssetResidencyClaim(&worker->queue, laneMask, 0u, NULL, NULL);
        if (slotIndex != BTRC_ASSET_RESIDENCY_INVALID_SLOT) {
            struct BtrEmuWorkerJob *job = &worker->jobs[slotIndex];
            if (kind == BTREMU_WORKER_IMAGE) btremu_worker_run_image(worker, slotIndex);
            else if (job->kind == BTREMU_WORKER_WARM) btremu_worker_run_warm(worker, slotIndex);
            else if (job->kind == BTREMU_WORKER_PROGRAM) btremu_worker_run_program(worker, slotIndex);
            else btremu_worker_run_chain(worker, slotIndex);
            continue;
        }
        btrcAssetResidencyWorkerPark(&worker->queue);
        if (!holding && btrcAssetResidencyLanePending(&worker->queue, kind == BTREMU_WORKER_IMAGE ? BTREMU_WORKER_LANE_IMAGE : BTREMU_WORKER_LANE_CHAIN) > 0u) {
            btrcAssetResidencyWorkerUnpark(&worker->queue);
            continue;
        }
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 4000000L; /* a signal the render thread sent between the scan and the wait costs at most 4 ms */
        if (until.tv_nsec >= 1000000000L) { until.tv_sec += 1; until.tv_nsec -= 1000000000L; }
        pthread_mutex_lock(&worker->lock);
        pthread_cond_timedwait(&worker->wake, &worker->lock, &until);
        pthread_mutex_unlock(&worker->lock);
        btrcAssetResidencyWorkerUnpark(&worker->queue);
    }
    return 0;
}

/* 1 once the threads run (started on first use); 0 when they could not start. */
static inline int btremu_worker_start(struct BtrEmuRenderWorker *worker) {
    int started = atomic_load_explicit(&worker->started, memory_order_acquire);
    if (started != 0) return started > 0;
    const char *disabled = getenv("BTREMU_RENDER_ASYNC");
    if (disabled && disabled[0] == '0') { atomic_store(&worker->started, -1); return 0; }
    btrcAssetResidencyInit(&worker->queue, worker->slots, BTREMU_WORKER_JOBS);
    worker->warm_slot = -1;
    pthread_mutex_init(&worker->lock, 0);
    pthread_cond_init(&worker->wake, 0);
    for (int index = 0; index < 2; index++) {
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
        int made = pthread_create(&worker->threads[index], &attributes, btremu_worker_main, (void *)((uintptr_t)worker | (uintptr_t)index));
        pthread_attr_destroy(&attributes);
        if (made != 0) { atomic_store_explicit(&worker->stop, 1, memory_order_release); atomic_store(&worker->started, -1); return 0; }
    }
    atomic_store(&worker->started, 1);
    return 1;
}

static inline void btremu_worker_reap_warm(struct BtrEmuRenderWorker *worker) {
    if (worker->warm_slot < 0) return;
    if (btrcAssetResidencyPoll(&worker->queue, worker->warm_slot, NULL, NULL, NULL)) {
        btrcAssetResidencyRelease(&worker->queue, worker->warm_slot);
        worker->warm_slot = -1;
    }
}

/* On the render thread with the emulator's context current: 1 when chain builds can run on the
 * worker. A new emulator context (GENERATION) makes a new share, once no build holds the old one. */
static inline int btremu_worker_share(struct BtrEmuRenderWorker *worker, unsigned long long generation, void *getProc) {
    if (!btremu_worker_start(worker)) return 0;
    btremu_worker_reap_warm(worker);
    int state = atomic_load_explicit(&worker->share_state, memory_order_acquire);
    if (state != 0 && worker->share_generation == generation) return state > 0;
    if (btrcAssetResidencyLanePending(&worker->queue, BTREMU_WORKER_LANE_CHAIN) != 0u ||
        btrcAssetResidencyLanePending(&worker->queue, BTREMU_WORKER_LANE_IMAGE) != 0u) return 0; /* an old share is still bound on a worker */
    if (state > 0) btremu_gl_share_destroy(&worker->share);
    if (worker->share_images.kind != BTREMU_GL_SHARE_NONE) btremu_gl_share_destroy(&worker->share_images); /* its staging buffer goes with it */
    worker->staging_buffer = 0;
    worker->staging_bytes = 0;
    worker->share_generation = generation;
    worker->get_proc = getProc;
    const char *wanted = getenv("BTREMU_RENDER_ASYNC_CHAINS");
    int made = !(wanted && wanted[0] == '0') && btremu_gl_share_create(&worker->share);
    if (made && !btremu_gl_share_create(&worker->share_images)) memset(&worker->share_images, 0, sizeof(worker->share_images)); /* uploads fall back to the render thread */
    atomic_store_explicit(&worker->share_state, made ? 1 : -1, memory_order_release);
    if (made) worker->warm_slot = btremu_worker_submit(worker, BTREMU_WORKER_WARM, "", generation, 0); /* the driver's first bind of a context is slow: now, at the context's start, not at the first switch */
    return made;
}

/* A job for KIND at PATH, or -1 when every slot is taken. Zero locks: wakes parked workers only when needed. */
static inline int btremu_worker_submit_sized(struct BtrEmuRenderWorker *worker, int kind, const char *path, unsigned long long generation, int lane, const int *sizes) {
    if (!path || !btremu_worker_start(worker) || (!path[0] && kind != BTREMU_WORKER_WARM)) return -1;
    btremu_worker_reap_warm(worker);
    /* Find a free slot via AssetResidency's lock-free scan, initialize sidecar job payload, and publish via submit. */
    int32_t candidate = BTRC_ASSET_RESIDENCY_INVALID_SLOT;
    for (uint32_t index = 0u; index < worker->queue.capacity; index++) {
        if (btrcAssetResidencyState(&worker->queue, (int32_t)index) == BTRC_ASSET_SLOT_FREE) {
            candidate = (int32_t)index;
            break;
        }
    }
    if (candidate == BTRC_ASSET_RESIDENCY_INVALID_SLOT) return -1;
    struct BtrEmuWorkerJob *job = &worker->jobs[candidate];
    job->kind = kind;
    job->lane = lane;
    snprintf(job->path, sizeof(job->path), "%s", path);
    job->chain = 0;
    job->program = 0;
    for (int size = 0; size < 4; size++) job->sizes[size] = sizes ? sizes[size] : 0;

    BtrcAssetRequest req;
    memset(&req, 0, sizeof(req));
    req.key = (uint64_t)generation;
    req.kind = (uint32_t)kind;
    req.lane = kind == BTREMU_WORKER_IMAGE ? BTREMU_WORKER_LANE_IMAGE : BTREMU_WORKER_LANE_CHAIN;
    req.priority = generation == 0ull ? 0 : 1; /* program link (generation 0) runs ahead of warm-up and switches */
    req.userArg = (uint64_t)lane;
    req.userData = (const void *)job;
    int status = 0;
    int32_t slotIndex = btrcAssetResidencySubmit(&worker->queue, &req, NULL, &status);
    if (slotIndex == BTRC_ASSET_RESIDENCY_INVALID_SLOT) return -1;
    if (slotIndex != candidate) {
        /* Copy sidecar if another slot was picked (render thread is sole submitter so candidate always matches). */
        worker->jobs[slotIndex] = *job;
    }
    if (status == BTRC_ASSET_SUBMIT_QUEUED_WAKE) {
        pthread_cond_broadcast(&worker->wake);
    }
    return (int)slotIndex;
}

static inline int btremu_worker_submit(struct BtrEmuRenderWorker *worker, int kind, const char *path, unsigned long long generation, int lane) { return btremu_worker_submit_sized(worker, kind, path, generation, lane, (const int *)0); }

static inline int btremu_worker_state(struct BtrEmuRenderWorker *worker, int index) {
    if (index < 0 || index >= BTREMU_WORKER_JOBS) return BTREMU_WORKER_FAILED;
    uint32_t state = btrcAssetResidencyState(&worker->queue, index);
    if (state == BTRC_ASSET_SLOT_FREE) return BTREMU_WORKER_FREE;
    if (state == BTRC_ASSET_SLOT_QUEUED) return BTREMU_WORKER_QUEUED;
    if (state == BTRC_ASSET_SLOT_RUNNING) return BTREMU_WORKER_RUNNING;
    if (state == BTRC_ASSET_SLOT_READY || state == BTRC_ASSET_SLOT_UPLOADING || state == BTRC_ASSET_SLOT_RESIDENT) return BTREMU_WORKER_DONE;
    return BTREMU_WORKER_FAILED;
}

static inline struct BtrEmuWorkerJob *btremu_worker_job(struct BtrEmuRenderWorker *worker, int index) { return index >= 0 && index < BTREMU_WORKER_JOBS ? &worker->jobs[index] : (struct BtrEmuWorkerJob *)0; }

static inline int btremu_worker_cancel_queued(struct BtrEmuRenderWorker *worker, int index) {
    if (index < 0 || index >= BTREMU_WORKER_JOBS) return 1;
    return btrcAssetResidencyCancel(&worker->queue, index) ? 1 : 0;
}

/* The slot back, with its pixels: a finished chain the caller did not take is the caller's to free in a
 * context that adopted it (btremu_worker_discard_chain). A job still queued is dropped; a running one
 * receives cancelRequested so it can abort and is freed by the next call. 1 when the slot is free. */
static inline int btremu_worker_free(struct BtrEmuRenderWorker *worker, int index) {
    if (index < 0 || index >= BTREMU_WORKER_JOBS) return 1;
    uint32_t state = btrcAssetResidencyState(&worker->queue, index);
    if (state == BTRC_ASSET_SLOT_RUNNING) {
        btrcAssetResidencyCancel(&worker->queue, index);
        return 0;
    }
    if (state == BTRC_ASSET_SLOT_QUEUED) return btrcAssetResidencyCancel(&worker->queue, index) ? 1 : 0;
    if (worker->slots[index].result.pixels) {
        btremu_image_free_pixels((unsigned char *)worker->slots[index].result.pixels);
        worker->slots[index].result.pixels = NULL;
    }
    worker->jobs[index].chain = 0;
    worker->jobs[index].program = 0;
    return btrcAssetResidencyRelease(&worker->queue, index) ? 1 : 0;
}

/* A built chain nobody will draw: adopted in the current (render) context only to be freed there, so
 * every name it deletes is one this context made. */
static inline void btremu_worker_discard_chain(libra_gl_filter_chain_t *chain) {
    if (!chain || !*chain) return;
    libra_error_t error = libra_gl_filter_chain_adopt_context(chain);
    if (error) libra_error_free(&error);
    error = libra_gl_filter_chain_free(chain);
    if (error) libra_error_free(&error);
    *chain = 0;
}

/* The renderer's one worker, and the calls its BTRC side makes: plain values in and out, never the struct. */
static struct BtrEmuRenderWorker btremu_render_worker;

static inline int btremu_render_worker_running(void) { return btremu_worker_start(&btremu_render_worker); }
static inline int btremu_render_worker_shared(void) { return atomic_load_explicit(&btremu_render_worker.share_state, memory_order_acquire) > 0; }
static inline int btremu_render_worker_share(unsigned long long generation, void *getProc) { return btremu_worker_share(&btremu_render_worker, generation, getProc); }
static inline int btremu_render_worker_submit(int kind, const char *path, unsigned long long generation, int lane) { return btremu_worker_submit(&btremu_render_worker, kind, path, generation, lane); }
static inline int btremu_render_worker_submit_chain(const char *path, unsigned long long generation, int lane, int nativeWidth, int nativeHeight, int outputWidth, int outputHeight) {
    int sizes[4] = { nativeWidth, nativeHeight, outputWidth, outputHeight };
    return btremu_worker_submit_sized(&btremu_render_worker, BTREMU_WORKER_CHAIN, path, generation, lane, sizes);
}
/* The compositor's program on the chain share: the texts stay alive until the job is done. -1 without a share. */
static inline int btremu_render_worker_submit_program(const char *vertex, const char *fragment) {
    if (atomic_load_explicit(&btremu_render_worker.share_state, memory_order_acquire) <= 0 || !vertex || !fragment) return -1;
    btremu_render_worker.program_sources[0] = vertex;
    btremu_render_worker.program_sources[1] = fragment;
    return btremu_worker_submit(&btremu_render_worker, BTREMU_WORKER_PROGRAM, "program", 0ull, 0); /* generation 0: before the context's warm-up */
}
static inline unsigned int btremu_render_worker_program(int index) { struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index); return job ? job->program : 0u; }
static inline int btremu_render_worker_state(int index) { return btremu_worker_state(&btremu_render_worker, index); }
static inline int btremu_render_worker_free(int index) { return btremu_worker_free(&btremu_render_worker, index); }
static inline int btremu_render_worker_cancel_queued(int index) { return btremu_worker_cancel_queued(&btremu_render_worker, index); }
static inline int btremu_render_worker_kind(int index) { struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index); return job ? job->kind : -1; }
static inline int btremu_render_worker_width(int index) { return (index >= 0 && index < BTREMU_WORKER_JOBS) ? (int)btremu_render_worker.slots[index].result.width : 0; }
static inline int btremu_render_worker_height(int index) { return (index >= 0 && index < BTREMU_WORKER_JOBS) ? (int)btremu_render_worker.slots[index].result.height : 0; }
static inline double btremu_render_worker_milliseconds(int index) { return (index >= 0 && index < BTREMU_WORKER_JOBS) ? btremu_render_worker.slots[index].result.elapsedMs : 0.0; }

/* Slices the next row-band via btrcAssetResidencyNextBand for budgeted render-thread upload. */
static inline int btremu_render_worker_next_band(int index, long long budgetBytes, int *outY, int *outRows, long long *outBytes, int *outIsLast, void **outPixels) {
    if (index < 0 || index >= BTREMU_WORKER_JOBS || budgetBytes < 1LL) return 0;
    if (btrcAssetResidencyState(&btremu_render_worker.queue, index) == BTRC_ASSET_SLOT_READY) {
        btrcAssetResidencyBeginUpload(&btremu_render_worker.queue, index);
    }
    BtrcAssetBand band;
    memset(&band, 0, sizeof(band));
    if (!btrcAssetResidencyNextBand(&btremu_render_worker.queue, index, (size_t)budgetBytes, &band)) return 0;
    unsigned char *pixels = (unsigned char *)btremu_render_worker.slots[index].result.pixels;
    if (!pixels) return 0;
    if (outY) *outY = (int)band.y;
    if (outRows) *outRows = (int)band.rows;
    if (outBytes) *outBytes = (long long)band.byteCount;
    if (outIsLast) *outIsLast = band.isLast ? 1 : 0;
    if (outPixels) *outPixels = (void *)(pixels + band.byteOffset);
    return 1;
}

/* An image the worker uploaded itself, handed over (0 when it left the pixels for the render thread). */
static inline unsigned int btremu_render_worker_take_texture(int index) {
    if (index < 0 || index >= BTREMU_WORKER_JOBS) return 0u;
    unsigned int texture = (unsigned int)btremu_render_worker.slots[index].result.gpuHandle;
    btremu_render_worker.slots[index].result.gpuHandle = 0u;
    return texture;
}

/* A built chain, handed over: the job no longer frees it. */
static inline libra_gl_filter_chain_t btremu_render_worker_take_chain(int index) {
    struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index);
    if (!job) return (libra_gl_filter_chain_t)0;
    libra_gl_filter_chain_t chain = job->chain;
    job->chain = (libra_gl_filter_chain_t)0;
    return chain;
}

/* A dropped job's built chain, freed in the current context (it shares the building one). */
static inline void btremu_render_worker_discard_chain(int index) {
    libra_gl_filter_chain_t chain = btremu_render_worker_take_chain(index);
    btremu_worker_discard_chain(&chain);
}

#endif
