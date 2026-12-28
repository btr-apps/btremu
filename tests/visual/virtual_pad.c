/*
 * A virtual gamepad for headless input tests, over /dev/uinput (Linux).
 * usage: virtual_pad [--steam-virtual-pad | --steam-virtual-pad-slot N] SECONDS_BEFORE_FIRST token...
 *        tokens press:NAME hold:NAME release:NAME sleep:SECONDS listen:PATH
 */
#define _DEFAULT_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "btremu_evdev.h"

static int plain_button_code(const char *name) {
	if (strcmp(name, "south") == 0) { return BTN_SOUTH; }
	if (strcmp(name, "east") == 0) { return BTN_EAST; }
	if (strcmp(name, "north") == 0) { return BTN_NORTH; }
	if (strcmp(name, "west") == 0) { return BTN_WEST; }
	if (strcmp(name, "tl") == 0) { return BTN_TL; }
	if (strcmp(name, "tr") == 0) { return BTN_TR; }
	if (strcmp(name, "select") == 0) { return BTN_SELECT; }
	if (strcmp(name, "start") == 0) { return BTN_START; }
	if (strcmp(name, "dpad_up") == 0) { return BTN_DPAD_UP; }
	if (strcmp(name, "dpad_down") == 0) { return BTN_DPAD_DOWN; }
	if (strcmp(name, "dpad_left") == 0) { return BTN_DPAD_LEFT; }
	if (strcmp(name, "dpad_right") == 0) { return BTN_DPAD_RIGHT; }
	return -1;
}

static int steam_button_code(const char *name) {
	if (strcmp(name, "south") == 0) { return BTN_SOUTH; }
	if (strcmp(name, "east") == 0) { return BTN_EAST; }
	if (strcmp(name, "west") == 0) { return BTN_NORTH; }
	if (strcmp(name, "north") == 0) { return BTN_WEST; }
	if (strcmp(name, "tl") == 0) { return BTN_TL; }
	if (strcmp(name, "tr") == 0) { return BTN_TR; }
	if (strcmp(name, "select") == 0) { return BTN_SELECT; }
	if (strcmp(name, "start") == 0) { return BTN_START; }
	if (strcmp(name, "mode") == 0) { return BTN_MODE; }
	if (strcmp(name, "thumbl") == 0) { return BTN_THUMBL; }
	if (strcmp(name, "thumbr") == 0) { return BTN_THUMBR; }
	return -1;
}

static int steam_axis_code(const char *name) {
	if (strcmp(name, "dpad_up") == 0 || strcmp(name, "dpad_down") == 0) { return ABS_HAT0Y; }
	if (strcmp(name, "dpad_left") == 0 || strcmp(name, "dpad_right") == 0) { return ABS_HAT0X; }
	if (strcmp(name, "tl2") == 0) { return ABS_Z; }
	if (strcmp(name, "tr2") == 0) { return ABS_RZ; }
	return -1;
}

static int steam_axis_pressed(const char *name) {
	if (strcmp(name, "dpad_up") == 0 || strcmp(name, "dpad_left") == 0) { return -1; }
	if (strcmp(name, "dpad_down") == 0 || strcmp(name, "dpad_right") == 0) { return 1; }
	return 255;
}

typedef struct VirtualPad {
	int device;
	bool steam;
	int slot;
} VirtualPad;

static void vpad_axis(VirtualPad *pad, int code, int minimum, int maximum, int flat) {
	struct uinput_abs_setup setup;
	memset(&setup, 0, sizeof(setup));
	setup.code = (unsigned short)code;
	setup.absinfo.minimum = minimum;
	setup.absinfo.maximum = maximum;
	setup.absinfo.flat = flat;
	ioctl(pad->device, (unsigned long)UI_ABS_SETUP, &setup);
}

static bool vpad_create(VirtualPad *pad) {
	pad->device = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
	if (pad->device < 0) { return false; }
	ioctl(pad->device, (unsigned long)UI_SET_EVBIT, EV_KEY);
	ioctl(pad->device, (unsigned long)UI_SET_EVBIT, EV_SYN);
	struct uinput_setup setup;
	memset(&setup, 0, sizeof(setup));
	if (pad->steam) {
		static const int steam_buttons[] = {
			BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR,
			BTN_SELECT, BTN_START, BTN_MODE, BTN_THUMBL, BTN_THUMBR
		};
		static const int sticks[] = { ABS_X, ABS_Y, ABS_RX, ABS_RY };
		static const int triggers[] = { ABS_Z, ABS_RZ };
		static const int hat[] = { ABS_HAT0X, ABS_HAT0Y };
		ioctl(pad->device, (unsigned long)UI_SET_EVBIT, EV_ABS);
		for (size_t i = 0; i < sizeof(steam_buttons) / sizeof(steam_buttons[0]); i++) {
			ioctl(pad->device, (unsigned long)UI_SET_KEYBIT, steam_buttons[i]);
		}
		for (size_t i = 0; i < sizeof(sticks) / sizeof(sticks[0]); i++) {
			ioctl(pad->device, (unsigned long)UI_SET_ABSBIT, sticks[i]);
			vpad_axis(pad, sticks[i], -32768, 32767, 128);
		}
		for (size_t i = 0; i < sizeof(triggers) / sizeof(triggers[0]); i++) {
			ioctl(pad->device, (unsigned long)UI_SET_ABSBIT, triggers[i]);
			vpad_axis(pad, triggers[i], 0, 255, 0);
		}
		for (size_t i = 0; i < sizeof(hat) / sizeof(hat[0]); i++) {
			ioctl(pad->device, (unsigned long)UI_SET_ABSBIT, hat[i]);
			vpad_axis(pad, hat[i], -1, 1, 0);
		}
		setup.id.bustype = BUS_USB;
		setup.id.vendor = 0x28de;
		setup.id.product = 0x11ff;
		setup.id.version = 0x0001;
		snprintf(setup.name, UINPUT_MAX_NAME_SIZE, "Microsoft X-Box 360 pad %d", pad->slot);
	} else {
		static const int plain_buttons[] = {
			BTN_SOUTH, BTN_EAST, BTN_NORTH, BTN_WEST, BTN_TL, BTN_TR,
			BTN_SELECT, BTN_START, BTN_DPAD_UP, BTN_DPAD_DOWN, BTN_DPAD_LEFT, BTN_DPAD_RIGHT
		};
		for (size_t i = 0; i < sizeof(plain_buttons) / sizeof(plain_buttons[0]); i++) {
			ioctl(pad->device, (unsigned long)UI_SET_KEYBIT, plain_buttons[i]);
		}
		setup.id.bustype = BUS_VIRTUAL;
		setup.id.vendor = 0x5345;
		setup.id.product = 0x4d55;
		snprintf(setup.name, UINPUT_MAX_NAME_SIZE, "%s", "BTREmu Test Gamepad");
	}
	return ioctl(pad->device, (unsigned long)UI_DEV_SETUP, &setup) >= 0
		&& ioctl(pad->device, (unsigned long)UI_DEV_CREATE) >= 0;
}

static void vpad_send(VirtualPad *pad, int type, int code, int value) {
	struct input_event event;
	memset(&event, 0, sizeof(event));
	event.type = (unsigned short)type;
	event.code = (unsigned short)code;
	event.value = value;
	ssize_t ignored = write(pad->device, &event, sizeof(event));
	memset(&event, 0, sizeof(event));
	event.type = (unsigned short)EV_SYN;
	event.code = (unsigned short)SYN_REPORT;
	ignored = write(pad->device, &event, sizeof(event));
	(void)ignored;
}

static bool vpad_knows(const VirtualPad *pad, const char *name) {
	if (pad->steam) { return steam_button_code(name) >= 0 || steam_axis_code(name) >= 0; }
	return plain_button_code(name) >= 0;
}

static void vpad_set(VirtualPad *pad, const char *name, bool down) {
	if (!pad->steam) {
		vpad_send(pad, EV_KEY, plain_button_code(name), down ? 1 : 0);
		return;
	}
	int button = steam_button_code(name);
	if (button >= 0) {
		vpad_send(pad, EV_KEY, button, down ? 1 : 0);
		return;
	}
	vpad_send(pad, EV_ABS, steam_axis_code(name), down ? steam_axis_pressed(name) : 0);
}

static void vpad_remove(VirtualPad *pad) {
	if (pad->device < 0) { return; }
	ioctl(pad->device, (unsigned long)UI_DEV_DESTROY);
	close(pad->device);
	pad->device = -1;
}

static int apply_token(VirtualPad *pad, char *token);

static int listen_file(VirtualPad *pad, const char *path) {
	FILE *input = fopen(path, "r");
	if (input == NULL) {
		fprintf(stderr, "virtual_pad: cannot read %s\n", path);
		return 64;
	}
	char line[256];
	int status = 0;
	while (status == 0 && fgets(line, (int)sizeof(line), input) != NULL) {
		line[strcspn(line, "\r\n")] = '\0';
		status = apply_token(pad, line);
	}
	fclose(input);
	return status;
}

static int apply_token(VirtualPad *pad, char *token) {
	char *colon = strchr(token, ':');
	if (colon == NULL) { return 0; }
	*colon = '\0';
	char *name = colon + 1;
	if (strcmp(token, "sleep") == 0) {
		usleep((useconds_t)(atof(name) * 1000000.0));
		return 0;
	}
	if (strcmp(token, "listen") == 0) { return listen_file(pad, name); }
	if (!vpad_knows(pad, name)) {
		fprintf(stderr, "virtual_pad: unknown button %s\n", name);
		return 64;
	}
	if (strcmp(token, "press") == 0 || strcmp(token, "hold") == 0) {
		vpad_set(pad, name, true);
		usleep(80000);
	}
	if (strcmp(token, "press") == 0 || strcmp(token, "release") == 0) {
		vpad_set(pad, name, false);
		usleep(120000);
	}
	return 0;
}

int main(int argc, char **argv) {
	int first = 1;
	bool steam = argc > 1 && strcmp(argv[1], "--steam-virtual-pad") == 0;
	int slot = 0;
	if (steam) { first = 2; }
	if (argc > 2 && strcmp(argv[1], "--steam-virtual-pad-slot") == 0) {
		steam = true;
		slot = atoi(argv[2]);
		first = 3;
	}
	if (argc <= first) {
		fprintf(stderr, "usage: virtual_pad [--steam-virtual-pad | --steam-virtual-pad-slot N] SECONDS_BEFORE_FIRST press:NAME|hold:NAME|release:NAME|sleep:SECONDS|listen:PATH ...\n");
		return 64;
	}
	VirtualPad pad = { -1, steam, slot };
	if (!vpad_create(&pad)) {
		fprintf(stderr, "virtual_pad: cannot create a device on /dev/uinput\n");
		return 1;
	}
	usleep((useconds_t)(atof(argv[first]) * 1000000.0));
	for (int index = first + 1; index < argc; index++) {
		char copy[512];
		snprintf(copy, sizeof(copy), "%s", argv[index]);
		if (apply_token(&pad, copy) != 0) {
			vpad_remove(&pad);
			return 64;
		}
	}
	usleep(300000);
	vpad_remove(&pad);
	return 0;
}
