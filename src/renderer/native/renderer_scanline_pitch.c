#include <math.h>
#ifdef BTREMU_USE_BTRC_MATH
#include "BtrEmuRenderer.h"
#endif

/* BTREMU_PROTOS */
float RendererScanlinePitch_divider(int nativeHeight, int outputHeight);
int RendererScanlinePitch_rows(int nativeHeight, int outputHeight);

float RendererScanlinePitch_divider(int nativeHeight, int outputHeight) {
#ifdef BTREMU_USE_BTRC_MATH
    return btremu_scanline_divider(nativeHeight, outputHeight);
#else
    if (nativeHeight < 1 || outputHeight < 1) { return 0.0f; }
    float scale = (float)outputHeight / (float)nativeHeight;
    float rows = roundf(scale);
    if (rows < 1.0f) { rows = 1.0f; }
    float divider = rows / scale;
    return fabsf(divider - 1.0f) < 0.005f ? 0.0f : divider;
#endif
}

int RendererScanlinePitch_rows(int nativeHeight, int outputHeight) {
#ifdef BTREMU_USE_BTRC_MATH
    return btremu_scanline_rows(nativeHeight, outputHeight);
#else
    if (nativeHeight < 1 || outputHeight < 1) { return 0; }
    float rows = roundf((float)outputHeight / (float)nativeHeight);
    return rows < 1.0f ? 1 : (int)rows;
#endif
}
