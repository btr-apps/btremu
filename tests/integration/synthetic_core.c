/* Content-free libretro test core for headless RetroArch tests (ISO C11). */
#define _DEFAULT_SOURCE
// A content-free libretro core that draws a test card, so RetroArch can run headless without a ROM.
// It honors the BTREmu surface contract (BTREMU_RENDER_SURFACE_COUNT and SURFACE_<n>_NATIVE): one
// card per declared screen, stacked top over bottom at native size, the way dual-screen cores do.
// It prints each press and release of the RetroPad pointer, so a touch test can read where a tap
// landed in the core's frame. BTREMU_SYNTHETIC_LIBRARY_NAME stands it in for a real core's name.

#include <libretro.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool (*SyntheticEnvironment)(unsigned int, void*);
void (*SyntheticVideo)(const void*, unsigned int, unsigned int, size_t);
void (*SyntheticAudio)(int16_t, int16_t);
size_t (*SyntheticAudioBatch)(const int16_t*, size_t);
void (*SyntheticInputPoll)(void);
int16_t (*SyntheticInputState)(unsigned int, unsigned int, unsigned int, unsigned int);
uint32_t SyntheticPixels[1024 * 1024];
unsigned long long SyntheticFrame;
int SyntheticScreens;
int SyntheticWidths[2];
int SyntheticHeights[2];
int SyntheticFrameWidth;
int SyntheticFrameHeight;
float SyntheticAspect;
int SyntheticPointerDown;

// libretro.h's constants by value. BTRC resolves a C macro only through a native binding declared in a
// manifest, and this core is transpiled alone, without one; the values are libretro's frozen ABI.

static unsigned int LibretroValues_apiVersion(void) { return 1u; }
  // RETRO_API_VERSION

static unsigned int LibretroValues_devicePointer(void) { return 6u; }
  // RETRO_DEVICE_POINTER

static unsigned int LibretroValues_pointerX(void) { return 0u; }
  // RETRO_DEVICE_ID_POINTER_X

static unsigned int LibretroValues_pointerY(void) { return 1u; }
  // RETRO_DEVICE_ID_POINTER_Y

static unsigned int LibretroValues_pointerPressed(void) { return 2u; }
  // RETRO_DEVICE_ID_POINTER_PRESSED

static unsigned int LibretroValues_regionNtsc(void) { return 0u; }
  // RETRO_REGION_NTSC

static unsigned int LibretroValues_setPixelFormat(void) { return 10u; }
  // RETRO_ENVIRONMENT_SET_PIXEL_FORMAT

static unsigned int LibretroValues_setSupportNoGame(void) { return 18u; }
  // RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME

static int LibretroValues_pixelFormatXrgb8888(void) { return 1; }
  // RETRO_PIXEL_FORMAT_XRGB8888



static void SyntheticGeometry_load(void) {  // the launcher's surface contract, else the classic 256x240 card
		SyntheticScreens = 1;
		SyntheticWidths[0] = 256;
		SyntheticHeights[0] = 240;
		SyntheticWidths[1] = 0;
		SyntheticHeights[1] = 0;
		char* count = getenv("BTREMU_RENDER_SURFACE_COUNT");
		int screens = count == NULL ? 1 : atoi(count);
		if (screens < 1 || screens > 2) { screens = 1; }
		for (int index = 0; index < screens; index++) {
			char name[64];
			snprintf(name, sizeof(name), "BTREMU_RENDER_SURFACE_%d_NATIVE", index);
			char* native = getenv(name);
			int width = 0;
			int height = 0;
			if (native != NULL && sscanf(native, "%dx%d", &width, &height) == 2 && width > 0 && height > 0 && width <= 1024 && height <= 512) {
				SyntheticWidths[index] = width;
				SyntheticHeights[index] = height;
				SyntheticScreens = index + 1;
			}
		}
		SyntheticFrameWidth = SyntheticWidths[0] > SyntheticWidths[1] ? SyntheticWidths[0] : SyntheticWidths[1];
		SyntheticFrameHeight = SyntheticHeights[0] + SyntheticHeights[1];
		SyntheticAspect = (float)SyntheticFrameWidth / (float)SyntheticFrameHeight;
		int aspectWidth = 0;
		int aspectHeight = 0;
		char* aspect = getenv("BTREMU_RENDER_ASPECT");  // single screens present at the system's display aspect, as the launcher declares it
		if (SyntheticScreens == 1 && aspect != NULL && sscanf(aspect, "%d:%d", &aspectWidth, &aspectHeight) == 2 && aspectWidth > 0 && aspectHeight > 0) {
			SyntheticAspect = (float)aspectWidth / (float)aspectHeight;
		}
	}




static uint32_t SyntheticPattern_color(int red, int green, int blue) { return 0xff000000u | ((uint32_t)red << 16) | ((uint32_t)green << 8) | (uint32_t)blue; }


static void SyntheticPattern_card(int screen, int originX, int originY, int width, int height) {  // border, checker corners, crosshair, a moving marker; hue differs per screen
		uint32_t sky = screen == 0 ? SyntheticPattern_color(48, 96, 224) : SyntheticPattern_color(200, 72, 48);
		uint32_t ground = screen == 0 ? SyntheticPattern_color(48, 200, 64) : SyntheticPattern_color(232, 176, 40);
		uint32_t border = SyntheticPattern_color(255, 255, 255);
		uint32_t dark = SyntheticPattern_color(16, 16, 16);
		uint32_t marker = SyntheticPattern_color(240, 224, 24);
		int horizon = height * 2 / 3;
		int cell = width >= 320 ? 16 : 8;
		for (int y = 0; y < height; y++) {
			for (int x = 0; x < width; x++) {
				uint32_t value = y < horizon ? sky : ground;
				bool edge = x < 2 || y < 2 || x >= width - 2 || y >= height - 2;
				bool corner = (x < cell * 4 || x >= width - cell * 4) && (y < cell * 4 || y >= height - cell * 4);
				bool cross = x == width / 2 || y == height / 2;
				if (corner) { value = ((x / cell + y / cell) % 2 == 0) ? border : dark; }
				if (cross) { value = border; }
				if (edge) { value = border; }
				SyntheticPixels[(originY + y) * SyntheticFrameWidth + originX + x] = value;
			}
		}
		int tick = (int)(SyntheticFrame % (unsigned long long)(width > 40 ? width - 40 : 1));
		for (int y = height / 2 - 12; y < height / 2 + 12; y++) {
			for (int x = tick + 4; x < tick + 36 && x < width; x++) { SyntheticPixels[(originY + y) * SyntheticFrameWidth + originX + x] = marker; }
		}
	}


static void SyntheticPattern_fill(void) {
		for (int index = 0; index < SyntheticFrameWidth * SyntheticFrameHeight; index++) { SyntheticPixels[index] = 0xff000000u; }
		int originY = 0;
		for (int screen = 0; screen < SyntheticScreens; screen++) {  // narrower screens sit centered, as Azahar stacks 320 under 400
			int originX = (SyntheticFrameWidth - SyntheticWidths[screen]) / 2;
			SyntheticPattern_card(screen, originX, originY, SyntheticWidths[screen], SyntheticHeights[screen]);
			originY += SyntheticHeights[screen];
		}
	}




static float SyntheticPointer_normalized(int16_t value) { return ((float)value + 32767.0f) / 65534.0f; }
  // libretro -32767..32767 to 0..1

static void SyntheticPointer_report(void) {  // the pointer as the core reads it, on each press edge
		if (SyntheticInputState == NULL) { return; }
		int pressed = SyntheticInputState(0, LibretroValues_devicePointer(), 0, LibretroValues_pointerPressed()) != 0 ? 1 : 0;
		if (pressed == SyntheticPointerDown) { return; }
		SyntheticPointerDown = pressed;
		if (pressed == 0) {
			fputs("synthetic: pointer release\n", stderr);
			return;
		}
		int16_t x = SyntheticInputState(0, LibretroValues_devicePointer(), 0, LibretroValues_pointerX());
		int16_t y = SyntheticInputState(0, LibretroValues_devicePointer(), 0, LibretroValues_pointerY());
		fprintf(stderr, "synthetic: pointer press %d,%d normalized %.4f,%.4f\n", (int)x, (int)y, SyntheticPointer_normalized(x), SyntheticPointer_normalized(y));
	}



void retro_init(void) { SyntheticFrame = 0ULL; SyntheticPointerDown = 0; SyntheticGeometry_load(); }

void retro_deinit(void) {}

unsigned int retro_api_version(void) { return LibretroValues_apiVersion(); }

void retro_set_environment(bool (*callback)(unsigned int, void*)) { SyntheticEnvironment = callback; }

void retro_set_video_refresh(void (*callback)(const void*, unsigned int, unsigned int, size_t)) { SyntheticVideo = callback; }

void retro_set_audio_sample(void (*callback)(int16_t, int16_t)) { SyntheticAudio = callback; }

void retro_set_audio_sample_batch(size_t (*callback)(const int16_t*, size_t)) { SyntheticAudioBatch = callback; }

void retro_set_input_poll(void (*callback)(void)) { SyntheticInputPoll = callback; }

void retro_set_input_state(int16_t (*callback)(unsigned int, unsigned int, unsigned int, unsigned int)) { SyntheticInputState = callback; }

void retro_get_system_info(struct retro_system_info* info) {
	memset(info, 0, sizeof(*info));
	char* name = getenv("BTREMU_SYNTHETIC_LIBRARY_NAME");  // a real core's name, so RetroArch loads that core's remap file
	info->library_name = name != NULL && name[0] != 0 ? name : "BTREmu Synthetic";
	info->library_version = "1";
	info->valid_extensions = "btremu";
	info->need_fullpath = false;
	info->block_extract = false;
}

void retro_get_system_av_info(struct retro_system_av_info* info) {
	memset(info, 0, sizeof(*info));
	SyntheticGeometry_load();
	info->geometry.base_width = (unsigned int)SyntheticFrameWidth;
	info->geometry.base_height = (unsigned int)SyntheticFrameHeight;
	info->geometry.max_width = 1024;
	info->geometry.max_height = 1024;
	info->geometry.aspect_ratio = SyntheticAspect;
	info->timing.fps = 60.0;
	info->timing.sample_rate = 48000.0;
}

void retro_set_controller_port_device(unsigned int port, unsigned int device) { (void)port; (void)device; }

void retro_reset(void) {  // logged, so a test can tell RetroArch reset the core
	SyntheticFrame = 0ULL;
	fputs("synthetic: reset\n", stderr);
}

bool retro_load_game(const struct retro_game_info* game) {
	(void)game;
	int format = LibretroValues_pixelFormatXrgb8888();  // enum retro_pixel_format, an int
	unsigned int setFormat = LibretroValues_setPixelFormat();
	if (SyntheticEnvironment == NULL || !SyntheticEnvironment(setFormat, &format)) { return false; }
	bool supportsNoGame = true;
	unsigned int setNoGame = LibretroValues_setSupportNoGame();
	SyntheticEnvironment(setNoGame, &supportsNoGame);
	return true;
}

void retro_unload_game(void) {}

unsigned int retro_get_region(void) { return LibretroValues_regionNtsc(); }

size_t retro_serialize_size(void) { return sizeof(SyntheticFrame); }

bool retro_serialize(void* data, size_t size) {
	if (size < sizeof(SyntheticFrame)) { return false; }
	memcpy(data, &SyntheticFrame, sizeof(SyntheticFrame));
	return true;
}

bool retro_unserialize(const void* data, size_t size) {
	if (size < sizeof(SyntheticFrame)) { return false; }
	memcpy(&SyntheticFrame, data, sizeof(SyntheticFrame));
	return true;
}

void* retro_get_memory_data(unsigned int id) { (void)id; return NULL; }

size_t retro_get_memory_size(unsigned int id) { (void)id; return 0; }

void retro_cheat_reset(void) {}

void retro_cheat_set(unsigned int index, bool enabled, const char* code) { (void)index; (void)enabled; (void)code; }

bool retro_load_game_special(unsigned int type, const struct retro_game_info* info, size_t count) { (void)type; (void)info; (void)count; return false; }

void retro_run(void) {
	SyntheticFrame++;
	if (SyntheticInputPoll != NULL) { SyntheticInputPoll(); }
	SyntheticPointer_report();
	SyntheticPattern_fill();
	size_t pitch = (size_t)SyntheticFrameWidth * sizeof(uint32_t);
	if (SyntheticVideo != NULL) { SyntheticVideo(SyntheticPixels, (unsigned int)SyntheticFrameWidth, (unsigned int)SyntheticFrameHeight, pitch); }
}
