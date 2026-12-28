#include "probe.h"
#include <stddef.h>

extern int btremu_render_game_gl(void *frame);

int btremu_loader_probe_null_game(void) {
    return btremu_render_game_gl(NULL);
}
