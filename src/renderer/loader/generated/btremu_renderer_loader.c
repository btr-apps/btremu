/* The three renderer entry points an emulator links, forwarded to libbtremurenderer.so loaded at
 * run time ($BTREMU_RENDERER_LIBRARY, else the loader's search path). Emulators link only this, so
 * a renderer change never rebuilds them; without the library every frame passes through. */

#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef int (*btremu_loader_frame_fn)(void *frame);
typedef void (*btremu_loader_invalidate_fn)(uint64_t context_generation);

static struct {
    int attempted;
    void *game;
    void *post_ui;
    void *invalidate;
} btremu_renderer_loaded;

static void btremu_renderer_loader_load(void) {
    if (btremu_renderer_loaded.attempted != 0) {
        return;
    }
    btremu_renderer_loaded.attempted = 1;
    const char *configured = getenv("BTREMU_RENDERER_LIBRARY");
    const char *path = (configured != NULL && configured[0] != '\0') ? configured : "libbtremurenderer.so";
    void *library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (library == NULL) {
        fprintf(stderr, "btremu-renderer-loader: %s; frames pass through\n", dlerror());
        return;
    }
    btremu_renderer_loaded.game = dlsym(library, "btremu_render_game_gl");
    btremu_renderer_loaded.post_ui = dlsym(library, "btremu_render_post_ui_gl");
    btremu_renderer_loaded.invalidate = dlsym(library, "btremu_render_context_invalidate_gl");
    if (btremu_renderer_loaded.game == NULL ||
        btremu_renderer_loaded.post_ui == NULL ||
        btremu_renderer_loaded.invalidate == NULL) {
        fprintf(stderr, "btremu-renderer-loader: %s lacks the ABI 3 entry points; frames pass through\n", path);
        btremu_renderer_loaded.game = NULL;
        btremu_renderer_loaded.post_ui = NULL;
        btremu_renderer_loaded.invalidate = NULL;
    }
}

static int btremu_renderer_loader_frame(void *entry, void *frame) {
    if (entry == NULL) {
        return 0;
    }
    btremu_loader_frame_fn call;
    memcpy(&call, &entry, sizeof(call));
    return call(frame);
}

int btremu_render_game_gl(void *frame) {
    btremu_renderer_loader_load();
    return btremu_renderer_loader_frame(btremu_renderer_loaded.game, frame);
}

int btremu_render_post_ui_gl(void *frame) {
    btremu_renderer_loader_load();
    return btremu_renderer_loader_frame(btremu_renderer_loaded.post_ui, frame);
}

void btremu_render_context_invalidate_gl(uint64_t context_generation) {
    btremu_renderer_loader_load();
    if (btremu_renderer_loaded.invalidate == NULL) {
        return;
    }
    btremu_loader_invalidate_fn call;
    memcpy(&call, &btremu_renderer_loaded.invalidate, sizeof(call));
    call(context_generation);
}
