#ifndef BTREMU_NATIVE_RENDERER_WORKERS_H
#define BTREMU_NATIVE_RENDERER_WORKERS_H

#include "librashader_gl.h"
#include "renderer_image.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct RendererGlApi;
struct BtrEmuRenderFrameGl;
struct RendererLaneGeometry;
struct RendererCompositionGeometry;

typedef enum RendererWorkStage {
    RENDER_FREE = 0,
    RENDER_DECODE = 1,
    RENDER_UPLOAD = 2,
    RENDER_CHAIN = 3,
    RENDER_PROGRAM = 4,
    RENDER_RUNNING = 5,
    RENDER_READY = 6,
    RENDER_FAILED = 7
} RendererWorkStage;

typedef struct RendererWork {
    RendererWorkStage stage;
    bool discarded;
    char path[4096];
    RendererDecodedImage image;
    unsigned int texture;
    unsigned int program;
    BtrEmuLibrashaderOpenGLChain *chain;
    double elapsed;
    int lane;
    int input_width;
    int input_height;
    int output_width;
    int output_height;
} RendererWork;

void btremu_workers_open(struct RendererGlApi *gl, struct BtrEmuRenderFrameGl *frame, unsigned long long generation);
void btremu_workers_close(bool context_is_current);
bool btremu_workers_shared(void);
RendererWork *btremu_workers_job(int index);
int btremu_workers_request(RendererWorkStage stage, const char *path);
int btremu_workers_request_chain(const char *path, int lane, struct RendererLaneGeometry *size);
void btremu_workers_recycle(int index, bool context_is_current);
void btremu_workers_pump(void);
BtrEmuLibrashaderOpenGLChain *btremu_work_take_chain(RendererWork *work);
unsigned int btremu_work_take_texture(RendererWork *work);
unsigned int btremu_work_take_program(RendererWork *work);
bool btremu_work_pending(const RendererWork *work);

typedef struct RendererCapture {
    int bounds[16];
    int lanes;
    char path[8192];
    unsigned long long frame;
    unsigned long long hash;
    bool nonblank;
    bool written;
    double milliseconds;
    bool pending;
    bool succeeded;
} RendererCapture;

extern RendererCapture *RendererFrameCapture;

RendererCapture *btremu_capture_new(void);
bool btremu_capture_issue(RendererCapture *cap, struct RendererGlApi *gl,
    struct BtrEmuRenderFrameGl *frame, struct RendererCompositionGeometry *geometry);
bool btremu_capture_completed(RendererCapture *cap, unsigned long long generation);
void btremu_capture_close(RendererCapture *cap);

#endif
