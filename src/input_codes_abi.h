/* Binding header for the kernel's input event codes.
 *
 * btrc resolves C declarations through a declared native binding whose header
 * must be a file in this package. The BTN and KEY names are macros, so they
 * are listed in the manifest's symbol list.
 *
 * The kernel header exists on Linux only. Elsewhere the codes are the ones
 * src/launch/btremu_evdev.h defines, so the same binding reads on macOS. */
#if defined(__linux__)
#include <linux/input-event-codes.h>
#else
#include "launch/btremu_evdev.h"
#endif
