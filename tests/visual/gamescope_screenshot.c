/*
 * Takes a typed Gamescope screenshot directly through the gamescope_control Wayland protocol
 * (take_screenshot, opcode 2), because gamescopectl's gamescope_private.execute drops argv[2]
 * and can only capture BASE_PLANE_ONLY (type 1, which omits the cursor plane).
 * usage: gamescope_screenshot OUTPUT_PNG [TYPE]   # TYPE: 1 base, 2 layers, 3 full+cursor, 4 screen
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

static void wire_put_u32(unsigned char *buf, int offset, uint32_t value) {
	buf[offset] = (unsigned char)(value & 0xFFu);
	buf[offset + 1] = (unsigned char)((value >> 8) & 0xFFu);
	buf[offset + 2] = (unsigned char)((value >> 16) & 0xFFu);
	buf[offset + 3] = (unsigned char)((value >> 24) & 0xFFu);
}

static uint32_t wire_get_u32(const unsigned char *buf, int offset) {
	return ((uint32_t)buf[offset])
		| ((uint32_t)buf[offset + 1] << 8)
		| ((uint32_t)buf[offset + 2] << 16)
		| ((uint32_t)buf[offset + 3] << 24);
}

static int wire_put_string(unsigned char *buf, int offset, const char *text) {
	int raw = (int)strlen(text) + 1;
	int padded = (raw + 3) & ~3;
	wire_put_u32(buf, offset, (uint32_t)raw);
	memset(buf + offset + 4, 0, (size_t)padded);
	memcpy(buf + offset + 4, text, (size_t)raw);
	return offset + 4 + padded;
}

static bool wire_write_all(int fd, const unsigned char *data, int length) {
	int done = 0;
	while (done < length) {
		ssize_t wrote = write(fd, data + done, (size_t)(length - done));
		if (wrote <= 0) { return false; }
		done += (int)wrote;
	}
	return true;
}

static bool wire_read_all(int fd, unsigned char *data, int length) {
	int done = 0;
	while (done < length) {
		ssize_t got = read(fd, data + done, (size_t)(length - done));
		if (got <= 0) { return false; }
		done += (int)got;
	}
	return true;
}

static bool wire_send_packet(int fd, uint32_t object_id, uint32_t opcode, const unsigned char *payload, int payload_length) {
	unsigned char header[8];
	uint32_t total = (uint32_t)(8 + payload_length);
	wire_put_u32(header, 0, object_id);
	wire_put_u32(header, 4, (total << 16) | (opcode & 0xFFFFu));
	return wire_write_all(fd, header, 8) && (payload_length == 0 || wire_write_all(fd, payload, payload_length));
}

static int connect_display(void) {
	const char *display = getenv("GAMESCOPE_WAYLAND_DISPLAY");
	if (display == NULL || display[0] == '\0') { display = "gamescope-0"; }
	char path[256];
	if (display[0] == '/') {
		snprintf(path, sizeof(path), "%s", display);
	} else {
		const char *runtime = getenv("XDG_RUNTIME_DIR");
		if (runtime == NULL || runtime[0] == '\0') { return -1; }
		snprintf(path, sizeof(path), "%s/%s", runtime, display);
	}
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) { return -1; }
	struct timeval timeout;
	timeout.tv_sec = 15;
	timeout.tv_usec = 0;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, (socklen_t)sizeof(timeout));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, (socklen_t)sizeof(timeout));
	struct sockaddr_un address;
	memset(&address, 0, sizeof(address));
	address.sun_family = AF_UNIX;
	if (strlen(path) >= sizeof(address.sun_path)) { close(fd); return -1; }
	snprintf(address.sun_path, sizeof(address.sun_path), "%s", path);
	if (connect(fd, (struct sockaddr *)&address, (socklen_t)sizeof(address)) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static int take_shot(const char *output_path, uint32_t shot_type) {
	if ((int)strlen(output_path) > 3500) {
		fprintf(stderr, "gamescope_screenshot: output path too long\n");
		return 64;
	}
	int fd = connect_display();
	if (fd < 0) {
		fprintf(stderr, "gamescope_screenshot: cannot connect to GAMESCOPE_WAYLAND_DISPLAY\n");
		return 1;
	}
	unsigned char payload[4096];
	wire_put_u32(payload, 0, 2u); /* wl_display.get_registry -> id 2 */
	if (!wire_send_packet(fd, 1u, 1u, payload, 4)) { close(fd); return 1; }
	wire_put_u32(payload, 0, 3u); /* wl_display.sync -> id 3 */
	if (!wire_send_packet(fd, 1u, 0u, payload, 4)) { close(fd); return 1; }

	uint32_t control_name = 0u;
	uint32_t control_version = 0u;
	unsigned char header[8];
	unsigned char body[4096];
	for (;;) {
		if (!wire_read_all(fd, header, 8)) { close(fd); return 1; }
		uint32_t obj = wire_get_u32(header, 0);
		uint32_t word = wire_get_u32(header, 4);
		int body_len = (int)(word >> 16) - 8;
		uint32_t opcode = word & 0xFFFFu;
		if (body_len < 0 || body_len > 4096 || (body_len > 0 && !wire_read_all(fd, body, body_len))) { close(fd); return 1; }
		if (obj == 1u && opcode == 0u) { close(fd); return 1; } /* wl_display.error */
		if (obj == 2u && opcode == 0u && body_len >= 12) { /* wl_registry.global */
			uint32_t name = wire_get_u32(body, 0);
			uint32_t slen = wire_get_u32(body, 4);
			int padded = ((int)slen + 3) & ~3;
			if (slen > 0u && 8 + padded + 4 <= body_len && strcmp((const char *)(body + 8), "gamescope_control") == 0) {
				control_name = name;
				uint32_t offered = wire_get_u32(body, 8 + padded);
				control_version = offered < 3u ? offered : 3u;
			}
		}
		if (obj == 3u && opcode == 0u) { break; } /* wl_callback.done */
	}
	if (control_name == 0u || control_version < 3u) {
		fprintf(stderr, "gamescope_screenshot: gamescope_control v3 not advertised\n");
		close(fd);
		return 1;
	}
	wire_put_u32(payload, 0, control_name);
	int cursor = wire_put_string(payload, 4, "gamescope_control");
	wire_put_u32(payload, cursor, control_version);
	wire_put_u32(payload, cursor + 4, 4u); /* new_id = 4 */
	if (!wire_send_packet(fd, 2u, 0u, payload, cursor + 8)) { close(fd); return 1; }

	cursor = wire_put_string(payload, 0, output_path);
	wire_put_u32(payload, cursor, shot_type);
	wire_put_u32(payload, cursor + 4, 0u); /* flags */
	if (!wire_send_packet(fd, 4u, 2u, payload, cursor + 8)) { close(fd); return 1; } /* take_screenshot */

	for (;;) {
		if (!wire_read_all(fd, header, 8)) { close(fd); return 1; }
		uint32_t obj = wire_get_u32(header, 0);
		uint32_t word = wire_get_u32(header, 4);
		int body_len = (int)(word >> 16) - 8;
		uint32_t opcode = word & 0xFFFFu;
		if (body_len < 0 || body_len > 4096 || (body_len > 0 && !wire_read_all(fd, body, body_len))) { close(fd); return 1; }
		if (obj == 1u && opcode == 0u) { close(fd); return 1; } /* wl_display.error */
		if (obj == 4u && opcode == 2u) { close(fd); return 0; } /* screenshot_taken */
	}
}

int main(int argc, char **argv) {
	if (argc < 2 || argc > 3) {
		fprintf(stderr, "usage: gamescope_screenshot OUTPUT_PNG [TYPE]\n");
		return 64;
	}
	uint32_t shot_type = 1u;
	if (argc == 3) {
		int parsed = atoi(argv[2]);
		if (parsed < 1 || parsed > 4) {
			fprintf(stderr, "gamescope_screenshot: TYPE must be 1..4\n");
			return 64;
		}
		shot_type = (uint32_t)parsed;
	}
	return take_shot(argv[1], shot_type);
}
