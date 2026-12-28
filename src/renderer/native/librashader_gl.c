#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "librashader_gl.h"

#include <stdlib.h>
#include <string.h>

static void btremu_libra_error_clear(BtrEmuLibrashaderOpenGLChain *chain) {
    if (chain->error != (libra_error_t)0) {
        libra_error_t err = chain->error;
        libra_error_free(&err);
        chain->error = err;
    }
}

static bool btremu_libra_error_capture(BtrEmuLibrashaderOpenGLChain *chain, libra_error_t err) {
    btremu_libra_error_clear(chain);
    chain->error = err;
    return (void *)chain->error == NULL;
}

static void btremu_libra_begin(BtrEmuLibrashaderOpenGLChain *chain) {
    btremu_libra_error_clear(chain);
    chain->failure = BTREMU_LIBRASHADER_FAILURE_NONE;
}

static bool btremu_libra_on_generation(const BtrEmuLibrashaderOpenGLChain *chain, unsigned long long gen) {
    return chain->context_generation != 0ULL && chain->context_generation == gen;
}

BtrEmuLibrashaderOpenGLChain *btremu_libra_chain_new(void *loader, unsigned long long context_generation) {
    BtrEmuLibrashaderOpenGLChain *chain = (BtrEmuLibrashaderOpenGLChain *)calloc(1, sizeof(*chain));
    if (chain == NULL) {
        return NULL;
    }
    chain->loader = loader;
    chain->context_generation = context_generation;
    chain->failure = BTREMU_LIBRASHADER_FAILURE_NONE;
    return chain;
}

void btremu_libra_chain_free(BtrEmuLibrashaderOpenGLChain *chain) {
    if (chain == NULL) {
        return;
    }
    btremu_libra_chain_abandon(chain);
    free(chain);
}

bool btremu_libra_chain_create(BtrEmuLibrashaderOpenGLChain *chain, const char *preset_path,
    unsigned int glsl_version, bool use_dsa, bool force_no_mipmaps, bool disable_cache,
    bool original_aspect_uniforms, bool frametime_uniforms) {
    if (chain == NULL) {
        return false;
    }
    btremu_libra_begin(chain);
    if ((void *)chain->handle != NULL) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_ALREADY_ACTIVE;
        return false;
    }
    if (preset_path == NULL || chain->loader == NULL || chain->context_generation == 0ULL) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_INVALID_ARGUMENT;
        return false;
    }

    struct libra_preset_opt_t preset_opt;
    memset(&preset_opt, 0, sizeof(preset_opt));
    preset_opt.version = LIBRASHADER_CURRENT_VERSION;
    preset_opt.original_aspect_uniforms = original_aspect_uniforms;
    preset_opt.frametime_uniforms = frametime_uniforms;

    libra_shader_preset_t preset = (libra_shader_preset_t)0;
    if (!btremu_libra_error_capture(chain,
            libra_preset_create_with_options(preset_path, (libra_preset_ctx_t *)0, &preset_opt, &preset))) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_LIBRARY;
        return false;
    }

    struct filter_chain_gl_opt_t options;
    memset(&options, 0, sizeof(options));
    options.version = LIBRASHADER_CURRENT_VERSION;
    options.glsl_version = glsl_version;
    options.use_dsa = use_dsa;
    options.force_no_mipmaps = force_no_mipmaps;
    options.disable_cache = disable_cache;

    libra_gl_loader_t gl_loader;
    memcpy(&gl_loader, &chain->loader, sizeof(gl_loader));

    libra_gl_filter_chain_t created_handle = (libra_gl_filter_chain_t)0;
    bool created = btremu_libra_error_capture(chain,
        libra_gl_filter_chain_create(&preset, gl_loader, &options, &created_handle));
    if (!created) {
        if ((void *)created_handle != NULL) {
            libra_error_t close_err = libra_gl_filter_chain_free(&created_handle);
            if ((void *)close_err != NULL) {
                libra_error_free(&close_err);
            }
        }
        chain->failure = BTREMU_LIBRASHADER_FAILURE_LIBRARY;
        return false;
    }
    chain->handle = created_handle;
    return true;
}

int btremu_libra_chain_render(BtrEmuLibrashaderOpenGLChain *chain,
    unsigned int input_texture, unsigned int input_format, unsigned int input_width, unsigned int input_height,
    unsigned int output_texture, unsigned int output_format, unsigned int output_width, unsigned int output_height,
    size_t frame_count, bool clear_history, int frame_direction, unsigned int rotation,
    float aspect_ratio, float frames_per_second, unsigned int frametime_delta_ms,
    unsigned long long context_generation) {
    if (chain == NULL) {
        return BTREMU_LIBRASHADER_PASSTHROUGH;
    }
    btremu_libra_begin(chain);
    if ((void *)chain->handle == NULL) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_NOT_ACTIVE;
        return BTREMU_LIBRASHADER_PASSTHROUGH;
    }
    if (!btremu_libra_on_generation(chain, context_generation)) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_WRONG_CONTEXT;
        return BTREMU_LIBRASHADER_PASSTHROUGH;
    }
    if (input_texture == 0u || output_texture == 0u ||
        input_width == 0u || input_height == 0u ||
        output_width == 0u || output_height == 0u) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_INVALID_ARGUMENT;
        return BTREMU_LIBRASHADER_PASSTHROUGH;
    }

    struct libra_image_gl_t input;
    memset(&input, 0, sizeof(input));
    input.handle = input_texture;
    input.format = input_format;
    input.width = input_width;
    input.height = input_height;

    struct libra_image_gl_t output;
    memset(&output, 0, sizeof(output));
    output.handle = output_texture;
    output.format = output_format;
    output.width = output_width;
    output.height = output_height;

    struct frame_gl_opt_t options;
    memset(&options, 0, sizeof(options));
    options.version = LIBRASHADER_CURRENT_VERSION;
    options.clear_history = clear_history;
    options.frame_direction = frame_direction;
    options.rotation = rotation;
    options.total_subframes = 1;
    options.current_subframe = 1;
    options.aspect_ratio = aspect_ratio;
    options.frames_per_second = frames_per_second;
    options.frametime_delta = frametime_delta_ms;

    libra_gl_filter_chain_t framed = chain->handle;
    bool ok = btremu_libra_error_capture(chain,
        libra_gl_filter_chain_frame(&framed, frame_count, input, output,
            (const struct libra_viewport_t *)0, (const float *)0, &options));
    chain->handle = framed;
    if (!ok) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_LIBRARY;
        return BTREMU_LIBRASHADER_PASSTHROUGH;
    }
    return BTREMU_LIBRASHADER_RENDERED;
}

bool btremu_libra_chain_release_for_handoff(BtrEmuLibrashaderOpenGLChain *chain) {
    if (chain == NULL) {
        return false;
    }
    btremu_libra_begin(chain);
    libra_gl_filter_chain_t h = chain->handle;
    bool ok = btremu_libra_error_capture(chain, libra_gl_filter_chain_release_context_objects(&h));
    chain->handle = h;
    return ok;
}

bool btremu_libra_chain_adopt(BtrEmuLibrashaderOpenGLChain *chain) {
    if (chain == NULL) {
        return false;
    }
    btremu_libra_begin(chain);
    libra_gl_filter_chain_t h = chain->handle;
    bool ok = btremu_libra_error_capture(chain, libra_gl_filter_chain_adopt_context(&h));
    chain->handle = h;
    if (!ok) {
        btremu_libra_chain_close(chain, chain->context_generation);
    }
    return ok;
}

bool btremu_libra_chain_set_parameter(BtrEmuLibrashaderOpenGLChain *chain, const char *name, float value) {
    if (chain == NULL || (void *)chain->handle == NULL || name == NULL) {
        return false;
    }
    libra_gl_filter_chain_t h = chain->handle;
    libra_error_t result = libra_gl_filter_chain_set_param(&h, name, value);
    chain->handle = h;
    if ((void *)result == NULL) {
        return true;
    }
    libra_error_free(&result);
    return false;
}

bool btremu_libra_chain_close(BtrEmuLibrashaderOpenGLChain *chain, unsigned long long context_generation) {
    if (chain == NULL) {
        return true;
    }
    btremu_libra_begin(chain);
    if ((void *)chain->handle == NULL) {
        chain->context_generation = 0ULL;
        return true;
    }
    if (!btremu_libra_on_generation(chain, context_generation)) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_WRONG_CONTEXT;
        return false;
    }
    libra_gl_filter_chain_t freed = chain->handle;
    bool ok = btremu_libra_error_capture(chain, libra_gl_filter_chain_free(&freed));
    chain->handle = freed;
    if (!ok) {
        chain->failure = BTREMU_LIBRASHADER_FAILURE_LIBRARY;
        return false;
    }
    chain->context_generation = 0ULL;
    return true;
}

void btremu_libra_chain_abandon(BtrEmuLibrashaderOpenGLChain *chain) {
    if (chain == NULL) {
        return;
    }
    btremu_libra_error_clear(chain);
    chain->handle = (libra_gl_filter_chain_t)0;
    chain->loader = NULL;
    chain->context_generation = 0ULL;
    chain->failure = BTREMU_LIBRASHADER_FAILURE_NONE;
}

int btremu_libra_chain_last_failure(const BtrEmuLibrashaderOpenGLChain *chain) {
    return chain != NULL ? chain->failure : BTREMU_LIBRASHADER_FAILURE_NONE;
}

int btremu_libra_chain_last_error_code(const BtrEmuLibrashaderOpenGLChain *chain) {
    return (chain != NULL && (void *)chain->error != NULL) ? (int)libra_error_errno(chain->error) : -1;
}

void btremu_libra_chain_print_error(const BtrEmuLibrashaderOpenGLChain *chain) {
    if (chain != NULL && (void *)chain->error != NULL) {
        libra_error_print(chain->error);
    }
}
