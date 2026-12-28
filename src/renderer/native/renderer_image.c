#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "renderer_image.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

unsigned int btremu_mip_levels(unsigned int width, unsigned int height) {
    if (width == 0u || height == 0u) {
        return 0u;
    }
    unsigned int levels = 1u;
    unsigned int w = width;
    unsigned int h = height;
    while (w > 1u || h > 1u) {
        w = w > 1u ? w / 2u : 1u;
        h = h > 1u ? h / 2u : 1u;
        levels++;
    }
    return levels;
}

size_t btremu_mip_chain_bytes(unsigned int width, unsigned int height, unsigned int channels) {
    if (width == 0u || height == 0u || channels == 0u) {
        return 0u;
    }
    size_t total = 0u;
    unsigned int w = width;
    unsigned int h = height;
    for (;;) {
        total += (size_t)w * (size_t)h * (size_t)channels;
        if (w == 1u && h == 1u) {
            break;
        }
        w = w > 1u ? w / 2u : 1u;
        h = h > 1u ? h / 2u : 1u;
    }
    return total;
}

void btremu_halve_rgba8(const unsigned char *src, unsigned int src_w, unsigned int src_h,
    unsigned char *dst, unsigned int dst_w, unsigned int dst_h) {
    if (src == NULL || dst == NULL || src_w == 0u || src_h == 0u || dst_w == 0u || dst_h == 0u) {
        return;
    }
    for (unsigned int y = 0u; y < dst_h; y++) {
        unsigned int sy0 = y * 2u;
        unsigned int sy1 = sy0 + 1u < src_h ? sy0 + 1u : src_h - 1u;
        for (unsigned int x = 0u; x < dst_w; x++) {
            unsigned int sx0 = x * 2u;
            unsigned int sx1 = sx0 + 1u < src_w ? sx0 + 1u : src_w - 1u;
            const unsigned char *p00 = src + ((size_t)sy0 * src_w + sx0) * 4u;
            const unsigned char *p10 = src + ((size_t)sy0 * src_w + sx1) * 4u;
            const unsigned char *p01 = src + ((size_t)sy1 * src_w + sx0) * 4u;
            const unsigned char *p11 = src + ((size_t)sy1 * src_w + sx1) * 4u;
            unsigned char *out = dst + ((size_t)y * dst_w + x) * 4u;
            for (int c = 0; c < 4; c++) {
                unsigned int sum = (unsigned int)p00[c] + (unsigned int)p10[c] + (unsigned int)p01[c] + (unsigned int)p11[c] + 2u;
                out[c] = (unsigned char)(sum >> 2u);
            }
        }
    }
}

void btremu_image_init(RendererDecodedImage *img) {
    if (img == NULL) {
        return;
    }
    img->pixels = NULL;
    img->width = 0;
    img->height = 0;
}

void btremu_image_clear(RendererDecodedImage *img) {
    if (img == NULL) {
        return;
    }
    free(img->pixels);
    img->pixels = NULL;
    img->width = 0;
    img->height = 0;
}

bool btremu_image_decode_file(RendererDecodedImage *img, const char *path) {
    if (img == NULL || path == NULL || path[0] == '\0') {
        return false;
    }
    btremu_image_clear(img);

    png_image png;
    memset(&png, 0, sizeof(png));
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&png, path)) {
        return false;
    }
    png.format = PNG_FORMAT_RGBA;
    if (png.width < 1u || png.height < 1u || png.width > 16384u || png.height > 16384u) {
        png_image_free(&png);
        return false;
    }
    size_t bytes = (size_t)png.width * (size_t)png.height * 4u;
    unsigned char *pixels = (unsigned char *)malloc(bytes);
    if (pixels == NULL) {
        png_image_free(&png);
        return false;
    }
    if (!png_image_finish_read(&png, NULL, pixels, 0, NULL)) {
        free(pixels);
        png_image_free(&png);
        return false;
    }
    img->pixels = pixels;
    img->width = (int)png.width;
    img->height = (int)png.height;
    return true;
}

void btremu_image_fill_mips(const RendererDecodedImage *img, unsigned char *mapped, unsigned char *scratch) {
    size_t base = (size_t)img->width * (size_t)img->height * 4u;
    memcpy(mapped, img->pixels, base);
    if (img->width == 1 && img->height == 1) {
        return;
    }
    const unsigned char *source = img->pixels;
    size_t offset = 0u;
    int width = img->width;
    int height = img->height;
    while (width > 1 || height > 1) {
        int next_w = width > 1 ? width / 2 : 1;
        int next_h = height > 1 ? height / 2 : 1;
        unsigned char *destination = scratch + offset;
        btremu_halve_rgba8(source, (unsigned int)width, (unsigned int)height,
            destination, (unsigned int)next_w, (unsigned int)next_h);
        source = destination;
        offset += (size_t)next_w * (size_t)next_h * 4u;
        width = next_w;
        height = next_h;
    }
    memcpy(mapped + base, scratch, offset);
}
