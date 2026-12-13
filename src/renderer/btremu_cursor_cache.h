/* Lock-free atomic symbol and per-Display Xcursor cache for libbtremucursor.so (G13).
 *
 * Replaces pthread_mutex_t on X11 cursor preload hooks so emulator render/input threads
 * never lock, block, or invert priority on XDefineCursor / XUndefineCursor / XIDefineCursor /
 * XIUndefineCursor. Uses ISO C11 <stdatomic.h> acquire/release semantics:
 *   - Symbol slots are write-once with sentinel (uintptr_t)1 for resolved-absent, so dlsym
 *     runs at most once per symbol and hot calls are one acquire load.
 *   - The 8-entry (Display*, Cursor) table uses wait-free acquire lookups and CAS slot claim
 *     (0 = empty, 1 = claiming, >1 = published Display*) so concurrent threads stay race-free
 *     under the C11 memory model. */
#ifndef BTREMU_CURSOR_CACHE_H
#define BTREMU_CURSOR_CACHE_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define BTREMU_CURSOR_CACHE_CAPACITY 8
#define BTREMU_CURSOR_SYM_COUNT 6
#define BTREMU_CURSOR_SYM_DEFINE 0
#define BTREMU_CURSOR_SYM_UNDEFINE 1
#define BTREMU_CURSOR_SYM_DEFINE_INPUT 2
#define BTREMU_CURSOR_SYM_UNDEFINE_INPUT 3
#define BTREMU_CURSOR_SYM_LOAD_LIBRARY 4
#define BTREMU_CURSOR_SYM_CREATE_FONT 5

#define BTREMU_CURSOR_SENTINEL ((uintptr_t)1u)

struct BtrEmuCursorCacheSlot {
    _Atomic uintptr_t display;
    _Atomic unsigned long cursor;
};

struct BtrEmuCursorCache {
    _Atomic uintptr_t symbols[BTREMU_CURSOR_SYM_COUNT];
    struct BtrEmuCursorCacheSlot entries[BTREMU_CURSOR_CACHE_CAPACITY];
};

static inline int btremu_cursor_symbol_resolved(struct BtrEmuCursorCache *cache, int slot, void **out) {
    if (!cache || slot < 0 || slot >= BTREMU_CURSOR_SYM_COUNT) {
        if (out) { *out = NULL; }
        return 1;
    }
    uintptr_t raw = atomic_load_explicit(&cache->symbols[slot], memory_order_acquire);
    if (raw == 0u) {
        if (out) { *out = NULL; }
        return 0;
    }
    if (out) { *out = (raw == BTREMU_CURSOR_SENTINEL) ? NULL : (void *)raw; }
    return 1;
}

static inline void *btremu_cursor_symbol_publish(struct BtrEmuCursorCache *cache, int slot, void *resolved) {
    if (!cache || slot < 0 || slot >= BTREMU_CURSOR_SYM_COUNT) { return resolved; }
    uintptr_t encoded = resolved ? (uintptr_t)resolved : BTREMU_CURSOR_SENTINEL;
    atomic_store_explicit(&cache->symbols[slot], encoded, memory_order_release);
    return resolved;
}

static inline unsigned long btremu_cursor_cache_lookup(struct BtrEmuCursorCache *cache, void *display) {
    uintptr_t target = (uintptr_t)display;
    if (!cache || target <= BTREMU_CURSOR_SENTINEL) { return 0UL; }
    for (int index = 0; index < BTREMU_CURSOR_CACHE_CAPACITY; index++) {
        uintptr_t seen = atomic_load_explicit(&cache->entries[index].display, memory_order_acquire);
        if (seen == target) {
            return atomic_load_explicit(&cache->entries[index].cursor, memory_order_relaxed);
        }
        if (seen == 0u) { break; }
    }
    return 0UL;
}

static inline unsigned long btremu_cursor_cache_store(struct BtrEmuCursorCache *cache, void *display, unsigned long cursor) {
    uintptr_t target = (uintptr_t)display;
    if (!cache || target <= BTREMU_CURSOR_SENTINEL || cursor == 0UL) { return cursor; }
    for (int index = 0; index < BTREMU_CURSOR_CACHE_CAPACITY; index++) {
        uintptr_t seen = atomic_load_explicit(&cache->entries[index].display, memory_order_acquire);
        if (seen == target) {
            return atomic_load_explicit(&cache->entries[index].cursor, memory_order_relaxed);
        }
        if (seen == 0u) {
            uintptr_t expected = 0u;
            if (atomic_compare_exchange_strong_explicit(
                    &cache->entries[index].display, &expected, BTREMU_CURSOR_SENTINEL,
                    memory_order_acq_rel, memory_order_acquire)) {
                atomic_store_explicit(&cache->entries[index].cursor, cursor, memory_order_relaxed);
                atomic_store_explicit(&cache->entries[index].display, target, memory_order_release);
                return cursor;
            }
            if (expected == target) {
                return atomic_load_explicit(&cache->entries[index].cursor, memory_order_relaxed);
            }
        }
    }
    return cursor;
}

static inline void btremu_cursor_cache_reset(struct BtrEmuCursorCache *cache) {
    if (!cache) { return; }
    for (int index = 0; index < BTREMU_CURSOR_SYM_COUNT; index++) {
        atomic_store_explicit(&cache->symbols[index], 0u, memory_order_relaxed);
    }
    for (int index = 0; index < BTREMU_CURSOR_CACHE_CAPACITY; index++) {
        atomic_store_explicit(&cache->entries[index].display, 0u, memory_order_relaxed);
        atomic_store_explicit(&cache->entries[index].cursor, 0UL, memory_order_relaxed);
    }
}

#endif
