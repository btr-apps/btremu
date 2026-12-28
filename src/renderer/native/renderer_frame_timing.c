// What an off-screen run reads from the composed frames of any emulator (BTREMU_RENDER_DEBUG): every change of the
// framebuffer the game phase composes into, with its frame and time, so a boot that draws into a stale smaller
// surface shows in the log; and every two seconds the frame rate, the longest gap between two frames, and what
// the game phase (picture, shader, bezel, reflections) cost on the CPU. BTREMU_RENDER_GPU_TIME=1 adds its GPU time,
// read back from GL_TIME_ELAPSED queries four frames later, so the reading never waits on the GPU.
// The ms= stamp is the wall clock, which a harness lines up with its own date +%s%3N.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
struct RendererFrameTimingState {
	bool debug_initialized;
	bool gpu_initialized;
	bool debug;
	bool gpu;  // BTREMU_RENDER_GPU_TIME=1, and the context answered every query entry point
	int last_width;
	int last_height;
	unsigned long long frames;
	long long window_started_ns;  // the two-second window a rate line covers
	long long previous_frame_ns;
	long long longest_gap_ns;
	int window_frames;
	long long compose_started_ns;
	long long compose_total_ns;
	long long compose_longest_ns;
	unsigned int queries[4];  // a ring: the query begun four frames ago is read before it is reused
	bool query_pending[4];
	int query_next;
	long long gpu_total_ns;
	long long gpu_longest_ns;
	int gpu_samples;
	void (*generate_queries)(int, unsigned int*);
	void (*begin_query)(unsigned int, unsigned int);
	void (*end_query)(unsigned int);
	void (*query_unsigned)(unsigned int, unsigned int, unsigned int*);
	void (*query_unsigned_long)(unsigned int, unsigned int, unsigned long long*);
	unsigned int (*get_error)(void);
};

struct RendererFrameTimingState RendererFrameClock;


/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
/* BTREMU_PROTOS */
long long RendererFrameTiming_nanoseconds(void);
void RendererFrameTiming_bind(void* slot, struct BtrEmuRenderFrameGl* frame, const char* name);
void RendererFrameTiming_initializeDebug(void);
void RendererFrameTiming_initialize(struct BtrEmuRenderFrameGl* frame);
void RendererFrameTiming_collect(int slot);
long long RendererFrameTiming_noteFrame(struct BtrEmuRenderFrameGl* frame);
void RendererFrameTiming_finishWindow(long long now, long long spent);
void RendererFrameTiming_bypass(struct BtrEmuRenderFrameGl* frame);
void RendererFrameTiming_begin(struct BtrEmuRenderFrameGl* frame);
void RendererFrameTiming_end(void);
void RendererFrameTiming_report(long long window);

long long RendererFrameTiming_nanoseconds(void) {  // monotonic
		struct timespec now;
		clock_gettime(CLOCK_MONOTONIC, &now);
		return (long long)now.tv_sec * 1000000000LL + (long long)now.tv_nsec;
	}


void RendererFrameTiming_bind(void* slot, struct BtrEmuRenderFrameGl* frame, const char* name) {  // C11 forbids casting void* to a function pointer
		void* symbol = frame->get_proc(name);
		memcpy(slot, &symbol, sizeof(symbol));
	}


void RendererFrameTiming_initializeDebug(void) {
		if (RendererFrameClock.debug_initialized) { return; }
		RendererFrameClock.debug_initialized = true;
		RendererFrameClock.debug = getenv("BTREMU_RENDER_DEBUG") != NULL;
	}


void RendererFrameTiming_initialize(struct BtrEmuRenderFrameGl* frame) {
		RendererFrameTiming_initializeDebug();
		if (RendererFrameClock.gpu_initialized) { return; }
		RendererFrameClock.gpu_initialized = true;
		char* gpu = getenv("BTREMU_RENDER_GPU_TIME");
		if (!RendererFrameClock.debug || gpu == NULL || strcmp(gpu, "1") != 0 || frame->get_proc == NULL) { return; }
		RendererFrameTiming_bind(&RendererFrameClock.generate_queries, frame, "glGenQueries");
		RendererFrameTiming_bind(&RendererFrameClock.begin_query, frame, "glBeginQuery");
		RendererFrameTiming_bind(&RendererFrameClock.end_query, frame, "glEndQuery");
		RendererFrameTiming_bind(&RendererFrameClock.query_unsigned, frame, "glGetQueryObjectuiv");
		RendererFrameTiming_bind(&RendererFrameClock.query_unsigned_long, frame, "glGetQueryObjectui64v");
		RendererFrameTiming_bind(&RendererFrameClock.get_error, frame, "glGetError");
		RendererFrameClock.gpu = RendererFrameClock.generate_queries != NULL && RendererFrameClock.begin_query != NULL && RendererFrameClock.end_query != NULL && RendererFrameClock.query_unsigned != NULL && RendererFrameClock.query_unsigned_long != NULL && RendererFrameClock.get_error != NULL;
		if (RendererFrameClock.gpu) { RendererFrameClock.generate_queries(4, RendererFrameClock.queries); }
		fprintf(stderr, "btremu-renderer: GPU time %s\n", RendererFrameClock.gpu ? "measured" : "unavailable (no timer queries)");
	}


void RendererFrameTiming_collect(int slot) {  // a finished query's nanoseconds into the window; an unfinished one is dropped, never waited for
		if (!RendererFrameClock.query_pending[slot]) { return; }
		RendererFrameClock.query_pending[slot] = false;
		unsigned int available = 0u;
		RendererFrameClock.query_unsigned(RendererFrameClock.queries[slot], 0x8867u, &available);  // GL_QUERY_RESULT_AVAILABLE
		if (available == 0u) { return; }
		unsigned long long elapsed = 0ULL;
		RendererFrameClock.query_unsigned_long(RendererFrameClock.queries[slot], 0x8866u, &elapsed);  // GL_QUERY_RESULT
		RendererFrameClock.gpu_total_ns = RendererFrameClock.gpu_total_ns + (long long)elapsed;
		if ((long long)elapsed > RendererFrameClock.gpu_longest_ns) { RendererFrameClock.gpu_longest_ns = (long long)elapsed; }
		RendererFrameClock.gpu_samples = RendererFrameClock.gpu_samples + 1;
	}


long long RendererFrameTiming_noteFrame(struct BtrEmuRenderFrameGl* frame) {  // size line and inter-frame gap; returns monotonic ns
		long long now = RendererFrameTiming_nanoseconds();
		RendererFrameClock.frames = RendererFrameClock.frames + 1ULL;
		if (frame->framebuffer_width != RendererFrameClock.last_width || frame->framebuffer_height != RendererFrameClock.last_height) {
			fprintf(stderr, "btremu-renderer: framebuffer %dx%d (was %dx%d) at frame %llu ms=%lld\n", frame->framebuffer_width, frame->framebuffer_height, RendererFrameClock.last_width, RendererFrameClock.last_height, RendererFrameClock.frames, RendererClock_epochMilliseconds());
			RendererFrameClock.last_width = frame->framebuffer_width;
			RendererFrameClock.last_height = frame->framebuffer_height;
		}
		if (RendererFrameClock.window_started_ns == 0LL) { RendererFrameClock.window_started_ns = now; }
		if (RendererFrameClock.previous_frame_ns != 0LL && now - RendererFrameClock.previous_frame_ns > RendererFrameClock.longest_gap_ns) {
			RendererFrameClock.longest_gap_ns = now - RendererFrameClock.previous_frame_ns;
		}
		RendererFrameClock.previous_frame_ns = now;
		return now;
	}


void RendererFrameTiming_finishWindow(long long now, long long spent) {
		RendererFrameClock.compose_total_ns = RendererFrameClock.compose_total_ns + spent;
		if (spent > RendererFrameClock.compose_longest_ns) { RendererFrameClock.compose_longest_ns = spent; }
		RendererFrameClock.window_frames = RendererFrameClock.window_frames + 1;
		long long window = now - RendererFrameClock.window_started_ns;
		if (window < 2000000000LL) { return; }
		RendererFrameTiming_report(window);
		RendererFrameClock.window_started_ns = now;
		RendererFrameClock.window_frames = 0;
		RendererFrameClock.longest_gap_ns = 0LL;
		RendererFrameClock.compose_total_ns = 0LL;
		RendererFrameClock.compose_longest_ns = 0LL;
		RendererFrameClock.gpu_total_ns = 0LL;
		RendererFrameClock.gpu_longest_ns = 0LL;
		RendererFrameClock.gpu_samples = 0;
	}


	// A frame handed straight to present without GL: keep size changes and frame rate in BTREMU_RENDER_DEBUG.
void RendererFrameTiming_bypass(struct BtrEmuRenderFrameGl* frame) {
		RendererFrameTiming_initializeDebug();
		if (!RendererFrameClock.debug) { return; }
		long long now = RendererFrameTiming_noteFrame(frame);
		RendererFrameTiming_finishWindow(now, 0LL);
	}


	// Before the game phase draws: the size line, the gap since the last frame, and the GPU query opened.
void RendererFrameTiming_begin(struct BtrEmuRenderFrameGl* frame) {
		RendererFrameTiming_initialize(frame);
		if (!RendererFrameClock.debug) { return; }
		RendererFrameClock.compose_started_ns = RendererFrameTiming_noteFrame(frame);
		if (!RendererFrameClock.gpu) { return; }
		int slot = RendererFrameClock.query_next;
		RendererFrameTiming_collect(slot);
		RendererFrameClock.get_error();  // nothing of the emulator's is left for the query to be blamed on
		RendererFrameClock.begin_query(0x88BFu, RendererFrameClock.queries[slot]);  // GL_TIME_ELAPSED
		RendererFrameClock.query_pending[slot] = RendererFrameClock.get_error() == 0u;  // another time query open: no sample, no error left behind
	}


	// After the game phase drew: the GPU query closed, the CPU cost counted, and every two seconds the rate line.
void RendererFrameTiming_end(void) {
		if (!RendererFrameClock.debug) { return; }
		int slot = RendererFrameClock.query_next;
		if (RendererFrameClock.gpu) {
			if (RendererFrameClock.query_pending[slot]) { RendererFrameClock.end_query(0x88BFu); }
			RendererFrameClock.query_next = (slot + 1) % 4;
		}
		long long now = RendererFrameTiming_nanoseconds();
		RendererFrameTiming_finishWindow(now, now - RendererFrameClock.compose_started_ns);
	}


void RendererFrameTiming_report(long long window) {  // one line for the window that just closed
		int frames = RendererFrameClock.window_frames;
		char gpu[96];
		gpu[0] = 0;
		if (RendererFrameClock.gpu_samples > 0) {
			snprintf(gpu, sizeof(gpu), ", GPU %.2f ms mean %.2f max", (double)RendererFrameClock.gpu_total_ns / (double)RendererFrameClock.gpu_samples / 1000000.0, (double)RendererFrameClock.gpu_longest_ns / 1000000.0);
		}
		fprintf(stderr, "btremu-renderer: %d frames in %lld ms (%.1f per second), longest gap %.1f ms, composing %.2f ms mean %.2f max%s ms=%lld\n", frames, window / 1000000LL, (double)frames * 1000000000.0 / (double)window, (double)RendererFrameClock.longest_gap_ns / 1000000.0, (double)RendererFrameClock.compose_total_ns / (double)frames / 1000000.0, (double)RendererFrameClock.compose_longest_ns / 1000000.0, gpu, RendererClock_epochMilliseconds());
	}


