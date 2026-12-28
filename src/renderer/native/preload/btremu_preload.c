// LD_PRELOAD shim for SDL2 + OpenGL emulators: BTREmu composes bezel and shader
// at SDL_GL_SwapWindow, reading the emulator's back buffer and writing the
// composed frame back before the real swap. Configuration comes from the
// BTREMU_RENDER_* environment the launcher already emits for hooked emulators.
// It also interposes XIQueryPointer, so an emulator that aims by its window pointer (Dolphin's Wii
// Remote IR) points where the finger is on the composed picture (BtrEmuPointerRemap).
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct BtrEmuPreloadState {
	bool initialized;
	void (*swap)(void*);
	void (*drawable)(void*, int*, int*);
	void* (*get_proc)(const char*);
	unsigned int (*egl_swap)(void*, void*);
	unsigned int (*egl_query)(void*, void*, int, int*);
	void* (*egl_get_proc)(const char*);
	void (*glx_swap)(void*, unsigned long);
	void (*glx_query)(void*, unsigned long, int, unsigned int*);
	void* (*glx_get_proc)(const unsigned char*);
	int (*query_pointer)(void*, int, unsigned long, unsigned long*, unsigned long*, double*, double*, double*, double*, void*, void*, void*);  // libXi's XIQueryPointer
	int reported_x;  // the last window point the debug line named, so a still pointer logs once
	int reported_y;
};

struct BtrEmuPreloadState BtrEmuPreload;


/* BTREMU_PROTOS */
void BtrEmuPreloadHooks_bind(void* slot, void* handle, const char* name);
void BtrEmuPreloadHooks_initialize(void);
void BtrEmuPreloadHooks_rebind(void);
void SDL_GL_SwapWindow(void* window);
bool BtrEmuPointerRemap_apply(double* windowX, double* windowY);
void BtrEmuPointerRemap_report(double windowX, double windowY, float emulatorX, float emulatorY);

void BtrEmuPreloadHooks_bind(void* slot, void* handle, const char* name) {  // C11 forbids casting void* to a function pointer
		void* symbol = dlsym(handle, name);
		memcpy(slot, &symbol, sizeof(symbol));
	}


void BtrEmuPreloadHooks_initialize(void) {
		if (BtrEmuPreload.initialized) { return; }
		BtrEmuPreload.initialized = true;
		void* next = RTLD_NEXT;
		void* any = RTLD_DEFAULT;
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.swap, next, "SDL_GL_SwapWindow");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.drawable, any, "SDL_GL_GetDrawableSize");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.get_proc, any, "SDL_GL_GetProcAddress");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.egl_swap, next, "eglSwapBuffers");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.egl_query, any, "eglQuerySurface");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.egl_get_proc, any, "eglGetProcAddress");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.glx_swap, next, "glXSwapBuffers");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.glx_query, any, "glXQueryDrawable");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.glx_get_proc, any, "glXGetProcAddressARB");
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.query_pointer, next, "XIQueryPointer");
		BtrEmuPreload.reported_x = -1;
		BtrEmuPreload.reported_y = -1;
		if (BtrEmuCompose_debug()) {
			fprintf(stderr, "btremu-preload: %s (sdl=%d egl=%d glx=%d)\n", BtrEmuCompose_enabled() ? "active" : "inactive", BtrEmuPreload.swap != NULL ? 1 : 0, BtrEmuPreload.egl_swap != NULL ? 1 : 0, BtrEmuPreload.glx_swap != NULL ? 1 : 0);
		}
	}


void BtrEmuPreloadHooks_rebind(void) {  // libEGL/libGLX may be dlopened after the first swap of another API
		void* any = RTLD_DEFAULT;
		if (BtrEmuPreload.egl_query == NULL) { BtrEmuPreloadHooks_bind(&BtrEmuPreload.egl_query, any, "eglQuerySurface"); }
		if (BtrEmuPreload.egl_get_proc == NULL) { BtrEmuPreloadHooks_bind(&BtrEmuPreload.egl_get_proc, any, "eglGetProcAddress"); }
		if (BtrEmuPreload.glx_query == NULL) { BtrEmuPreloadHooks_bind(&BtrEmuPreload.glx_query, any, "glXQueryDrawable"); }
		if (BtrEmuPreload.glx_get_proc == NULL) { BtrEmuPreloadHooks_bind(&BtrEmuPreload.glx_get_proc, any, "glXGetProcAddressARB"); }
		if (BtrEmuPreload.drawable == NULL) { BtrEmuPreloadHooks_bind(&BtrEmuPreload.drawable, any, "SDL_GL_GetDrawableSize"); }
		if (BtrEmuPreload.get_proc == NULL) { BtrEmuPreloadHooks_bind(&BtrEmuPreload.get_proc, any, "SDL_GL_GetProcAddress"); }
	}


void BtrEmuPreloadHooks_compose(int width, int height, void* (*getProc)(const char*)) {  // the window's back buffer
		BtrEmuCompose_compose(width, height, getProc, 0u, 0x0405u);  // GL_BACK
	}


void SDL_GL_SwapWindow(void* window) {
	BtrEmuPreloadHooks_initialize();
	BtrEmuPreloadHooks_rebind();
	if (BtrEmuCompose_enabled() && BtrEmuPreload.drawable != NULL) {
		int width = 0;
		int height = 0;
		BtrEmuPreload.drawable(window, &width, &height);
		BtrEmuPreloadHooks_compose(width, height, BtrEmuPreload.get_proc);
	}
	if (BtrEmuPreload.swap != NULL) { BtrEmuPreload.swap(window); }
}

unsigned int eglSwapBuffers(void* display, void* surface) {
	BtrEmuPreloadHooks_initialize();
	BtrEmuPreloadHooks_rebind();
	if (BtrEmuCompose_enabled() && BtrEmuPreload.egl_query != NULL) {
		int width = 0;
		int height = 0;
		BtrEmuPreload.egl_query(display, surface, 0x3057, &width);  // EGL_WIDTH
		BtrEmuPreload.egl_query(display, surface, 0x3056, &height);  // EGL_HEIGHT
		BtrEmuPreloadHooks_compose(width, height, BtrEmuPreload.egl_get_proc);
	}
	return BtrEmuPreload.egl_swap != NULL ? BtrEmuPreload.egl_swap(display, surface) : 0u;
}

void glXSwapBuffers(void* display, unsigned long drawable) {
	BtrEmuPreloadHooks_initialize();
	BtrEmuPreloadHooks_rebind();
	if (BtrEmuCompose_enabled() && BtrEmuPreload.glx_query != NULL) {
		unsigned int width = 0;
		unsigned int height = 0;
		BtrEmuPreload.glx_query(display, drawable, 0x801D, &width);  // GLX_WIDTH
		BtrEmuPreload.glx_query(display, drawable, 0x801E, &height);  // GLX_HEIGHT
		void* (*getProc)(const char*);
		memcpy(&getProc, &BtrEmuPreload.glx_get_proc, sizeof(getProc));  // same ABI, different declared parameter type
		BtrEmuPreloadHooks_compose((int)width, (int)height, getProc);
	}
	if (BtrEmuPreload.glx_swap != NULL) { BtrEmuPreload.glx_swap(display, drawable); }
}

// Dolphin's XInput2 backend aims the Wii Remote IR by the pointer inside its render window, scaled
// so its own letterboxed picture spans the IR range (XInput2.cpp:268-313). BTREmu shows that picture
// inside a bezel, so the point under the finger on the composed picture is handed to Dolphin as the
// point it drew there, clamped to the picture: the IR follows the finger and reaches the edges.

bool BtrEmuPointerRemap_apply(double* windowX, double* windowY) {
		int screen = BtrEmuCompose_pointerSurface();
		if (!BtrEmuCompose_enabled() || screen < 0 || windowX == NULL || windowY == NULL) { return false; }
		float emulatorX = 0.0f;
		float emulatorY = 0.0f;
		if (BtrEmuCompose_unmapOn(screen, (float)*windowX, (float)*windowY, true, &emulatorX, &emulatorY) != 1) { return false; }
		BtrEmuPointerRemap_report(*windowX, *windowY, emulatorX, emulatorY);
		*windowX = (double)emulatorX;
		*windowY = (double)emulatorY;
		return true;
	}


void BtrEmuPointerRemap_report(double windowX, double windowY, float emulatorX, float emulatorY) {  // BTREMU_RENDER_DEBUG: one line per new window point
		if (!BtrEmuCompose_debug() || ((int)windowX == BtrEmuPreload.reported_x && (int)windowY == BtrEmuPreload.reported_y)) { return; }
		BtrEmuPreload.reported_x = (int)windowX;
		BtrEmuPreload.reported_y = (int)windowY;
		fprintf(stderr, "btremu-preload: pointer %.1f,%.1f -> %.1f,%.1f\n", windowX, windowY, (double)emulatorX, (double)emulatorY);
	}



int XIQueryPointer(void* display, int device, unsigned long window, unsigned long* root, unsigned long* child, double* rootX, double* rootY, double* windowX, double* windowY, void* buttons, void* modifiers, void* group) {
	BtrEmuPreloadHooks_initialize();
	if (BtrEmuPreload.query_pointer == NULL) {  // libXi loaded after the first hook
		void* next = RTLD_NEXT;
		BtrEmuPreloadHooks_bind(&BtrEmuPreload.query_pointer, next, "XIQueryPointer");
	}
	if (BtrEmuPreload.query_pointer == NULL) { return 0; }
	int found = BtrEmuPreload.query_pointer(display, device, window, root, child, rootX, rootY, windowX, windowY, buttons, modifiers, group);
	if (found != 0) { BtrEmuPointerRemap_apply(windowX, windowY); }
	return found;
}
