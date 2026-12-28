// LD_PRELOAD shim for Linux X11 emulators that use BTREmu's Xcursor crosshair theme
// (XCURSOR_PATH/XCURSOR_THEME=btremu/XCURSOR_SIZE): when a toolkit unhides its pointer with
// XUndefineCursor, XIUndefineCursor, or XDefineCursor/XIDefineCursor with None (0) (such as
// wxGTK/Cemu's SetCursor(wxNullCursor)), X11 would otherwise inherit the root window's system
// arrow. Substituting the theme's "default" crosshair (loaded via XcursorLibraryLoadCursor or
// XCreateFontCursor(XC_left_ptr)) keeps BTREmu's crosshair active while passing every non-zero
// cursor (including the emulator's blank idle-hide cursor) through unchanged.

#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "btremu_cursor_cache.h"

struct BtrEmuCursorCache BtrEmuCursorCacheState;


/* BTREMU_PROTOS */
int BtrEmuCursorPreload_symDefine(void);
int BtrEmuCursorPreload_symUndefine(void);
int BtrEmuCursorPreload_symDefineInput(void);
int BtrEmuCursorPreload_symUndefineInput(void);
int BtrEmuCursorPreload_symLoadLibrary(void);
int BtrEmuCursorPreload_symCreateFont(void);
void BtrEmuCursorPreload_bind(void* slot, void* symbol);
void* BtrEmuCursorPreload_symbol(int slot, void* handle, const char* name);
unsigned long BtrEmuCursorPreload_defaultCursor(void* display);
int BtrEmuCursorPreload_define(void* display, unsigned long window, unsigned long cursor);
int BtrEmuCursorPreload_undefine(void* display, unsigned long window);
int BtrEmuCursorPreload_defineInput(void* display, int deviceId, unsigned long window, unsigned long cursor);
int BtrEmuCursorPreload_undefineInput(void* display, int deviceId, unsigned long window);

int BtrEmuCursorPreload_symDefine(void) { return 0; }


int BtrEmuCursorPreload_symUndefine(void) { return 1; }


int BtrEmuCursorPreload_symDefineInput(void) { return 2; }


int BtrEmuCursorPreload_symUndefineInput(void) { return 3; }


int BtrEmuCursorPreload_symLoadLibrary(void) { return 4; }


int BtrEmuCursorPreload_symCreateFont(void) { return 5; }


void BtrEmuCursorPreload_bind(void* slot, void* symbol) {  // C11 forbids casting void* to a function pointer
		memcpy(slot, &symbol, sizeof(symbol));
	}


void* BtrEmuCursorPreload_symbol(int slot, void* handle, const char* name) {  // lock-free acquire fast path; dlsym at most once
		void* cached = NULL;
		if (btremu_cursor_symbol_resolved(&BtrEmuCursorCacheState, slot, &cached) != 0) { return cached; }
		return btremu_cursor_symbol_publish(&BtrEmuCursorCacheState, slot, dlsym(handle, name));
	}


unsigned long BtrEmuCursorPreload_defaultCursor(void* display) {  // wait-free cached per Display*; 0 if Xcursor theme is inactive
		if (display == NULL) { return 0UL; }
		const char* theme = getenv("XCURSOR_THEME");
		if (theme == NULL || theme[0] == 0) { return 0UL; }
		unsigned long cached = btremu_cursor_cache_lookup(&BtrEmuCursorCacheState, display);
		if (cached != 0UL) { return cached; }

		unsigned long (*loadLibrary)(void*, const char*);
		unsigned long (*createFont)(void*, unsigned int);
		BtrEmuCursorPreload_bind(&loadLibrary, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symLoadLibrary(), RTLD_DEFAULT, "XcursorLibraryLoadCursor"));
		BtrEmuCursorPreload_bind(&createFont, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symCreateFont(), RTLD_DEFAULT, "XCreateFontCursor"));
		unsigned long cursor = 0UL;
		if (loadLibrary != NULL) { cursor = loadLibrary(display, "default"); }
		if (cursor == 0UL && createFont != NULL) { cursor = createFont(display, 68u); }  // XC_left_ptr -> Xcursor "left_ptr"
		if (cursor == 0UL) { return 0UL; }
		return btremu_cursor_cache_store(&BtrEmuCursorCacheState, display, cursor);
	}


int BtrEmuCursorPreload_define(void* display, unsigned long window, unsigned long cursor) {
		int (*realDefine)(void*, unsigned long, unsigned long);
		BtrEmuCursorPreload_bind(&realDefine, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symDefine(), RTLD_NEXT, "XDefineCursor"));
		if (realDefine == NULL) { return 0; }
		if (cursor == 0UL) {
			unsigned long themed = BtrEmuCursorPreload_defaultCursor(display);
			if (themed != 0UL) { cursor = themed; }
		}
		return realDefine(display, window, cursor);
	}


int BtrEmuCursorPreload_undefine(void* display, unsigned long window) {
		unsigned long themed = BtrEmuCursorPreload_defaultCursor(display);
		int (*realDefine)(void*, unsigned long, unsigned long);
		int (*realUndefine)(void*, unsigned long);
		BtrEmuCursorPreload_bind(&realDefine, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symDefine(), RTLD_NEXT, "XDefineCursor"));
		BtrEmuCursorPreload_bind(&realUndefine, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symUndefine(), RTLD_NEXT, "XUndefineCursor"));
		if (themed != 0UL && realDefine != NULL) { return realDefine(display, window, themed); }
		return realUndefine != NULL ? realUndefine(display, window) : 0;
	}


int BtrEmuCursorPreload_defineInput(void* display, int deviceId, unsigned long window, unsigned long cursor) {
		int (*realDefine)(void*, int, unsigned long, unsigned long);
		BtrEmuCursorPreload_bind(&realDefine, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symDefineInput(), RTLD_NEXT, "XIDefineCursor"));
		if (realDefine == NULL) { return 0; }
		if (cursor == 0UL) {
			unsigned long themed = BtrEmuCursorPreload_defaultCursor(display);
			if (themed != 0UL) { cursor = themed; }
		}
		return realDefine(display, deviceId, window, cursor);
	}


int BtrEmuCursorPreload_undefineInput(void* display, int deviceId, unsigned long window) {
		unsigned long themed = BtrEmuCursorPreload_defaultCursor(display);
		int (*realDefine)(void*, int, unsigned long, unsigned long);
		int (*realUndefine)(void*, int, unsigned long);
		BtrEmuCursorPreload_bind(&realDefine, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symDefineInput(), RTLD_NEXT, "XIDefineCursor"));
		BtrEmuCursorPreload_bind(&realUndefine, BtrEmuCursorPreload_symbol(BtrEmuCursorPreload_symUndefineInput(), RTLD_NEXT, "XIUndefineCursor"));
		if (themed != 0UL && realDefine != NULL) { return realDefine(display, deviceId, window, themed); }
		return realUndefine != NULL ? realUndefine(display, deviceId, window) : 0;
	}



int XDefineCursor(void* display, unsigned long window, unsigned long cursor) { return BtrEmuCursorPreload_define(display, window, cursor); }

int XUndefineCursor(void* display, unsigned long window) { return BtrEmuCursorPreload_undefine(display, window); }

int XIDefineCursor(void* display, int deviceId, unsigned long window, unsigned long cursor) { return BtrEmuCursorPreload_defineInput(display, deviceId, window, cursor); }

int XIUndefineCursor(void* display, int deviceId, unsigned long window) { return BtrEmuCursorPreload_undefineInput(display, deviceId, window); }
