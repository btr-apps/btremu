/*
 * Offscreen macOS CGL (OpenGL 4.1 core) test host for the real BTREmu renderer.
 * Compiled directly against src/renderer/native/ + libBtrEmuRenderer.a + librashader + libpng.
 * usage: render_host WIDTH HEIGHT OUT.ppm [--reload SECOND.ppm | --switch BEZEL,SHADER TOAST.ppm AFTER.ppm]
 */
#define GL_SILENCE_DEPRECATION
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "btremu_renderer.h"
#include "renderer_image.h"
#include "action_abi.h"
#include "renderer_abi.h"
#include "renderer_config.h"
#include "renderer_surface_crop.h"
#include "renderer_capture.h"
#include "renderer_async_switch.h"

static void *btremu_host_procedure(const char *name) { return dlsym(RTLD_DEFAULT, name); }
static unsigned long long g_generation = 1ULL;
static unsigned long long g_startup = 0ULL;
static double g_gpu_times[1000];
static int g_gpu_samples = 0;

static bool host_context_create(void) {
	CGLPixelFormatAttribute attributes[5] = {
		kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
		kCGLPFAAccelerated, kCGLPFAAllowOfflineRenderers, (CGLPixelFormatAttribute)0
	};
	CGLPixelFormatObj format = NULL;
	GLint formats = 0;
	if (CGLChoosePixelFormat(attributes, &format, &formats) != kCGLNoError || format == NULL) { return false; }
	CGLContextObj context = NULL;
	CGLError created = CGLCreateContext(format, NULL, &context);
	CGLDestroyPixelFormat(format);
	return created == kCGLNoError && context != NULL && CGLSetCurrentContext(context) == kCGLNoError;
}

static int measuring_clip(int bar) {
	static const int table[8] = {
		14696512, 14704736, 14712960, 14721184, 14716992, 14725184, 14733376, 10543168
	};
	return table[(bar >= 0 && bar < 8) ? bar : 7];
}

static int measuring_color(const char *card, int width, int height, int column, int row) {
	if (strcmp(card, "ramp") == 0) {
		int shade = column * 16 / width * 17;
		return (shade << 16) | (shade << 8) | shade;
	}
	if (strcmp(card, "lines") == 0) {
		if (row < height / 2) { return column % 4 == 2 ? 16777215 : 0; }
		return row % 4 == 2 ? 16777215 : 0;
	}
	int bar = column * 8 / width;
	if (strcmp(card, "clip") == 0) { return measuring_clip(bar); }
	static const int bars[8] = {
		14696512, 4243520, 4219104, 15259728, 5294296, 13127880, 11591832, 15777952
	};
	return bars[(bar >= 0 && bar < 8) ? bar : 7];
}

static unsigned char *editor_card(unsigned char *data, int width, int height, int screen) {
	float cell = (float)width / 32.0f;
	if (cell < 1.0f) { cell = 1.0f; }
	float block = cell * 4.0f;
	for (int row = 0; row < height; row++) {
		for (int column = 0; column < width; column++) {
			bool upper = row * 3 < height * 2;
			int red = upper ? (screen == 0 ? 48 : 200) : (screen == 0 ? 48 : 232);
			int green = upper ? (screen == 0 ? 96 : 72) : (screen == 0 ? 200 : 176);
			int blue = upper ? (screen == 0 ? 224 : 48) : (screen == 0 ? 64 : 40);
			if (column == 0 || row == 0 || column == width - 1 || row == height - 1 || column == width / 2 || row == height / 2) {
				red = 255; green = 255; blue = 255;
			}
			bool corner_col = (float)column < block || (float)column >= (float)width - block;
			bool corner_row = (float)row < block || (float)row >= (float)height - block;
			if (corner_col && corner_row) {
				float across = (float)column < block ? (float)column : (float)column - ((float)width - block);
				float down = (float)row < block ? (float)row : (float)row - ((float)height - block);
				int shade = ((int)(across / cell) + (int)(down / cell)) % 2 == 0 ? 255 : 16;
				red = shade; green = shade; blue = shade;
			}
			int offset = ((height - 1 - row) * width + column) * 4;
			data[offset] = (unsigned char)red;
			data[offset + 1] = (unsigned char)green;
			data[offset + 2] = (unsigned char)blue;
			data[offset + 3] = 255;
		}
	}
	return data;
}

static unsigned char *editor_frame(unsigned char *data, int width, int height, int screen) {
	char name[64];
	snprintf(name, sizeof(name), "BTREMU_RENDER_SURFACE_%d_CROP", screen);
	struct RendererSurfaceCrop crop;
	renderer_surface_crop_parse(&crop, getenv(name));
	int kept_w = width - crop.left - crop.right;
	int kept_h = height - crop.top - crop.bottom;
	if (crop.set == 0 || kept_w < 1 || kept_h < 1) { return editor_card(data, width, height, screen); }
	unsigned char *kept = (unsigned char *)malloc((size_t)(kept_w * kept_h * 4));
	editor_card(kept, kept_w, kept_h, screen);
	for (int at = 0; at < width * height * 4; at += 4) {
		data[at] = 0; data[at + 1] = 0; data[at + 2] = 0; data[at + 3] = 255;
	}
	for (int row = 0; row < kept_h; row++) {
		memcpy(data + ((row + crop.bottom) * width + crop.left) * 4, kept + row * kept_w * 4, (size_t)(kept_w * 4));
	}
	free(kept);
	return data;
}

static bool picture_card(unsigned char *data, int width, int height, const char *path) {
	unsigned char *pixels = NULL;
	int pw = 0, ph = 0;
	if (!btremu_decode_rgba_image(path, &pixels, &pw, &ph) || pixels == NULL || pw < 1 || ph < 1) {
		fprintf(stderr, "render-host: RENDER_HOST_CARD %s is not a readable picture; drawing the test card\n", path);
		return false;
	}
	for (int row = 0; row < height; row++) {
		int src_y = row * ph / height;
		for (int col = 0; col < width; col++) {
			int from = (src_y * pw + col * pw / width) * 4;
			int offset = ((height - 1 - row) * width + col) * 4;
			memcpy(data + offset, pixels + from, 4);
		}
	}
	free(pixels);
	return true;
}

static unsigned char *test_card_pixels(int width, int height, int screen) {
	unsigned char *data = (unsigned char *)malloc((size_t)(width * height * 4));
	const char *second = getenv("RENDER_HOST_CARD_1");
	const char *flat = (screen == 1 && second != NULL) ? second : getenv("RENDER_HOST_CARD");
	const char *lit_text = getenv("RENDER_HOST_LIT");
	int lit = lit_text == NULL ? -1 : atoi(lit_text);
	if (flat != NULL && (strcmp(flat, "white") == 0 || strcmp(flat, "black") == 0)) {
		unsigned char shade = (strcmp(flat, "white") == 0 && (lit < 0 || lit == screen)) ? 255 : 0;
		for (int at = 0; at < width * height * 4; at += 4) {
			data[at] = shade; data[at + 1] = shade; data[at + 2] = shade; data[at + 3] = 255;
		}
		return data;
	}
	if (flat != NULL && (strcmp(flat, "ramp") == 0 || strcmp(flat, "lines") == 0 || strcmp(flat, "bars") == 0 || strcmp(flat, "clip") == 0)) {
		for (int row = 0; row < height; row++) {
			for (int col = 0; col < width; col++) {
				int colour = measuring_color(flat, width, height, col, row);
				int at = ((height - 1 - row) * width + col) * 4;
				data[at] = (unsigned char)((colour >> 16) & 255);
				data[at + 1] = (unsigned char)((colour >> 8) & 255);
				data[at + 2] = (unsigned char)(colour & 255);
				data[at + 3] = 255;
			}
		}
		return data;
	}
	if (flat != NULL && strcmp(flat, "editor") == 0) { return editor_frame(data, width, height, screen); }
	if (flat != NULL && strchr(flat, '/') != NULL && picture_card(data, width, height, flat)) { return data; }
	int cell = width < height ? width / 40 : height / 40;
	if (cell < 2) { cell = 2; }
	int corner = cell * 4;
	for (int row = 0; row < height; row++) {
		for (int col = 0; col < width; col++) {
			int red = row < height * 2 / 3 ? (screen == 0 ? 59 : 214) : (screen == 0 ? 91 : 228);
			int green = row < height * 2 / 3 ? (screen == 0 ? 91 : 96) : (screen == 0 ? 192 : 176);
			int blue = row < height * 2 / 3 ? (screen == 0 ? 219 : 60) : (screen == 0 ? 91 : 64);
			bool near_x = col < corner || col >= width - corner;
			bool near_y = row < corner || row >= height - corner;
			if (near_x && near_y) {
				int shade = ((col / cell) + (row / cell)) % 2 == 0 ? 255 : 0;
				red = shade; green = shade; blue = shade;
			}
			if (col == width / 2 || row == height / 2) { red = 235; green = 235; blue = 235; }
			int at = ((height - 1 - row) * width + col) * 4;
			data[at] = (unsigned char)red;
			data[at + 1] = (unsigned char)green;
			data[at + 2] = (unsigned char)blue;
			data[at + 3] = 255;
		}
	}
	return data;
}

typedef struct RenderHostTarget {
	GLuint framebuffer;
	GLuint color;
	int width;
	int height;
} RenderHostTarget;

static void target_init(RenderHostTarget *t, int width, int height) {
	t->width = width;
	t->height = height;
	t->framebuffer = 0;
	t->color = 0;
	glGenTextures(1, &t->color);
	glBindTexture(GL_TEXTURE_2D, t->color);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	glGenFramebuffers(1, &t->framebuffer);
	glBindFramebuffer(GL_FRAMEBUFFER, t->framebuffer);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->color, 0);
}

static bool target_write_ppm(const RenderHostTarget *t, const char *path) {
	unsigned char *data = (unsigned char *)malloc((size_t)(t->width * t->height * 4));
	glBindFramebuffer(GL_READ_FRAMEBUFFER, t->framebuffer);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, t->width, t->height, GL_RGBA, GL_UNSIGNED_BYTE, data);
	FILE *file = fopen(path, "wb");
	if (file == NULL) { free(data); return false; }
	fprintf(file, "P6\n%d %d\n255\n", t->width, t->height);
	for (int row = t->height - 1; row >= 0; row--) {
		for (int col = 0; col < t->width; col++) {
			int at = (row * t->width + col) * 4;
			fputc(data[at], file);
			fputc(data[at + 1], file);
			fputc(data[at + 2], file);
		}
	}
	fclose(file);
	free(data);
	return true;
}

static bool producer_kind(const char *expected) {
	const char *value = getenv("RENDER_HOST_PRODUCER");
	return value != NULL && strcmp(value, expected) == 0;
}

static int producer_rendered(void) {
	const char *value = getenv("BTREMU_RENDER_SCALE");
	int scale = value == NULL ? 1 : atoi(value);
	return scale > 1 && scale <= 8 ? scale : 1;
}

static int producer_scale(void) { return producer_kind("frame") ? producer_rendered() : 1; }

static bool producer_reports_scaled(void) {
	const char *value = getenv("BTREMU_RENDER_SURFACE_SCALED");
	return producer_scale() > 1 && value != NULL && strcmp(value, "1") == 0;
}

static float host_aspect(void) {
	const char *forced = getenv("RENDER_HOST_ASPECT");
	if (forced != NULL && atof(forced) > 0.1) { return (float)atof(forced); }
	const char *value = getenv("BTREMU_RENDER_ASPECT");
	int w = 0, h = 0;
	if (value != NULL && sscanf(value, "%d:%d", &w, &h) == 2 && w > 0 && h > 0) { return (float)w / (float)h; }
	return 0.0f;
}

static int host_native_part(int screen, int part) {
	char name[64];
	snprintf(name, sizeof(name), "BTREMU_RENDER_SURFACE_%d_NATIVE", screen);
	const char *reported = getenv("RENDER_HOST_NATIVE");
	const char *value = (screen == 0 && reported != NULL && reported[0] != '\0') ? reported : getenv(name);
	int w = 0, h = 0;
	if (value == NULL || sscanf(value, "%dx%d", &w, &h) != 2) { return 0; }
	return part == 0 ? w : h;
}

static int host_frame(RenderHostTarget *target, unsigned long long frame_id) {
	const char *count_text = getenv("BTREMU_RENDER_SURFACE_COUNT");
	int screens = count_text == NULL ? 1 : atoi(count_text);
	if (screens < 1) { screens = 1; }
	if (screens > 2) { screens = 2; }
	glBindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	glViewport(0, 0, target->width, target->height);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);

	struct BtrEmuRenderFrameGl frame;
	memset(&frame, 0, sizeof(frame));
	frame.abi = 3u;
	frame.struct_size = (unsigned int)sizeof(frame);
	frame.frame_id = frame_id + g_startup;
	frame.framebuffer = target->framebuffer;
	frame.color_buffer = GL_COLOR_ATTACHMENT0;
	frame.framebuffer_width = target->width;
	frame.framebuffer_height = target->height;
	frame.presentation_aspect = host_aspect();
	frame.surface_count = screens;
	frame.get_proc = btremu_host_procedure;
	frame.context_generation = g_generation;

	const char *cursor_env = getenv("RENDER_HOST_CURSOR");
	int cx = 0, cy = 0;
	if (cursor_env != NULL && sscanf(cursor_env, "%d,%d", &cx, &cy) == 2) {
		frame.cursor.visible = 1;
		frame.cursor.x = frame_id == 1ULL ? cx - 1 : cx;
		frame.cursor.y = cy;
	}

	int x = 0;
	for (int s = 0; s < screens; s++) {
		int w = host_native_part(s, 0);
		int h = host_native_part(s, 1);
		if (w < 1 || h < 1) { fprintf(stderr, "render-host: no BTREMU_RENDER_SURFACE_%d_NATIVE\n", s); return 2; }
		int scale = producer_scale();
		int rw = w * scale;
		int rh = h * scale;
		unsigned char *card = test_card_pixels(rw, rh, s);
		glBindTexture(GL_TEXTURE_2D, target->color);
		glTexSubImage2D(GL_TEXTURE_2D, 0, x, 0, rw, rh, GL_RGBA, GL_UNSIGNED_BYTE, card);
		free(card);
		frame.surfaces[s].x = x;
		frame.surfaces[s].y = 0;
		frame.surfaces[s].width = rw;
		frame.surfaces[s].height = rh;
		frame.surfaces[s].native_width = producer_reports_scaled() ? rw : w;
		frame.surfaces[s].native_height = producer_reports_scaled() ? rh : h;
		frame.surfaces[s].origin = 0;
		x += rw;
	}

	GLuint query = 0;
	if (getenv("RENDER_HOST_GPU_TIME") != NULL) {
		glGenQueries(1, &query);
		glBeginQuery(GL_TIME_ELAPSED, query);
	}
	int game = btremu_render_game_gl(&frame);
	int menu = btremu_render_post_ui_gl(&frame);
	if (query != 0) {
		glEndQuery(GL_TIME_ELAPSED);
		GLuint64 elapsed = 0;
		glGetQueryObjectui64v(query, GL_QUERY_RESULT, &elapsed);
		glDeleteQueries(1, &query);
		if (frame_id > 10ULL && g_gpu_samples < 1000) {
			g_gpu_times[g_gpu_samples++] = (double)elapsed / 1000000.0;
		}
	}
	glFinish();
	if (game != 1 && game != 0) {
		fprintf(stderr, "render-host: btremu_render_game_gl returned %d, post-ui %d\n", game, menu);
		return 3;
	}
	return 0;
}

int main(int argc, char **argv) {
	if (argc < 4) {
		fprintf(stderr, "usage: render_host WIDTH HEIGHT OUT.ppm [--reload SECOND.ppm | --switch BEZEL,SHADER TOAST.ppm AFTER.ppm]\n");
		return 64;
	}
	if (!producer_kind("frame") && !producer_kind("window")) {
		unsetenv("BTREMU_RENDER_SCALE");
		unsetenv("BTREMU_RENDER_SURFACE_SCALED");
	}
	int width = atoi(argv[1]);
	int height = atoi(argv[2]);
	if (width < 16 || height < 16 || !host_context_create()) {
		fprintf(stderr, "render-host: no OpenGL 4.1 core context\n");
		return 1;
	}
	RenderHostTarget target;
	target_init(&target, width, height);
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		fprintf(stderr, "render-host: the framebuffer is incomplete\n");
		return 1;
	}
	const char *frames_env = getenv("RENDER_HOST_FRAMES");
	int frames = (frames_env == NULL || frames_env[0] == '\0') ? 12 : atoi(frames_env);
	if (frames < 1 || frames > 1000) { frames = 12; }
	for (int i = 1; i <= frames; i++) {
		int rc = host_frame(&target, (unsigned long long)i);
		if (rc != 0) { btremu_render_context_invalidate_gl(g_generation); return rc; }
	}
	if (!target_write_ppm(&target, argv[3])) { btremu_render_context_invalidate_gl(g_generation); return 1; }
	if (argc >= 6 && strcmp(argv[4], "--reload") == 0) {
		const char *dir = getenv("BTREMU_RENDER_COMPOSITOR_DIR");
		if (dir != NULL) {
			char path[4096];
			snprintf(path, sizeof(path), "%s/compositor.frag", dir);
			FILE *f = fopen(path, "ab");
			if (f != NULL) { fputs("// render-host: edited\n", f); fclose(f); }
		}
		usleep(1200000);
		int rc = host_frame(&target, (unsigned long long)(frames + 1));
		if (rc != 0 || !target_write_ppm(&target, argv[5])) { btremu_render_context_invalidate_gl(g_generation); return 1; }
	}
	btremu_render_context_invalidate_gl(g_generation);
	return 0;
}
