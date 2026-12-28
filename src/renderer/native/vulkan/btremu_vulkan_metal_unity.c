#define _DARWIN_C_SOURCE
#define VK_USE_PLATFORM_METAL_EXT 1
#include <stdbool.h>
#include "../preload/btremu_frame_layout.c"
#include "../cursor_policy.c"
#include "../preload/btremu_compose.c"
#include "btremu_vulkan_core.c"
#include "btremu_vulkan_metal.c"
