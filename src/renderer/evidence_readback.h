/* The final-frame capture without a stall: glReadPixels into a pixel buffer with a fence, mapped once
 * the GPU has written it (a later frame, never waited on), then hashed, checked for game pixels and
 * written as a PPM on a thread that reads the mapping in place. The render thread only issues the copy,
 * polls the fence, and unmaps when the thread is done. One capture at a time. */
#ifndef BTREMU_EVIDENCE_READBACK_H
#define BTREMU_EVIDENCE_READBACK_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BTREMU_EVIDENCE_IDLE 0
#define BTREMU_EVIDENCE_READING 1 /* the copy is queued behind the frame */
#define BTREMU_EVIDENCE_WRITING 2 /* mapped: the thread hashes, checks and writes */
#define BTREMU_EVIDENCE_DONE 3 /* the result is ready for the render thread */
#define BTREMU_EVIDENCE_LANES 4

struct BtrEmuEvidenceReadback {
    _Atomic int state;
    unsigned int buffer;
    size_t buffer_bytes;
    void *sync;
    const unsigned char *pixels; /* the mapping, while WRITING */
    int width;
    int height;
    unsigned long long frame_id;
    unsigned long long context_generation;
    int lanes[BTREMU_EVIDENCE_LANES][4]; /* x, y, width, height of each game picture in the framebuffer */
    int lane_count;
    char path[8192];
    pthread_t thread;
    int thread_started;
    unsigned long long hash; /* results */
    int nonblank;
    int written;
    int read_ok;
    double milliseconds;
};

static struct BtrEmuEvidenceReadback btremu_evidence;

static inline void *btremu_evidence_proc(void *getProc, const char *name) { return ((void *(*)(const char *))getProc)(name); }

static inline int btremu_evidence_game_pixels(const unsigned char *rgba, int width, const struct BtrEmuEvidenceReadback *capture) {
    size_t sampled = 0, lit = 0;
    int minimum = 765, maximum = 0;
    for (int lane = 0; lane < capture->lane_count; lane++) {
        const int *rect = capture->lanes[lane];
        for (int y = rect[1]; y < rect[1] + rect[3] && y < capture->height; y++) {
            if (y < 0) continue;
            for (int x = rect[0]; x < rect[0] + rect[2] && x < width; x++) {
                if (x < 0) continue;
                const unsigned char *pixel = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4;
                int level = pixel[0] + pixel[1] + pixel[2];
                sampled++;
                if (level >= 12) lit++;
                if (level < minimum) minimum = level;
                if (level > maximum) maximum = level;
            }
        }
    }
    size_t required = sampled / 1000;
    if (required < 64) required = 64;
    if (required > sampled) required = sampled;
    return sampled > 0 && lit >= required && maximum - minimum >= 16;
}

static inline int btremu_evidence_write_ppm(const char *path, const unsigned char *rgba, int width, int height) {
    size_t rowBytes = (size_t)width * 3;
    unsigned char *row = (unsigned char *)malloc(rowBytes);
    if (!row) return 0;
    FILE *file = fopen(path, "wb");
    if (!file) { free(row); return 0; }
    int ok = fprintf(file, "P6\n%d %d\n255\n", width, height) > 0;
    for (int y = height - 1; ok && y >= 0; y--) { /* GL rows run bottom up */
        const unsigned char *source = rgba + (size_t)y * (size_t)width * 4;
        for (int x = 0; x < width; x++) { row[x * 3] = source[x * 4]; row[x * 3 + 1] = source[x * 4 + 1]; row[x * 3 + 2] = source[x * 4 + 2]; }
        ok = fwrite(row, 1, rowBytes, file) == rowBytes;
    }
    free(row);
    if (fclose(file) != 0) ok = 0;
    return ok;
}

static inline double btremu_evidence_now_ms(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

static inline void *btremu_evidence_main(void *argument) {
    struct BtrEmuEvidenceReadback *capture = (struct BtrEmuEvidenceReadback *)argument;
    double started = btremu_evidence_now_ms();
    size_t bytes = (size_t)capture->width * (size_t)capture->height * 4;
    unsigned long long value = 1469598103934665603ULL;
    for (size_t index = 0; index < bytes; index++) value = (value ^ (unsigned long long)capture->pixels[index]) * 1099511628211ULL;
    capture->hash = value;
    capture->nonblank = btremu_evidence_game_pixels(capture->pixels, capture->width, capture);
    capture->written = 0;
    if (capture->nonblank && capture->path[0]) {
        char temporary[8300];
        int length = snprintf(temporary, sizeof(temporary), "%s.tmp.%ld", capture->path, (long)getpid());
        if (length > 0 && (size_t)length < sizeof(temporary)) {
            capture->written = btremu_evidence_write_ppm(temporary, capture->pixels, capture->width, capture->height) && rename(temporary, capture->path) == 0;
            if (!capture->written) unlink(temporary);
        }
    }
    capture->milliseconds = btremu_evidence_now_ms() - started;
    atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_DONE, memory_order_release);
    return 0;
}

/* The copy of FRAMEBUFFER's COLOR_BUFFER into the pixel buffer, fenced. 1 queued, 0 not (a GL error, no
 * memory or a capture already in flight). LANES: LANE_COUNT rects of x, y, width, height. */
static inline int btremu_evidence_issue(void *getProc, unsigned long long contextGeneration, unsigned int framebuffer, unsigned int colorBuffer, int width, int height, unsigned long long frameId, const int *lanes, int laneCount, const char *path) {
    struct BtrEmuEvidenceReadback *capture = &btremu_evidence;
    if (!getProc || atomic_load_explicit(&capture->state, memory_order_acquire) != BTREMU_EVIDENCE_IDLE || width < 1 || height < 1) return 0;
    void (*genBuffers)(int, unsigned int *) = (void (*)(int, unsigned int *))btremu_evidence_proc(getProc, "glGenBuffers");
    void (*deleteBuffers)(int, const unsigned int *) = (void (*)(int, const unsigned int *))btremu_evidence_proc(getProc, "glDeleteBuffers");
    void (*bindBuffer)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_evidence_proc(getProc, "glBindBuffer");
    void (*bufferData)(unsigned int, ptrdiff_t, const void *, unsigned int) = (void (*)(unsigned int, ptrdiff_t, const void *, unsigned int))btremu_evidence_proc(getProc, "glBufferData");
    void (*bindFramebuffer)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_evidence_proc(getProc, "glBindFramebuffer");
    void (*readBuffer)(unsigned int) = (void (*)(unsigned int))btremu_evidence_proc(getProc, "glReadBuffer");
    void (*pixelStore)(unsigned int, int) = (void (*)(unsigned int, int))btremu_evidence_proc(getProc, "glPixelStorei");
    void (*readPixels)(int, int, int, int, unsigned int, unsigned int, void *) = (void (*)(int, int, int, int, unsigned int, unsigned int, void *))btremu_evidence_proc(getProc, "glReadPixels");
    void *(*fenceSync)(unsigned int, unsigned int) = (void *(*)(unsigned int, unsigned int))btremu_evidence_proc(getProc, "glFenceSync");
    unsigned int (*getError)(void) = (unsigned int (*)(void))btremu_evidence_proc(getProc, "glGetError");
    if (!genBuffers || !deleteBuffers || !bindBuffer || !bufferData || !bindFramebuffer || !readBuffer || !pixelStore || !readPixels || !fenceSync || !getError) return 0;
    if (capture->context_generation != contextGeneration) { capture->buffer = 0; capture->buffer_bytes = 0; capture->context_generation = contextGeneration; } /* the old context's buffer went with it */
    while (getError() != 0) {}
    size_t bytes = (size_t)width * (size_t)height * 4;
    if (!capture->buffer) genBuffers(1, &capture->buffer);
    bindBuffer(0x88EBu, capture->buffer); /* GL_PIXEL_PACK_BUFFER */
    if (capture->buffer_bytes < bytes) { bufferData(0x88EBu, (ptrdiff_t)bytes, 0, 0x88E9u); capture->buffer_bytes = bytes; } /* GL_STREAM_READ */
    bindFramebuffer(0x8CA8u, framebuffer); /* GL_READ_FRAMEBUFFER */
    readBuffer(colorBuffer);
    static const unsigned int packs[7] = { 0x0D00u, 0x0D01u, 0x0D02u, 0x806Bu, 0x0D04u, 0x0D03u, 0x806Cu }; /* swap, lsb, row length, image height, skip pixels, rows, images */
    for (int index = 0; index < 7; index++) pixelStore(packs[index], 0);
    pixelStore(0x0D05u, 1); /* GL_PACK_ALIGNMENT */
    readPixels(0, 0, width, height, 0x1908u, 0x1401u, 0); /* RGBA, UNSIGNED_BYTE, into the buffer */
    void *sync = fenceSync(0x9117u, 0); /* GL_SYNC_GPU_COMMANDS_COMPLETE */
    bindBuffer(0x88EBu, 0);
    if (getError() != 0 || !sync) {
        void (*deleteSync)(void *) = (void (*)(void *))btremu_evidence_proc(getProc, "glDeleteSync");
        if (sync && deleteSync) deleteSync(sync);
        return 0;
    }
    capture->sync = sync;
    capture->width = width;
    capture->height = height;
    capture->frame_id = frameId;
    capture->lane_count = laneCount < BTREMU_EVIDENCE_LANES ? (laneCount < 0 ? 0 : laneCount) : BTREMU_EVIDENCE_LANES;
    for (int lane = 0; lane < capture->lane_count; lane++) for (int field = 0; field < 4; field++) capture->lanes[lane][field] = lanes[lane * 4 + field];
    snprintf(capture->path, sizeof(capture->path), "%s", path ? path : "");
    capture->hash = 0;
    capture->nonblank = 0;
    capture->written = 0;
    capture->read_ok = 0;
    atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_READING, memory_order_release);
    return 1;
}

/* One look, never a wait: 0 idle, 1 in flight, 2 finished (read the results, then it is idle again). A
 * new context drops a capture in flight: its buffer and fence went with the old one. */
static inline int btremu_evidence_poll(void *getProc, unsigned long long contextGeneration) {
    struct BtrEmuEvidenceReadback *capture = &btremu_evidence;
    int state = atomic_load_explicit(&capture->state, memory_order_acquire);
    if (state == BTREMU_EVIDENCE_IDLE) return 0;
    if (state == BTREMU_EVIDENCE_READING && capture->context_generation != contextGeneration) {
        capture->sync = 0;
        atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_IDLE, memory_order_release);
        return 0;
    }
    void (*bindBuffer)(unsigned int, unsigned int) = (void (*)(unsigned int, unsigned int))btremu_evidence_proc(getProc, "glBindBuffer");
    unsigned char (*unmapBuffer)(unsigned int) = (unsigned char (*)(unsigned int))btremu_evidence_proc(getProc, "glUnmapBuffer");
    if (state == BTREMU_EVIDENCE_READING) {
        unsigned int (*clientWait)(void *, unsigned int, unsigned long long) = (unsigned int (*)(void *, unsigned int, unsigned long long))btremu_evidence_proc(getProc, "glClientWaitSync");
        void (*deleteSync)(void *) = (void (*)(void *))btremu_evidence_proc(getProc, "glDeleteSync");
        void *(*mapRange)(unsigned int, ptrdiff_t, ptrdiff_t, unsigned int) = (void *(*)(unsigned int, ptrdiff_t, ptrdiff_t, unsigned int))btremu_evidence_proc(getProc, "glMapBufferRange");
        if (!clientWait || !deleteSync || !mapRange || !bindBuffer || !unmapBuffer) return 1;
        unsigned int waited = clientWait(capture->sync, 0x1u, 0ull); /* GL_SYNC_FLUSH_COMMANDS_BIT, no timeout */
        if (waited == 0x911Bu) return 1; /* GL_TIMEOUT_EXPIRED: a later frame */
        deleteSync(capture->sync);
        capture->sync = 0;
        if (waited == 0x911Du) { /* GL_WAIT_FAILED */
            capture->read_ok = 0;
            atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_DONE, memory_order_release);
            return 1;
        }
        bindBuffer(0x88EBu, capture->buffer);
        capture->pixels = (const unsigned char *)mapRange(0x88EBu, 0, (ptrdiff_t)((size_t)capture->width * (size_t)capture->height * 4), 0x0001u); /* GL_MAP_READ_BIT */
        bindBuffer(0x88EBu, 0);
        capture->read_ok = capture->pixels != 0;
        if (!capture->read_ok) { atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_DONE, memory_order_release); return 1; }
        atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_WRITING, memory_order_release);
        capture->thread_started = pthread_create(&capture->thread, 0, btremu_evidence_main, capture) == 0;
        if (!capture->thread_started) btremu_evidence_main(capture); /* no thread: here, once */
        return 1;
    }
    if (state == BTREMU_EVIDENCE_WRITING) return 1;
    if (capture->thread_started) { pthread_join(capture->thread, 0); capture->thread_started = 0; }
    if (capture->pixels && bindBuffer && unmapBuffer) {
        if (capture->context_generation == contextGeneration) { bindBuffer(0x88EBu, capture->buffer); unmapBuffer(0x88EBu); bindBuffer(0x88EBu, 0); }
        capture->pixels = 0;
    }
    if (capture->context_generation != contextGeneration) { capture->buffer = 0; capture->buffer_bytes = 0; }
    atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_IDLE, memory_order_release);
    return 2;
}

/* CONTEXT_GENERATION is about to go: a thread reading its mapping finishes first (a capture's few ms), and
 * the capture is dropped with the buffer and fence the context takes with it. */
static inline void btremu_evidence_drop(unsigned long long contextGeneration) {
    struct BtrEmuEvidenceReadback *capture = &btremu_evidence;
    if (capture->context_generation != contextGeneration) return;
    if (capture->thread_started) { pthread_join(capture->thread, 0); capture->thread_started = 0; }
    capture->pixels = 0;
    capture->sync = 0;
    capture->buffer = 0;
    capture->buffer_bytes = 0;
    capture->context_generation = 0;
    atomic_store_explicit(&capture->state, BTREMU_EVIDENCE_IDLE, memory_order_release);
}

static inline unsigned long long btremu_evidence_hash(void) { return btremu_evidence.hash; }
static inline int btremu_evidence_nonblank(void) { return btremu_evidence.nonblank; }
static inline int btremu_evidence_written(void) { return btremu_evidence.written; }
static inline int btremu_evidence_read_ok(void) { return btremu_evidence.read_ok; }
static inline unsigned long long btremu_evidence_frame(void) { return btremu_evidence.frame_id; }
static inline double btremu_evidence_milliseconds(void) { return btremu_evidence.milliseconds; }

#endif
