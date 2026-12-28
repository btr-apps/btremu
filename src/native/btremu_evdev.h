// Evdev and uinput for the input supervisor: the kernel headers on Linux, and on every
// other host the same constants and records so it compiles, finds no /dev/input, idles.
#ifndef BTREMU_EVDEV_H
#define BTREMU_EVDEV_H

#if defined(__linux__)
#include <linux/input.h>
#include <linux/uinput.h>
#else
#include <stdint.h>
#include <sys/time.h>
struct input_event { struct timeval time; uint16_t type; uint16_t code; int32_t value; };
struct input_id { uint16_t bustype; uint16_t vendor; uint16_t product; uint16_t version; };
#define UINPUT_MAX_NAME_SIZE 80
struct uinput_setup { struct input_id id; char name[UINPUT_MAX_NAME_SIZE]; uint32_t ff_effects_max; };
struct input_absinfo { int32_t value; int32_t minimum; int32_t maximum; int32_t fuzz; int32_t flat; int32_t resolution; };
struct uinput_abs_setup { uint16_t code; struct input_absinfo absinfo; };
#define BUS_USB 0x03
#define BUS_VIRTUAL 0x06
#define EVIOCGNAME(len) 0UL
#define EVIOCGBIT(ev, len) 0UL
#define EVIOCGID 0UL
#define EVIOCGABS(abs) 0UL
#define EVIOCGKEY(len) 0UL
#define EVIOCGRAB 0UL
#define UI_DEV_CREATE 0UL
#define UI_DEV_DESTROY 0UL
#define UI_DEV_SETUP 0UL
#define UI_SET_EVBIT 0UL
#define UI_SET_KEYBIT 0UL
#define UI_SET_ABSBIT 0UL
#define UI_ABS_SETUP 0UL
#define ABS_X 0x00
#define ABS_Y 0x01
#define ABS_Z 0x02
#define ABS_RX 0x03
#define ABS_RY 0x04
#define ABS_RZ 0x05
#define ABS_HAT0X 0x10
#define ABS_HAT0Y 0x11
#define BTN_DPAD_DOWN 0x221
#define BTN_DPAD_LEFT 0x222
#define BTN_DPAD_RIGHT 0x223
#define BTN_DPAD_UP 0x220
#define BTN_EAST 0x131
#define BTN_MODE 0x13c
#define BTN_NORTH 0x133
#define BTN_SELECT 0x13a
#define BTN_SOUTH 0x130
#define BTN_START 0x13b
#define BTN_THUMBL 0x13d
#define BTN_THUMBR 0x13e
#define BTN_TL 0x136
#define BTN_TL2 0x138
#define BTN_TR 0x137
#define BTN_TR2 0x139
#define BTN_WEST 0x134
#define EV_ABS 0x03
#define EV_KEY 0x01
#define EV_SYN 0x00
#define KEY_0 11
#define KEY_1 2
#define KEY_2 3
#define KEY_3 4
#define KEY_4 5
#define KEY_5 6
#define KEY_6 7
#define KEY_7 8
#define KEY_8 9
#define KEY_9 10
#define KEY_A 30
#define KEY_B 48
#define KEY_BACKSPACE 14
#define KEY_C 46
#define KEY_D 32
#define KEY_DELETE 111
#define KEY_DOWN 108
#define KEY_E 18
#define KEY_END 107
#define KEY_ENTER 28
#define KEY_EQUAL 13
#define KEY_ESC 1
#define KEY_F 33
#define KEY_F1 59
#define KEY_F10 68
#define KEY_F11 87
#define KEY_F12 88
#define KEY_F13 183
#define KEY_F14 184
#define KEY_F15 185
#define KEY_F16 186
#define KEY_F17 187
#define KEY_F18 188
#define KEY_F19 189
#define KEY_F20 190
#define KEY_F21 191
#define KEY_F22 192
#define KEY_F23 193
#define KEY_F24 194
#define KEY_F2 60
#define KEY_F3 61
#define KEY_F4 62
#define KEY_F5 63
#define KEY_F6 64
#define KEY_F7 65
#define KEY_F8 66
#define KEY_F9 67
#define KEY_G 34
#define KEY_H 35
#define KEY_HOME 102
#define KEY_I 23
#define KEY_INSERT 110
#define KEY_J 36
#define KEY_KPMINUS 74
#define KEY_KPPLUS 78
#define KEY_K 37
#define KEY_L 38
#define KEY_LEFT 105
#define KEY_LEFTALT 56
#define KEY_LEFTCTRL 29
#define KEY_LEFTMETA 125
#define KEY_LEFTSHIFT 42
#define KEY_M 50
#define KEY_MINUS 12
#define KEY_N 49
#define KEY_O 24
#define KEY_P 25
#define KEY_PAGEDOWN 109
#define KEY_PAGEUP 104
#define KEY_PAUSE 119
#define KEY_Q 16
#define KEY_R 19
#define KEY_RIGHT 106
#define KEY_RIGHTALT 100
#define KEY_RIGHTCTRL 97
#define KEY_RIGHTMETA 126
#define KEY_RIGHTSHIFT 54
#define KEY_S 31
#define KEY_SPACE 57
#define KEY_T 20
#define KEY_TAB 15
#define KEY_U 22
#define KEY_UP 103
#define KEY_V 47
#define KEY_W 17
#define KEY_X 45
#define KEY_Y 21
#define KEY_Z 44
#define SYN_REPORT 0
#endif

// Hotplug: a watch on /dev/input wakes the supervisor when a node appears or udev opens it to us.
#if defined(__linux__)
#include <sys/inotify.h>
#include <unistd.h>
static inline int btremu_input_watch_open_at(const char *directory) {
    int watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (watch < 0) return -1;
    if (inotify_add_watch(watch, directory, IN_CREATE | IN_ATTRIB | IN_MOVED_TO) < 0) { close(watch); return -1; }
    return watch;
}
static inline int btremu_input_watch_open(void) { return btremu_input_watch_open_at("/dev/input"); }
static inline int btremu_input_watch_drain(int watch) {  /* 1 when anything changed since the last drain */
    char events[4096];
    int changed = 0;
    while (read(watch, events, sizeof(events)) > 0) changed = 1;
    return changed;
}
#else
static inline int btremu_input_watch_open_at(const char *directory) { (void)directory; return -1; }
static inline int btremu_input_watch_open(void) { return -1; }
static inline int btremu_input_watch_drain(int watch) { (void)watch; return 0; }
#endif

#endif
