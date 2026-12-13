{ writeText }:

# Emulator-facing direct OpenGL renderer ABI. Emulators link libbtremurendererloader, which dlopens
# libbtremurenderer at run time and forwards these entry points; BTREmu's own shims link it directly.
writeText "btremu_renderer.h" ''
  #ifndef BTREMU_RENDERER_H
  #define BTREMU_RENDERER_H

  #include <stdint.h>

  #ifdef __cplusplus
  extern "C" {
  #endif

  #define BTREMU_RENDER_ABI_GL 3u
  #define BTREMU_RENDER_MAX_SURFACES 2
  #define BTREMU_RENDER_ORIGIN_BOTTOM_LEFT 0
  #define BTREMU_RENDER_ORIGIN_TOP_LEFT 1
  #define BTREMU_RENDER_LAYOUT_AUTO 0u
  #define BTREMU_RENDER_LAYOUT_DEFAULT 1u
  #define BTREMU_RENDER_LAYOUT_VARIANT_B 2u
  #define BTREMU_RENDER_LAYOUT_VARIANT_C 3u
  #define BTREMU_RENDER_LAYOUT_VARIANT_D 4u
  #define BTREMU_RENDER_PASSTHROUGH 0
  #define BTREMU_RENDER_APPLIED 1
  #define BTREMU_RENDER_INVALID_FRAME (-1)
  #define BTREMU_RENDER_NO_CONTEXT (-2)
  #define BTREMU_RENDER_GL_UNAVAILABLE (-3)
  #define BTREMU_RENDER_PIPELINE_FAILED (-4)
  #define BTREMU_RENDER_ASSET_MISSING (-5)
  #define BTREMU_RENDER_POINTER_OUTSIDE 0
  #define BTREMU_RENDER_POINTER_MAPPED 1
  #define BTREMU_RENDER_POINTER_INVALID (-1)
  #define BTREMU_RENDER_POINTER_UNAVAILABLE (-2)
  #define BTREMU_RENDER_POINTER_STALE (-3)

  typedef void* (*BtrEmuRenderGetProc)(const char* name);

  typedef struct BtrEmuRenderSurfaceGl {
      int x;
      int y;
      int width;
      int height;
      int native_width;
      int native_height;
      int rotation;
      int origin;
  } BtrEmuRenderSurfaceGl;

  typedef struct BtrEmuRenderPointerSurface {
      int x;
      int y;
      int width;
      int height;
      int native_width;
      int native_height;
      int rotation;
      int origin;
  } BtrEmuRenderPointerSurface;

  typedef struct BtrEmuRenderPointerMap {
      unsigned int abi;
      unsigned int struct_size;
      uint64_t frame_id;
      int framebuffer_width;
      int framebuffer_height;
      int surface_count;
      BtrEmuRenderPointerSurface surfaces[BTREMU_RENDER_MAX_SURFACES];
  } BtrEmuRenderPointerMap;

  typedef struct BtrEmuRenderPointerQuery {
      unsigned int abi;
      unsigned int struct_size;
      uint64_t frame_id;
      float x;
      float y;
      int viewport_width;
      int viewport_height;
      int origin;
      int surface_index;
      int clamp;
  } BtrEmuRenderPointerQuery;

  typedef struct BtrEmuRenderPointerResult {
      unsigned int abi;
      unsigned int struct_size;
      uint64_t frame_id;
      int surface_index;
      int native_width;
      int native_height;
      int rotation;
      int origin;
      int clamped;
      float normalized_x;
      float normalized_y;
      float native_x;
      float native_y;
  } BtrEmuRenderPointerResult;

  typedef int (*BtrEmuRenderMapPointer)(BtrEmuRenderPointerMap* map,
      BtrEmuRenderPointerQuery* query, BtrEmuRenderPointerResult* result);

  /* Where the emulator's pointer is, for the cursor BTREmu draws on a touch screen system.
     Appended to ABI 3: the renderer reads it only when struct_size covers it. */
  typedef struct BtrEmuRenderCursorGl {
      int visible;
      int x;
      int y;
      int pressed;
  } BtrEmuRenderCursorGl;

  typedef struct BtrEmuRenderFrameGl {
      unsigned int abi;
      unsigned int struct_size;
      uint64_t frame_id;
      unsigned int framebuffer;
      unsigned int color_buffer;
      int framebuffer_width;
      int framebuffer_height;
      float presentation_aspect;
      unsigned int layout_variant;
      int surface_count;
      BtrEmuRenderSurfaceGl surfaces[BTREMU_RENDER_MAX_SURFACES];
      BtrEmuRenderGetProc get_proc;
      uint64_t context_generation;
      BtrEmuRenderPointerMap pointer_map;
      BtrEmuRenderMapPointer map_pointer;
      BtrEmuRenderCursorGl cursor;  /* framebuffer pixels from the top-left */
  } BtrEmuRenderFrameGl;

  void btremu_render_context_invalidate_gl(uint64_t context_generation);
  int btremu_render_game_gl(BtrEmuRenderFrameGl* frame);
  int btremu_render_post_ui_gl(BtrEmuRenderFrameGl* frame);

  #ifdef __cplusplus
  }
  #endif
  #endif
''
