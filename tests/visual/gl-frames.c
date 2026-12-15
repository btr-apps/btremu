// gl-frames: drives BTREmu's OpenGL renderer the way an emulator's frame path does, with no window, and
// measures what each frame costs the emulator's render thread. Uses CGL on macOS and EGL on Linux.
// Every frame draws a moving test card into the emulator's
// framebuffer, calls btremu_render_game_gl and btremu_render_post_ui_gl, and times the two calls on the CPU
// (CLOCK_MONOTONIC) and on the GPU (GL_TIME_ELAPSED). The renderer reads BTREMU_RENDER_* from the
// environment, as `btremu render-env` writes it.
// GL_FRAMES_ACTIONS=FRAME:ACTION:SLOT[,...] sends action records before the named frames, as the supervisor sends
// them (src/renderer/action_abi.btrc BtrEmuActionRecord, ABI 1): 80:1 is a shader select, 79:1 a bezel select.
// GL_FRAMES_TIMES=1 prints every frame ("frame N cpu MS gpu MS"); GL_FRAMES_HZ=120 paces frames like a display; GL_FRAMES_DEVICE=N picks the EGL device;
// GL_FRAMES_NATIVE=WxH sizes the game's picture (default 320x240); GL_FRAMES_CAPTURE=FILE.ppm writes the last frame.
// The summary line: frames, CPU p50/p95/p99/max, GPU p50/p95/max, and frames whose CPU cost passed 8.33 ms
// (one refresh at 120 Hz).
// build: cc -O2 gl-frames.c -I<btremu_renderer.h dir> -I../../src/renderer -lEGL -ldl -lm -pthread -o gl-frames
// On macOS replace -lEGL -ldl with -framework OpenGL.
// usage: gl-frames LIBRARY WIDTH HEIGHT FRAMES
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "btremu_renderer.h"
#include "shm_record_ring.h"

#ifndef __APPLE__
typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef float GLfloat;
typedef unsigned char GLboolean;
typedef unsigned long long GLuint64;
#endif
#define GL_TEXTURE_2D 0x0DE1
#define GL_RGBA8 0x8058
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FRAMEBUFFER 0x8D40
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_SCISSOR_TEST 0x0C11
#define GL_TIME_ELAPSED 0x88BF
#define GL_QUERY_RESULT 0x8866
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5

static void (*glGenTextures_)(GLsizei, GLuint *);
static void (*glBindTexture_)(GLenum, GLuint);
static void (*glTexImage2D_)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
static void (*glGenFramebuffers_)(GLsizei, GLuint *);
static void (*glBindFramebuffer_)(GLenum, GLuint);
static void (*glFramebufferTexture2D_)(GLenum, GLenum, GLenum, GLuint, GLint);
static GLenum (*glCheckFramebufferStatus_)(GLenum);
static void (*glViewport_)(GLint, GLint, GLsizei, GLsizei);
static void (*glScissor_)(GLint, GLint, GLsizei, GLsizei);
static void (*glEnable_)(GLenum);
static void (*glDisable_)(GLenum);
static void (*glClearColor_)(GLfloat, GLfloat, GLfloat, GLfloat);
static void (*glClear_)(GLenum);
static void (*glFinish_)(void);
static void (*glGenQueries_)(GLsizei, GLuint *);
static void (*glBeginQuery_)(GLenum, GLuint);
static void (*glEndQuery_)(GLenum);
static void (*glGetQueryObjectui64v_)(GLuint, GLenum, GLuint64 *);
static void (*glReadPixels_)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);

#ifdef __APPLE__
static void *procedure(const char *name) { return dlsym(RTLD_DEFAULT, name); }
#else
static void *procedure(const char *name) { return (void *)eglGetProcAddress(name); }
#endif

// The decoder needs a seekable plate. Hold its worker's first unpack
// mapping instead, before calling GL and without stalling the frame thread.
static double milliseconds(void);
static const char *uploadGate;
static pthread_t frameThread;
static _Atomic int held;
static void *(*mapRange)(unsigned int, long, long, unsigned int);

static void *holdUpload(unsigned int target, long offset, long bytes, unsigned int flags) {
    if (target == 0x88ECu && flags == 0x000Au && !atomic_exchange(&held, 1)) { // PIXEL_UNPACK_BUFFER, WRITE | INVALIDATE_BUFFER
        if (pthread_equal(pthread_self(), frameThread)) {
            fprintf(stderr, "gl-frames: unexpected frame-thread upload\n");
            return NULL;
        }
        fprintf(stderr, "gl-frames: holding worker upload\n");
        struct timespec pause = { 0, 1000000 };
        double limit = milliseconds() + 20000.0;
        while (access(uploadGate, F_OK) != 0) {
            if (milliseconds() >= limit) { fprintf(stderr, "gl-frames: upload gate timed out\n"); return NULL; }
            nanosleep(&pause, NULL);
        }
        fprintf(stderr, "gl-frames: releasing worker upload\n");
    }
    return mapRange(target, offset, bytes, flags);
}

static void *heldProcedure(const char *name) {
    return strcmp(name, "glMapBufferRange") == 0 ? (void *)holdUpload : procedure(name);
}

static int loadGl(void) {
#define LOAD(name) if (!(name##_ = procedure(#name))) { fprintf(stderr, "gl-frames: no %s\n", #name); return 0; }
    LOAD(glGenTextures) LOAD(glBindTexture) LOAD(glTexImage2D) LOAD(glGenFramebuffers) LOAD(glBindFramebuffer)
    LOAD(glFramebufferTexture2D) LOAD(glCheckFramebufferStatus) LOAD(glViewport) LOAD(glScissor) LOAD(glEnable)
    LOAD(glDisable) LOAD(glClearColor) LOAD(glClear) LOAD(glFinish) LOAD(glGenQueries) LOAD(glBeginQuery)
    LOAD(glEndQuery) LOAD(glGetQueryObjectui64v) LOAD(glReadPixels)
#undef LOAD
    return 1;
}

#ifdef __APPLE__
static int makeContext(void) {
    CGLPixelFormatAttribute attributes[] = {
        kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
        kCGLPFAAccelerated, kCGLPFAAllowOfflineRenderers, 0
    };
    CGLPixelFormatObj format = NULL;
    GLint count = 0;
    if (CGLChoosePixelFormat(attributes, &format, &count) != kCGLNoError || !format) {
        fprintf(stderr, "gl-frames: no CGL pixel format\n");
        return 0;
    }
    CGLContextObj context = NULL;
    CGLError error = CGLCreateContext(format, NULL, &context);
    CGLReleasePixelFormat(format);
    if (error == kCGLNoError) error = CGLSetCurrentContext(context);
    if (error != kCGLNoError) {
        fprintf(stderr, "gl-frames: cannot bind CGL context (%d)\n", error);
        return 0;
    }
    fprintf(stderr, "gl-frames: CGL 4.1 core\n");
    return 1;
}
#else
static int makeContext(void) {  // a core 3.3+ context on an EGL device, current with no surface
    PFNEGLQUERYDEVICESEXTPROC queryDevices = (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
    PFNEGLGETPLATFORMDISPLAYEXTPROC platformDisplay = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (!queryDevices || !platformDisplay) { fprintf(stderr, "gl-frames: no EGL device platform\n"); return 0; }
    EGLDeviceEXT devices[16];
    EGLint count = 0;
    if (!queryDevices(16, devices, &count) || count < 1) { fprintf(stderr, "gl-frames: no EGL device\n"); return 0; }
    const char *chosen = getenv("GL_FRAMES_DEVICE");
    int index = chosen ? atoi(chosen) : 0;
    if (index < 0 || index >= count) index = 0;
    EGLDisplay display = platformDisplay(EGL_PLATFORM_DEVICE_EXT, devices[index], NULL);
    EGLint major = 0, minor = 0;
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) { fprintf(stderr, "gl-frames: EGL device %d will not initialize\n", index); return 0; }
    EGLint configAttributes[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE };
    EGLConfig config;
    EGLint configs = 0;
    if (!eglChooseConfig(display, configAttributes, &config, 1, &configs) || configs < 1) { fprintf(stderr, "gl-frames: no EGL config\n"); return 0; }
    eglBindAPI(EGL_OPENGL_API);
    EGLint contextAttributes[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) { fprintf(stderr, "gl-frames: no current context (0x%x)\n", eglGetError()); return 0; }
    fprintf(stderr, "gl-frames: EGL %d.%d device %d of %d, %s\n", major, minor, index, count, eglQueryString(display, EGL_VENDOR));
    return 1;
}
#endif

static double threadMilliseconds(void) {  // this thread's CPU time: what the frame cost when the machine is busy with other work
    struct timespec now;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

static double milliseconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

static void journal(uint32_t frame) {  // GL_FRAMES_ACTIONS=FRAME:ACTION:SLOT[,FRAME:ACTION:SLOT...] into $BTREMU_RENDER_STATE_DIR
    static uint64_t sequence = 0;
    static struct BtrEmuShmRecordRing ring;
    const char *directory = getenv("BTREMU_RENDER_STATE_DIR"), *spec = getenv("GL_FRAMES_ACTIONS");
    if (!directory || !spec) return;
    char list[8192];
    snprintf(list, sizeof(list), "%s", spec);
    for (char *entry = strtok(list, ","); entry; entry = strtok(NULL, ",")) {
        unsigned int at = 0;
        int action = 0, slot = 0;
        if (sscanf(entry, "%u:%d:%d", &at, &action, &slot) != 3 || at != frame) continue;
        if (!ring.base) {
            char path[4200];
            snprintf(path, sizeof(path), "%s/%s", directory, BTREMU_ACTION_RING_FILE);
            if (!btremu_shm_record_ring_create(&ring, path, BTREMU_ACTION_RING_CAPACITY, BTREMU_ACTION_RECORD_SIZE)) { fprintf(stderr, "gl-frames: cannot create %s\n", path); return; }
        }
        struct BtrEmuActionWireRecord record = { 1u, (uint32_t)sizeof(struct BtrEmuActionWireRecord), ++sequence, (int64_t)milliseconds(), action, 0, slot, 0, "btremu" };
        btremu_shm_record_ring_write(&ring, &record);
        char log[4200];  // the supervisor's evidence log beside the ring (and what a renderer before the ring read)
        snprintf(log, sizeof(log), "%s/btremu-render-actions.bin", directory);
        FILE *file = fopen(log, "ab");
        if (file) { fwrite(&record, sizeof(record), 1, file); fclose(file); }
        printf("journal %u action %d slot %d\n", frame, action, slot);
    }
}

static int compare(const void *left, const void *right) { double a = *(const double *)left, b = *(const double *)right; return a < b ? -1 : (a > b ? 1 : 0); }

static double percentile(double *sorted, uint32_t count, double fraction) {
    if (count == 0) return 0.0;
    uint32_t at = (uint32_t)(fraction * (double)(count - 1) + 0.5);
    return sorted[at < count ? at : count - 1];
}

int main(int argc, char **argv) {
    if (argc != 5) { fprintf(stderr, "usage: gl-frames LIBRARY WIDTH HEIGHT FRAMES\n"); return 2; }
    int width = atoi(argv[2]), height = atoi(argv[3]);
    uint32_t frames = (uint32_t)atoi(argv[4]);
    if (width < 1 || height < 1 || atoi(argv[4]) < 1) return 2;
    int nativeWidth = 320, nativeHeight = 240;
    const char *native = getenv("GL_FRAMES_NATIVE");
    if (native) sscanf(native, "%dx%d", &nativeWidth, &nativeHeight);
    if (!makeContext() || !loadGl()) return 1;
    BtrEmuRenderGetProc getProc = procedure;
    uploadGate = getenv("GL_FRAMES_UPLOAD_GATE");
    if (uploadGate && *uploadGate) {
        frameThread = pthread_self();
        mapRange = procedure("glMapBufferRange");
        if (!mapRange) { fprintf(stderr, "gl-frames: no glMapBufferRange\n"); return 1; }
        getProc = heldProcedure;
    }
    void *library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) { fprintf(stderr, "gl-frames: %s\n", dlerror()); return 1; }
    int (*game)(BtrEmuRenderFrameGl *) = (int (*)(BtrEmuRenderFrameGl *))dlsym(library, "btremu_render_game_gl");
    int (*post)(BtrEmuRenderFrameGl *) = (int (*)(BtrEmuRenderFrameGl *))dlsym(library, "btremu_render_post_ui_gl");
    if (!game || !post) { fprintf(stderr, "gl-frames: %s lacks the GL entry points\n", argv[1]); return 1; }

    GLuint texture = 0, framebuffer = 0, query = 0;
    glGenTextures_(1, &texture);
    glBindTexture_(GL_TEXTURE_2D, texture);
    glTexImage2D_(GL_TEXTURE_2D, 0, (GLint)GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers_(1, &framebuffer);
    glBindFramebuffer_(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D_(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus_(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "gl-frames: framebuffer incomplete\n"); return 1; }
    glGenQueries_(1, &query);

    double *cpu = calloc(frames, sizeof(double)), *gpu = calloc(frames, sizeof(double)), *thread = calloc(frames, sizeof(double));
    int printEach = getenv("GL_FRAMES_TIMES") != NULL;
    uint32_t late = 0, skipped = 0, errors = 0, firstComposed = 0;
    const char *paced = getenv("GL_FRAMES_HZ");  // a display's refresh, so background work has the wall time it has in a game
    double period = paced && atof(paced) > 0.0 ? 1000.0 / atof(paced) : 0.0, deadline = milliseconds();
    double start = deadline;
    for (uint32_t frame = 1; frame <= frames; frame++) {
        if (period > 0.0) {
            deadline += period;
            double wait = deadline - milliseconds();
            if (wait > 0.0) { struct timespec pause = { (time_t)(wait / 1000.0), (long)(fmod(wait, 1000.0) * 1000000.0) }; nanosleep(&pause, NULL); }
            else deadline = milliseconds();
        }
        journal(frame);
        glBindFramebuffer_(GL_FRAMEBUFFER, framebuffer);  // the emulator draws its picture: a field that changes every frame and a moving bar
        glViewport_(0, 0, width, height);
        glDisable_(GL_SCISSOR_TEST);
        glClearColor_(0.0f, 0.0f, 0.0f, 1.0f);
        glClear_(GL_COLOR_BUFFER_BIT);
        glEnable_(GL_SCISSOR_TEST);
        glScissor_(0, 0, nativeWidth, nativeHeight);
        glClearColor_(0.2f + 0.1f * (float)(frame % 5), 0.4f, 0.6f, 1.0f);
        glClear_(GL_COLOR_BUFFER_BIT);
        glScissor_((int)(frame * 3 % (uint32_t)nativeWidth), 0, 8, nativeHeight);
        glClearColor_(1.0f, 1.0f, 1.0f, 1.0f);
        glClear_(GL_COLOR_BUFFER_BIT);
        glDisable_(GL_SCISSOR_TEST);

        BtrEmuRenderFrameGl request;
        memset(&request, 0, sizeof(request));
        request.abi = BTREMU_RENDER_ABI_GL;
        request.struct_size = (unsigned int)sizeof(request);
        request.frame_id = frame;
        request.framebuffer = framebuffer;
        request.color_buffer = GL_COLOR_ATTACHMENT0;
        request.framebuffer_width = width;
        request.framebuffer_height = height;
        request.presentation_aspect = (float)nativeWidth / (float)nativeHeight;
        request.surface_count = 1;
        request.surfaces[0].width = nativeWidth;
        request.surfaces[0].height = nativeHeight;
        request.surfaces[0].native_width = nativeWidth;
        request.surfaces[0].native_height = nativeHeight;
        request.get_proc = getProc;
        request.context_generation = 1;

        glFinish_();  // the card is drawn: time only BTREmu's share
        glBeginQuery_(GL_TIME_ELAPSED, query);
        double started = milliseconds(), threadStarted = threadMilliseconds();
        int composed = game(&request);
        int overlay = post(&request);
        double spent = milliseconds() - started;
        thread[frame - 1] = threadMilliseconds() - threadStarted;
        glEndQuery_(GL_TIME_ELAPSED);
        GLuint64 elapsed = 0;
        glGetQueryObjectui64v_(query, GL_QUERY_RESULT, &elapsed);  // waits for the GPU: the present the emulator makes next
        cpu[frame - 1] = spent;
        gpu[frame - 1] = (double)elapsed / 1000000.0;
        if (spent > 8.333) late++;
        if (composed != BTREMU_RENDER_APPLIED) skipped++;
        else if (firstComposed == 0) firstComposed = frame;
        if (composed < 0 || overlay < 0) errors++;
        if (printEach) printf("frame %u cpu %.3f gpu %.3f status %d thread %.3f\n", frame, spent, gpu[frame - 1], composed, thread[frame - 1]);
    }
    double duration = milliseconds() - start;
    printf("run frames %u first_composed %u first_composed_cpu %.3f errors %u fps %.2f\n",
        frames, firstComposed, firstComposed ? cpu[firstComposed - 1] : 0.0, errors, frames * 1000.0 / duration);
    const char *capture = getenv("GL_FRAMES_CAPTURE");
    if (capture) {
        unsigned char *pixels = malloc((size_t)width * (size_t)height * 4);
        glBindFramebuffer_(GL_FRAMEBUFFER, framebuffer);
        glReadPixels_(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        FILE *file = fopen(capture, "wb");
        if (file) {
            fprintf(file, "P6\n%d %d\n255\n", width, height);
            for (int row = height - 1; row >= 0; row--) for (int column = 0; column < width; column++) fwrite(pixels + ((size_t)row * (size_t)width + (size_t)column) * 4, 1, 3, file);
            fclose(file);
        }
        free(pixels);
    }
    uint32_t warm = frames > 20 ? 10 : 0;  // the first frames build the context's resources: reported apart
    double first = 0.0;
    for (uint32_t at = 0; at < warm; at++) if (cpu[at] > first) first = cpu[at];
    uint32_t count = frames - warm;
    double *cpuSorted = malloc(count * sizeof(double)), *gpuSorted = malloc(count * sizeof(double));
    memcpy(cpuSorted, cpu + warm, count * sizeof(double));
    memcpy(gpuSorted, gpu + warm, count * sizeof(double));
    qsort(cpuSorted, count, sizeof(double), compare);
    qsort(gpuSorted, count, sizeof(double), compare);
    double *threadSorted = malloc(count * sizeof(double));
    memcpy(threadSorted, thread + warm, count * sizeof(double));
    qsort(threadSorted, count, sizeof(double), compare);
    uint32_t threadLate = 0;
    for (uint32_t at = 0; at < count; at++) if (threadSorted[at] > 8.333) threadLate++;
    printf("summary frames %u warmup_max_cpu %.3f cpu_p50 %.3f cpu_p95 %.3f cpu_p99 %.3f cpu_max %.3f gpu_p50 %.3f gpu_p95 %.3f gpu_max %.3f over_8.33ms %u not_applied %u thread_p99 %.3f thread_max %.3f thread_over_8.33ms %u\n",
        count, first, percentile(cpuSorted, count, 0.5), percentile(cpuSorted, count, 0.95), percentile(cpuSorted, count, 0.99), cpuSorted[count - 1],
        percentile(gpuSorted, count, 0.5), percentile(gpuSorted, count, 0.95), gpuSorted[count - 1], late, skipped, percentile(threadSorted, count, 0.99), threadSorted[count - 1], threadLate);
    return errors ? 1 : 0;
}
