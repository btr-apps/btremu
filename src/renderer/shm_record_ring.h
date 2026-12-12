/* A ring of fixed-size records in a shared file mapping: any number of writers, any number of readers,
 * no locks, no allocation and no system call once it is mapped. Semu's supervisor sends its actions
 * through it and the renderer, inside the emulator, drains it once per frame; an empty ring costs the
 * reader two atomic loads.
 *
 * A writer reserves a sequence number with one fetch-add on the head and fills slot (sequence mod
 * capacity), bracketed by the slot's stamp: odd while it is being written, 2 * (sequence + 1) once it
 * is whole. A reader keeps its own cursor and never writes to the mapping, so readers in several
 * processes see every record. A reader that sees a stamp change under it (a writer lapped it) drops
 * that record and counts it lost. Words are copied with relaxed atomic loads and stores, so the
 * seqlock is race-free under the C11 memory model.
 *
 * This is the app-local stand-in for the fixed-record shared-memory ring btrc's standard library
 * should own (Library.System.IPC: tryWriteRecord / tryReadInto behind a raw C boundary); its calls are
 * the interface that ring would have. */
#ifndef SEMU_SHM_RECORD_RING_H
#define SEMU_SHM_RECORD_RING_H

#include <fcntl.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define SEMU_SHM_RING_MAGIC 0x474e5253u /* "SRNG" */
#define SEMU_SHM_RING_VERSION 1u
#define SEMU_SHM_RING_MAX_RECORD 256u
#define SEMU_ACTION_RING_FILE "semu-render-actions.ring"
#define SEMU_ACTION_RING_CAPACITY 256u
#define SEMU_ACTION_RECORD_SIZE 56u

struct SemuActionWireRecord { /* SemuActionRecord's layout (src/renderer/action_abi.btrc), for C writers */
    uint32_t abi;
    uint32_t size;
    uint64_t sequence;
    int64_t monotonic_ms;
    int32_t action;
    int32_t radial;
    int32_t slot;
    int32_t reserved;
    char source[16];
};

struct SemuShmRingHeader { /* one cache line of geometry, then the head on a line of its own */
    uint32_t magic;
    uint32_t version;
    uint32_t record_size;
    uint32_t capacity;
    _Atomic uint64_t epoch; /* bumped by every reset: a reader starts over */
    uint8_t line0[40];
    _Atomic uint64_t head; /* the next sequence a writer reserves */
    uint8_t line1[56];
};

struct SemuShmRecordRing { /* one process's view; the reader's cursor lives here, never in the mapping */
    unsigned char *base;
    size_t length;
    uint32_t capacity;
    uint32_t record_size;
    uint32_t stride; /* stamp plus record, rounded up to whole words */
    uint64_t cursor;
    uint64_t epoch;
    uint64_t lost; /* records a writer lapped before this reader got to them */
};

static inline uint32_t semu_shm_record_ring_stride(uint32_t record_size) { return 8u + ((record_size + 7u) & ~7u); }

static inline size_t semu_shm_record_ring_bytes(uint32_t capacity, uint32_t record_size) { return sizeof(struct SemuShmRingHeader) + (size_t)capacity * semu_shm_record_ring_stride(record_size); }

static inline _Atomic uint64_t *semu_shm_record_ring_words(struct SemuShmRecordRing *ring, uint64_t sequence) { /* the slot's stamp, then its record */
    return (_Atomic uint64_t *)(ring->base + sizeof(struct SemuShmRingHeader) + (size_t)(sequence % ring->capacity) * ring->stride);
}

static inline struct SemuShmRingHeader *semu_shm_record_ring_header(struct SemuShmRecordRing *ring) { return (struct SemuShmRingHeader *)ring->base; }

static inline void semu_shm_record_ring_close(struct SemuShmRecordRing *ring) {
    if (ring->base) munmap(ring->base, ring->length);
    memset(ring, 0, sizeof(*ring));
}

/* A writer's mapping at PATH, created or reset in place: a reader already mapped sees the epoch move
 * and starts over at the first record. 1 when mapped. */
static inline int semu_shm_record_ring_create(struct SemuShmRecordRing *ring, const char *path, uint32_t capacity, uint32_t record_size) {
    memset(ring, 0, sizeof(*ring));
    if (!path || capacity < 2u || record_size < 1u || record_size > SEMU_SHM_RING_MAX_RECORD) return 0;
    size_t length = semu_shm_record_ring_bytes(capacity, record_size);
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return 0;
    struct stat status;
    if (fstat(fd, &status) != 0 || ((size_t)status.st_size != length && ftruncate(fd, (off_t)length) != 0)) { close(fd); return 0; }
    void *base = mmap(NULL, length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (base == MAP_FAILED) return 0;
    ring->base = (unsigned char *)base;
    ring->length = length;
    ring->capacity = capacity;
    ring->record_size = record_size;
    ring->stride = semu_shm_record_ring_stride(record_size);
    struct SemuShmRingHeader *header = semu_shm_record_ring_header(ring);
    int same = header->magic == SEMU_SHM_RING_MAGIC && header->version == SEMU_SHM_RING_VERSION && header->record_size == record_size && header->capacity == capacity;
    uint64_t epoch = same ? atomic_load_explicit(&header->epoch, memory_order_relaxed) + 1u : 1u;
    atomic_store_explicit(&header->head, 0u, memory_order_relaxed);
    for (uint32_t index = 0; index < capacity; index++) atomic_store_explicit(semu_shm_record_ring_words(ring, index), 0u, memory_order_relaxed);
    header->magic = SEMU_SHM_RING_MAGIC;
    header->version = SEMU_SHM_RING_VERSION;
    header->record_size = record_size;
    header->capacity = capacity;
    atomic_store_explicit(&header->epoch, epoch, memory_order_release);
    ring->epoch = epoch;
    return 1;
}

/* A reader's mapping of the ring a writer made at PATH, or 0 when there is none (yet). The cursor
 * starts at the oldest record still held, so a renderer that maps late still sees the session's
 * records, as a reader of the old journal file did. */
static inline int semu_shm_record_ring_open(struct SemuShmRecordRing *ring, const char *path, uint32_t record_size) {
    memset(ring, 0, sizeof(*ring));
    if (!path) return 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat status;
    if (fstat(fd, &status) != 0 || (size_t)status.st_size < sizeof(struct SemuShmRingHeader)) { close(fd); return 0; }
    size_t length = (size_t)status.st_size;
    void *base = mmap(NULL, length, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (base == MAP_FAILED) return 0;
    struct SemuShmRingHeader *header = (struct SemuShmRingHeader *)base;
    if (header->magic != SEMU_SHM_RING_MAGIC || header->version != SEMU_SHM_RING_VERSION || header->record_size != record_size || header->capacity < 2u || semu_shm_record_ring_bytes(header->capacity, record_size) != length) {
        munmap(base, length);
        return 0;
    }
    ring->base = (unsigned char *)base;
    ring->length = length;
    ring->capacity = header->capacity;
    ring->record_size = record_size;
    ring->stride = semu_shm_record_ring_stride(record_size);
    ring->epoch = atomic_load_explicit(&header->epoch, memory_order_acquire);
    uint64_t head = atomic_load_explicit(&header->head, memory_order_acquire);
    ring->cursor = head > ring->capacity ? head - ring->capacity : 0u;
    return 1;
}

/* Appends RECORD (record_size bytes). Never blocks: a full ring overwrites its oldest record. */
static inline void semu_shm_record_ring_write(struct SemuShmRecordRing *ring, const void *record) {
    if (!ring->base || !record) return;
    struct SemuShmRingHeader *header = semu_shm_record_ring_header(ring);
    uint64_t sequence = atomic_fetch_add_explicit(&header->head, 1u, memory_order_acq_rel);
    _Atomic uint64_t *words = semu_shm_record_ring_words(ring, sequence);
    atomic_store_explicit(&words[0], 2u * sequence + 1u, memory_order_relaxed); /* odd: being written */
    atomic_thread_fence(memory_order_release);
    uint64_t buffer[SEMU_SHM_RING_MAX_RECORD / 8u];
    memset(buffer, 0, sizeof(buffer));
    memcpy(buffer, record, ring->record_size);
    uint32_t count = (ring->stride - 8u) / 8u;
    for (uint32_t index = 0; index < count; index++) atomic_store_explicit(&words[1u + index], buffer[index], memory_order_relaxed);
    atomic_store_explicit(&words[0], 2u * (sequence + 1u), memory_order_release); /* whole */
}

/* Copies the next record into OUT and returns 1, or returns 0 when there is nothing (more) to read.
 * An empty ring costs two atomic loads. A record still being written waits for the next call. */
static inline int semu_shm_record_ring_read(struct SemuShmRecordRing *ring, void *out) {
    if (!ring->base || !out) return 0;
    struct SemuShmRingHeader *header = semu_shm_record_ring_header(ring);
    uint64_t epoch = atomic_load_explicit(&header->epoch, memory_order_acquire); /* first: a reset session can reach the old cursor again */
    uint64_t head = atomic_load_explicit(&header->head, memory_order_acquire);
    if (epoch != ring->epoch || head < ring->cursor) { /* reset under us: the new session from its start */
        ring->epoch = epoch;
        ring->cursor = 0u;
    }
    if (head == ring->cursor) return 0;
    while (ring->cursor < head) {
        if (head - ring->cursor > ring->capacity) { /* lapped: the oldest held is head - capacity */
            ring->lost += head - ring->capacity - ring->cursor;
            ring->cursor = head - ring->capacity;
        }
        _Atomic uint64_t *words = semu_shm_record_ring_words(ring, ring->cursor);
        uint64_t whole = 2u * (ring->cursor + 1u);
        uint64_t before = atomic_load_explicit(&words[0], memory_order_acquire);
        if (before < whole) return 0; /* reserved, not yet written: next frame */
        if (before != whole) { ring->lost++; ring->cursor++; continue; } /* a later lap owns the slot */
        uint64_t buffer[SEMU_SHM_RING_MAX_RECORD / 8u];
        uint32_t count = (ring->stride - 8u) / 8u;
        for (uint32_t index = 0; index < count; index++) buffer[index] = atomic_load_explicit(&words[1u + index], memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        uint64_t after = atomic_load_explicit(&words[0], memory_order_relaxed);
        ring->cursor++;
        if (after != whole) { ring->lost++; continue; } /* overwritten while copied */
        memcpy(out, buffer, ring->record_size);
        return 1;
    }
    return 0;
}

#endif
