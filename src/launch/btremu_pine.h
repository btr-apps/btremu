// PCSX2's PINE socket for the input supervisor: save and load a state slot and read PCSX2's own answer.
// The socket is $XDG_RUNTIME_DIR/pcsx2.sock (macOS: $TMPDIR), with ".<slot>" for a slot other than
// 28011. A message is its whole length (u32, little-endian), an opcode and its arguments; the answer is
// a length and 0 (done) or 0xFF (refused). One connection is kept for the launch and remade once on error.
#ifndef BTREMU_PINE_H
#define BTREMU_PINE_H

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0 /* macOS: SO_NOSIGPIPE on the socket instead */
#endif

#define BTREMU_PINE_SAVE_STATE 9
#define BTREMU_PINE_LOAD_STATE 10
#define BTREMU_PINE_STATUS 15
#define BTREMU_PINE_DEFAULT_SLOT 28011

static int btremu_pine_descriptor = -1;
static int btremu_pine_port = 0;

static inline int btremu_pine_path(int port, char *path, size_t capacity) {
#ifdef __APPLE__
    const char *directory = getenv("TMPDIR");
#else
    const char *directory = getenv("XDG_RUNTIME_DIR");
#endif
    int written = port == BTREMU_PINE_DEFAULT_SLOT
        ? snprintf(path, capacity, "%s/pcsx2.sock", directory && directory[0] ? directory : "/tmp")
        : snprintf(path, capacity, "%s/pcsx2.sock.%d", directory && directory[0] ? directory : "/tmp", port);
    return written > 0 && (size_t)written < capacity;
}

static inline void btremu_pine_close(void) {
    if (btremu_pine_descriptor >= 0) close(btremu_pine_descriptor);
    btremu_pine_descriptor = -1;
}

static inline int btremu_pine_connect(int port) {
    if (btremu_pine_descriptor >= 0 && btremu_pine_port == port) return 1;
    btremu_pine_close();
    struct sockaddr_un address;
    memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    if (!btremu_pine_path(port, address.sun_path, sizeof(address.sun_path))) return 0;
    int descriptor = socket(AF_UNIX, SOCK_STREAM, 0);
    if (descriptor < 0) return 0;
    fcntl(descriptor, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    int quiet = 1;
    setsockopt(descriptor, SOL_SOCKET, SO_NOSIGPIPE, &quiet, sizeof(quiet));
#endif
    if (connect(descriptor, (struct sockaddr *)&address, sizeof(address)) != 0) { close(descriptor); return 0; }
    btremu_pine_descriptor = descriptor;
    btremu_pine_port = port;
    return 1;
}

static inline int btremu_pine_exchange(const unsigned char *request, int length, unsigned char *answer, int capacity, int timeoutMs) {  /* bytes answered, or -1 */
    if (send(btremu_pine_descriptor, request, (size_t)length, MSG_NOSIGNAL) != (ssize_t)length) return -1;
    int received = 0;
    while (received < 4 || received < (int)(answer[0] | answer[1] << 8 | answer[2] << 16 | (unsigned)answer[3] << 24)) {
        struct pollfd wait = { btremu_pine_descriptor, POLLIN, 0 };
        if (poll(&wait, 1, timeoutMs) <= 0) return -1;
        ssize_t got = recv(btremu_pine_descriptor, answer + received, (size_t)(capacity - received), 0);
        if (got <= 0) return -1;
        received += (int)got;
        if (received >= capacity) break;
    }
    return received;
}

/* 1 when PCSX2 did it, 0 when it refused, -1 when nothing answered (no socket, or no reply in time). */
static inline int btremu_pine_state(int port, int opcode, int slot, int timeoutMs) {
    unsigned char request[6] = { 6, 0, 0, 0, (unsigned char)opcode, (unsigned char)slot };
    unsigned char answer[16];
    memset(answer, 0, sizeof(answer));
    for (int attempt = 0; attempt < 2; attempt++) {
        if (!btremu_pine_connect(port)) return -1;
        int received = btremu_pine_exchange(request, 6, answer, (int)sizeof(answer), timeoutMs);
        if (received >= 5) return answer[4] == 0 ? 1 : 0;
        btremu_pine_close(); /* a connection PCSX2 dropped: one fresh try */
    }
    return -1;
}

/* PCSX2 VM status over PINE: 0 Running, 1 Paused, 2 Shutdown, -1 when nothing answered or refused. */
static inline int btremu_pine_status(int port, int timeoutMs) {
    unsigned char request[5] = { 5, 0, 0, 0, (unsigned char)BTREMU_PINE_STATUS };
    unsigned char answer[16];
    memset(answer, 0, sizeof(answer));
    for (int attempt = 0; attempt < 2; attempt++) {
        if (!btremu_pine_connect(port)) return -1;
        int received = btremu_pine_exchange(request, 5, answer, (int)sizeof(answer), timeoutMs);
        if (received >= 9 && answer[4] == 0) {
            return (int)(answer[5] | (answer[6] << 8) | (answer[7] << 16) | ((unsigned)answer[8] << 24));
        }
        if (received >= 5) return -1;
        btremu_pine_close();
    }
    return -1;
}

#endif
