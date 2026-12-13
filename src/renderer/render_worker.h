/* The renderer's background work, off the emulator's render thread: PNG and JPEG decodes on one thread,
 * librashader filter-chain builds on another that binds a context sharing the emulator's objects
 * (gl_share.h). The render thread submits a job (a store and a signal, no lock) and polls its state
 * with one atomic load per frame; it never waits for a job. Each job carries the generation it was
 * asked for, so the caller drops a result a newer request has made stale.
 *
 * A finished chain has already given up the objects GL never shares (its framebuffers and vertex array,
 * patched librashader: libra_gl_filter_chain_release_context_objects); the render thread adopts it in
 * its own context with libra_gl_filter_chain_adopt_context before it draws. Decoded pixels stay with
 * the job until the render thread has uploaded them and frees the job; at most two decoded images wait,
 * so a bezel of twelve 4K layers never holds more than two in memory. */
#ifndef BTREMU_RENDER_WORKER_H
#define BTREMU_RENDER_WORKER_H

#define LIBRA_RUNTIME_OPENGL 1
#include <librashader/librashader.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gl_share.h"

/* stb_image's two calls, declared rather than included: the renderer's one C file already compiles
 * stb_image.h with its implementation, and a second inclusion would define it twice. */
extern unsigned char *stbi_load(char const *filename, int *x, int *y, int *comp, int req_comp);
extern void stbi_image_free(void *retval_from_stbi_load);

#define BTREMU_WORKER_JOBS 32
#define BTREMU_WORKER_FREE 0
#define BTREMU_WORKER_QUEUED 1
#define BTREMU_WORKER_RUNNING 2
#define BTREMU_WORKER_DONE 3
#define BTREMU_WORKER_FAILED 4
#define BTREMU_WORKER_QUEUED_IMAGE 5
#define BTREMU_WORKER_DECODED 6
#define BTREMU_WORKER_IMAGE 0
#define BTREMU_WORKER_CHAIN 1
#define BTREMU_WORKER_WAITING_IMAGES 2
#define BTREMU_WORKER_WARM 2 /* bind the shared context once, so the driver sets it up before the first switch */
#define BTREMU_WORKER_PROGRAM 3 /* the compositor's program, compiled and linked on the chain share while the first frames pass through */

struct BtrEmuWorkerJob {
    _Atomic int state;
    int kind;
    _Atomic unsigned long long generation;
    int lane;
    int sizes[4]; /* a chain: the lane's picture and output sizes, for the one frame it draws here first */
    char path[4096];
    unsigned char *pixels; /* an image: RGBA8, stbi's, freed by btremu_worker_free (or once uploaded here) */
    unsigned int texture; /* an image uploaded on the worker's own shared context, mipmapped: the render thread only takes it */
    int width;
    int height;
    libra_gl_filter_chain_t chain; /* a chain: built, its unshared objects already released */
    double milliseconds; /* how long the job ran on its thread */
    unsigned int program; /* a program job: the linked program, shared with the render context */
};

struct BtrEmuRenderWorker {
    _Atomic int started; /* 1 running, -1 could not start: everything stays on the render thread */
    _Atomic int stop;
    pthread_t threads[2];
    pthread_mutex_t lock;
    pthread_cond_t wake;
    struct BtrEmuGlShare share;
    struct BtrEmuGlShare share_images; /* a second shared context, for the decode thread's uploads */
    unsigned int staging_buffer; /* the decode thread's pixel buffer on share_images, grown to the largest image */
    size_t staging_bytes;
    _Atomic int share_state; /* 0 not made, 1 made, -1 this context cannot share */
    unsigned long long share_generation; /* the emulator context the share was made from */
    void *get_proc; /* the emulator's GL loader, for librashader on the worker */
    _Atomic unsigned long long chain_builds; /* chain jobs running or queued: the share stays bound to its thread */
    _Atomic unsigned long long image_jobs; /* image jobs running or queued: the image share stays bound to its thread */
    const char *program_sources[2]; /* the program job's vertex and fragment text, kept alive by the render thread until it is done */
    struct BtrEmuWorkerJob jobs[BTREMU_WORKER_JOBS];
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
        if (atomic_load_explicit(&worker->jobs[index].state, memory_order_acquire) == BTREMU_WORKER_DECODED) waiting++;
    }
    return waiting;
}

static inline void *btremu_worker_gl(struct BtrEmuRenderWorker *worker, const char *name);

/* One mip level from the one above: each pixel the average of the 2x2 (or 2x1, 1x2) block over it. */
static inline void btremu_worker_halve(const unsigned char *above, int width, int height, unsigned char *below, int belowWidth, int belowHeight) {
    for (int row = 0; row < belowHeight; row++) {
        int top = row * 2, bottom = top + 1 < height ? top + 1 : top;
        for (int column = 0; column < belowWidth; column++) {
            int left = column * 2, right = left + 1 < width ? left + 1 : left;
            const unsigned char *a = above + ((size_t)top * width + left) * 4, *b = above + ((size_t)top * width + right) * 4;
            const unsigned char *c = above + ((size_t)bottom * width + left) * 4, *d = above + ((size_t)bottom * width + right) * 4;
            unsigned char *out = below + ((size_t)row * belowWidth + column) * 4;
            for (int channel = 0; channel < 4; channel++) out[channel] = (unsigned char)((a[channel] + b[channel] + c[channel] + d[channel] + 2) / 4);
        }
    }
}

/* The decoded image as a mipmapped texture, made on the image share, so the render thread never copies a byte.
 * The mips are averaged here on the CPU and every level goes through a staging buffer the worker maps and fills
 * outside any GL call: the driver's lock, shared with the emulator's context, is held only to queue copies, and
 * the GPU does no work for it but those copies. */
static inline void btremu_worker_upload(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job) {
    if (worker->share_images.kind == BTREMU_GL_SHARE_NONE) return;
    size_t total = 0;
    int levels = 0;
    for (int width = job->width, height = job->height;; levels++) {
        total += (size_t)width * (size_t)height * 4u;
        if (width == 1 && height == 1) { levels++; break; }
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }
    unsigned char *mips = (unsigned char *)malloc(total - (size_t)job->width * (size_t)job->height * 4u + 4u);
    if (!mips) return;
    {
        const unsigned char *above = job->pixels;
        unsigned char *below = mips;
        for (int width = job->width, height = job->height; width > 1 || height > 1;) {
            int belowWidth = width > 1 ? width / 2 : 1, belowHeight = height > 1 ? height / 2 : 1;
            btremu_worker_halve(above, width, height, below, belowWidth, belowHeight);
            above = below;
            below += (size_t)belowWidth * (size_t)belowHeight * 4u;
            width = belowWidth;
            height = belowHeight;
        }
    }
    if (!btremu_gl_share_bind(&worker->share_images)) { free(mips); return; }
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
    if (gen && bind && parameter && store && (storage || image) && sub && genBuffers && bindBuffer && bufferData && map && unmap && error && finish && remove) {
        while (error() != 0) {}
        if (!worker->staging_buffer) genBuffers(1, &worker->staging_buffer);
        bindBuffer(0x88EC /* PIXEL_UNPACK_BUFFER */, worker->staging_buffer);
        if (worker->staging_bytes < total) { /* grown once to the largest image; kept for the next */
            bufferData(0x88EC, (ptrdiff_t)total, (const void *)0, 0x88E0 /* STREAM_DRAW */);
            worker->staging_bytes = total;
        }
        unsigned char *staged = (unsigned char *)map(0x88EC, 0, (ptrdiff_t)total, 0x0002 | 0x0008 /* WRITE, INVALIDATE_BUFFER */);
        unsigned int texture = 0;
        if (staged) {
            memcpy(staged, job->pixels, (size_t)job->width * (size_t)job->height * 4u); /* no GL call: the driver's lock is free */
            memcpy(staged + (size_t)job->width * (size_t)job->height * 4u, mips, total - (size_t)job->width * (size_t)job->height * 4u);
            unmap(0x88EC);
            gen(1, &texture);
            bind(0x0DE1, texture);
            if (storage) storage(0x0DE1, levels, 0x8058 /* RGBA8 */, job->width, job->height); /* GL 4.2; macOS's 4.1 gets each level below */
            parameter(0x0DE1, 0x813C /* BASE_LEVEL */, 0);
            parameter(0x0DE1, 0x813D /* MAX_LEVEL */, levels - 1);
            parameter(0x0DE1, 0x2801 /* MIN_FILTER */, 0x2703 /* LINEAR_MIPMAP_LINEAR: plates up to 4400 px shrink without aliasing */);
            parameter(0x0DE1, 0x2800 /* MAG_FILTER */, 0x2601);
            parameter(0x0DE1, 0x2802, 0x812F); /* clamped at the edges */
            parameter(0x0DE1, 0x2803, 0x812F);
            store(0x0CF5 /* UNPACK_ALIGNMENT */, 1);
            size_t offset = 0;
            for (int level = 0, width = job->width, height = job->height; level < levels; level++) {
                if (storage) sub(0x0DE1, level, 0, 0, width, height, 0x1908, 0x1401, (const void *)(uintptr_t)offset);
                else image(0x0DE1, level, 0x8058, width, height, 0, 0x1908, 0x1401, (const void *)(uintptr_t)offset);
                offset += (size_t)width * (size_t)height * 4u;
                width = width > 1 ? width / 2 : 1;
                height = height > 1 ? height / 2 : 1;
            }
            bind(0x0DE1, 0);
        }
        bindBuffer(0x88EC, 0);
        finish(); /* whole before the render thread binds it */
        if (texture && error() == 0) job->texture = texture;
        else if (texture) remove(1, &texture);
    }
    btremu_gl_share_unbind(&worker->share_images);
    free(mips);
    if (job->texture) { stbi_image_free(job->pixels); job->pixels = 0; }
}

static inline void btremu_worker_run_image(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job) {
    int channels = 0;
    double started = btremu_worker_milliseconds();
    job->pixels = stbi_load(job->path, &job->width, &job->height, &channels, 4);
    int whole = job->pixels != 0 && job->width > 0 && job->height > 0;
    if (!whole && job->pixels) { stbi_image_free(job->pixels); job->pixels = 0; }
    if (whole) btremu_worker_upload(worker, job);
    job->milliseconds = btremu_worker_milliseconds() - started;
    atomic_fetch_sub_explicit(&worker->image_jobs, 1u, memory_order_acq_rel);
    int result = !whole ? BTREMU_WORKER_FAILED : job->pixels ? BTREMU_WORKER_DECODED : BTREMU_WORKER_DONE;
    atomic_store_explicit(&job->state, result, memory_order_release);
}

static inline void *btremu_worker_gl(struct BtrEmuRenderWorker *worker, const char *name) { return ((void *(*)(const char *))worker->get_proc)(name); }

/* One frame of the new chain into scratch textures the lane's sizes, here: its pass framebuffers and history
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

static inline void btremu_worker_run_chain(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job) {
    double started = btremu_worker_milliseconds();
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
    job->milliseconds = btremu_worker_milliseconds() - started;
    atomic_fetch_sub_explicit(&worker->chain_builds, 1u, memory_order_acq_rel);
    atomic_store_explicit(&job->state, built ? BTREMU_WORKER_DONE : BTREMU_WORKER_FAILED, memory_order_release);
}

static inline void btremu_worker_run_warm(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job) {
    double started = btremu_worker_milliseconds();
    struct BtrEmuGlShare *shares[2] = { &worker->share, &worker->share_images };
    for (int index = 0; index < 2; index++) { /* each context's first bind, while nothing else waits on this thread */
        if (shares[index]->kind == BTREMU_GL_SHARE_NONE || !btremu_gl_share_bind(shares[index])) continue;
        void (*finish)(void) = (void (*)(void))btremu_worker_gl(worker, "glFinish");
        if (finish) finish();
        btremu_gl_share_unbind(shares[index]);
    }
    job->milliseconds = btremu_worker_milliseconds() - started;
    atomic_fetch_sub_explicit(&worker->chain_builds, 1u, memory_order_acq_rel);
    atomic_store_explicit(&job->state, BTREMU_WORKER_FREE, memory_order_release); /* nobody waits on it: the slot frees itself */
}

static inline unsigned int btremu_worker_shader(struct BtrEmuRenderWorker *worker, unsigned int stage, const char *text) {  /* compiled, or 0 */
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

static inline void btremu_worker_run_program(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job) {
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
    job->milliseconds = btremu_worker_milliseconds() - started;
    atomic_fetch_sub_explicit(&worker->chain_builds, 1u, memory_order_acq_rel);
    atomic_store_explicit(&job->state, program ? BTREMU_WORKER_DONE : BTREMU_WORKER_FAILED, memory_order_release);
}

static inline void *btremu_worker_main(void *argument) {
    struct BtrEmuRenderWorker *worker = (struct BtrEmuRenderWorker *)((uintptr_t)argument & ~(uintptr_t)1);
    int kind = (int)((uintptr_t)argument & (uintptr_t)1); /* thread 0 decodes, thread 1 builds chains */
    int queue = kind == BTREMU_WORKER_IMAGE ? BTREMU_WORKER_QUEUED_IMAGE : BTREMU_WORKER_QUEUED;
    while (!atomic_load_explicit(&worker->stop, memory_order_acquire)) {
        struct BtrEmuWorkerJob *next = 0;
        unsigned long long oldest = ~0ull;
        int holding = kind == BTREMU_WORKER_IMAGE && btremu_worker_decoded_waiting(worker) >= BTREMU_WORKER_WAITING_IMAGES;
        for (int index = 0; !holding && index < BTREMU_WORKER_JOBS; index++) {
            struct BtrEmuWorkerJob *job = &worker->jobs[index];
            if (atomic_load_explicit(&job->state, memory_order_acquire) != queue) continue;
            unsigned long long generation = atomic_load_explicit(&job->generation, memory_order_relaxed);
            if (generation <= oldest) { next = job; oldest = generation; }
        }
        if (next) {
            int expected = queue; /* cancellation can reuse this slot for the other worker */
            if (!atomic_compare_exchange_strong(&next->state, &expected, BTREMU_WORKER_RUNNING)) continue;
            if (kind == BTREMU_WORKER_IMAGE) btremu_worker_run_image(worker, next);
            else if (next->kind == BTREMU_WORKER_WARM) btremu_worker_run_warm(worker, next);
            else if (next->kind == BTREMU_WORKER_PROGRAM) btremu_worker_run_program(worker, next);
            else btremu_worker_run_chain(worker, next);
            continue;
        }
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += 4000000L; /* a signal the render thread sent between the scan and the wait costs at most 4 ms */
        if (until.tv_nsec >= 1000000000L) { until.tv_sec += 1; until.tv_nsec -= 1000000000L; }
        pthread_mutex_lock(&worker->lock);
        pthread_cond_timedwait(&worker->wake, &worker->lock, &until);
        pthread_mutex_unlock(&worker->lock);
    }
    return 0;
}

/* 1 once the threads run (started on first use); 0 when they could not start. */
static inline int btremu_worker_start(struct BtrEmuRenderWorker *worker) {
    int started = atomic_load_explicit(&worker->started, memory_order_acquire);
    if (started != 0) return started > 0;
    const char *disabled = getenv("BTREMU_RENDER_ASYNC");
    if (disabled && disabled[0] == '0') { atomic_store(&worker->started, -1); return 0; }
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

/* On the render thread with the emulator's context current: 1 when chain builds can run on the
 * worker. A new emulator context (GENERATION) makes a new share, once no build holds the old one. */
static inline int btremu_worker_share(struct BtrEmuRenderWorker *worker, unsigned long long generation, void *getProc) {
    if (!btremu_worker_start(worker)) return 0;
    int state = atomic_load_explicit(&worker->share_state, memory_order_acquire);
    if (state != 0 && worker->share_generation == generation) return state > 0;
    if (atomic_load_explicit(&worker->chain_builds, memory_order_acquire) != 0 || atomic_load_explicit(&worker->image_jobs, memory_order_acquire) != 0) return 0; /* an old share is still bound on a worker */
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
    if (made) btremu_worker_submit(worker, BTREMU_WORKER_WARM, "", generation, 0); /* the driver's first bind of a context is slow: now, at the context's start, not at the first switch */
    return made;
}

/* A job for KIND at PATH, or -1 when every slot is taken. No lock: the signal wakes a waiting thread. */
static inline int btremu_worker_submit_sized(struct BtrEmuRenderWorker *worker, int kind, const char *path, unsigned long long generation, int lane, const int *sizes) {
    if (!path || !btremu_worker_start(worker) || (!path[0] && kind != BTREMU_WORKER_WARM)) return -1;
    for (int index = 0; index < BTREMU_WORKER_JOBS; index++) {
        struct BtrEmuWorkerJob *job = &worker->jobs[index];
        if (atomic_load_explicit(&job->state, memory_order_acquire) != BTREMU_WORKER_FREE) continue;
        job->kind = kind;
        atomic_store_explicit(&job->generation, generation, memory_order_relaxed);
        job->lane = lane;
        snprintf(job->path, sizeof(job->path), "%s", path);
        job->pixels = 0;
        job->width = 0;
        job->height = 0;
        job->chain = 0;
        job->milliseconds = 0.0;
        for (int size = 0; size < 4; size++) job->sizes[size] = sizes ? sizes[size] : 0;
        job->texture = 0;
        job->program = 0;
        if (kind == BTREMU_WORKER_IMAGE) atomic_fetch_add_explicit(&worker->image_jobs, 1u, memory_order_acq_rel);
        if (kind != BTREMU_WORKER_IMAGE) atomic_fetch_add_explicit(&worker->chain_builds, 1u, memory_order_acq_rel);
        atomic_store_explicit(&job->state, kind == BTREMU_WORKER_IMAGE ? BTREMU_WORKER_QUEUED_IMAGE : BTREMU_WORKER_QUEUED, memory_order_release);
        pthread_cond_broadcast(&worker->wake);
        return index;
    }
    return -1;
}

static inline int btremu_worker_submit(struct BtrEmuRenderWorker *worker, int kind, const char *path, unsigned long long generation, int lane) { return btremu_worker_submit_sized(worker, kind, path, generation, lane, (const int *)0); }

static inline int btremu_worker_state(struct BtrEmuRenderWorker *worker, int index) {
    if (index < 0 || index >= BTREMU_WORKER_JOBS) return BTREMU_WORKER_FAILED;
    int state = atomic_load_explicit(&worker->jobs[index].state, memory_order_acquire);
    if (state == BTREMU_WORKER_QUEUED_IMAGE) return BTREMU_WORKER_QUEUED;
    return state == BTREMU_WORKER_DECODED ? BTREMU_WORKER_DONE : state;
}

static inline struct BtrEmuWorkerJob *btremu_worker_job(struct BtrEmuRenderWorker *worker, int index) { return index >= 0 && index < BTREMU_WORKER_JOBS ? &worker->jobs[index] : (struct BtrEmuWorkerJob *)0; }

static inline int btremu_worker_cancel_queued(struct BtrEmuRenderWorker *worker, struct BtrEmuWorkerJob *job, int state) {
    if (state != BTREMU_WORKER_QUEUED && state != BTREMU_WORKER_QUEUED_IMAGE) return 0;
    if (!atomic_compare_exchange_strong(&job->state, &state, BTREMU_WORKER_FREE)) return 0;
    if (state == BTREMU_WORKER_QUEUED_IMAGE) atomic_fetch_sub_explicit(&worker->image_jobs, 1u, memory_order_acq_rel);
    else atomic_fetch_sub_explicit(&worker->chain_builds, 1u, memory_order_acq_rel);
    return 1;
}

/* The slot back, with its pixels: a finished chain the caller did not take is the caller's to free in a
 * context that adopted it (btremu_worker_discard_chain). A job still queued is dropped; a running one
 * finishes and is freed by the next call. 1 when the slot is free. */
static inline int btremu_worker_free(struct BtrEmuRenderWorker *worker, int index) {
    struct BtrEmuWorkerJob *job = btremu_worker_job(worker, index);
    if (!job) return 1;
    int state = atomic_load_explicit(&job->state, memory_order_acquire);
    if (state == BTREMU_WORKER_RUNNING) return 0;
    if (state == BTREMU_WORKER_QUEUED || state == BTREMU_WORKER_QUEUED_IMAGE) return btremu_worker_cancel_queued(worker, job, state);
    if (job->pixels) { stbi_image_free(job->pixels); job->pixels = 0; }
    atomic_store_explicit(&job->state, BTREMU_WORKER_FREE, memory_order_release);
    return 1;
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
static inline int btremu_render_worker_cancel_queued(int index) {
    struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index);
    return !job || btremu_worker_cancel_queued(&btremu_render_worker, job, atomic_load_explicit(&job->state, memory_order_acquire));
}
static inline int btremu_render_worker_kind(int index) { struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index); return job ? job->kind : -1; }
static inline int btremu_render_worker_width(int index) { struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index); return job ? job->width : 0; }
static inline int btremu_render_worker_height(int index) { struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index); return job ? job->height : 0; }
static inline double btremu_render_worker_milliseconds(int index) { struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index); return job ? job->milliseconds : 0.0; }

/* ROWS rows of a decoded image, from row FIRST: where glTexSubImage2D reads them. */
static inline void *btremu_render_worker_rows(int index, int first) {
    struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index);
    return job && job->pixels ? (void *)(job->pixels + (size_t)first * (size_t)job->width * 4u) : (void *)0;
}

/* An image the worker uploaded itself, handed over (0 when it left the pixels for the render thread). */
static inline unsigned int btremu_render_worker_take_texture(int index) {
    struct BtrEmuWorkerJob *job = btremu_worker_job(&btremu_render_worker, index);
    if (!job) return 0;
    unsigned int texture = job->texture;
    job->texture = 0;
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
