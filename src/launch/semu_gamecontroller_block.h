/* The value-changed handler Semu gives each GameController pad on macOS: a global Objective-C block,
 * built by hand from the blocks ABI (no -fblocks), whose body only raises a flag. GameController calls
 * it on the main queue, which the supervisor's run loop services, so a press ends the supervisor's wait
 * at once instead of at its next 10 ms poll. */
#ifndef SEMU_GAMECONTROLLER_BLOCK_H
#define SEMU_GAMECONTROLLER_BLOCK_H

#include <dlfcn.h>
#include <stdatomic.h>

struct SemuBlockDescriptor { unsigned long reserved; unsigned long size; };

struct SemuBlockLiteral {
    void *isa; /* _NSConcreteGlobalBlock */
    int flags;
    int reserved;
    void (*invoke)(void *block, void *gamepad, void *element);
    const struct SemuBlockDescriptor *descriptor;
};

static atomic_int semu_gamecontroller_changed;

static void semu_gamecontroller_changed_invoke(void *block, void *gamepad, void *element) {
    (void)block; (void)gamepad; (void)element;
    atomic_store_explicit(&semu_gamecontroller_changed, 1, memory_order_release);
}

static const struct SemuBlockDescriptor semu_gamecontroller_descriptor = { 0, sizeof(struct SemuBlockLiteral) };
static struct SemuBlockLiteral semu_gamecontroller_block;

/* The handler block, or 0 where the blocks runtime is missing (Linux). Copying a global block is a no-op. */
static inline void *semu_gamecontroller_handler(void) {
    if (!semu_gamecontroller_block.isa) {
        void *isa = dlsym(RTLD_DEFAULT, "_NSConcreteGlobalBlock");
        if (!isa) return (void *)0;
        semu_gamecontroller_block.isa = isa;
        semu_gamecontroller_block.flags = 1 << 28; /* BLOCK_IS_GLOBAL */
        semu_gamecontroller_block.invoke = semu_gamecontroller_changed_invoke;
        semu_gamecontroller_block.descriptor = &semu_gamecontroller_descriptor;
    }
    return &semu_gamecontroller_block;
}

/* 1 when a pad changed since the last call. */
static inline int semu_gamecontroller_take_change(void) { return atomic_exchange_explicit(&semu_gamecontroller_changed, 0, memory_order_acq_rel); }

#endif
