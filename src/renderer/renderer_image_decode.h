/* Runtime-free C11 RGBA8 image decoder bridge over btrc's stdlib ImageDecode.h. */
#ifndef BTREMU_RENDERER_IMAGE_DECODE_H
#define BTREMU_RENDERER_IMAGE_DECODE_H

#include <ImageDecode.h>

static inline unsigned char *btremu_image_decode_rgba8(const char *path, int *width, int *height) {
    BtrcDecodedImage decoded;
    memset(&decoded, 0, sizeof(decoded));
    if (!path || !path[0] || btrcImageDecodeFileRGBA8(path, (const BtrcImageDecodeOptions *)0, &decoded) != BTRC_IMAGE_DECODE_OK) {
        if (width) *width = 0;
        if (height) *height = 0;
        return (unsigned char *)0;
    }
    if (decoded.width < 1u || decoded.height < 1u || !decoded.pixels) {
        btrcImageFree(&decoded);
        if (width) *width = 0;
        if (height) *height = 0;
        return (unsigned char *)0;
    }
    if (width) *width = (int)decoded.width;
    if (height) *height = (int)decoded.height;
    return decoded.pixels;
}

static inline void btremu_image_free_pixels(unsigned char *pixels) {
    btrcImageFreePixels(pixels);
}

#endif
