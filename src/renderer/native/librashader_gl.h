#ifndef BTREMU_NATIVE_LIBRASHADER_GL_H
#define BTREMU_NATIVE_LIBRASHADER_GL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LIBRA_RUNTIME_OPENGL 1
#include <librashader/librashader.h>

#define BTREMU_LIBRASHADER_PASSTHROUGH 0
#define BTREMU_LIBRASHADER_RENDERED 1

#define BTREMU_LIBRASHADER_FAILURE_NONE 0
#define BTREMU_LIBRASHADER_FAILURE_INVALID_ARGUMENT 1
#define BTREMU_LIBRASHADER_FAILURE_WRONG_CONTEXT 3
#define BTREMU_LIBRASHADER_FAILURE_ALREADY_ACTIVE 4
#define BTREMU_LIBRASHADER_FAILURE_NOT_ACTIVE 5
#define BTREMU_LIBRASHADER_FAILURE_LIBRARY 6

typedef struct BtrEmuLibrashaderOpenGLChain {
    libra_gl_filter_chain_t handle;
    void *loader;
    unsigned long long context_generation;
    libra_error_t error;
    int failure;
} BtrEmuLibrashaderOpenGLChain;

BtrEmuLibrashaderOpenGLChain *btremu_libra_chain_new(void *loader, unsigned long long context_generation);
void btremu_libra_chain_free(BtrEmuLibrashaderOpenGLChain *chain);
bool btremu_libra_chain_create(BtrEmuLibrashaderOpenGLChain *chain, const char *preset_path,
    unsigned int glsl_version, bool use_dsa, bool force_no_mipmaps, bool disable_cache,
    bool original_aspect_uniforms, bool frametime_uniforms);
int btremu_libra_chain_render(BtrEmuLibrashaderOpenGLChain *chain,
    unsigned int input_texture, unsigned int input_format, unsigned int input_width, unsigned int input_height,
    unsigned int output_texture, unsigned int output_format, unsigned int output_width, unsigned int output_height,
    size_t frame_count, bool clear_history, int frame_direction, unsigned int rotation,
    float aspect_ratio, float frames_per_second, unsigned int frametime_delta_ms,
    unsigned long long context_generation);
bool btremu_libra_chain_release_for_handoff(BtrEmuLibrashaderOpenGLChain *chain);
bool btremu_libra_chain_adopt(BtrEmuLibrashaderOpenGLChain *chain);
bool btremu_libra_chain_set_parameter(BtrEmuLibrashaderOpenGLChain *chain, const char *name, float value);
bool btremu_libra_chain_close(BtrEmuLibrashaderOpenGLChain *chain, unsigned long long context_generation);
void btremu_libra_chain_abandon(BtrEmuLibrashaderOpenGLChain *chain);
int btremu_libra_chain_last_failure(const BtrEmuLibrashaderOpenGLChain *chain);
int btremu_libra_chain_last_error_code(const BtrEmuLibrashaderOpenGLChain *chain);
void btremu_libra_chain_print_error(const BtrEmuLibrashaderOpenGLChain *chain);

#endif
