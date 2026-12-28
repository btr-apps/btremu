/* Background worker pool (decode pthread + shared GL context shader/upload threads)
 * and off-frame capture writer for libbtremurenderer. */

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#ifndef GL_SILENCE_DEPRECATION
#define GL_SILENCE_DEPRECATION 1
#endif
#ifndef RGL_PACK_ALIGNMENT
#define RGL_PACK_ALIGNMENT 0x0D05
#endif
#include "renderer_workers.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <OpenGL/OpenGL.h>
#endif

/* ---- Image GL upload helpers (called from compositor, async switch, and staging) ---- */

void btremu_image_upload_base(const RendererDecodedImage *img, struct RendererGlApi *gl) {
    if (img == NULL || img->pixels == NULL || gl == NULL) {
        return;
    }
    gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8,
        img->width, img->height, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, img->pixels);
}

int btremu_image_upload_band(const RendererDecodedImage *img, struct RendererGlApi *gl, int first, long long budget) {
    if (img == NULL || img->pixels == NULL || budget <= 0LL || first >= img->height) {
        return 0;
    }
    long long stride = (long long)img->width * 4LL;
    int rows = (int)(budget / stride);
    if (rows < 1) {
        rows = 1;
    }
    if (rows > img->height - first) {
        rows = img->height - first;
    }
    gl->texture_sub_image_2d((unsigned int)RGL_TEXTURE_2D, 0, 0, first, img->width, rows,
        (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, img->pixels + (size_t)first * (size_t)stride);
    return rows;
}

void btremu_staging_init(RendererImageStaging *staging) {
    memset(staging, 0, sizeof(*staging));
}

void btremu_staging_close(RendererImageStaging *staging, struct RendererGlApi *gl) {
    if (staging == NULL) {
        return;
    }
    if (staging->buffer != 0u && gl != NULL && gl->delete_buffers != NULL) {
        unsigned int buf = staging->buffer;
        gl->delete_buffers(1, &buf);
    }
    staging->buffer = 0u;
    staging->capacity = 0u;
    free(staging->scratch);
    staging->scratch = NULL;
    staging->scratch_capacity = 0u;
}

static bool btremu_staging_stage(RendererImageStaging *staging, struct RendererGlApi *gl,
    const RendererDecodedImage *img, size_t bytes) {
    unsigned int unpack = (unsigned int)RGL_PIXEL_UNPACK_BUFFER;
    if (staging->capacity < bytes) {
        gl->buffer_data(unpack, (long)bytes, NULL, 0x88E0u); /* GL_STREAM_DRAW */
        if (!RendererGlErrors_none(gl)) {
            return false;
        }
        staging->capacity = bytes;
    }
    unsigned char *mapped = (unsigned char *)gl->map_buffer_range(unpack, 0, (long)bytes, 0x000Au);
    if (mapped == NULL) {
        return false;
    }
    btremu_image_fill_mips(img, mapped, staging->scratch);
    return gl->unmap_buffer(unpack) != 0;
}

unsigned int btremu_staging_upload(RendererImageStaging *staging, struct RendererGlApi *gl,
    const RendererDecodedImage *img) {
    if (gl == NULL || img == NULL || img->pixels == NULL ||
        gl->gen_buffers == NULL || gl->delete_buffers == NULL ||
        gl->buffer_data == NULL || gl->map_buffer_range == NULL || gl->unmap_buffer == NULL) {
        return 0u;
    }
    int width = img->width;
    int height = img->height;
    int levels = (int)btremu_mip_levels((unsigned int)width, (unsigned int)height);
    size_t bytes = btremu_mip_chain_bytes((unsigned int)width, (unsigned int)height, 4u);
    size_t base = (size_t)width * (size_t)height * 4u;
    if (levels < 1 || bytes < base || bytes - base > (size_t)2147483646) {
        return 0u;
    }
    if (staging->scratch_capacity < bytes - base) {
        unsigned char *grown = (unsigned char *)realloc(staging->scratch, bytes - base > 0u ? bytes - base : 1u);
        if (grown == NULL) {
            return 0u;
        }
        staging->scratch = grown;
        staging->scratch_capacity = bytes - base;
    }
    RendererGlErrors_clear(gl);
    if (staging->buffer == 0u) {
        unsigned int buf = 0u;
        gl->gen_buffers(1, &buf);
        staging->buffer = buf;
    }
    if (staging->buffer == 0u) {
        return 0u;
    }
    gl->bind_buffer((unsigned int)RGL_PIXEL_UNPACK_BUFFER, staging->buffer);
    unsigned int texture = 0u;
    if (btremu_staging_stage(staging, gl, img, bytes)) {
        gl->gen_textures(1, &texture);
        RendererResources_configureTexture(gl, texture, RGL_LINEAR);
        unsigned int target = (unsigned int)RGL_TEXTURE_2D;
        gl->texture_parameter(target, (unsigned int)RGL_TEXTURE_MAX_LEVEL, levels - 1);
        gl->texture_parameter(target, (unsigned int)RGL_TEXTURE_MIN_FILTER, RGL_LINEAR_MIPMAP_LINEAR);
        gl->pixel_store((unsigned int)RGL_UNPACK_ALIGNMENT, 1);
        bool immutable = gl->texture_storage_2d != NULL;
        if (immutable) {
            gl->texture_storage_2d(target, levels, (unsigned int)RGL_RGBA8, width, height);
        }
        size_t offset = 0u;
        int w = width;
        int h = height;
        for (int level = 0; level < levels; level++) {
            if (immutable) {
                gl->texture_sub_image_2d(target, level, 0, 0, w, h,
                    (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, (void *)(uintptr_t)offset);
            } else {
                gl->texture_image_2d(target, level, RGL_RGBA8, w, h, 0,
                    (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, (void *)(uintptr_t)offset);
            }
            offset += (size_t)w * (size_t)h * 4u;
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
        gl->bind_texture(target, 0u);
    }
    gl->bind_buffer((unsigned int)RGL_PIXEL_UNPACK_BUFFER, 0u);
    if (RendererGlErrors_none(gl)) {
        return texture;
    }
    if (texture != 0u) {
        gl->delete_textures(1, &texture);
    }
    return 0u;
}

/* ---- Platform shared OpenGL worker context (EGL / GLX on Linux, CGL on macOS) ---- */

typedef struct SharedGlContext {
    int kind; /* 0=none, 1=CGL, 2=EGL */
    void *display;
    void *surface;
    void *context;
    void *lib;
} SharedGlContext;

#if defined(__APPLE__)
static bool shared_gl_create(SharedGlContext *out) {
    memset(out, 0, sizeof(*out));
    CGLContextObj cur = CGLGetCurrentContext();
    if (cur == NULL) {
        return false;
    }
    CGLPixelFormatObj pf = CGLGetPixelFormat(cur);
    if (pf == NULL) {
        return false;
    }
    CGLContextObj shared = NULL;
    if (CGLCreateContext(pf, cur, &shared) != kCGLNoError || shared == NULL) {
        return false;
    }
    out->kind = 1;
    out->context = shared;
    return true;
}

static bool shared_gl_make_current(SharedGlContext *ctx) {
    if (ctx->kind == 1 && ctx->context != NULL) {
        return CGLSetCurrentContext((CGLContextObj)ctx->context) == kCGLNoError;
    }
    return false;
}

static void shared_gl_release_current(SharedGlContext *ctx) {
    if (ctx->kind == 1) {
        CGLSetCurrentContext(NULL);
    }
}

static void shared_gl_destroy(SharedGlContext *ctx) {
    if (ctx->kind == 1 && ctx->context != NULL) {
        CGLDestroyContext((CGLContextObj)ctx->context);
    }
    memset(ctx, 0, sizeof(*ctx));
}
#else
typedef void *(*egl_get_current_display_fn)(void);
typedef void *(*egl_get_current_context_fn)(void);
typedef unsigned int (*egl_query_context_fn)(void *, void *, int, int *);
typedef unsigned int (*egl_choose_config_fn)(void *, const int *, void **, int, int *);
typedef void *(*egl_create_pbuffer_fn)(void *, void *, const int *);
typedef void *(*egl_create_context_fn)(void *, void *, void *, const int *);
typedef unsigned int (*egl_make_current_fn)(void *, void *, void *, void *);
typedef unsigned int (*egl_destroy_context_fn)(void *, void *);
typedef unsigned int (*egl_destroy_surface_fn)(void *, void *);
typedef unsigned int (*egl_bind_api_fn)(unsigned int);

static bool shared_gl_create(SharedGlContext *out) {
    memset(out, 0, sizeof(*out));
    void *lib = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_NOLOAD);
    if (lib == NULL) {
        return false;
    }
    egl_get_current_display_fn get_dpy = NULL;
    egl_get_current_context_fn get_ctx = NULL;
    egl_query_context_fn query_ctx = NULL;
    egl_choose_config_fn choose_cfg = NULL;
    egl_create_pbuffer_fn create_pb = NULL;
    egl_create_context_fn create_ctx = NULL;
    egl_destroy_surface_fn destroy_surf = NULL;
    void *p;
    p = dlsym(lib, "eglGetCurrentDisplay"); memcpy(&get_dpy, &p, sizeof(p));
    p = dlsym(lib, "eglGetCurrentContext"); memcpy(&get_ctx, &p, sizeof(p));
    p = dlsym(lib, "eglQueryContext"); memcpy(&query_ctx, &p, sizeof(p));
    p = dlsym(lib, "eglChooseConfig"); memcpy(&choose_cfg, &p, sizeof(p));
    p = dlsym(lib, "eglCreatePbufferSurface"); memcpy(&create_pb, &p, sizeof(p));
    p = dlsym(lib, "eglCreateContext"); memcpy(&create_ctx, &p, sizeof(p));
    p = dlsym(lib, "eglDestroySurface"); memcpy(&destroy_surf, &p, sizeof(p));
    if (!get_dpy || !get_ctx || !query_ctx || !choose_cfg || !create_pb || !create_ctx) {
        return false;
    }
    void *dpy = get_dpy();
    void *cur = get_ctx();
    if (dpy == NULL || cur == NULL) {
        return false;
    }
    int cfg_id = 0;
    if (!query_ctx(dpy, cur, 0x3028, &cfg_id)) { /* EGL_CONFIG_ID */
        return false;
    }
    int cfg_attrs[] = { 0x3028, cfg_id, 0x3038 }; /* EGL_CONFIG_ID, id, EGL_NONE */
    void *cfg = NULL;
    int num = 0;
    if (!choose_cfg(dpy, cfg_attrs, &cfg, 1, &num) || num < 1 || cfg == NULL) {
        return false;
    }
    int pb_attrs[] = { 0x3057, 1, 0x3056, 1, 0x3038 }; /* EGL_WIDTH=1, EGL_HEIGHT=1, EGL_NONE */
    void *surf = create_pb(dpy, cfg, pb_attrs);
    int ctx_attrs[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, 0x3038 }; /* major=3, minor=3, core, EGL_NONE */
    void *ctx = create_ctx(dpy, cfg, cur, ctx_attrs);
    if (ctx == NULL) {
        int fallback_attrs[] = { 0x3098, 3, 0x3038 };
        ctx = create_ctx(dpy, cfg, cur, fallback_attrs);
    }
    if (ctx == NULL) {
        if (surf != NULL && destroy_surf != NULL) {
            destroy_surf(dpy, surf);
        }
        return false;
    }
    out->kind = 2;
    out->display = dpy;
    out->surface = surf;
    out->context = ctx;
    out->lib = lib;
    return true;
}

static bool shared_gl_make_current(SharedGlContext *ctx) {
    if (ctx->kind != 2 || ctx->lib == NULL) {
        return false;
    }
    egl_bind_api_fn bind_api = NULL;
    egl_make_current_fn make_cur = NULL;
    void *p;
    p = dlsym(ctx->lib, "eglBindAPI"); memcpy(&bind_api, &p, sizeof(p));
    p = dlsym(ctx->lib, "eglMakeCurrent"); memcpy(&make_cur, &p, sizeof(p));
    if (bind_api != NULL) {
        bind_api(0x30A2u); /* EGL_OPENGL_API */
    }
    return make_cur != NULL && make_cur(ctx->display, ctx->surface, ctx->surface, ctx->context) != 0u;
}

static void shared_gl_release_current(SharedGlContext *ctx) {
    if (ctx->kind != 2 || ctx->lib == NULL) {
        return;
    }
    egl_make_current_fn make_cur = NULL;
    void *p = dlsym(ctx->lib, "eglMakeCurrent");
    memcpy(&make_cur, &p, sizeof(p));
    if (make_cur != NULL) {
        make_cur(ctx->display, NULL, NULL, NULL);
    }
}

static void shared_gl_destroy(SharedGlContext *ctx) {
    if (ctx->kind == 2 && ctx->lib != NULL) {
        egl_destroy_context_fn destroy_ctx = NULL;
        egl_destroy_surface_fn destroy_surf = NULL;
        void *p;
        p = dlsym(ctx->lib, "eglDestroyContext"); memcpy(&destroy_ctx, &p, sizeof(p));
        p = dlsym(ctx->lib, "eglDestroySurface"); memcpy(&destroy_surf, &p, sizeof(p));
        if (ctx->context != NULL && destroy_ctx != NULL) {
            destroy_ctx(ctx->display, ctx->context);
        }
        if (ctx->surface != NULL && destroy_surf != NULL) {
            destroy_surf(ctx->display, ctx->surface);
        }
    }
    memset(ctx, 0, sizeof(*ctx));
}
#endif

/* ---- Single-lane worker thread (used for decode, shaders, and uploads) ---- */

typedef int (*worker_run_fn)(void *ctx, int slot, int arg);

typedef struct WorkerLane {
    pthread_t thread;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool started;
    bool stop;
    bool busy;
    bool done;
    int slot;
    int arg;
    int result;
    worker_run_fn run;
    void *ctx;
    bool has_gl;
    SharedGlContext gl_ctx;
} WorkerLane;

static void *worker_lane_main(void *raw) {
    WorkerLane *lane = (WorkerLane *)raw;
    bool gl_ok = true;
    if (lane->has_gl) {
        gl_ok = shared_gl_make_current(&lane->gl_ctx);
    }
    pthread_mutex_lock(&lane->mu);
    for (;;) {
        while (!lane->stop && !lane->busy) {
            pthread_cond_wait(&lane->cv, &lane->mu);
        }
        if (lane->stop) {
            break;
        }
        int slot = lane->slot;
        int arg = lane->arg;
        worker_run_fn fn = lane->run;
        void *ctx = lane->ctx;
        pthread_mutex_unlock(&lane->mu);

        int res = gl_ok ? fn(ctx, slot, arg) : 0;

        pthread_mutex_lock(&lane->mu);
        lane->result = res;
        lane->busy = false;
        lane->done = true;
    }
    pthread_mutex_unlock(&lane->mu);
    if (lane->has_gl) {
        shared_gl_release_current(&lane->gl_ctx);
    }
    return NULL;
}

static bool worker_lane_start(WorkerLane *lane, worker_run_fn run, void *ctx, bool with_gl) {
    memset(lane, 0, sizeof(*lane));
    lane->run = run;
    lane->ctx = ctx;
    lane->slot = -1;
    if (with_gl) {
        if (!shared_gl_create(&lane->gl_ctx)) {
            return false;
        }
        lane->has_gl = true;
    }
    pthread_mutex_init(&lane->mu, NULL);
    pthread_cond_init(&lane->cv, NULL);
    if (pthread_create(&lane->thread, NULL, worker_lane_main, lane) != 0) {
        pthread_cond_destroy(&lane->cv);
        pthread_mutex_destroy(&lane->mu);
        if (lane->has_gl) {
            shared_gl_destroy(&lane->gl_ctx);
        }
        return false;
    }
    lane->started = true;
    return true;
}

static void worker_lane_stop(WorkerLane *lane) {
    if (!lane->started) {
        return;
    }
    pthread_mutex_lock(&lane->mu);
    lane->stop = true;
    pthread_cond_signal(&lane->cv);
    pthread_mutex_unlock(&lane->mu);
    pthread_join(lane->thread, NULL);
    pthread_cond_destroy(&lane->cv);
    pthread_mutex_destroy(&lane->mu);
    if (lane->has_gl) {
        shared_gl_destroy(&lane->gl_ctx);
    }
    memset(lane, 0, sizeof(*lane));
}

static bool worker_lane_submit(WorkerLane *lane, int slot, int arg) {
    if (!lane->started) {
        return false;
    }
    pthread_mutex_lock(&lane->mu);
    if (lane->busy || lane->done) {
        pthread_mutex_unlock(&lane->mu);
        return false;
    }
    lane->slot = slot;
    lane->arg = arg;
    lane->result = 0;
    lane->busy = true;
    lane->done = false;
    pthread_cond_signal(&lane->cv);
    pthread_mutex_unlock(&lane->mu);
    return true;
}

/* Returns 0 if pending, 1 if done (and writes *out_result). */
static int worker_lane_poll(WorkerLane *lane, int *out_result) {
    if (!lane->started) {
        return 0;
    }
    pthread_mutex_lock(&lane->mu);
    if (!lane->done) {
        pthread_mutex_unlock(&lane->mu);
        return 0;
    }
    if (out_result != NULL) {
        *out_result = lane->result;
    }
    lane->done = false;
    lane->slot = -1;
    pthread_mutex_unlock(&lane->mu);
    return 1;
}

/* ---- RendererWorkerPool ---- */

typedef struct WorkerPool {
    bool open;
    struct RendererGlApi *gl;
    void *loader;
    unsigned long long generation;
    RendererImageStaging staging;
    RendererWork slots[32];
    int decoding;
    int uploading;
    int building;
    int occupied;
    WorkerLane decode_lane;
    WorkerLane shader_lane;
    WorkerLane upload_lane;
    bool has_shaders;
    bool has_uploads;
} WorkerPool;

static WorkerPool g_pool;

static unsigned int work_scratch_tex(struct RendererGlApi *gl, int width, int height) {
    unsigned int tex = 0u;
    gl->gen_textures(1, &tex);
    RendererResources_configureTexture(gl, tex, RGL_LINEAR);
    gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, width, height, 0,
        (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, NULL);
    return tex;
}

static void work_prewarm(WorkerPool *pool, RendererWork *work, BtrEmuLibrashaderOpenGLChain *chain) {
    struct RendererGlApi *gl = pool->gl;
    unsigned int input = work_scratch_tex(gl, work->input_width, work->input_height);
    unsigned int output = work_scratch_tex(gl, work->output_width, work->output_height);
    gl->bind_texture((unsigned int)RGL_TEXTURE_2D, 0u);
    bool warmed = false;
    if (input != 0u && output != 0u) {
        warmed = btremu_libra_chain_render(chain,
            input, (unsigned int)RGL_RGBA8, (unsigned int)work->input_width, (unsigned int)work->input_height,
            output, (unsigned int)RGL_RGBA8, (unsigned int)work->output_width, (unsigned int)work->output_height,
            0u, false, 1, 0u, (float)work->input_width / (float)work->input_height, 60.0f, 16u,
            pool->generation) == BTREMU_LIBRASHADER_RENDERED;
    }
    if (getenv("BTREMU_RENDER_DEBUG") != NULL) {
        fprintf(stderr, "btremu-renderer: worker prewarm lane %d %dx%d to %dx%d ok=%d\n",
            work->lane, work->input_width, work->input_height, work->output_width, work->output_height, warmed ? 1 : 0);
    }
    gl->delete_textures(1, &input);
    gl->delete_textures(1, &output);
}

static bool work_build_chain(WorkerPool *pool, RendererWork *work) {
    BtrEmuLibrashaderOpenGLChain *chain = btremu_libra_chain_new(pool->loader, pool->generation);
    if (chain == NULL) {
        return false;
    }
    if (!btremu_libra_chain_create(chain, work->path, 330u, false, false, false, true, true)) {
        btremu_libra_chain_print_error(chain);
        btremu_libra_chain_free(chain);
        return false;
    }
    work_prewarm(pool, work, chain);
    if (!btremu_libra_chain_release_for_handoff(chain)) {
        btremu_libra_chain_print_error(chain);
        btremu_libra_chain_close(chain, pool->generation);
        btremu_libra_chain_free(chain);
        return false;
    }
    work->chain = chain;
    return true;
}

static bool work_link_program(WorkerPool *pool, RendererWork *work) {
    struct RendererCompositorSource source;
    source.vertex = NULL;
    source.fragment = NULL;
    if (!RendererCompositorFiles_load(&source)) {
        RendererFallbackCompositor_use(&source);
    }
    work->program = RendererResources_link(pool->gl, &source);
    RendererCompositorFiles_discard(&source);
    return work->program != 0u;
}

static int run_decode_job(void *raw, int slot, int arg) {
    (void)arg;
    WorkerPool *pool = (WorkerPool *)raw;
    RendererWork *work = &pool->slots[slot];
    double start = RendererPhases_clock(0);
    bool ok = btremu_image_decode_file(&work->image, work->path);
    work->elapsed = RendererPhases_clock(0) - start;
    return ok ? 1 : 0;
}

static int run_gl_job(void *raw, int slot, int arg) {
    WorkerPool *pool = (WorkerPool *)raw;
    RendererWork *work = &pool->slots[slot];
    double start = RendererPhases_clock(0);
    bool ok = true;
    if (arg == (int)RENDER_PROGRAM) {
        ok = work_link_program(pool, work);
    } else if (arg == (int)RENDER_CHAIN) {
        ok = work_build_chain(pool, work);
    } else if (arg == (int)RENDER_UPLOAD) {
        work->texture = btremu_staging_upload(&pool->staging, pool->gl, &work->image);
        if (work->texture != 0u) {
            btremu_image_clear(&work->image);
        } else {
            ok = false;
        }
    }
    work->elapsed += RendererPhases_clock(0) - start;
    return ok ? 1 : 0;
}

static void work_recycle_internal(WorkerPool *pool, RendererWork *work, bool context_is_current) {
    if (work->chain != NULL) {
        if (context_is_current) {
            BtrEmuLibrashaderOpenGLChain *c = btremu_work_take_chain(work);
            if (c != NULL) {
                btremu_libra_chain_close(c, pool->generation);
                btremu_libra_chain_free(c);
            }
        } else {
            btremu_libra_chain_abandon(work->chain);
            btremu_libra_chain_free(work->chain);
            work->chain = NULL;
        }
    }
    if (context_is_current && work->texture != 0u && pool->gl != NULL) {
        unsigned int tex = work->texture;
        pool->gl->delete_textures(1, &tex);
    }
    if (context_is_current && work->program != 0u && pool->gl != NULL) {
        pool->gl->delete_program(work->program);
    }
    work->texture = 0u;
    work->program = 0u;
    btremu_image_clear(&work->image);
    work->stage = RENDER_FREE;
    work->discarded = false;
    work->elapsed = 0.0;
}

void btremu_workers_open(struct RendererGlApi *gl, struct BtrEmuRenderFrameGl *frame, unsigned long long generation) {
    if (g_pool.open) {
        return;
    }
    memset(&g_pool, 0, sizeof(g_pool));
    g_pool.open = true;
    g_pool.gl = gl;
    g_pool.generation = generation;
    g_pool.decoding = -1;
    g_pool.uploading = -1;
    g_pool.building = -1;
    if (frame != NULL) {
        memcpy(&g_pool.loader, &frame->get_proc, sizeof(g_pool.loader));
    }
    btremu_staging_init(&g_pool.staging);
    worker_lane_start(&g_pool.decode_lane, run_decode_job, &g_pool, false);
    const char *wanted = getenv("BTREMU_RENDER_ASYNC_CHAINS");
    if (wanted == NULL || wanted[0] != '0') {
        g_pool.has_shaders = worker_lane_start(&g_pool.shader_lane, run_gl_job, &g_pool, true);
        if (g_pool.has_shaders) {
            g_pool.has_uploads = worker_lane_start(&g_pool.upload_lane, run_gl_job, &g_pool, true);
        }
    }
}

void btremu_workers_close(bool context_is_current) {
    if (!g_pool.open) {
        return;
    }
    worker_lane_stop(&g_pool.decode_lane);
    worker_lane_stop(&g_pool.shader_lane);
    worker_lane_stop(&g_pool.upload_lane);
    if (context_is_current) {
        btremu_staging_close(&g_pool.staging, g_pool.gl);
    } else {
        free(g_pool.staging.scratch);
        g_pool.staging.scratch = NULL;
    }
    for (int i = 0; i < 32; i++) {
        work_recycle_internal(&g_pool, &g_pool.slots[i], context_is_current);
    }
    memset(&g_pool, 0, sizeof(g_pool));
}

bool btremu_workers_shared(void) {
    return g_pool.open && g_pool.has_shaders;
}

RendererWork *btremu_workers_job(int index) {
    if (!g_pool.open || index < 0 || index >= 32) {
        return NULL;
    }
    return &g_pool.slots[index];
}

int btremu_workers_request(RendererWorkStage stage, const char *path) {
    if (!g_pool.open) {
        return -1;
    }
    for (int i = 0; i < 32; i++) {
        RendererWork *work = &g_pool.slots[i];
        if (work->stage != RENDER_FREE) {
            continue;
        }
        snprintf(work->path, sizeof(work->path), "%s", path != NULL ? path : "");
        work->stage = stage;
        work->discarded = false;
        work->elapsed = 0.0;
        g_pool.occupied++;
        return i;
    }
    return -1;
}

int btremu_workers_request_chain(const char *path, int lane, struct RendererLaneGeometry *size) {
    int idx = btremu_workers_request(RENDER_CHAIN, path);
    if (idx >= 0 && size != NULL) {
        RendererWork *work = &g_pool.slots[idx];
        work->lane = lane;
        work->input_width = size->native_width;
        work->input_height = size->native_height;
        work->output_width = size->output_width;
        work->output_height = size->output_height;
    }
    return idx;
}

void btremu_workers_recycle(int index, bool context_is_current) {
    if (!g_pool.open || index < 0 || index >= 32) {
        return;
    }
    RendererWork *work = &g_pool.slots[index];
    if (work->stage == RENDER_RUNNING) {
        work->discarded = true;
        return;
    }
    if (work->stage != RENDER_FREE) {
        work_recycle_internal(&g_pool, work, context_is_current);
        g_pool.occupied--;
    }
}

static void workers_finish(int index, RendererWorkStage stage) {
    RendererWork *work = &g_pool.slots[index];
    work->stage = stage;
    if (work->discarded) {
        btremu_workers_recycle(index, true);
    }
}

void btremu_workers_pump(void) {
    if (!g_pool.open || g_pool.occupied == 0) {
        return;
    }
    int res = 0;
    if (g_pool.decoding >= 0 && worker_lane_poll(&g_pool.decode_lane, &res)) {
        RendererWorkStage next = g_pool.has_uploads ? RENDER_UPLOAD : RENDER_READY;
        workers_finish(g_pool.decoding, res == 1 ? next : RENDER_FAILED);
        g_pool.decoding = -1;
    }
    if (g_pool.building >= 0 && worker_lane_poll(&g_pool.shader_lane, &res)) {
        workers_finish(g_pool.building, res == 1 ? RENDER_READY : RENDER_FAILED);
        g_pool.building = -1;
    }
    if (g_pool.uploading >= 0 && worker_lane_poll(&g_pool.upload_lane, &res)) {
        workers_finish(g_pool.uploading, res == 1 ? RENDER_READY : RENDER_FAILED);
        g_pool.uploading = -1;
    }
    int decode = -1;
    int waiting = g_pool.uploading < 0 ? 0 : 1;
    for (int i = 0; i < 32; i++) {
        RendererWork *work = &g_pool.slots[i];
        if (work->stage == RENDER_FREE || work->stage == RENDER_RUNNING) {
            continue;
        }
        if (work->stage == RENDER_DECODE && decode < 0) {
            decode = i;
        }
        if (work->stage == RENDER_READY && work->image.pixels != NULL) {
            waiting++;
        }
        if (work->stage == RENDER_UPLOAD) {
            waiting++;
            if (g_pool.uploading < 0 && g_pool.has_uploads && worker_lane_submit(&g_pool.upload_lane, i, (int)RENDER_UPLOAD)) {
                work->stage = RENDER_RUNNING;
                g_pool.uploading = i;
            }
        }
        if (work->stage == RENDER_PROGRAM || work->stage == RENDER_CHAIN) {
            if (g_pool.building < 0 && g_pool.has_shaders && worker_lane_submit(&g_pool.shader_lane, i, (int)work->stage)) {
                work->stage = RENDER_RUNNING;
                g_pool.building = i;
            }
        }
    }
    if (waiting < 2 && decode >= 0 && g_pool.decoding < 0 &&
        worker_lane_submit(&g_pool.decode_lane, decode, (int)RENDER_DECODE)) {
        g_pool.slots[decode].stage = RENDER_RUNNING;
        g_pool.decoding = decode;
    }
}

BtrEmuLibrashaderOpenGLChain *btremu_work_take_chain(RendererWork *work) {
    if (work == NULL || work->chain == NULL) {
        return NULL;
    }
    BtrEmuLibrashaderOpenGLChain *chain = work->chain;
    work->chain = NULL;
    if (btremu_libra_chain_adopt(chain)) {
        return chain;
    }
    btremu_libra_chain_free(chain);
    return NULL;
}

unsigned int btremu_work_take_texture(RendererWork *work) {
    if (work == NULL) {
        return 0u;
    }
    unsigned int tex = work->texture;
    work->texture = 0u;
    return tex;
}

unsigned int btremu_work_take_program(RendererWork *work) {
    if (work == NULL) {
        return 0u;
    }
    unsigned int prog = work->program;
    work->program = 0u;
    return prog;
}

bool btremu_work_pending(const RendererWork *work) {
    return work != NULL && work->stage != RENDER_READY && work->stage != RENDER_FAILED;
}

/* ---- Off-frame capture writer ---- */

RendererCapture *RendererFrameCapture = NULL;

typedef struct CaptureJob {
    RendererCapture *cap;
    unsigned char *rgba;
    int width;
    int height;
    unsigned long long frame_id;
    pthread_t thread;
    bool running;
    bool finished;
} CaptureJob;

static CaptureJob g_capture_job;

static bool capture_has_picture(const RendererCapture *cap, int width, int height, const unsigned char *rgba) {
    int sampled = 0;
    int lit = 0;
    int minimum = 765;
    int maximum = 0;
    for (int lane = 0; lane < cap->lanes; lane++) {
        int left = cap->bounds[lane * 4];
        int bottom = cap->bounds[lane * 4 + 1];
        long long right = (long long)left + cap->bounds[lane * 4 + 2];
        long long top = (long long)bottom + cap->bounds[lane * 4 + 3];
        for (int y = bottom < 0 ? 0 : bottom; y < top && y < height; y++) {
            for (int x = left < 0 ? 0 : left; x < right && x < width; x++) {
                size_t offset = (size_t)((y * width + x) * 4);
                int level = (int)rgba[offset] + (int)rgba[offset + 1] + (int)rgba[offset + 2];
                sampled++;
                if (level >= 12) {
                    lit++;
                }
                if (level < minimum) {
                    minimum = level;
                }
                if (level > maximum) {
                    maximum = level;
                }
            }
        }
    }
    int required = sampled / 1000;
    if (required < 64) {
        required = 64;
    }
    if (required > sampled) {
        required = sampled;
    }
    return sampled > 0 && lit >= required && maximum - minimum >= 16;
}

static bool capture_write_ppm(const char *path, int width, int height, const unsigned char *rgba) {
    if (path == NULL || path[0] == '\0') {
        return false;
    }
    char tmp[8256];
    snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
    FILE *file = fopen(tmp, "wb");
    if (file == NULL) {
        return false;
    }
    bool ok = fprintf(file, "P6\n%d %d\n255\n", width, height) > 0;
    unsigned char *row = (unsigned char *)malloc((size_t)width * 3u);
    if (row == NULL) {
        fclose(file);
        unlink(tmp);
        return false;
    }
    for (int y = height - 1; ok && y >= 0; y--) {
        const unsigned char *src = rgba + (size_t)y * (size_t)width * 4u;
        for (int x = 0; x < width; x++) {
            row[x * 3] = src[x * 4];
            row[x * 3 + 1] = src[x * 4 + 1];
            row[x * 3 + 2] = src[x * 4 + 2];
        }
        ok = fwrite(row, 1u, (size_t)width * 3u, file) == (size_t)width * 3u;
    }
    free(row);
    if (fclose(file) != 0) {
        ok = false;
    }
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return false;
    }
    return true;
}

static void *capture_thread_main(void *raw) {
    CaptureJob *job = (CaptureJob *)raw;
    double started = RendererPhases_clock(0);
    size_t total = (size_t)job->width * (size_t)job->height * 4u;
    unsigned long long value = 1469598103934665603ULL;
    for (size_t i = 0u; i < total; i++) {
        value = (value ^ (unsigned long long)job->rgba[i]) * 1099511628211ULL;
    }
    job->cap->frame = job->frame_id;
    job->cap->hash = value;
    job->cap->nonblank = capture_has_picture(job->cap, job->width, job->height, job->rgba);
    job->cap->written = job->cap->nonblank && capture_write_ppm(job->cap->path, job->width, job->height, job->rgba);
    job->cap->milliseconds = RendererPhases_clock(0) - started;
    free(job->rgba);
    job->rgba = NULL;
    job->finished = true;
    return NULL;
}

RendererCapture *btremu_capture_new(void) {
    RendererCapture *cap = (RendererCapture *)calloc(1, sizeof(*cap));
    if (cap == NULL) {
        return NULL;
    }
    const char *root = RendererStatePaths_root();
    if (root != NULL && root[0] != '\0') {
        snprintf(cap->path, sizeof(cap->path), "%s/btremu-render-final.ppm", root);
    }
    return cap;
}

bool btremu_capture_issue(RendererCapture *cap, struct RendererGlApi *gl,
    struct BtrEmuRenderFrameGl *frame, struct RendererCompositionGeometry *geometry) {
    if (cap == NULL || gl == NULL || frame == NULL || geometry == NULL || cap->pending) {
        return false;
    }
    if (frame->framebuffer_width < 1 || frame->framebuffer_height < 1 || gl->read_pixels == NULL) {
        return false;
    }
    size_t bytes = (size_t)frame->framebuffer_width * (size_t)frame->framebuffer_height * 4u;
    unsigned char *rgba = (unsigned char *)malloc(bytes);
    if (rgba == NULL) {
        return false;
    }
    RendererGlErrors_clear(gl);
    gl->bind_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER, frame->framebuffer);
    if (frame->color_buffer != 0u && gl->read_buffer != NULL) {
        gl->read_buffer(frame->color_buffer);
    }
    gl->pixel_store((unsigned int)RGL_PACK_ALIGNMENT, 1);
    gl->read_pixels(0, 0, frame->framebuffer_width, frame->framebuffer_height,
        (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, rgba);
    if (!RendererGlErrors_none(gl)) {
        free(rgba);
        return false;
    }
    cap->lanes = geometry->lane_count < 4 ? geometry->lane_count : 4;
    for (int i = 0; i < cap->lanes; i++) {
        cap->bounds[i * 4] = geometry->lanes[i].output_x;
        cap->bounds[i * 4 + 1] = geometry->lanes[i].output_y;
        cap->bounds[i * 4 + 2] = geometry->lanes[i].output_width;
        cap->bounds[i * 4 + 3] = geometry->lanes[i].output_height;
    }
    memset(&g_capture_job, 0, sizeof(g_capture_job));
    g_capture_job.cap = cap;
    g_capture_job.rgba = rgba;
    g_capture_job.width = frame->framebuffer_width;
    g_capture_job.height = frame->framebuffer_height;
    g_capture_job.frame_id = frame->frame_id;
    g_capture_job.running = true;
    g_capture_job.finished = false;
    if (pthread_create(&g_capture_job.thread, NULL, capture_thread_main, &g_capture_job) != 0) {
        free(rgba);
        g_capture_job.running = false;
        return false;
    }
    cap->pending = true;
    return true;
}

bool btremu_capture_completed(RendererCapture *cap, unsigned long long generation) {
    (void)generation;
    if (cap == NULL || !cap->pending) {
        return false;
    }
    if (g_capture_job.running && !g_capture_job.finished) {
        return false;
    }
    if (g_capture_job.running) {
        pthread_join(g_capture_job.thread, NULL);
        g_capture_job.running = false;
    }
    cap->pending = false;
    cap->succeeded = true;
    return true;
}

void btremu_capture_close(RendererCapture *cap) {
    if (cap == NULL) {
        return;
    }
    if (g_capture_job.running) {
        pthread_join(g_capture_job.thread, NULL);
        g_capture_job.running = false;
    }
    free(g_capture_job.rgba);
    g_capture_job.rgba = NULL;
    cap->pending = false;
    free(cap);
}
