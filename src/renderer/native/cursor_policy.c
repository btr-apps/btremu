// When a frame carries BTREmu's touch cursor, header-free and shared by every route that reports a
// pointer: RetroArch's bridge and the standalone compositor (btremu_compose.c).

#ifndef BTREMU_CURSOR_POLICY_C
#define BTREMU_CURSOR_POLICY_C

#include <stdbool.h>
#include <stddef.h>

static bool BtrEmuCursorPolicy_shown(int touchIndex, bool allowed, int screenX, int screenY, int framebufferWidth, int framebufferHeight) {
	return touchIndex >= 0 && allowed && screenX >= 0 && screenY >= 0 && screenX < framebufferWidth && screenY < framebufferHeight;
}

static void BtrEmuCursorPolicy_fill(int touchIndex, bool allowed, int screenX, int screenY, bool pressed, bool fresh, int framebufferWidth, int framebufferHeight, int* visible, int* cursorX, int* cursorY, int* cursorPressed) {
	bool shown = BtrEmuCursorPolicy_shown(touchIndex, allowed, screenX, screenY, framebufferWidth, framebufferHeight);
	*visible = shown ? (fresh ? 2 : 1) : 0;
	*cursorX = shown ? screenX : 0;
	*cursorY = shown ? screenY : 0;
	*cursorPressed = shown && pressed ? 1 : 0;
}

static bool BtrEmuCursorPolicy_fresh(int serial, int* consumed) {
	bool result = serial != *consumed;
	*consumed = serial;
	return result;
}

static int BtrEmuCursorPolicy_touchIndex(const char* value) {
	if (value == NULL || value[0] == '\0') { return -1; }
	int index = 0;
	for (int position = 0; value[position] != '\0'; position++) {
		if (value[position] < '0' || value[position] > '9' || position >= 4) { return -1; }
		index = index * 10 + (int)(value[position] - '0');
	}
	return index;
}

#endif
