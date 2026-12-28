#ifndef BTREMU_NATIVE_RENDERER_IMAGE_H
#define BTREMU_NATIVE_RENDERER_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct RendererGlApi;

typedef struct RendererDecodedImage {
    unsigned char *pixels;
    int width;
    int height;
} RendererDecodedImage;

typedef struct RendererImageStaging {
    unsigned int buffer;
    size_t capacity;
    unsigned char *scratch;
    size_t scratch_capacity;
} RendererImageStaging;

unsigned int btremu_mip_levels(unsigned int width, unsigned int height);
size_t btremu_mip_chain_bytes(unsigned int width, unsigned int height, unsigned int channels);
void btremu_halve_rgba8(const unsigned char *src, unsigned int src_w, unsigned int src_h,
    unsigned char *dst, unsigned int dst_w, unsigned int dst_h);

void btremu_image_init(RendererDecodedImage *img);
void btremu_image_clear(RendererDecodedImage *img);
bool btremu_image_decode_file(RendererDecodedImage *img, const char *path);
void btremu_image_upload_base(const RendererDecodedImage *img, struct RendererGlApi *gl);
int btremu_image_upload_band(const RendererDecodedImage *img, struct RendererGlApi *gl, int first, long long budget);
void btremu_image_fill_mips(const RendererDecodedImage *img, unsigned char *mapped, unsigned char *scratch);

void btremu_staging_init(RendererImageStaging *staging);
void btremu_staging_close(RendererImageStaging *staging, struct RendererGlApi *gl);
unsigned int btremu_staging_upload(RendererImageStaging *staging, struct RendererGlApi *gl, const RendererDecodedImage *img);

#endif
