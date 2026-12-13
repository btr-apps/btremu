/* The value-changed handler BTREmu gives each GameController pad on macOS: a global Objective-C block,
 * built by hand from the blocks ABI (no -fblocks), whose body only raises a flag. GameController calls
 * it on the main queue, which the supervisor's run loop services, so a press ends the supervisor's wait
 * at once instead of at its next 10 ms poll. */
#ifndef BTREMU_GAMECONTROLLER_BLOCK_H
#define BTREMU_GAMECONTROLLER_BLOCK_H

#include <dlfcn.h>
#include <stdatomic.h>

struct BtrEmuBlockDescriptor { unsigned long reserved; unsigned long size; };

struct BtrEmuBlockLiteral {
    void *isa; /* _NSConcreteGlobalBlock */
    int flags;
    int reserved;
    void (*invoke)(void *block, void *gamepad, void *element);
    const struct BtrEmuBlockDescriptor *descriptor;
};

static atomic_int btremu_gamecontroller_changed;

static void btremu_gamecontroller_changed_invoke(void *block, void *gamepad, void *element) {
    (void)block; (void)gamepad; (void)element;
    atomic_store_explicit(&btremu_gamecontroller_changed, 1, memory_order_release);
}

static const struct BtrEmuBlockDescriptor btremu_gamecontroller_descriptor = { 0, sizeof(struct BtrEmuBlockLiteral) };
static struct BtrEmuBlockLiteral btremu_gamecontroller_block;

/* The handler block, or 0 where the blocks runtime is missing (Linux). Copying a global block is a no-op. */
static inline void *btremu_gamecontroller_handler(void) {
    if (!btremu_gamecontroller_block.isa) {
        void *isa = dlsym(RTLD_DEFAULT, "_NSConcreteGlobalBlock");
        if (!isa) return (void *)0;
        btremu_gamecontroller_block.isa = isa;
        btremu_gamecontroller_block.flags = 1 << 28; /* BLOCK_IS_GLOBAL */
        btremu_gamecontroller_block.invoke = btremu_gamecontroller_changed_invoke;
        btremu_gamecontroller_block.descriptor = &btremu_gamecontroller_descriptor;
    }
    return &btremu_gamecontroller_block;
}

/* 1 when a pad changed since the last call. */
static inline int btremu_gamecontroller_take_change(void) { return atomic_exchange_explicit(&btremu_gamecontroller_changed, 0, memory_order_acq_rel); }

#endif
