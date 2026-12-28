#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "btremu_os.h"
#include "btremu_evdev.h"
#include "btremu_gamecontroller_block.h"
#include "btremu_pine.h"
#include "btremu_x11.h"
#include "shm_record_ring.h"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__linux__)
#include <sys/inotify.h>
#include <sys/syscall.h>
#endif

static volatile sig_atomic_t g_stop_signal = 0;

static void btremu_on_stop_signal(int sig) {
    g_stop_signal = sig;
}

int btremu_os_pid(void) {
    return (int)getpid();
}

int btremu_os_process_alive(int pid) {
    if (pid <= 1) {
        return 0;
    }
    errno = 0;
    return (kill((pid_t)pid, 0) == 0 || errno == EPERM) ? 1 : 0;
}

void btremu_os_install_stop_signals(void) {
    g_stop_signal = 0;
    signal(SIGTERM, btremu_on_stop_signal);
    signal(SIGINT, btremu_on_stop_signal);
    signal(SIGHUP, btremu_on_stop_signal);
}

int btremu_os_stop_signal_pending(void) {
    return (int)g_stop_signal;
}

int btremu_os_spawn_group(const char *const *argv, const char *const *envp) {
    if (argv == NULL || argv[0] == NULL) {
        return -1;
    }
    pid_t child = fork();
    if (child < 0) {
        return -1;
    }
    if (child == 0) {
        setpgid(0, 0);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        if (envp != NULL) {
            for (int i = 0; envp[i] != NULL; i++) {
                char *copy = strdup(envp[i]);
                if (copy != NULL) {
                    putenv(copy);
                }
            }
        }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    setpgid(child, child);
    return (int)child;
}

int btremu_os_poll_exit(int pid, int *exited_out) {
    if (exited_out != NULL) {
        *exited_out = 0;
    }
    if (pid <= 0) {
        if (exited_out != NULL) {
            *exited_out = 1;
        }
        return 1;
    }
    int status = 0;
    pid_t waited = waitpid((pid_t)pid, &status, WNOHANG);
    if (waited == 0) {
        return 0;
    }
    if (exited_out != NULL) {
        *exited_out = 1;
    }
    if (waited < 0) {
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return 1;
}

int btremu_os_group_alive(int pid) {
    if (pid <= 0) {
        return 0;
    }
    errno = 0;
    return !(kill(-(pid_t)pid, 0) != 0 && errno == ESRCH) ? 1 : 0;
}

void btremu_os_reap_group(int pid) {
    if (pid <= 0) {
        return;
    }
    int status = 0;
    while (waitpid(-(pid_t)pid, &status, WNOHANG) > 0) {}
}

void btremu_os_signal_group(int pid, int sig) {
    if (pid <= 0) {
        return;
    }
    kill(-(pid_t)pid, sig);
}

int btremu_os_fork_detach(const char *log_path) {
    fflush(stdout);
    fflush(stderr);
    pid_t child = fork();
    if (child != 0) {
        return (int)child;
    }
    setsid();
    int quiet = open("/dev/null", O_RDONLY);
    if (quiet >= 0) {
        dup2(quiet, 0);
        close(quiet);
    }
    if (log_path != NULL && log_path[0] != '\0') {
        int out = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0600);
        if (out >= 0) {
            dup2(out, 1);
            dup2(out, 2);
            close(out);
        }
    }
    return 0;
}

void btremu_os_exit_immediate(int code) {
    fflush(stdout);
    fflush(stderr);
    _exit(code);
}

void btremu_os_sleep_ms(int ms) {
    if (ms <= 0) {
        return;
    }
    struct timespec req;
    req.tv_sec = ms / 1000;
    req.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&req, NULL);
}

static int g_udp_fd = -1;

static int btremu_udp_handle(void) {
    if (g_udp_fd < 0) {
        g_udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
        if (g_udp_fd >= 0) {
            fcntl(g_udp_fd, F_SETFD, FD_CLOEXEC);
        }
    }
    return g_udp_fd;
}

int btremu_os_udp_send_loopback(int port, const char *command) {
    if (port <= 0 || port > 65535 || command == NULL || command[0] == '\0') {
        return 0;
    }
    int fd = btremu_udp_handle();
    if (fd < 0) {
        return 0;
    }
    struct sockaddr_in target;
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_port = htons((unsigned short)port);
    target.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    size_t len = strlen(command);
    if (len > 63u) {
        len = 63u;
    }
    ssize_t sent = sendto(fd, command, len, 0, (struct sockaddr *)&target, (socklen_t)sizeof(target));
    if (sent != (ssize_t)len) {
        close(fd);
        g_udp_fd = -1;
        fd = btremu_udp_handle();
        if (fd < 0) {
            return 0;
        }
        sent = sendto(fd, command, len, 0, (struct sockaddr *)&target, (socklen_t)sizeof(target));
    }
    return sent == (ssize_t)len ? 1 : 0;
}

/* ---- Filesystem extras ---- */

int btremu_os_rename_noreplace(const char *src, const char *dst) {
    if (src == NULL || dst == NULL) {
        return -1;
    }
#if defined(__APPLE__)
    if (renamex_np(src, dst, RENAME_EXCL) == 0) {
        return 0;
    }
    if (errno == EEXIST) {
        return 1;
    }
    if (errno == EXDEV) {
        return 2;
    }
    return -1;
#elif defined(__linux__) && defined(SYS_renameat2)
    long rc = syscall(SYS_renameat2, AT_FDCWD, src, AT_FDCWD, dst, 1u /* RENAME_NOREPLACE */);
    if (rc == 0) {
        return 0;
    }
    if (errno == EEXIST) {
        return 1;
    }
    if (errno == EXDEV) {
        return 2;
    }
    return -1;
#else
    struct stat st;
    if (lstat(dst, &st) == 0) {
        return 1;
    }
    if (rename(src, dst) == 0) {
        return 0;
    }
    if (errno == EXDEV) {
        return 2;
    }
    return -1;
#endif
}

int btremu_os_lock_create_excl(const char *path, const char *content) {
    if (path == NULL) {
        return 0;
    }
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (fd < 0) {
        return 0;
    }
    if (content != NULL && content[0] != '\0') {
        size_t len = strlen(content);
        ssize_t ignored = write(fd, content, len);
        (void)ignored;
    }
    close(fd);
    return 1;
}

int btremu_os_append_bytes(const char *path, const uint8_t *data, int length) {
    if (path == NULL || data == NULL || length < 1) {
        return 0;
    }
    FILE *f = fopen(path, "ab");
    if (f == NULL) {
        return 0;
    }
    size_t wrote = fwrite(data, 1u, (size_t)length, f);
    fclose(f);
    return wrote == (size_t)length ? 1 : 0;
}

int btremu_os_file_watch_open(const char *directory) {
#if defined(__linux__)
    int fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    uint32_t mask = IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO | IN_CLOSE_WRITE | IN_ATTRIB;
    if (inotify_add_watch(fd, directory, mask) < 0) {
        close(fd);
        return -1;
    }
    return fd;
#else
    (void)directory;
    return -1;
#endif
}

int btremu_os_file_watch_poll(int fd, int timeout_ms) {
    if (fd < 0) {
        return 0;
    }
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    if (poll(&pfd, 1, timeout_ms) <= 0 || !(pfd.revents & POLLIN)) {
        return 0;
    }
    char buf[4096];
    int changed = 0;
    while (read(fd, buf, sizeof(buf)) > 0) {
        changed = 1;
    }
    return changed;
}

void btremu_os_file_watch_close(int fd) {
    if (fd >= 0) {
        close(fd);
    }
}

int64_t btremu_os_lstat_inode(const char *path) {
    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    struct stat st;
    if (lstat(path, &st) != 0) {
        return -1;
    }
    return (int64_t)st.st_ino;
}

int64_t btremu_os_stat_device(const char *path, int follow) {
    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    struct stat st;
    int rc = follow ? stat(path, &st) : lstat(path, &st);
    if (rc != 0) {
        return -1;
    }
    return (int64_t)st.st_dev;
}

int btremu_os_format_g(double value, uint8_t *out, int capacity) {
    if (out == NULL || capacity < 2) {
        return 0;
    }
    int written = snprintf((char *)out, (size_t)capacity, "%.6g", value);
    if (written < 0) {
        out[0] = 0;
        return 0;
    }
    if (written >= capacity) {
        written = capacity - 1;
    }
    return written;
}

int btremu_os_format_json_number(double value, uint8_t *out, int capacity) {
    if (out == NULL || capacity < 2) {
        return 0;
    }
    int written = snprintf((char *)out, (size_t)capacity, "%.17g", value);
    if (written < 0) {
        out[0] = 0;
        return 0;
    }
    if (written >= capacity) {
        written = capacity - 1;
    }
    return written;
}

int btremu_os_open_devnull(void) {
    return open("/dev/null", O_RDONLY | O_CLOEXEC);
}

int btremu_os_socketpair_nonblock(int *reader_out, int *writer_out) {
    if (reader_out) *reader_out = -1;
    if (writer_out) *writer_out = -1;
    int ends[2] = {-1, -1};
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, ends) != 0) {
        return 0;
    }
    int flags = fcntl(ends[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(ends[0], F_SETFL, flags | O_NONBLOCK);
    }
    if (reader_out) *reader_out = ends[0];
    if (writer_out) *writer_out = ends[1];
    return 1;
}

int btremu_os_evdev_write_event(int fd, int ev_type, int code, int value) {
    if (fd < 0) {
        return 0;
    }
    struct input_event events[2];
    memset(events, 0, sizeof(events));
    events[0].type = (uint16_t)ev_type;
    events[0].code = (uint16_t)code;
    events[0].value = value;
    events[1].type = (uint16_t)EV_SYN;
    events[1].code = (uint16_t)SYN_REPORT;
    events[1].value = 0;
    ssize_t wrote = write(fd, events, sizeof(events));
    return wrote == (ssize_t)sizeof(events) ? 1 : 0;
}

/* ---- PCSX2 PINE ---- */

int btremu_os_pine_state(int port, int opcode, int slot, int timeout_ms) {
    return btremu_pine_state(port, opcode, slot, timeout_ms);
}

int btremu_os_pine_status(int port, int timeout_ms) {
    return btremu_pine_status(port, timeout_ms);
}

void btremu_os_pine_close(void) {
    btremu_pine_close();
}

/* ---- Action Ring ---- */

static struct BtrEmuShmRecordRing g_action_ring;
static char g_action_ring_path[4096];

int btremu_os_action_ring_open(const char *path, int capacity, int record_size, int reset) {
    if (path == NULL || path[0] == '\0' || capacity < 1 || record_size < 1) {
        return 0;
    }
    if (!reset && g_action_ring.base != NULL && strcmp(g_action_ring_path, path) == 0) {
        return 1;
    }
    btremu_shm_record_ring_close(&g_action_ring);
    snprintf(g_action_ring_path, sizeof(g_action_ring_path), "%s", path);
    return btremu_shm_record_ring_create(&g_action_ring, g_action_ring_path,
        (unsigned int)capacity, (unsigned int)record_size) != 0 ? 1 : 0;
}

int btremu_os_action_ring_write(const uint8_t *record, int length) {
    if (g_action_ring.base == NULL || record == NULL || length < 1) {
        return 0;
    }
    btremu_shm_record_ring_write(&g_action_ring, record);
    return 1;
}

int btremu_os_action_ring_read(uint8_t *out, int capacity) {
    if (g_action_ring.base == NULL || out == NULL || capacity < (int)g_action_ring.record_size) {
        return 0;
    }
    return btremu_shm_record_ring_read(&g_action_ring, out) != 0 ? 1 : 0;
}

void btremu_os_action_ring_close(void) {
    btremu_shm_record_ring_close(&g_action_ring);
    g_action_ring_path[0] = '\0';
}

typedef struct {
    int in_use;
    int is_mem;
    struct BtrEmuShmRecordRing shm;
    uint8_t *mem;
    uint32_t capacity;
    uint32_t record_size;
    uint64_t head;
    uint64_t tail;
} ManagedRing;

static ManagedRing g_rings[16];

int btremu_os_ring_create(const char *path, int capacity, int record_size, int reset) {
    if (capacity < 2 || record_size < 1) {
        return -1;
    }
    uint32_t cap = 2u;
    while (cap < (uint32_t)capacity && cap < 65536u) {
        cap <<= 1u;
    }
    int slot = -1;
    for (int i = 0; i < 16; i++) {
        if (!g_rings[i].in_use) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return -1;
    }
    memset(&g_rings[slot], 0, sizeof(ManagedRing));
    if (path == NULL || path[0] == '\0') {
        g_rings[slot].mem = (uint8_t *)calloc((size_t)cap, (size_t)record_size);
        if (g_rings[slot].mem == NULL) {
            return -1;
        }
        g_rings[slot].in_use = 1;
        g_rings[slot].is_mem = 1;
        g_rings[slot].capacity = cap;
        g_rings[slot].record_size = (uint32_t)record_size;
        return slot;
    }
    (void)reset;
    if (btremu_shm_record_ring_create(&g_rings[slot].shm, path, cap, (uint32_t)record_size) == 0) {
        return -1;
    }
    g_rings[slot].in_use = 1;
    g_rings[slot].is_mem = 0;
    g_rings[slot].capacity = cap;
    g_rings[slot].record_size = (uint32_t)record_size;
    return slot;
}

int btremu_os_ring_write(int handle, const uint8_t *record, int length) {
    if (handle < 0 || handle >= 16 || !g_rings[handle].in_use || record == NULL || length < (int)g_rings[handle].record_size) {
        return 0;
    }
    ManagedRing *r = &g_rings[handle];
    if (r->is_mem) {
        if (r->head - r->tail >= (uint64_t)r->capacity) {
            return 0;
        }
        uint64_t idx = r->head & (uint64_t)(r->capacity - 1u);
        memcpy(r->mem + idx * (uint64_t)r->record_size, record, (size_t)r->record_size);
        r->head += 1u;
        return 1;
    }
    btremu_shm_record_ring_write(&r->shm, record);
    return 1;
}

int btremu_os_ring_read(int handle, uint8_t *out, int capacity) {
    if (handle < 0 || handle >= 16 || !g_rings[handle].in_use || out == NULL || capacity < (int)g_rings[handle].record_size) {
        return 0;
    }
    ManagedRing *r = &g_rings[handle];
    if (r->is_mem) {
        if (r->tail >= r->head) {
            return 0;
        }
        uint64_t idx = r->tail & (uint64_t)(r->capacity - 1u);
        memcpy(out, r->mem + idx * (uint64_t)r->record_size, (size_t)r->record_size);
        r->tail += 1u;
        return (int)r->record_size;
    }
    return btremu_shm_record_ring_read(&r->shm, out) != 0 ? (int)r->record_size : 0;
}

int btremu_os_ring_pending(int handle) {
    if (handle < 0 || handle >= 16 || !g_rings[handle].in_use) {
        return 0;
    }
    ManagedRing *r = &g_rings[handle];
    if (r->is_mem) {
        return (int)(r->head - r->tail);
    }
    return 0;
}

void btremu_os_ring_close(int handle) {
    if (handle < 0 || handle >= 16 || !g_rings[handle].in_use) {
        return;
    }
    ManagedRing *r = &g_rings[handle];
    if (r->is_mem) {
        free(r->mem);
    } else {
        btremu_shm_record_ring_close(&r->shm);
    }
    memset(r, 0, sizeof(ManagedRing));
}

/* ---- Evdev / uinput / poll ---- */

int btremu_os_input_watch_open(void) {
    return btremu_input_watch_open();
}

int btremu_os_input_watch_drain(int fd) {
    return btremu_input_watch_drain(fd);
}

void btremu_os_fd_close(int fd) {
    if (fd >= 0) {
        close(fd);
    }
}

void btremu_os_fd_set_nonblock(int fd) {
    if (fd < 0) {
        return;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

int btremu_os_fd_read(int fd, uint8_t *out, int capacity) {
    if (fd < 0 || out == NULL || capacity < 1) {
        return 0;
    }
    ssize_t got = read(fd, out, (size_t)capacity);
    return got > 0 ? (int)got : 0;
}

int btremu_os_evdev_open(const char *path) {
    if (path == NULL) {
        return -1;
    }
    return open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
}

int btremu_os_evdev_name(int fd, uint8_t *out, int capacity) {
    if (fd < 0 || out == NULL || capacity < 2) {
        return 0;
    }
    memset(out, 0, (size_t)capacity);
#if defined(__linux__)
    int len = ioctl(fd, EVIOCGNAME((size_t)(capacity - 1)), out);
    if (len < 0) {
        return 0;
    }
    out[capacity - 1] = 0;
    return (int)strlen((const char *)out);
#else
    return 0;
#endif
}

int btremu_os_evdev_id(int fd, int *bustype, int *vendor, int *product, int *version) {
    if (bustype) *bustype = 0;
    if (vendor) *vendor = 0;
    if (product) *product = 0;
    if (version) *version = 0;
#if defined(__linux__)
    struct input_id id;
    memset(&id, 0, sizeof(id));
    if (fd < 0 || ioctl(fd, EVIOCGID, &id) < 0) {
        return 0;
    }
    if (bustype) *bustype = (int)id.bustype;
    if (vendor) *vendor = (int)id.vendor;
    if (product) *product = (int)id.product;
    if (version) *version = (int)id.version;
    return 1;
#else
    (void)fd;
    return 0;
#endif
}

static int evdev_test_bit(const unsigned long *bits, int code) {
    int word_bits = (int)(sizeof(unsigned long) * 8u);
    return (bits[code / word_bits] & (1UL << (code % word_bits))) != 0UL ? 1 : 0;
}

int btremu_os_evdev_has_ev(int fd, int ev) {
#if defined(__linux__)
    unsigned long bits[4];
    memset(bits, 0, sizeof(bits));
    if (fd < 0 || ev < 0 || ev >= 64 || ioctl(fd, EVIOCGBIT(0, sizeof(bits)), bits) < 0) {
        return 0;
    }
    return evdev_test_bit(bits, ev);
#else
    (void)fd; (void)ev;
    return 0;
#endif
}

int btremu_os_evdev_has_key(int fd, int code) {
#if defined(__linux__)
    unsigned long bits[16];
    memset(bits, 0, sizeof(bits));
    if (fd < 0 || code < 0 || code >= 768 || ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(bits)), bits) < 0) {
        return 0;
    }
    return evdev_test_bit(bits, code);
#else
    (void)fd; (void)code;
    return 0;
#endif
}

int btremu_os_evdev_key_down(int fd, int code) {
#if defined(__linux__)
    unsigned long bits[16];
    memset(bits, 0, sizeof(bits));
    if (fd < 0 || code < 0 || code >= 768 || ioctl(fd, EVIOCGKEY(sizeof(bits)), bits) < 0) {
        return 0;
    }
    return evdev_test_bit(bits, code);
#else
    (void)fd; (void)code;
    return 0;
#endif
}

int btremu_os_evdev_abs_info(int fd, int axis, int *val, int *minv, int *maxv, int *flat) {
    if (val) *val = 0;
    if (minv) *minv = 0;
    if (maxv) *maxv = 0;
    if (flat) *flat = 0;
#if defined(__linux__)
    struct input_absinfo info;
    memset(&info, 0, sizeof(info));
    if (fd < 0 || axis < 0 || axis >= 64 || ioctl(fd, EVIOCGABS(axis), &info) < 0) {
        return 0;
    }
    if (val) *val = info.value;
    if (minv) *minv = info.minimum;
    if (maxv) *maxv = info.maximum;
    if (flat) *flat = info.flat;
    return 1;
#else
    (void)fd; (void)axis;
    return 0;
#endif
}

int btremu_os_evdev_grab(int fd, int grab) {
#if defined(__linux__)
    if (fd < 0) {
        return 0;
    }
    return ioctl(fd, EVIOCGRAB, grab ? 1UL : 0UL) == 0 ? 1 : 0;
#else
    (void)fd; (void)grab;
    return 0;
#endif
}

int btremu_os_evdev_read(int fd, int *type_out, int *code_out, int *val_out) {
    if (type_out) *type_out = 0;
    if (code_out) *code_out = 0;
    if (val_out) *val_out = 0;
    if (fd < 0) {
        return -1;
    }
    struct input_event ev;
    ssize_t got = read(fd, &ev, sizeof(ev));
    if (got == (ssize_t)sizeof(ev)) {
        if (type_out) *type_out = (int)ev.type;
        if (code_out) *code_out = (int)ev.code;
        if (val_out) *val_out = (int)ev.value;
        return 1;
    }
    if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
        return 0;
    }
    return -1;
}

int btremu_os_uinput_open_keyboard(const char *name) {
#if defined(__linux__)
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_EVBIT, EV_SYN);
    for (int key = 1; key < 256; key++) {
        ioctl(fd, UI_SET_KEYBIT, key);
    }
    struct uinput_setup setup;
    memset(&setup, 0, sizeof(setup));
    setup.id.bustype = BUS_VIRTUAL;
    setup.id.vendor = 0x5345;
    setup.id.product = 0x4d55;
    setup.id.version = 1;
    snprintf(setup.name, sizeof(setup.name), "%s", name != NULL ? name : "BTREmu Virtual Keyboard");
    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) {
        close(fd);
        return -1;
    }
    return fd;
#else
    (void)name;
    return -1;
#endif
}

int btremu_os_uinput_emit_key(int fd, int code, int pressed) {
    if (fd < 0 || code < 0) {
        return 0;
    }
    struct input_event ev[2];
    memset(ev, 0, sizeof(ev));
    ev[0].type = EV_KEY;
    ev[0].code = (uint16_t)code;
    ev[0].value = pressed ? 1 : 0;
    ev[1].type = EV_SYN;
    ev[1].code = SYN_REPORT;
    ev[1].value = 0;
    return write(fd, ev, sizeof(ev)) == (ssize_t)sizeof(ev) ? 1 : 0;
}

void btremu_os_uinput_destroy(int fd) {
    if (fd < 0) {
        return;
    }
#if defined(__linux__)
    ioctl(fd, UI_DEV_DESTROY);
#endif
    close(fd);
}

int btremu_os_poll_fds(const int32_t *fds, int count, int timeout_ms) {
    if (fds == NULL || count <= 0) {
        btremu_os_sleep_ms(timeout_ms);
        return 0;
    }
    if (count > 128) {
        count = 128;
    }
    struct pollfd pfds[128];
    for (int i = 0; i < count; i++) {
        pfds[i].fd = fds[i];
        pfds[i].events = POLLIN;
        pfds[i].revents = 0;
    }
    int r = poll(pfds, (nfds_t)count, timeout_ms);
    return r > 0 ? r : 0;
}

int btremu_os_poll_fds_revents(const int32_t *fds, int count, int32_t *revents_out, int revents_count, int timeout_ms) {
    if (fds == NULL || revents_out == NULL || count <= 0 || revents_count <= 0) {
        btremu_os_sleep_ms(timeout_ms);
        return 0;
    }
    if (revents_count < count) {
        count = revents_count;
    }
    if (count > 128) {
        count = 128;
    }
    struct pollfd pfds[128];
    for (int i = 0; i < count; i++) {
        pfds[i].fd = fds[i];
        pfds[i].events = POLLIN;
        pfds[i].revents = 0;
        revents_out[i] = 0;
    }
    int r = poll(pfds, (nfds_t)count, timeout_ms);
    if (r > 0) {
        for (int i = 0; i < count; i++) {
            int mask = 0;
            if ((pfds[i].revents & POLLIN) != 0) mask |= 1;
            if ((pfds[i].revents & (POLLERR | POLLHUP)) != 0) mask |= 2;
            revents_out[i] = mask;
        }
    }
    return r > 0 ? r : 0;
}

/* ---- X11 libxcb raw key listener & XTest (dlopen-backed, never Xlib) ---- */

typedef struct {
    int attempted;
    int ready;
    void *(*connect_fn)(const char *, int *);
    int (*has_error_fn)(void *);
    int (*fd_fn)(void *);
    const unsigned char *(*setup_fn)(void *);
    const unsigned char *(*ext_data_fn)(void *, void *);
    void *input_ext;
    unsigned int (*xi_query_ver_fn)(void *, uint16_t, uint16_t);
    void *(*xi_query_ver_reply_fn)(void *, unsigned int, void **);
    unsigned int (*xi_select_events_fn)(void *, uint32_t, uint16_t, const void *);
    int (*flush_fn)(void *);
    unsigned char *(*poll_event_fn)(void *);
    void (*disconnect_fn)(void *);
    unsigned int (*xtest_fake_fn)(void *, uint8_t, uint8_t, uint32_t, uint32_t, int16_t, int16_t, uint8_t);
    void *connection;
    int opcode;
    int fd;
} X11Runtime;

static X11Runtime g_x11 = { .fd = -1, .opcode = -1 };

static int x11_load(void) {
    if (g_x11.attempted) {
        return g_x11.ready;
    }
    g_x11.attempted = 1;
    void *core = dlopen(BTREMU_XCB_LIBRARY, RTLD_NOW | RTLD_LOCAL);
    void *input = core ? dlopen(BTREMU_XCB_INPUT_LIBRARY, RTLD_NOW | RTLD_LOCAL) : NULL;
    void *xtest = core ? dlopen(BTREMU_XCB_TEST_LIBRARY, RTLD_NOW | RTLD_LOCAL) : NULL;
    if (!core || !input) {
        return 0;
    }
    void *p;
    p = dlsym(core, "xcb_connect"); memcpy(&g_x11.connect_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_connection_has_error"); memcpy(&g_x11.has_error_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_get_file_descriptor"); memcpy(&g_x11.fd_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_get_setup"); memcpy(&g_x11.setup_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_get_extension_data"); memcpy(&g_x11.ext_data_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_flush"); memcpy(&g_x11.flush_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_poll_for_event"); memcpy(&g_x11.poll_event_fn, &p, sizeof(p));
    p = dlsym(core, "xcb_disconnect"); memcpy(&g_x11.disconnect_fn, &p, sizeof(p));
    g_x11.input_ext = dlsym(input, "xcb_input_id");
    p = dlsym(input, "xcb_input_xi_query_version"); memcpy(&g_x11.xi_query_ver_fn, &p, sizeof(p));
    p = dlsym(input, "xcb_input_xi_query_version_reply"); memcpy(&g_x11.xi_query_ver_reply_fn, &p, sizeof(p));
    p = dlsym(input, "xcb_input_xi_select_events"); memcpy(&g_x11.xi_select_events_fn, &p, sizeof(p));
    if (xtest) {
        p = dlsym(xtest, "xcb_test_fake_input"); memcpy(&g_x11.xtest_fake_fn, &p, sizeof(p));
    }
    g_x11.ready = (g_x11.connect_fn && g_x11.has_error_fn && g_x11.fd_fn && g_x11.setup_fn &&
        g_x11.ext_data_fn && g_x11.flush_fn && g_x11.poll_event_fn && g_x11.disconnect_fn &&
        g_x11.input_ext && g_x11.xi_query_ver_fn && g_x11.xi_query_ver_reply_fn && g_x11.xi_select_events_fn) ? 1 : 0;
    return g_x11.ready;
}

static uint16_t x11_u16(const unsigned char *b, int off) {
    uint16_t v = 0; memcpy(&v, b + off, 2); return v;
}

static uint32_t x11_u32(const unsigned char *b, int off) {
    uint32_t v = 0; memcpy(&v, b + off, 4); return v;
}

static uint32_t x11_root_window(const unsigned char *setup, int screen) {
    if (!setup || screen < 0 || screen >= (int)setup[BTREMU_X11_SETUP_ROOTS]) {
        return 0u;
    }
    int total = 8 + 4 * (int)x11_u16(setup, BTREMU_X11_SETUP_LENGTH);
    int vendor = (int)x11_u16(setup, BTREMU_X11_SETUP_VENDOR_LENGTH);
    int offset = BTREMU_X11_SETUP_FIXED + ((vendor + 3) / 4) * 4 + 8 * (int)setup[BTREMU_X11_SETUP_FORMATS];
    for (int s = 0; s < screen; s++) {
        if (offset + BTREMU_X11_SCREEN_FIXED > total) return 0u;
        int depths = (int)setup[offset + BTREMU_X11_SCREEN_DEPTHS];
        offset += BTREMU_X11_SCREEN_FIXED;
        for (int d = 0; d < depths; d++) {
            if (offset + BTREMU_X11_DEPTH_FIXED > total) return 0u;
            int visuals = (int)x11_u16(setup, offset + BTREMU_X11_DEPTH_VISUALS);
            offset += BTREMU_X11_DEPTH_FIXED + BTREMU_X11_VISUAL_SIZE * visuals;
        }
    }
    return offset + 4 <= total ? x11_u32(setup, offset) : 0u;
}

void btremu_os_x11_close(void) {
    if (g_x11.connection && g_x11.disconnect_fn) {
        g_x11.disconnect_fn(g_x11.connection);
    }
    g_x11.connection = NULL;
    g_x11.opcode = -1;
    g_x11.fd = -1;
}

int btremu_os_x11_open(const char *display) {
    if (g_x11.connection) {
        return 1;
    }
    if (!display || display[0] == '\0' || !x11_load()) {
        return 0;
    }
    int screen = 0;
    void *conn = g_x11.connect_fn(display, &screen);
    if (!conn || g_x11.has_error_fn(conn)) {
        if (conn) g_x11.disconnect_fn(conn);
        return 0;
    }
    const unsigned char *reply = g_x11.ext_data_fn(conn, g_x11.input_ext);
    if (!reply || reply[BTREMU_X11_REPLY_PRESENT] == 0) {
        g_x11.disconnect_fn(conn);
        return 0;
    }
    int opcode = (int)reply[BTREMU_X11_REPLY_OPCODE];
    uint32_t root = x11_root_window(g_x11.setup_fn(conn), screen);
    if (root == 0u) {
        g_x11.disconnect_fn(conn);
        return 0;
    }
    unsigned int cookie = g_x11.xi_query_ver_fn(conn, 2, 0);
    void *ver_reply = g_x11.xi_query_ver_reply_fn(conn, cookie, NULL);
    free(ver_reply);
    unsigned char mask[8];
    uint16_t dev = BTREMU_X11_ALL_MASTER_DEVICES;
    uint16_t words = 1;
    uint32_t bits = BTREMU_X11_RAW_KEY_MASK;
    memcpy(mask, &dev, 2);
    memcpy(mask + 2, &words, 2);
    memcpy(mask + 4, &bits, 4);
    g_x11.xi_select_events_fn(conn, root, 1, mask);
    g_x11.flush_fn(conn);
    g_x11.connection = conn;
    g_x11.opcode = opcode;
    g_x11.fd = g_x11.fd_fn(conn);
    return 1;
}

int btremu_os_x11_fd(void) {
    return g_x11.fd;
}

int btremu_os_x11_poll_key(int *code_out, int *pressed_out) {
    if (code_out) *code_out = 0;
    if (pressed_out) *pressed_out = 0;
    if (!g_x11.connection || !g_x11.poll_event_fn) {
        return 0;
    }
    if (g_x11.has_error_fn(g_x11.connection)) {
        btremu_os_x11_close();
        return -1;
    }
    for (;;) {
        unsigned char *ev = g_x11.poll_event_fn(g_x11.connection);
        if (!ev) {
            return 0;
        }
        bool matched = false;
        if (((int)ev[0] & ~BTREMU_X11_SEND_EVENT_BIT) == BTREMU_X11_GENERIC_EVENT &&
            (int)ev[BTREMU_X11_EVENT_EXTENSION] == g_x11.opcode) {
            int type = (int)x11_u16(ev, BTREMU_X11_EVENT_TYPE);
            if (type == BTREMU_X11_RAW_KEY_PRESS || type == BTREMU_X11_RAW_KEY_RELEASE) {
                bool repeat = (type == BTREMU_X11_RAW_KEY_PRESS) &&
                    ((x11_u32(ev, BTREMU_X11_EVENT_FLAGS) & BTREMU_X11_KEY_REPEAT_FLAG) != 0u);
                uint32_t detail = x11_u32(ev, BTREMU_X11_EVENT_DETAIL);
                if (!repeat && detail >= BTREMU_X11_KEYCODE_OFFSET) {
                    if (code_out) *code_out = (int)(detail - BTREMU_X11_KEYCODE_OFFSET);
                    if (pressed_out) *pressed_out = (type == BTREMU_X11_RAW_KEY_PRESS) ? 1 : 0;
                    matched = true;
                }
            }
        }
        free(ev);
        if (matched) {
            return 1;
        }
    }
}

int btremu_os_x11_xtest_ready(void) {
    return (g_x11.connection != NULL && g_x11.xtest_fake_fn != NULL && g_x11.flush_fn != NULL) ? 1 : 0;
}

int btremu_os_x11_fake_key(const char *display, int code, int pressed) {
    if (!x11_load() || !g_x11.xtest_fake_fn || code < 0) {
        return 0;
    }
    void *conn = g_x11.connection;
    bool owned = false;
    if (!conn && display && display[0] != '\0') {
        conn = g_x11.connect_fn(display, NULL);
        if (conn && g_x11.has_error_fn(conn)) {
            g_x11.disconnect_fn(conn);
            conn = NULL;
        }
        owned = (conn != NULL);
    }
    if (!conn) {
        return 0;
    }
    uint8_t type = pressed ? BTREMU_X11_KEY_PRESS : BTREMU_X11_KEY_RELEASE;
    uint8_t keycode = (uint8_t)(code + BTREMU_X11_KEYCODE_OFFSET);
    g_x11.xtest_fake_fn(conn, type, keycode, 0u, 0u, 0, 0, 0u);
    g_x11.flush_fn(conn);
    if (owned) {
        g_x11.disconnect_fn(conn);
    }
    return 1;
}

/* ---- macOS GameController bridge ---- */

typedef struct {
    int attempted;
    int ready;
    void *(*get_class)(const char *);
    void *(*sel_reg)(const char *);
    void *send_fn;
    void *(*pool_push)(void);
    void (*pool_pop)(void *);
    int (*run_loop)(const void *, double, unsigned char);
    void **default_mode;
    void *hooked[16];
} GcRuntime;

static GcRuntime g_gc;

static void *gc_msg0(void *obj, const char *sel) {
    if (!obj) return NULL;
    void *(*call)(void *, void *);
    memcpy(&call, &g_gc.send_fn, sizeof(call));
    return call(obj, g_gc.sel_reg(sel));
}

static unsigned char gc_pressed(void *el) {
    if (!el) return 0;
    unsigned char (*call)(void *, void *);
    memcpy(&call, &g_gc.send_fn, sizeof(call));
    return call(el, g_gc.sel_reg("isPressed"));
}

static unsigned long gc_count(void *arr) {
    if (!arr) return 0UL;
    unsigned long (*call)(void *, void *);
    memcpy(&call, &g_gc.send_fn, sizeof(call));
    return call(arr, g_gc.sel_reg("count"));
}

static void *gc_item(void *arr, unsigned long idx) {
    void *(*call)(void *, void *, unsigned long);
    memcpy(&call, &g_gc.send_fn, sizeof(call));
    return call(arr, g_gc.sel_reg("objectAtIndex:"), idx);
}

int btremu_os_gc_begin(void) {
    if (g_gc.attempted) {
        return g_gc.ready;
    }
    g_gc.attempted = 1;
#if defined(__APPLE__)
    void *rt = dlopen("/usr/lib/libobjc.A.dylib", RTLD_NOW);
    void *fw = dlopen("/System/Library/Frameworks/GameController.framework/GameController", RTLD_NOW);
    void *cf = dlopen("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation", RTLD_NOW);
    if (!rt || !fw || !cf) {
        return 0;
    }
    void *p;
    p = dlsym(rt, "objc_getClass"); memcpy(&g_gc.get_class, &p, sizeof(p));
    p = dlsym(rt, "sel_registerName"); memcpy(&g_gc.sel_reg, &p, sizeof(p));
    g_gc.send_fn = dlsym(rt, "objc_msgSend");
    p = dlsym(rt, "objc_autoreleasePoolPush"); memcpy(&g_gc.pool_push, &p, sizeof(p));
    p = dlsym(rt, "objc_autoreleasePoolPop"); memcpy(&g_gc.pool_pop, &p, sizeof(p));
    p = dlsym(cf, "CFRunLoopRunInMode"); memcpy(&g_gc.run_loop, &p, sizeof(p));
    g_gc.default_mode = (void **)dlsym(cf, "kCFRunLoopDefaultMode");
    if (!g_gc.get_class || !g_gc.sel_reg || !g_gc.send_fn || !g_gc.pool_push || !g_gc.pool_pop || !g_gc.run_loop || !g_gc.default_mode) {
        return 0;
    }
    void *cls = g_gc.get_class("GCController");
    if (!cls) {
        return 0;
    }
    void (*set_bg)(void *, void *, unsigned char);
    memcpy(&set_bg, &g_gc.send_fn, sizeof(set_bg));
    set_bg(cls, g_gc.sel_reg("setShouldMonitorBackgroundEvents:"), 1);
    g_gc.ready = 1;
#endif
    return g_gc.ready;
}

int btremu_os_gc_wait(int timeout_ms) {
    if (!g_gc.ready) {
        return 0;
    }
    g_gc.run_loop(*g_gc.default_mode, (double)timeout_ms / 1000.0, 1);
    return 1;
}

int btremu_os_gc_take_change(void) {
    return btremu_gamecontroller_take_change();
}

int btremu_os_gc_poll_pads(int *count_out, uint32_t *buttons_out, int buttons_cap, uint64_t *ids_out, int ids_cap) {
    int max_pads = buttons_cap < ids_cap ? buttons_cap : ids_cap;
    if (count_out) *count_out = 0;
    if (!g_gc.ready || max_pads < 1) {
        return 0;
    }
    void *pool = g_gc.pool_push();
    g_gc.run_loop(*g_gc.default_mode, 0.0, 1);
    void *cls = g_gc.get_class("GCController");
    void *arr = gc_msg0(cls, "controllers");
    unsigned long n = gc_count(arr);
    int out_n = 0;
    for (unsigned long i = 0UL; i < n && out_n < max_pads; i++) {
        void *ctrl = gc_item(arr, i);
        void *pad = gc_msg0(ctrl, "extendedGamepad");
        if (!pad) continue;
        bool hooked = false;
        for (int h = 0; h < 16; h++) {
            if (g_gc.hooked[h] == pad) { hooked = true; break; }
        }
        if (!hooked) {
            void *handler = btremu_gamecontroller_handler();
            if (handler) {
                void (*set_h)(void *, void *, void *);
                memcpy(&set_h, &g_gc.send_fn, sizeof(set_h));
                set_h(pad, g_gc.sel_reg("setValueChangedHandler:"), handler);
                for (int h = 0; h < 16; h++) {
                    if (!g_gc.hooked[h]) { g_gc.hooked[h] = pad; break; }
                }
            }
        }
        void *dpad = gc_msg0(pad, "dpad");
        uint32_t mask = 0u;
        if (gc_pressed(gc_msg0(pad, "buttonA"))) mask |= (1u << 0);
        if (gc_pressed(gc_msg0(pad, "buttonB"))) mask |= (1u << 1);
        if (gc_pressed(gc_msg0(pad, "buttonX"))) mask |= (1u << 2);
        if (gc_pressed(gc_msg0(pad, "buttonY"))) mask |= (1u << 3);
        if (gc_pressed(gc_msg0(pad, "leftShoulder"))) mask |= (1u << 4);
        if (gc_pressed(gc_msg0(pad, "rightShoulder"))) mask |= (1u << 5);
        if (gc_pressed(gc_msg0(pad, "leftTrigger"))) mask |= (1u << 6);
        if (gc_pressed(gc_msg0(pad, "rightTrigger"))) mask |= (1u << 7);
        if (gc_pressed(gc_msg0(pad, "buttonOptions"))) mask |= (1u << 8);
        if (gc_pressed(gc_msg0(pad, "buttonMenu"))) mask |= (1u << 9);
        if (gc_pressed(gc_msg0(pad, "buttonHome"))) mask |= (1u << 10);
        if (gc_pressed(gc_msg0(pad, "leftThumbstickButton"))) mask |= (1u << 11);
        if (gc_pressed(gc_msg0(pad, "rightThumbstickButton"))) mask |= (1u << 12);
        if (gc_pressed(gc_msg0(dpad, "up"))) mask |= (1u << 13);
        if (gc_pressed(gc_msg0(dpad, "down"))) mask |= (1u << 14);
        if (gc_pressed(gc_msg0(dpad, "left"))) mask |= (1u << 15);
        if (gc_pressed(gc_msg0(dpad, "right"))) mask |= (1u << 16);
        if (buttons_out) buttons_out[out_n] = mask;
        if (ids_out) ids_out[out_n] = (uint64_t)(uintptr_t)ctrl;
        out_n++;
    }
    if (count_out) *count_out = out_n;
    g_gc.pool_pop(pool);
    return 1;
}

/* ---- Action extension registry ---- */

static char g_action_ext_ids[64][64];
static int g_action_ext_count = 0;

void btremu_os_action_ext_reset(void) {
    memset(g_action_ext_ids, 0, sizeof(g_action_ext_ids));
    g_action_ext_count = 0;
}

int btremu_os_action_ext_code(const char *action_id) {
    if (action_id == NULL || strstr(action_id, ".controller.") == NULL) {
        return 0;
    }
    for (int i = 0; i < g_action_ext_count; i++) {
        if (strcmp(g_action_ext_ids[i], action_id) == 0) {
            return 13 + i;
        }
    }
    if (g_action_ext_count >= 64 || strlen(action_id) >= 64u) {
        return 0;
    }
    snprintf(g_action_ext_ids[g_action_ext_count], 64u, "%s", action_id);
    int idx = g_action_ext_count;
    g_action_ext_count++;
    return 13 + idx;
}

int btremu_os_action_ext_id(int action, uint8_t *out, int capacity) {
    int slot = action - 13;
    if (slot < 0 || slot >= g_action_ext_count || out == NULL || capacity < 1) {
        return 0;
    }
    size_t len = strlen(g_action_ext_ids[slot]);
    if ((int)len > capacity) {
        len = (size_t)capacity;
    }
    memcpy(out, g_action_ext_ids[slot], len);
    return (int)len;
}
