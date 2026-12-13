#ifndef BTREMU_RENDERER_INTERNAL_H
#define BTREMU_RENDERER_INTERNAL_H

#include "btremu_renderer.h"

/* Internal entry point for the Vulkan layer and macOS MoltenVK stand-in:
 * polls the action journal without GL and returns 1 when the frame needs no
 * composition (no bezel, no shader, no crop, exact bare geometry, menu closed,
 * no toast, no cursor, no capture due, no live switch pending). */
int btremu_render_passthrough_gl(struct BtrEmuRenderFrameGl* frame);

#endif
