// DYLD_INSERT_LIBRARIES shim for macOS standalone emulators: a game window
// appears the way ES-DE's own window does. Native fullscreen moves a window
// into a new Space, so a launch showed a small window, a slide to a black
// Space, and the window growing. Here fullscreen is a borderless window
// covering the screen on the current Space, the Dock and menu bar hidden, and
// every titled window stays transparent until it is fullscreen, then fades in
// over the frontend beneath it. A window that never asks for fullscreen (a
// dialog) is revealed after a moment. AppKit is reached through the
// Objective-C runtime's C interface; nothing else in the app changes.
// An OpenGL emulator (Dolphin) is also composed here when the launcher asks for it
// (BTREMU_WINDOW_COMPOSE, only for render_preload emulators): at -[NSOpenGLContext flushBuffer]
// the back buffer goes through libbtremurenderer before it is shown, as the Linux preload does at the GL swap.
#include <dlfcn.h>
#include <objc/runtime.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <CoreFoundation/CoreFoundation.h>

struct BtrEmuWindowRect {  // CGRect: four doubles, returned and passed in floating-point registers on arm64
	double x;
	double y;
	double width;
	double height;
};

struct BtrEmuWindowEntry {
	void* window;
	bool fullscreen;
	bool revealed;
	unsigned long windowedStyle;
	struct BtrEmuWindowRect windowedFrame;
};

struct BtrEmuWindowState {
	bool installed;
	bool debug;
	int count;
	struct BtrEmuWindowEntry entries[32];
	void* (*sendObject)(void*, void*);
	void* (*sendObjectIndex)(void*, void*, unsigned long);
	unsigned long (*sendUnsigned)(void*, void*);
	double (*sendDouble)(void*, void*);
	struct BtrEmuWindowRect (*sendRect)(void*, void*);
	void (*setUnsigned)(void*, void*, unsigned long);
	void (*setDouble)(void*, void*, double);
	void (*setObject)(void*, void*, void*);
	void (*setBoolean)(void*, void*, signed char);
	void (*setFrame)(void*, void*, struct BtrEmuWindowRect, signed char);
	signed char (*predicate)(void*, void*, void*);  // isKindOfClass:, respondsToSelector:
	void (*toggle)(void*, void*, void*);
	void (*order)(void*, void*, long, long);
	void (*style)(void*, void*, unsigned long);
	void (*flush)(void*, void*);
	struct BtrEmuWindowRect (*convertRect)(void*, void*, struct BtrEmuWindowRect);
};

struct BtrEmuWindowState BtrEmuWindow;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuWindowEntry;
/* BTREMU_PROTOS */
void BtrEmuWindowShim_bind(void* slot, void* symbol);
void* BtrEmuWindowShim_selector(const char* name);
void* BtrEmuWindowShim_send(void* receiver, const char* name);
void* BtrEmuWindowShim_application(void);
struct BtrEmuWindowEntry* BtrEmuWindowShim_entry(void* window, bool create);
bool BtrEmuWindowShim_isGameWindow(void* window);
bool BtrEmuWindowShim_isLive(void* window);
void BtrEmuWindowShim_fade(void* timer, void* info);
void BtrEmuWindowShim_revealRemaining(void* timer, void* info);
void BtrEmuWindowShim_enterFullscreen(void* window, struct BtrEmuWindowEntry* entry);
void BtrEmuWindowShim_leaveFullscreen(void* window, struct BtrEmuWindowEntry* entry);
void BtrEmuWindowShim_toggle(void* window, void* command, void* sender);
void BtrEmuWindowShim_restyle(void* window, void* command, unsigned long style);
void BtrEmuWindowShim_order(void* window, void* command, long place, long relative);
void* BtrEmuWindowShim_glProc(const char* name);
void BtrEmuWindowShim_flushBuffer(void* context, void* command);
void BtrEmuWindowShim_install(void);
void btremu_window_load(void);

void BtrEmuWindowShim_bind(void* slot, void* symbol) {  // C11 forbids casting void* to a function pointer
		memcpy(slot, &symbol, sizeof(symbol));
	}


void* BtrEmuWindowShim_selector(const char* name) { return (void*)sel_registerName(name); }


void* BtrEmuWindowShim_send(void* receiver, const char* name) { return BtrEmuWindow.sendObject(receiver, BtrEmuWindowShim_selector(name)); }


void* BtrEmuWindowShim_application(void) { return BtrEmuWindow.sendObject((void*)objc_lookUpClass("NSApplication"), BtrEmuWindowShim_selector("sharedApplication")); }


struct BtrEmuWindowEntry* BtrEmuWindowShim_entry(void* window, bool create) {
		int reusable = -1;
		for (int index = 0; index < BtrEmuWindow.count; index++) {
			if (BtrEmuWindow.entries[index].window == window) { return &BtrEmuWindow.entries[index]; }
			if (create && reusable < 0 && (BtrEmuWindow.entries[index].window == NULL || !BtrEmuWindowShim_isLive(BtrEmuWindow.entries[index].window))) {
				reusable = index;
			}
		}
		if (!create) { return NULL; }
		struct BtrEmuWindowEntry* added = NULL;
		if (reusable >= 0) {
			added = &BtrEmuWindow.entries[reusable];
		} else {
			if (BtrEmuWindow.count >= 32) { return NULL; }
			added = &BtrEmuWindow.entries[BtrEmuWindow.count];
			BtrEmuWindow.count = BtrEmuWindow.count + 1;
		}
		memset(added, 0, sizeof(struct BtrEmuWindowEntry));
		added->window = window;
		return added;
	}


bool BtrEmuWindowShim_isGameWindow(void* window) {  // a titled document window, not a panel, menu, or tooltip
		unsigned long style = BtrEmuWindow.sendUnsigned(window, BtrEmuWindowShim_selector("styleMask"));
		void* panel = (void*)objc_lookUpClass("NSPanel");
		if ((style & 1ul) == 0ul) { return false; }  // NSWindowStyleMaskTitled
		if (panel != NULL && BtrEmuWindow.predicate(window, BtrEmuWindowShim_selector("isKindOfClass:"), panel) != 0) { return false; }
		return true;
	}


bool BtrEmuWindowShim_isLive(void* window) {  // still one of the application's windows
		void* windows = BtrEmuWindowShim_send(BtrEmuWindowShim_application(), "windows");
		unsigned long count = BtrEmuWindow.sendUnsigned(windows, BtrEmuWindowShim_selector("count"));
		for (unsigned long index = 0ul; index < count; index++) {
			if (BtrEmuWindow.sendObjectIndex(windows, BtrEmuWindowShim_selector("objectAtIndex:"), index) == window) { return true; }
		}
		return false;
	}


void BtrEmuWindowShim_schedule(double delay, double interval, void (*callback)(void*, void*)) { btremu_cf_schedule_timer(delay, interval, callback); }

void BtrEmuWindowShim_fade(void* timer, void* info) {  // fullscreen windows step to opaque over about 160 ms
		bool fading = false;
		for (int index = 0; index < BtrEmuWindow.count; index++) {
			struct BtrEmuWindowEntry* entry = &BtrEmuWindow.entries[index];
			if (!entry->fullscreen || entry->revealed || !BtrEmuWindowShim_isLive(entry->window)) { continue; }
			double alpha = BtrEmuWindow.sendDouble(entry->window, BtrEmuWindowShim_selector("alphaValue")) + 0.1;
			if (alpha >= 1.0) {
				alpha = 1.0;
				entry->revealed = true;
			} else {
				fading = true;
			}
			BtrEmuWindow.setDouble(entry->window, BtrEmuWindowShim_selector("setAlphaValue:"), alpha);
		}
		if (!fading) { CFRunLoopTimerInvalidate(timer); }
	}


void BtrEmuWindowShim_revealRemaining(void* timer, void* info) {  // a window that never went fullscreen is shown as it is
		for (int index = 0; index < BtrEmuWindow.count; index++) {
			struct BtrEmuWindowEntry* entry = &BtrEmuWindow.entries[index];
			if (entry->fullscreen || entry->revealed || !BtrEmuWindowShim_isLive(entry->window)) { continue; }
			entry->revealed = true;
			BtrEmuWindow.setDouble(entry->window, BtrEmuWindowShim_selector("setAlphaValue:"), 1.0);
		}
	}


void BtrEmuWindowShim_enterFullscreen(void* window, struct BtrEmuWindowEntry* entry) {
		void* screen = BtrEmuWindowShim_send(window, "screen");
		if (screen == NULL) { screen = BtrEmuWindowShim_send((void*)objc_lookUpClass("NSScreen"), "mainScreen"); }
		if (screen == NULL) { return; }
		entry->windowedStyle = BtrEmuWindow.sendUnsigned(window, BtrEmuWindowShim_selector("styleMask"));
		entry->windowedFrame = BtrEmuWindow.sendRect(window, BtrEmuWindowShim_selector("frame"));
		entry->fullscreen = true;
		void* application = BtrEmuWindowShim_application();
		if (BtrEmuWindow.predicate(application, BtrEmuWindowShim_selector("respondsToSelector:"), BtrEmuWindowShim_selector("activate")) != 0) {  // macOS 14 and later
			BtrEmuWindow.sendObject(application, BtrEmuWindowShim_selector("activate"));
		} else {
			BtrEmuWindow.setBoolean(application, BtrEmuWindowShim_selector("activateIgnoringOtherApps:"), (signed char)1);
		}
		BtrEmuWindow.setUnsigned(application, BtrEmuWindowShim_selector("setPresentationOptions:"), (1ul << 1) | (1ul << 3));  // hide Dock and menu bar
		BtrEmuWindow.style(window, BtrEmuWindowShim_selector("setStyleMask:"), 0ul);  // borderless
		BtrEmuWindow.setFrame(window, BtrEmuWindowShim_selector("setFrame:display:"), BtrEmuWindow.sendRect(screen, BtrEmuWindowShim_selector("frame")), (signed char)1);
		BtrEmuWindow.setObject(window, BtrEmuWindowShim_selector("makeKeyAndOrderFront:"), NULL);
		if (!entry->revealed) { BtrEmuWindowShim_schedule(0.12, 0.016, BtrEmuWindowShim_fade); }  // the app redraws at the new size first
		if (BtrEmuWindow.debug) { fprintf(stderr, "btremu-window: fullscreen %p\n", window); }
	}


void BtrEmuWindowShim_leaveFullscreen(void* window, struct BtrEmuWindowEntry* entry) {
		entry->fullscreen = false;
		BtrEmuWindow.setUnsigned(BtrEmuWindowShim_application(), BtrEmuWindowShim_selector("setPresentationOptions:"), 0ul);
		BtrEmuWindow.style(window, BtrEmuWindowShim_selector("setStyleMask:"), entry->windowedStyle);
		BtrEmuWindow.setFrame(window, BtrEmuWindowShim_selector("setFrame:display:"), entry->windowedFrame, (signed char)1);
		entry->revealed = true;
		BtrEmuWindow.setDouble(window, BtrEmuWindowShim_selector("setAlphaValue:"), 1.0);
	}


void BtrEmuWindowShim_toggle(void* window, void* command, void* sender) {
		unsigned long style = BtrEmuWindow.sendUnsigned(window, BtrEmuWindowShim_selector("styleMask"));
		struct BtrEmuWindowEntry* entry = BtrEmuWindowShim_entry(window, true);
		if ((style & (1ul << 14)) != 0ul || entry == NULL) {  // already in a native fullscreen Space: let AppKit leave it
			BtrEmuWindow.toggle(window, command, sender);
			return;
		}
		if (entry->fullscreen) {
			BtrEmuWindowShim_leaveFullscreen(window, entry);
		} else {
			BtrEmuWindowShim_enterFullscreen(window, entry);
		}
	}


void BtrEmuWindowShim_restyle(void* window, void* command, unsigned long style) {  // a fullscreen window keeps no title bar; the app's style returns when it leaves
		struct BtrEmuWindowEntry* entry = BtrEmuWindowShim_entry(window, false);
		if (entry != NULL && entry->fullscreen) {
			entry->windowedStyle = style;
			return;
		}
		BtrEmuWindow.style(window, command, style);
	}


void BtrEmuWindowShim_order(void* window, void* command, long place, long relative) {
		if (place != 0l && BtrEmuWindowShim_entry(window, false) == NULL && BtrEmuWindowShim_isGameWindow(window)) {
			BtrEmuWindowShim_entry(window, true);
			BtrEmuWindow.setDouble(window, BtrEmuWindowShim_selector("setAlphaValue:"), 0.0);  // hidden until fullscreen
			BtrEmuWindowShim_schedule(1.5, 0.0, BtrEmuWindowShim_revealRemaining);
		}
		BtrEmuWindow.order(window, command, place, relative);
	}


void* BtrEmuWindowShim_glProc(const char* name) {
		void* everywhere = RTLD_DEFAULT;
		return dlsym(everywhere, name);
	}


void BtrEmuWindowShim_flushBuffer(void* context, void* command) {  // the back buffer, composed, then shown
		void* view = BtrEmuWindowShim_send(context, "view");
		if (view != NULL) {
			struct BtrEmuWindowRect bounds = BtrEmuWindow.sendRect(view, BtrEmuWindowShim_selector("bounds"));
			struct BtrEmuWindowRect pixels = BtrEmuWindow.convertRect(view, BtrEmuWindowShim_selector("convertRectToBacking:"), bounds);
			BtrEmuCompose_compose((int)pixels.width, (int)pixels.height, BtrEmuWindowShim_glProc, 0u, 0x0405u);  // GL_BACK
		}
		BtrEmuWindow.flush(context, command);
	}


void BtrEmuWindowShim_install(void) {
		void* windowClass = (void*)objc_lookUpClass("NSWindow");
		if (BtrEmuWindow.installed || windowClass == NULL) { return; }
		BtrEmuWindow.installed = true;
		BtrEmuWindow.debug = getenv("BTREMU_WINDOW_DEBUG") != NULL;
		void* send = dlsym(RTLD_DEFAULT, "objc_msgSend");
		BtrEmuWindowShim_bind(&BtrEmuWindow.sendObject, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.sendObjectIndex, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.sendUnsigned, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.sendDouble, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.sendRect, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.setUnsigned, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.setDouble, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.setObject, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.setBoolean, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.setFrame, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.predicate, send);
		BtrEmuWindowShim_bind(&BtrEmuWindow.convertRect, send);
		void* toggleMethod = (void*)class_getInstanceMethod(windowClass, sel_registerName("toggleFullScreen:"));
		void* orderMethod = (void*)class_getInstanceMethod(windowClass, sel_registerName("orderWindow:relativeTo:"));
		void* styleMethod = (void*)class_getInstanceMethod(windowClass, sel_registerName("setStyleMask:"));
		if (toggleMethod != NULL) {
			void (*replacement)(void*, void*, void*) = BtrEmuWindowShim_toggle;
			btremu_objc_swizzle(toggleMethod, &replacement, &BtrEmuWindow.toggle);
		}
		if (orderMethod != NULL) {
			void (*replacement)(void*, void*, long, long) = BtrEmuWindowShim_order;
			btremu_objc_swizzle(orderMethod, &replacement, &BtrEmuWindow.order);
		}
		if (styleMethod != NULL) {
			void (*replacement)(void*, void*, unsigned long) = BtrEmuWindowShim_restyle;
			btremu_objc_swizzle(styleMethod, &replacement, &BtrEmuWindow.style);
		}
		void* openGlContext = (void*)objc_lookUpClass("NSOpenGLContext");
		void* flushMethod = openGlContext != NULL ? (void*)class_getInstanceMethod(openGlContext, sel_registerName("flushBuffer")) : NULL;
		if (flushMethod != NULL && getenv("BTREMU_WINDOW_COMPOSE") != NULL && BtrEmuCompose_enabled()) {  // a Vulkan emulator's toolkit may flush GL contexts of its own
			void (*replacement)(void*, void*) = BtrEmuWindowShim_flushBuffer;
			btremu_objc_swizzle(flushMethod, &replacement, &BtrEmuWindow.flush);
		}
		if (BtrEmuWindow.debug) { fprintf(stderr, "btremu-window: installed (toggle %d, order %d)\n", toggleMethod != NULL, orderMethod != NULL); }
	}



void btremu_window_load(void) {  // the dylib initializer (-init); the shim links AppKit, so its classes are loaded here even in apps that open it later
	BtrEmuWindowShim_install();
}
