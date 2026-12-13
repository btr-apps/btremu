/* A published snapshot of a small plain-data struct: one writer (the render thread, once a frame) and
 * any number of readers (input threads) with no lock, so an input event never waits behind a frame.
 * Two banks and a sequence word: the writer fills the bank readers are not pointed at, then bumps the
 * sequence; a reader copies the bank the sequence names and retries only if the writer lapped it
 * twice meanwhile. Words move with relaxed atomics and the sequence orders them, so it is race-free
 * under the C11 memory model.
 *
 * This is the app-local stand-in for the general publish btrc's standard library should own
 * (Library.Media.Realtime.BankSwitch generalised into System.Concurrency with a raw C boundary). */
#ifndef BTREMU_SNAPSHOT_H
#define BTREMU_SNAPSHOT_H

#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#define BTREMU_SNAPSHOT_WORDS 128 /* 1 KB a bank */

struct BtrEmuSnapshot {
    _Atomic uint64_t sequence; /* even: bank (sequence / 2) % 2 is whole; odd: the other is being written */
    _Atomic uint64_t banks[2][BTREMU_SNAPSHOT_WORDS];
};

static inline int btremu_snapshot_fits(size_t size) { return size <= sizeof(uint64_t) * BTREMU_SNAPSHOT_WORDS; }

/* The writer: SIZE bytes of DATA become what readers see next. Never waits. */
static inline void btremu_snapshot_publish(struct BtrEmuSnapshot *snapshot, const void *data, size_t size) {
    if (!btremu_snapshot_fits(size)) return;
    uint64_t sequence = atomic_load_explicit(&snapshot->sequence, memory_order_relaxed);
    uint64_t bank = ((sequence / 2u) + 1u) % 2u;
    uint64_t words[BTREMU_SNAPSHOT_WORDS];
    size_t count = (size + 7u) / 8u;
    memset(words, 0, count * 8u);
    memcpy(words, data, size);
    atomic_store_explicit(&snapshot->sequence, sequence + 1u, memory_order_relaxed); /* odd: writing */
    atomic_thread_fence(memory_order_release);
    for (size_t index = 0; index < count; index++) atomic_store_explicit(&snapshot->banks[bank][index], words[index], memory_order_relaxed);
    atomic_store_explicit(&snapshot->sequence, sequence + 2u, memory_order_release); /* even: the new bank */
}

/* A reader: copies the last whole snapshot into OUT. 0 when nothing was ever published. */
static inline int btremu_snapshot_read(struct BtrEmuSnapshot *snapshot, void *out, size_t size) {
    if (!btremu_snapshot_fits(size)) return 0;
    uint64_t words[BTREMU_SNAPSHOT_WORDS];
    size_t count = (size + 7u) / 8u;
    for (int attempt = 0; attempt < 64; attempt++) {
        uint64_t before = atomic_load_explicit(&snapshot->sequence, memory_order_acquire);
        if (before == 0u) return 0;
        uint64_t whole = before & ~(uint64_t)1u; /* while one bank is written, the other is whole */
        uint64_t bank = (whole / 2u) % 2u;
        for (size_t index = 0; index < count; index++) words[index] = atomic_load_explicit(&snapshot->banks[bank][index], memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        uint64_t after = atomic_load_explicit(&snapshot->sequence, memory_order_relaxed);
        if (after - whole < 3u) { /* the writer has not started on this bank again */
            memcpy(out, words, size);
            return 1;
        }
    }
    return 0;
}

#endif
