#ifndef BTREMU_OS_H
#define BTREMU_OS_H

#include <stdint.h>

/* Process, signals, clocks, UDP */
int btremu_os_pid(void);
int btremu_os_process_alive(int pid);
void btremu_os_install_stop_signals(void);
int btremu_os_stop_signal_pending(void);
int btremu_os_spawn_group(const char *const *argv, const char *const *envp);
int btremu_os_poll_exit(int pid, int *exited_out);
int btremu_os_group_alive(int pid);
void btremu_os_reap_group(int pid);
void btremu_os_signal_group(int pid, int sig);
int btremu_os_fork_detach(const char *log_path);
void btremu_os_exit_immediate(int code);
void btremu_os_sleep_ms(int ms);
int btremu_os_udp_send_loopback(int port, const char *command);

/* Filesystem extras (RENAME_NOREPLACE, exclusive lockfile, append, inotify watcher) */
int btremu_os_rename_noreplace(const char *src, const char *dst);
int btremu_os_lock_create_excl(const char *path, const char *content);
int btremu_os_append_bytes(const char *path, const uint8_t *data, int length);
int btremu_os_file_watch_open(const char *directory);
int btremu_os_file_watch_poll(int fd, int timeout_ms);
void btremu_os_file_watch_close(int fd);
int64_t btremu_os_lstat_inode(const char *path);
int64_t btremu_os_stat_device(const char *path, int follow);
int btremu_os_format_g(double value, uint8_t *out, int capacity);
int btremu_os_format_json_number(double value, uint8_t *out, int capacity);
int btremu_os_open_devnull(void);
int btremu_os_socketpair_nonblock(int *reader_out, int *writer_out);
int btremu_os_evdev_write_event(int fd, int ev_type, int code, int value);

/* PCSX2 PINE Unix socket */
int btremu_os_pine_state(int port, int opcode, int slot, int timeout_ms);
int btremu_os_pine_status(int port, int timeout_ms);
void btremu_os_pine_close(void);

/* Shared-memory action record rings */
int btremu_os_action_ring_open(const char *path, int capacity, int record_size, int reset);
int btremu_os_action_ring_write(const uint8_t *record, int length);
int btremu_os_action_ring_read(uint8_t *out, int capacity);
void btremu_os_action_ring_close(void);
int btremu_os_ring_create(const char *path, int capacity, int record_size, int reset);
int btremu_os_ring_write(int handle, const uint8_t *record, int length);
int btremu_os_ring_read(int handle, uint8_t *out, int capacity);
int btremu_os_ring_pending(int handle);
void btremu_os_ring_close(int handle);

/* Linux evdev, uinput, /dev/input hotplug watch, poll */
int btremu_os_input_watch_open(void);
int btremu_os_input_watch_drain(int fd);
void btremu_os_fd_close(int fd);
void btremu_os_fd_set_nonblock(int fd);
int btremu_os_fd_read(int fd, uint8_t *out, int capacity);
int btremu_os_evdev_open(const char *path);
int btremu_os_evdev_name(int fd, uint8_t *out, int capacity);
int btremu_os_evdev_id(int fd, int *bustype, int *vendor, int *product, int *version);
int btremu_os_evdev_has_ev(int fd, int ev);
int btremu_os_evdev_has_key(int fd, int code);
int btremu_os_evdev_key_down(int fd, int code);
int btremu_os_evdev_abs_info(int fd, int axis, int *val, int *minv, int *maxv, int *flat);
int btremu_os_evdev_grab(int fd, int grab);
int btremu_os_evdev_read(int fd, int *type_out, int *code_out, int *val_out);
int btremu_os_uinput_open_keyboard(const char *name);
int btremu_os_uinput_emit_key(int fd, int code, int pressed);
void btremu_os_uinput_destroy(int fd);
int btremu_os_poll_fds(const int32_t *fds, int count, int timeout_ms);
int btremu_os_poll_fds_revents(const int32_t *fds, int count, int32_t *revents_out, int revents_count, int timeout_ms);

/* Linux X11 XCB raw key listener & XTest key synthesis (dlopen-backed, never Xlib) */
int btremu_os_x11_open(const char *display);
int btremu_os_x11_fd(void);
int btremu_os_x11_poll_key(int *code_out, int *pressed_out);
int btremu_os_x11_xtest_ready(void);
int btremu_os_x11_fake_key(const char *display, int code, int pressed);
void btremu_os_x11_close(void);

/* macOS GameController framework bridge (no-op on Linux) */
int btremu_os_gc_begin(void);
int btremu_os_gc_wait(int timeout_ms);
int btremu_os_gc_take_change(void);
int btremu_os_gc_poll_pads(int *count_out, uint32_t *buttons_out, int buttons_cap, uint64_t *ids_out, int ids_cap);

/* Action extension registry (matches action_abi.c) */
void btremu_os_action_ext_reset(void);
int btremu_os_action_ext_code(const char *action_id);
int btremu_os_action_ext_id(int action, uint8_t *out, int capacity);

#endif
