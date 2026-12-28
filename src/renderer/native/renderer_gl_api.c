#include <stdio.h>
#include <stdlib.h>
// OpenGL procedure loading and complete caller-state preservation. Every
// symbol comes from the emulator-provided callback in BtrEmuRenderFrameGl.

#include <string.h>
#include <time.h>
int RGL_VIEWPORT = 0x0BA2;
int RGL_SCISSOR_BOX = 0x0C10;
int RGL_VERSION = 0x1F02;
int RGL_SHADING_LANGUAGE_VERSION = 0x8B8C;
int RGL_TEXTURE_2D = 0x0DE1;
int RGL_TEXTURE0 = 0x84C0;
int RGL_TEXTURE_BINDING_2D = 0x8069;
int RGL_TEXTURE_MIN_FILTER = 0x2801;
int RGL_TEXTURE_MAG_FILTER = 0x2800;
int RGL_TEXTURE_BASE_LEVEL = 0x813C;
int RGL_TEXTURE_MAX_LEVEL = 0x813D;
int RGL_TEXTURE_WRAP_S = 0x2802;
int RGL_TEXTURE_WRAP_T = 0x2803;
int RGL_LINEAR = 0x2601;
int RGL_NEAREST = 0x2600;
int RGL_CLAMP_TO_EDGE = 0x812F;
int RGL_SAMPLER_BINDING = 0x8919;
int RGL_ACTIVE_TEXTURE = 0x84E0;
int RGL_MAX_COMBINED_TEXTURE_IMAGE_UNITS = 0x8B4D;
int RGL_CURRENT_PROGRAM = 0x8B8D;
int RGL_VERTEX_ARRAY_BINDING = 0x85B5;
int RGL_DRAW_FRAMEBUFFER = 0x8CA9;
int RGL_READ_FRAMEBUFFER = 0x8CA8;
int RGL_DRAW_FRAMEBUFFER_BINDING = 0x8CA6;
int RGL_READ_FRAMEBUFFER_BINDING = 0x8CAA;
int RGL_DRAW_BUFFER = 0x0C01;
int RGL_READ_BUFFER = 0x0C02;
int RGL_ARRAY_BUFFER = 0x8892;
int RGL_ELEMENT_ARRAY_BUFFER = 0x8893;
int RGL_ARRAY_BUFFER_BINDING = 0x8894;
int RGL_ELEMENT_ARRAY_BUFFER_BINDING = 0x8895;
int RGL_PIXEL_UNPACK_BUFFER = 0x88EC;
int RGL_VERTEX_SHADER = 0x8B31;
int RGL_FRAGMENT_SHADER = 0x8B30;
int RGL_LINK_STATUS = 0x8B82;
int RGL_TRIANGLES = 0x0004;
int RGL_ZERO = 0;
int RGL_ONE = 1;
int RGL_SRC_ALPHA = 0x0302;
int RGL_ONE_MINUS_SRC_ALPHA = 0x0303;
int RGL_DST_COLOR = 0x0306;
int RGL_ONE_MINUS_SRC_COLOR = 0x0301;
int RGL_FUNC_ADD = 0x8006;
int RGL_PIXEL_UNPACK_BUFFER_BINDING = 0x88EF;
int RGL_UNPACK_SWAP_BYTES = 0x0CF0;
int RGL_UNPACK_LSB_FIRST = 0x0CF1;
int RGL_UNPACK_ROW_LENGTH = 0x0CF2;
int RGL_UNPACK_SKIP_ROWS = 0x0CF3;
int RGL_UNPACK_SKIP_PIXELS = 0x0CF4;
int RGL_UNPACK_ALIGNMENT = 0x0CF5;
int RGL_UNPACK_IMAGE_HEIGHT = 0x806E;
int RGL_UNPACK_SKIP_IMAGES = 0x806D;
int RGL_BLEND_SRC_RGB = 0x80C9;
int RGL_BLEND_DST_RGB = 0x80C8;
int RGL_BLEND_SRC_ALPHA = 0x80CB;
int RGL_BLEND_DST_ALPHA = 0x80CA;
int RGL_BLEND_EQUATION_RGB = 0x8009;
int RGL_BLEND_EQUATION_ALPHA = 0x883D;
int RGL_COLOR_WRITEMASK = 0x0C23;
int RGL_DEPTH_WRITEMASK = 0x0B72;
int RGL_STENCIL_WRITEMASK = 0x0B98;
int RGL_STENCIL_BACK_WRITEMASK = 0x8CA5;
int RGL_DEPTH_TEST = 0x0B71;
int RGL_BLEND = 0x0BE2;
int RGL_SCISSOR_TEST = 0x0C11;
int RGL_CULL_FACE = 0x0B44;
int RGL_STENCIL_TEST = 0x0B90;
int RGL_MULTISAMPLE = 0x809D;
int RGL_FRAMEBUFFER_SRGB = 0x8DB9;
int RGL_FRAMEBUFFER_COMPLETE = 0x8CD5;
int RGL_COLOR_ATTACHMENT0 = 0x8CE0;
int RGL_COLOR_BUFFER_BIT = 0x00004000;
int RGL_RGBA = 0x1908;
int RGL_RGBA8 = 0x8058;
int RGL_UNSIGNED_BYTE = 0x1401;
int RGL_COMPILE_STATUS = 0x8B81;
int RGL_FRONT = 0x0404;
int RGL_BACK = 0x0405;
int RGL_NO_ERROR = 0;
int RGL_LINEAR_MIPMAP_LINEAR = 0x2703;
int RGL_UNIFORM_BUFFER = 0x8A11;
int RGL_UNIFORM_BUFFER_BINDING = 0x8A28;
int RGL_UNIFORM_BUFFER_START = 0x8A29;
int RGL_UNIFORM_BUFFER_SIZE = 0x8A2A;
int RGL_COLOR_CLEAR_VALUE = 0x0C22;
int BTREMU_RENDER_TEXTURE_UNITS = 10;  // game, art, glass, menu, game2, glass2, background, raw, raw2, the room light
int BTREMU_RENDER_GUARDED_TEXTURE_UNITS = 16;  // librashader binds pass textures on units 0..15
int BTREMU_RENDER_GUARDED_UNIFORM_BUFFERS = 4;  // librashader and PCSX2 bind indexed UBOs 0..3

struct RendererGlApi {
	void (*get_integer)(unsigned int, int*);
	unsigned char* (*get_string)(unsigned int);
	void (*get_boolean)(unsigned int, unsigned char*);
	unsigned char (*is_enabled)(unsigned int);
	unsigned char (*is_program)(unsigned int);
	void (*gen_textures)(int, unsigned int*);
	void (*delete_textures)(int, unsigned int*);
	void (*bind_texture)(unsigned int, unsigned int);
	void (*texture_image_2d)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, void*);
	void (*texture_sub_image_2d)(unsigned int, int, int, int, int, int, unsigned int, unsigned int, void*);
	void (*texture_parameter)(unsigned int, unsigned int, int);
	void (*active_texture)(unsigned int);
	void (*bind_sampler)(unsigned int, unsigned int);
	void (*gen_vertex_arrays)(int, unsigned int*);
	void (*delete_vertex_arrays)(int, unsigned int*);
	void (*bind_vertex_array)(unsigned int);
	void (*gen_framebuffers)(int, unsigned int*);
	void (*delete_framebuffers)(int, unsigned int*);
	void (*bind_framebuffer)(unsigned int, unsigned int);
	void (*framebuffer_texture_2d)(unsigned int, unsigned int, unsigned int, unsigned int, int);
	unsigned int (*check_framebuffer)(unsigned int);
	void (*blit_framebuffer)(int, int, int, int, int, int, int, int, unsigned int, unsigned int);
	void (*draw_buffer)(unsigned int);
	void (*read_buffer)(unsigned int);
	unsigned int (*create_shader)(unsigned int);
	void (*shader_source)(unsigned int, int, char**, int*);
	void (*compile_shader)(unsigned int);
	void (*delete_shader)(unsigned int);
	void (*get_shader_integer)(unsigned int, unsigned int, int*);
	unsigned int (*create_program)(void);
	void (*delete_program)(unsigned int);
	void (*attach_shader)(unsigned int, unsigned int);
	void (*link_program)(unsigned int);
	void (*get_program_integer)(unsigned int, unsigned int, int*);
	void (*use_program)(unsigned int);
	int (*uniform_location)(unsigned int, char*);
	void (*uniform_1i)(int, int);
	void (*uniform_1f)(int, float);
	void (*uniform_4f)(int, float, float, float, float);
	void (*draw_arrays)(unsigned int, int, int);
	void (*viewport)(int, int, int, int);
	void (*scissor)(int, int, int, int);
	void (*enable)(unsigned int);
	void (*disable)(unsigned int);
	void (*pixel_store)(unsigned int, int);
	void (*bind_buffer)(unsigned int, unsigned int);
	void (*gen_buffers)(int, unsigned int*);
	void (*delete_buffers)(int, unsigned int*);
	void (*buffer_data)(unsigned int, long, void*, unsigned int);
	void* (*map_buffer_range)(unsigned int, long, long, unsigned int);
	unsigned char (*unmap_buffer)(unsigned int);
	void (*texture_storage_2d)(unsigned int, int, unsigned int, int, int);
	void (*blend_function_separate)(unsigned int, unsigned int, unsigned int, unsigned int);
	void (*blend_equation_separate)(unsigned int, unsigned int);
	void (*color_mask)(unsigned char, unsigned char, unsigned char, unsigned char);
	void (*depth_mask)(unsigned char);
	void (*stencil_mask_separate)(unsigned int, unsigned int);
	void (*read_pixels)(int, int, int, int, unsigned int, unsigned int, void*);
	unsigned int (*get_error)(void);
	void (*generate_mipmap)(unsigned int);
	void (*get_float)(unsigned int, float*);
	void (*clear_color)(float, float, float, float);
	void (*get_integer_indexed)(unsigned int, unsigned int, int*);
	void (*bind_buffer_base)(unsigned int, unsigned int, unsigned int);
	void (*bind_buffer_range)(unsigned int, unsigned int, unsigned int, long, long);
	int max_texture_units;  // cached once at GL load to avoid per-frame glGetIntegerv stall
};

struct RendererGlState {
	int valid;
	int guard_mode;  // 2 full game+librashader guard, 1 compositor-only game guard (units 0..9), 0 post-UI guard (unit 3)
	int unpack_saved;  // 1 once PIXEL_UNPACK_BUFFER and UNPACK_* were lazily saved before texture upload/resize
	int program;
	int vertex_array;
	int active_texture;
	int guarded_units;  // units saved: the smaller of the context's and BTREMU_RENDER_GUARDED_TEXTURE_UNITS
	int textures[16];  // BTREMU_RENDER_GUARDED_TEXTURE_UNITS
	int samplers[16];
	int uniform_buffer;  // the generic binding, which glBindBufferBase also moves
	int uniform_buffers[4];  // BTREMU_RENDER_GUARDED_UNIFORM_BUFFERS: buffer, start, size each
	int uniform_buffer_starts[4];
	int uniform_buffer_sizes[4];
	float clear_color[4];
	int viewport[4];
	int scissor[4];
	int draw_framebuffer;
	int read_framebuffer;
	int draw_buffer;
	int read_buffer;
	int array_buffer;
	int element_buffer;
	int unpack_buffer;
	int unpack[8];
	int blend[6];
	unsigned char enables[7];
	unsigned char color_mask[4];
	unsigned char depth_mask;
	unsigned int stencil_front_mask;
	unsigned int stencil_back_mask;
};

struct RendererGlAtomicTarget {
	unsigned int texture;
	unsigned int framebuffer;
	int width;
	int height;
	int configured;
	int complete;
	unsigned int last_dest_framebuffer;
	unsigned int last_dest_color_buffer;
	int dest_complete;
};


/* BTREMU_STRUCT_FWDS */
struct BtrEmuRenderFrameGl;
struct RendererGlApi;
struct RendererGlAtomicTarget;
struct RendererGlState;
/* BTREMU_PROTOS */
int RendererGlCapabilities_parseVersion(const unsigned char* text);
bool RendererGlCapabilities_supported(struct RendererGlApi* gl);
void* RendererGlProcedures_resolve(struct BtrEmuRenderFrameGl* frame, const char* name);
void RendererGlProcedures_bind(void* slot, struct BtrEmuRenderFrameGl* frame, const char* name);
bool RendererGlProcedures_load(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame);
double RendererPhases_clock(int kind);
bool RendererPhases_on(void);
void RendererPhases_begin(void);
void RendererPhases_mark(int phase);
void RendererPhases_report(unsigned long long frameId);
void RendererGlErrors_clear(struct RendererGlApi* gl);
bool RendererGlErrors_none(struct RendererGlApi* gl);
bool RendererGlErrors_perCall(void);
void RendererGlErrors_mark(struct RendererGlApi* gl);
bool RendererGlErrors_step(struct RendererGlApi* gl);
unsigned int RendererGlShader_compile(struct RendererGlApi* gl, unsigned int kind, const char* source);
bool RendererGlAtomicComposition_allocated(struct RendererGlAtomicTarget* target);
bool RendererGlAtomicComposition_prepare(struct RendererGlApi* gl, struct RendererGlAtomicTarget* target, int width, int height);
bool RendererGlAtomicComposition_commit(struct RendererGlApi* gl, struct RendererGlAtomicTarget* target, unsigned int destinationFramebuffer, unsigned int destinationColorBuffer, int width, int height);
int RendererGlStateGuard_integer(struct RendererGlApi* gl, unsigned int name);
void RendererGlStateGuard_saveUnpack(struct RendererGlApi* gl);
bool RendererGlStateGuard_saveMode(struct RendererGlApi* gl, struct RendererGlState* state, int guardMode);
bool RendererGlStateGuard_saveWith(struct RendererGlApi* gl, struct RendererGlState* state, bool fullGuard);
bool RendererGlStateGuard_saveGame(struct RendererGlApi* gl, struct RendererGlState* state, bool withLibrashader);
bool RendererGlStateGuard_save(struct RendererGlApi* gl, struct RendererGlState* state);
bool RendererGlStateGuard_savePostUi(struct RendererGlApi* gl, struct RendererGlState* state);
void RendererGlStateGuard_restoreCapability(struct RendererGlApi* gl, unsigned int capability, unsigned char enabled);
void RendererGlStateGuard_restore(struct RendererGlApi* gl, struct RendererGlState* state);

int RendererGlCapabilities_parseVersion(const unsigned char* text) {
		if (text == NULL) { return 0; }
		int index = 0;
		int majorVersion = 0;
		int majorDigits = 0;
		while (text[index] >= '0' && text[index] <= '9') {
			majorVersion = majorVersion * 10 + (int)(text[index] - '0');
			majorDigits = majorDigits + 1;
			index = index + 1;
		}
		if (majorDigits == 0 || text[index] != '.') { return 0; }
		index = index + 1;
		int minorVersion = 0;
		int minorDigits = 0;
		while (text[index] >= '0' && text[index] <= '9') {
			minorVersion = minorVersion * 10 + (int)(text[index] - '0');
			minorDigits = minorDigits + 1;
			index = index + 1;
		}
		if (minorDigits == 0 || minorDigits > 2) { return 0; }
		if (minorDigits == 1) { minorVersion = minorVersion * 10; }
		return majorVersion * 100 + minorVersion;
	}


bool RendererGlCapabilities_supported(struct RendererGlApi* gl) {
		if (gl == NULL || gl->get_string == NULL) { return false; }
		int openGl = RendererGlCapabilities_parseVersion(gl->get_string((unsigned int)RGL_VERSION));
		int shadingLanguage = RendererGlCapabilities_parseVersion(gl->get_string((unsigned int)RGL_SHADING_LANGUAGE_VERSION));
		if (getenv("BTREMU_RENDER_DEBUG") != NULL) {
			fprintf(stderr, "btremu-renderer: GL %d GLSL %d version '%s' glsl '%s'\n", openGl, shadingLanguage, (char*)gl->get_string((unsigned int)RGL_VERSION), (char*)gl->get_string((unsigned int)RGL_SHADING_LANGUAGE_VERSION));
		}
		return openGl >= 330 && shadingLanguage >= 330;
	}




void* RendererGlProcedures_resolve(struct BtrEmuRenderFrameGl* frame, const char* name) { return frame == NULL || frame->get_proc == NULL ? NULL : frame->get_proc(name); }


void RendererGlProcedures_bind(void* slot, struct BtrEmuRenderFrameGl* frame, const char* name) {  // C11 forbids casting void* to a function pointer
		void* procedure = RendererGlProcedures_resolve(frame, name);
		if (procedure == NULL && getenv("BTREMU_RENDER_DEBUG") != NULL) { fprintf(stderr, "btremu-renderer: get_proc(%s) is null\n", name); }
		memcpy(slot, &procedure, sizeof(procedure));
	}


bool RendererGlProcedures_load(struct RendererGlApi* gl, struct BtrEmuRenderFrameGl* frame) {
		if (gl == NULL || frame == NULL || frame->get_proc == NULL) { return false; }
		memset(gl, 0, sizeof(struct RendererGlApi));
		RendererGlProcedures_bind(&gl->get_integer, frame, "glGetIntegerv");
		RendererGlProcedures_bind(&gl->get_string, frame, "glGetString");
		RendererGlProcedures_bind(&gl->get_boolean, frame, "glGetBooleanv");
		RendererGlProcedures_bind(&gl->is_enabled, frame, "glIsEnabled");
		RendererGlProcedures_bind(&gl->is_program, frame, "glIsProgram");
		RendererGlProcedures_bind(&gl->gen_textures, frame, "glGenTextures");
		RendererGlProcedures_bind(&gl->delete_textures, frame, "glDeleteTextures");
		RendererGlProcedures_bind(&gl->bind_texture, frame, "glBindTexture");
		RendererGlProcedures_bind(&gl->texture_image_2d, frame, "glTexImage2D");
		RendererGlProcedures_bind(&gl->texture_sub_image_2d, frame, "glTexSubImage2D");
		RendererGlProcedures_bind(&gl->texture_parameter, frame, "glTexParameteri");
		RendererGlProcedures_bind(&gl->active_texture, frame, "glActiveTexture");
		RendererGlProcedures_bind(&gl->bind_sampler, frame, "glBindSampler");
		RendererGlProcedures_bind(&gl->gen_vertex_arrays, frame, "glGenVertexArrays");
		RendererGlProcedures_bind(&gl->delete_vertex_arrays, frame, "glDeleteVertexArrays");
		RendererGlProcedures_bind(&gl->bind_vertex_array, frame, "glBindVertexArray");
		RendererGlProcedures_bind(&gl->gen_framebuffers, frame, "glGenFramebuffers");
		RendererGlProcedures_bind(&gl->delete_framebuffers, frame, "glDeleteFramebuffers");
		RendererGlProcedures_bind(&gl->bind_framebuffer, frame, "glBindFramebuffer");
		RendererGlProcedures_bind(&gl->framebuffer_texture_2d, frame, "glFramebufferTexture2D");
		RendererGlProcedures_bind(&gl->check_framebuffer, frame, "glCheckFramebufferStatus");
		RendererGlProcedures_bind(&gl->blit_framebuffer, frame, "glBlitFramebuffer");
		RendererGlProcedures_bind(&gl->draw_buffer, frame, "glDrawBuffer");
		RendererGlProcedures_bind(&gl->read_buffer, frame, "glReadBuffer");
		RendererGlProcedures_bind(&gl->create_shader, frame, "glCreateShader");
		RendererGlProcedures_bind(&gl->shader_source, frame, "glShaderSource");
		RendererGlProcedures_bind(&gl->compile_shader, frame, "glCompileShader");
		RendererGlProcedures_bind(&gl->delete_shader, frame, "glDeleteShader");
		RendererGlProcedures_bind(&gl->get_shader_integer, frame, "glGetShaderiv");
		RendererGlProcedures_bind(&gl->create_program, frame, "glCreateProgram");
		RendererGlProcedures_bind(&gl->delete_program, frame, "glDeleteProgram");
		RendererGlProcedures_bind(&gl->attach_shader, frame, "glAttachShader");
		RendererGlProcedures_bind(&gl->link_program, frame, "glLinkProgram");
		RendererGlProcedures_bind(&gl->get_program_integer, frame, "glGetProgramiv");
		RendererGlProcedures_bind(&gl->use_program, frame, "glUseProgram");
		RendererGlProcedures_bind(&gl->uniform_location, frame, "glGetUniformLocation");
		RendererGlProcedures_bind(&gl->uniform_1i, frame, "glUniform1i");
		RendererGlProcedures_bind(&gl->uniform_1f, frame, "glUniform1f");
		RendererGlProcedures_bind(&gl->uniform_4f, frame, "glUniform4f");
		RendererGlProcedures_bind(&gl->draw_arrays, frame, "glDrawArrays");
		RendererGlProcedures_bind(&gl->viewport, frame, "glViewport");
		RendererGlProcedures_bind(&gl->scissor, frame, "glScissor");
		RendererGlProcedures_bind(&gl->enable, frame, "glEnable");
		RendererGlProcedures_bind(&gl->disable, frame, "glDisable");
		RendererGlProcedures_bind(&gl->pixel_store, frame, "glPixelStorei");
		RendererGlProcedures_bind(&gl->bind_buffer, frame, "glBindBuffer");
		RendererGlProcedures_bind(&gl->gen_buffers, frame, "glGenBuffers");
		RendererGlProcedures_bind(&gl->delete_buffers, frame, "glDeleteBuffers");
		RendererGlProcedures_bind(&gl->buffer_data, frame, "glBufferData");
		RendererGlProcedures_bind(&gl->map_buffer_range, frame, "glMapBufferRange");
		RendererGlProcedures_bind(&gl->unmap_buffer, frame, "glUnmapBuffer");
		RendererGlProcedures_bind(&gl->texture_storage_2d, frame, "glTexStorage2D");
		RendererGlProcedures_bind(&gl->blend_function_separate, frame, "glBlendFuncSeparate");
		RendererGlProcedures_bind(&gl->blend_equation_separate, frame, "glBlendEquationSeparate");
		RendererGlProcedures_bind(&gl->color_mask, frame, "glColorMask");
		RendererGlProcedures_bind(&gl->depth_mask, frame, "glDepthMask");
		RendererGlProcedures_bind(&gl->stencil_mask_separate, frame, "glStencilMaskSeparate");
		RendererGlProcedures_bind(&gl->read_pixels, frame, "glReadPixels");
		RendererGlProcedures_bind(&gl->get_error, frame, "glGetError");
		RendererGlProcedures_bind(&gl->generate_mipmap, frame, "glGenerateMipmap");
		RendererGlProcedures_bind(&gl->get_float, frame, "glGetFloatv");
		RendererGlProcedures_bind(&gl->clear_color, frame, "glClearColor");
		RendererGlProcedures_bind(&gl->get_integer_indexed, frame, "glGetIntegeri_v");
		RendererGlProcedures_bind(&gl->bind_buffer_base, frame, "glBindBufferBase");
		RendererGlProcedures_bind(&gl->bind_buffer_range, frame, "glBindBufferRange");
		bool loaded = gl->get_integer != NULL && gl->get_string != NULL && gl->get_boolean != NULL && gl->is_enabled != NULL && gl->is_program != NULL && gl->gen_textures != NULL && gl->delete_textures != NULL && gl->bind_texture != NULL && gl->texture_image_2d != NULL && gl->texture_parameter != NULL && gl->active_texture != NULL && gl->bind_sampler != NULL && gl->gen_vertex_arrays != NULL && gl->delete_vertex_arrays != NULL && gl->bind_vertex_array != NULL && gl->gen_framebuffers != NULL && gl->delete_framebuffers != NULL && gl->bind_framebuffer != NULL && gl->framebuffer_texture_2d != NULL && gl->check_framebuffer != NULL && gl->blit_framebuffer != NULL && gl->draw_buffer != NULL && gl->read_buffer != NULL && gl->create_shader != NULL && gl->shader_source != NULL && gl->compile_shader != NULL && gl->delete_shader != NULL && gl->get_shader_integer != NULL && gl->create_program != NULL && gl->delete_program != NULL && gl->attach_shader != NULL && gl->link_program != NULL && gl->get_program_integer != NULL && gl->use_program != NULL && gl->uniform_location != NULL && gl->uniform_1i != NULL && gl->uniform_1f != NULL && gl->uniform_4f != NULL && gl->draw_arrays != NULL && gl->viewport != NULL && gl->scissor != NULL && gl->enable != NULL && gl->disable != NULL && gl->pixel_store != NULL && gl->bind_buffer != NULL && gl->blend_function_separate != NULL && gl->blend_equation_separate != NULL && gl->color_mask != NULL && gl->depth_mask != NULL && gl->stencil_mask_separate != NULL && gl->read_pixels != NULL && gl->get_error != NULL && gl->generate_mipmap != NULL && gl->get_float != NULL && gl->clear_color != NULL && gl->get_integer_indexed != NULL && gl->bind_buffer_base != NULL && gl->bind_buffer_range != NULL && RendererGlCapabilities_supported(gl);
		if (loaded) {
			gl->get_integer((unsigned int)RGL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &gl->max_texture_units);
		}
		return loaded;
	}



int RendererGlErrorsPerCall = -1;  // unknown until the first check

double RendererPhaseWall[8];  // BTREMU_RENDER_PHASES=1: each phase's wall and thread milliseconds this frame
double RendererPhaseThread[8];
double RendererPhaseLastWall = 0.0;
double RendererPhaseLastThread = 0.0;
int RendererPhasesOn = -1;

  // where a slow frame went: printed only for frames over 8 ms, with BTREMU_RENDER_PHASES=1
double RendererPhases_clock(int kind) {
		struct timespec now;
		if (kind == 0) { clock_gettime(CLOCK_MONOTONIC, &now); }
		else { clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now); }
		return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
	}


bool RendererPhases_on(void) {
		if (RendererPhasesOn < 0) { RendererPhasesOn = getenv("BTREMU_RENDER_PHASES") != NULL ? 1 : 0; }
		return RendererPhasesOn != 0;
	}


void RendererPhases_begin(void) {
		if (!RendererPhases_on()) { return; }
		memset(RendererPhaseWall, 0, sizeof(RendererPhaseWall));
		memset(RendererPhaseThread, 0, sizeof(RendererPhaseThread));
		RendererPhaseLastWall = RendererPhases_clock(0);
		RendererPhaseLastThread = RendererPhases_clock(1);
	}


void RendererPhases_mark(int phase) {  // the time since the last mark belongs to this phase
		if (!RendererPhases_on() || phase < 0 || phase > 7) { return; }
		double wall = RendererPhases_clock(0);
		double thread = RendererPhases_clock(1);
		RendererPhaseWall[phase] = RendererPhaseWall[phase] + wall - RendererPhaseLastWall;
		RendererPhaseThread[phase] = RendererPhaseThread[phase] + thread - RendererPhaseLastThread;
		RendererPhaseLastWall = wall;
		RendererPhaseLastThread = thread;
	}


void RendererPhases_report(unsigned long long frameId) {
		if (!RendererPhases_on()) { return; }
		double total = 0.0;
		for (int phase = 0; phase < 8; phase++) { total = total + RendererPhaseWall[phase]; }
		if (total < 8.0) { return; }
		fprintf(stderr, "btremu-renderer: phases frame %llu wall/thread ms: apply %.1f/%.1f init %.1f/%.1f extract %.1f/%.1f chain %.1f/%.1f passes %.1f/%.1f fade %.1f/%.1f commit %.1f/%.1f other %.1f/%.1f\n", frameId, RendererPhaseWall[0], RendererPhaseThread[0], RendererPhaseWall[1], RendererPhaseThread[1], RendererPhaseWall[2], RendererPhaseThread[2], RendererPhaseWall[3], RendererPhaseThread[3], RendererPhaseWall[4], RendererPhaseThread[4], RendererPhaseWall[5], RendererPhaseThread[5], RendererPhaseWall[6], RendererPhaseThread[6], RendererPhaseWall[7], RendererPhaseThread[7]);
	}




void RendererGlErrors_clear(struct RendererGlApi* gl) {
		if (gl == NULL || gl->get_error == NULL) { return; }
		for (int count = 0; count < 32 && gl->get_error() != (unsigned int)RGL_NO_ERROR; count++) {}
	}


bool RendererGlErrors_none(struct RendererGlApi* gl) { return gl != NULL && gl->get_error != NULL && gl->get_error() == (unsigned int)RGL_NO_ERROR; }


bool RendererGlErrors_perCall(void) {  // BTREMU_RENDER_GL_DEBUG: every step checked; otherwise once per frame, since each check syncs a threaded driver
		if (RendererGlErrorsPerCall < 0) {
			char* wanted = getenv("BTREMU_RENDER_GL_DEBUG");
			RendererGlErrorsPerCall = wanted != NULL && wanted[0] != 0 && wanted[0] != '0' ? 1 : 0;
		}
		return RendererGlErrorsPerCall == 1;
	}


void RendererGlErrors_mark(struct RendererGlApi* gl) {  // a step's start: cleared only when steps are checked
		if (RendererGlErrors_perCall()) { RendererGlErrors_clear(gl); }
	}


bool RendererGlErrors_step(struct RendererGlApi* gl) { return !RendererGlErrors_perCall() || RendererGlErrors_none(gl); }
  // the frame's one check catches it otherwise



unsigned int RendererGlShader_compile(struct RendererGlApi* gl, unsigned int kind, const char* source) {
		if (gl == NULL || source == NULL || gl->create_shader == NULL || gl->shader_source == NULL || gl->compile_shader == NULL || gl->get_shader_integer == NULL || gl->delete_shader == NULL || gl->get_error == NULL) {
			return 0u;
		}
		RendererGlErrors_clear(gl);
		unsigned int shader = gl->create_shader(kind);
		if (shader == 0u) {
			RendererGlErrors_clear(gl);
			return 0u;
		}
		char* text = (char*)source;
		gl->shader_source(shader, 1, &text, NULL);
		gl->compile_shader(shader);
		int compiled = 0;
		gl->get_shader_integer(shader, (unsigned int)RGL_COMPILE_STATUS, &compiled);
		if (compiled == 0 || !RendererGlErrors_none(gl)) {
			gl->delete_shader(shader);
			return 0u;
		}
		return shader;
	}




bool RendererGlAtomicComposition_allocated(struct RendererGlAtomicTarget* target) { return target != NULL && target->texture != 0u && target->framebuffer != 0u; }


bool RendererGlAtomicComposition_prepare(struct RendererGlApi* gl, struct RendererGlAtomicTarget* target, int width, int height) {
		if (gl == NULL || !RendererGlAtomicComposition_allocated(target) || width < 1 || height < 1 || gl->active_texture == NULL || gl->bind_sampler == NULL || gl->bind_texture == NULL || gl->texture_parameter == NULL || gl->bind_buffer == NULL || gl->texture_image_2d == NULL || gl->bind_framebuffer == NULL || gl->framebuffer_texture_2d == NULL || gl->draw_buffer == NULL || gl->check_framebuffer == NULL || gl->get_error == NULL) {
			return false;
		}
		bool resized = target->width != width || target->height != height;
		if (target->configured == 0 || resized || target->complete == 0) {
			RendererGlErrors_clear(gl);
			gl->active_texture((unsigned int)RGL_TEXTURE0);
			gl->bind_sampler(0, 0);
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, target->texture);
			if (target->configured == 0) {
				gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_BASE_LEVEL, 0);
				gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAX_LEVEL, 0);
				gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MIN_FILTER, RGL_NEAREST);
				gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAG_FILTER, RGL_NEAREST);
				gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_WRAP_S, RGL_CLAMP_TO_EDGE);
				gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_WRAP_T, RGL_CLAMP_TO_EDGE);
				target->configured = 1;
			}
			if (resized) {
				RendererGlStateGuard_saveUnpack(gl);
				gl->bind_buffer((unsigned int)RGL_PIXEL_UNPACK_BUFFER, 0);
				gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, width, height, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, NULL);
				if (!RendererGlErrors_none(gl)) { target->complete = 0; return false; }
				target->width = width;
				target->height = height;
				target->complete = 0;
			}
			gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, target->framebuffer);
			gl->framebuffer_texture_2d((unsigned int)RGL_DRAW_FRAMEBUFFER, (unsigned int)RGL_COLOR_ATTACHMENT0, (unsigned int)RGL_TEXTURE_2D, target->texture, 0);
			gl->draw_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
			bool ready = gl->check_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER) == (unsigned int)RGL_FRAMEBUFFER_COMPLETE && RendererGlErrors_none(gl);
			target->complete = ready ? 1 : 0;
			return ready;
		}
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, target->framebuffer);
		gl->draw_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
		return true;
	}


bool RendererGlAtomicComposition_commit(struct RendererGlApi* gl, struct RendererGlAtomicTarget* target, unsigned int destinationFramebuffer, unsigned int destinationColorBuffer, int width, int height) {
		if (gl == NULL || !RendererGlAtomicComposition_allocated(target) || target->width != width || target->height != height || gl->bind_framebuffer == NULL || gl->framebuffer_texture_2d == NULL || gl->read_buffer == NULL || gl->draw_buffer == NULL || gl->check_framebuffer == NULL || gl->blit_framebuffer == NULL || gl->get_error == NULL) {
			return false;
		}
		RendererGlErrors_mark(gl);
		gl->bind_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER, target->framebuffer);
		gl->read_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
		if (target->complete == 0) {
			gl->framebuffer_texture_2d((unsigned int)RGL_READ_FRAMEBUFFER, (unsigned int)RGL_COLOR_ATTACHMENT0, (unsigned int)RGL_TEXTURE_2D, target->texture, 0);
			if (gl->check_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER) != (unsigned int)RGL_FRAMEBUFFER_COMPLETE) { return false; }
			target->complete = 1;
		}
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, destinationFramebuffer);
		gl->draw_buffer(destinationColorBuffer);
		if (target->dest_complete == 0 || target->last_dest_framebuffer != destinationFramebuffer || target->last_dest_color_buffer != destinationColorBuffer) {
			bool destinationReady = gl->check_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER) == (unsigned int)RGL_FRAMEBUFFER_COMPLETE;
			if (!destinationReady || !RendererGlErrors_none(gl)) {
				target->dest_complete = 0;
				return false;
			}
			target->last_dest_framebuffer = destinationFramebuffer;
			target->last_dest_color_buffer = destinationColorBuffer;
			target->dest_complete = 1;
		}
		gl->blit_framebuffer(0, 0, width, height, 0, 0, width, height, (unsigned int)RGL_COLOR_BUFFER_BIT, (unsigned int)RGL_NEAREST);
		return RendererGlErrors_step(gl);
	}



struct RendererGlState* RendererActiveGlState = NULL;


int RendererGlStateGuard_integer(struct RendererGlApi* gl, unsigned int name) {
		int value = 0;
		gl->get_integer(name, &value);
		return value;
	}


void RendererGlStateGuard_saveUnpack(struct RendererGlApi* gl) {  // lazy: steady frames never upload or resize textures, saving 9 queries + 9 restores per phase
		struct RendererGlState* state = RendererActiveGlState;
		if (gl == NULL || state == NULL || state->valid == 0 || state->unpack_saved != 0) { return; }
		state->unpack_buffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_PIXEL_UNPACK_BUFFER_BINDING);
		unsigned int unpackNames[8] = {
			(unsigned int)RGL_UNPACK_SWAP_BYTES, (unsigned int)RGL_UNPACK_LSB_FIRST,
			(unsigned int)RGL_UNPACK_ROW_LENGTH, (unsigned int)RGL_UNPACK_IMAGE_HEIGHT,
			(unsigned int)RGL_UNPACK_SKIP_PIXELS, (unsigned int)RGL_UNPACK_SKIP_ROWS,
			(unsigned int)RGL_UNPACK_SKIP_IMAGES, (unsigned int)RGL_UNPACK_ALIGNMENT
		};
		for (int index = 0; index < 8; index++) {
			state->unpack[index] = RendererGlStateGuard_integer(gl, unpackNames[index]);
		}
		state->unpack_saved = 1;
	}


bool RendererGlStateGuard_saveMode(struct RendererGlApi* gl, struct RendererGlState* state, int guardMode) {
		if (gl == NULL || state == NULL) { return false; }
		state->valid = 0;
		state->unpack_saved = 0;
		int units = gl->max_texture_units;
		if (units <= 0) {
			units = RendererGlStateGuard_integer(gl, (unsigned int)RGL_MAX_COMBINED_TEXTURE_IMAGE_UNITS);
			gl->max_texture_units = units;
		}
		if (units < BTREMU_RENDER_TEXTURE_UNITS || units > 1024) { return false; }
		state->guard_mode = guardMode;
		state->program = RendererGlStateGuard_integer(gl, (unsigned int)RGL_CURRENT_PROGRAM);
		state->vertex_array = RendererGlStateGuard_integer(gl, (unsigned int)RGL_VERTEX_ARRAY_BINDING);
		state->active_texture = RendererGlStateGuard_integer(gl, (unsigned int)RGL_ACTIVE_TEXTURE);
		if (guardMode >= 1) {
			int wantUnits = guardMode >= 2 ? BTREMU_RENDER_GUARDED_TEXTURE_UNITS : BTREMU_RENDER_TEXTURE_UNITS;
			state->guarded_units = units < wantUnits ? units : wantUnits;
			for (int unit = 0; unit < state->guarded_units; unit++) {
				gl->active_texture((unsigned int)(RGL_TEXTURE0 + unit));
				state->textures[unit] = RendererGlStateGuard_integer(gl, (unsigned int)RGL_TEXTURE_BINDING_2D);
				state->samplers[unit] = RendererGlStateGuard_integer(gl, (unsigned int)RGL_SAMPLER_BINDING);
			}
			gl->active_texture((unsigned int)state->active_texture);
		} else {
			state->guarded_units = 0;
			gl->active_texture((unsigned int)(RGL_TEXTURE0 + 3));
			state->textures[3] = RendererGlStateGuard_integer(gl, (unsigned int)RGL_TEXTURE_BINDING_2D);
			state->samplers[3] = RendererGlStateGuard_integer(gl, (unsigned int)RGL_SAMPLER_BINDING);
			gl->active_texture((unsigned int)state->active_texture);
		}
		if (guardMode >= 2) {
			state->uniform_buffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_UNIFORM_BUFFER_BINDING);
			for (int index = 0; index < BTREMU_RENDER_GUARDED_UNIFORM_BUFFERS; index++) {
				gl->get_integer_indexed((unsigned int)RGL_UNIFORM_BUFFER_BINDING, (unsigned int)index, &state->uniform_buffers[index]);
				gl->get_integer_indexed((unsigned int)RGL_UNIFORM_BUFFER_START, (unsigned int)index, &state->uniform_buffer_starts[index]);
				gl->get_integer_indexed((unsigned int)RGL_UNIFORM_BUFFER_SIZE, (unsigned int)index, &state->uniform_buffer_sizes[index]);
			}
			gl->get_float((unsigned int)RGL_COLOR_CLEAR_VALUE, state->clear_color);
			gl->get_integer((unsigned int)RGL_SCISSOR_BOX, state->scissor);
			state->array_buffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_ARRAY_BUFFER_BINDING);
			state->element_buffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_ELEMENT_ARRAY_BUFFER_BINDING);
		}
		gl->get_integer((unsigned int)RGL_VIEWPORT, state->viewport);
		state->draw_framebuffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_DRAW_FRAMEBUFFER_BINDING);
		state->read_framebuffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_READ_FRAMEBUFFER_BINDING);
		state->draw_buffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_DRAW_BUFFER);
		state->read_buffer = RendererGlStateGuard_integer(gl, (unsigned int)RGL_READ_BUFFER);
		unsigned int blendNames[6] = {
			(unsigned int)RGL_BLEND_SRC_RGB, (unsigned int)RGL_BLEND_DST_RGB,
			(unsigned int)RGL_BLEND_SRC_ALPHA, (unsigned int)RGL_BLEND_DST_ALPHA,
			(unsigned int)RGL_BLEND_EQUATION_RGB,
			(unsigned int)RGL_BLEND_EQUATION_ALPHA
		};
		for (int index = 0; index < 6; index++) {
			state->blend[index] = RendererGlStateGuard_integer(gl, blendNames[index]);
		}
		unsigned int capabilities[7] = {
			(unsigned int)RGL_DEPTH_TEST, (unsigned int)RGL_BLEND,
			(unsigned int)RGL_SCISSOR_TEST, (unsigned int)RGL_CULL_FACE,
			(unsigned int)RGL_STENCIL_TEST, (unsigned int)RGL_MULTISAMPLE,
			(unsigned int)RGL_FRAMEBUFFER_SRGB
		};
		for (int index = 0; index < 7; index++) {
			state->enables[index] = gl->is_enabled(capabilities[index]);
		}
		gl->get_boolean((unsigned int)RGL_COLOR_WRITEMASK, state->color_mask);
		gl->get_boolean((unsigned int)RGL_DEPTH_WRITEMASK, &state->depth_mask);
		if (guardMode >= 1) {
			int stencil = RendererGlStateGuard_integer(gl, (unsigned int)RGL_STENCIL_WRITEMASK);
			state->stencil_front_mask = (unsigned int)stencil;
			stencil = RendererGlStateGuard_integer(gl, (unsigned int)RGL_STENCIL_BACK_WRITEMASK);
			state->stencil_back_mask = (unsigned int)stencil;
		}
		state->valid = 1;
		RendererActiveGlState = state;
		return true;
	}


bool RendererGlStateGuard_saveWith(struct RendererGlApi* gl, struct RendererGlState* state, bool fullGuard) { return RendererGlStateGuard_saveMode(gl, state, fullGuard ? 2 : 0); }


bool RendererGlStateGuard_saveGame(struct RendererGlApi* gl, struct RendererGlState* state, bool withLibrashader) { return RendererGlStateGuard_saveMode(gl, state, withLibrashader ? 2 : 1); }


bool RendererGlStateGuard_save(struct RendererGlApi* gl, struct RendererGlState* state) { return RendererGlStateGuard_saveMode(gl, state, 2); }


bool RendererGlStateGuard_savePostUi(struct RendererGlApi* gl, struct RendererGlState* state) { return RendererGlStateGuard_saveMode(gl, state, 0); }


void RendererGlStateGuard_restoreCapability(struct RendererGlApi* gl, unsigned int capability, unsigned char enabled) {
		if (enabled != 0) { gl->enable(capability); }
		else { gl->disable(capability); }
	}


void RendererGlStateGuard_restore(struct RendererGlApi* gl, struct RendererGlState* state) {
		if (gl == NULL || state == NULL || state->valid == 0) { return; }
		if (RendererActiveGlState == state) { RendererActiveGlState = NULL; }
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, (unsigned int)state->draw_framebuffer);
		gl->draw_buffer((unsigned int)state->draw_buffer);
		gl->bind_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER, (unsigned int)state->read_framebuffer);
		gl->read_buffer((unsigned int)state->read_buffer);
		gl->blend_function_separate((unsigned int)state->blend[0], (unsigned int)state->blend[1], (unsigned int)state->blend[2], (unsigned int)state->blend[3]);
		gl->blend_equation_separate((unsigned int)state->blend[4], (unsigned int)state->blend[5]);
		gl->color_mask(state->color_mask[0], state->color_mask[1], state->color_mask[2], state->color_mask[3]);
		gl->depth_mask(state->depth_mask);
		if (state->guard_mode >= 1) {
			gl->stencil_mask_separate((unsigned int)RGL_FRONT, state->stencil_front_mask);
			gl->stencil_mask_separate((unsigned int)RGL_BACK, state->stencil_back_mask);
		}
		if (state->unpack_saved != 0) {
			unsigned int unpackNames[8] = {
				(unsigned int)RGL_UNPACK_SWAP_BYTES, (unsigned int)RGL_UNPACK_LSB_FIRST,
				(unsigned int)RGL_UNPACK_ROW_LENGTH, (unsigned int)RGL_UNPACK_IMAGE_HEIGHT,
				(unsigned int)RGL_UNPACK_SKIP_PIXELS, (unsigned int)RGL_UNPACK_SKIP_ROWS,
				(unsigned int)RGL_UNPACK_SKIP_IMAGES, (unsigned int)RGL_UNPACK_ALIGNMENT
			};
			for (int index = 0; index < 8; index++) { gl->pixel_store(unpackNames[index], state->unpack[index]); }
			gl->bind_buffer((unsigned int)RGL_PIXEL_UNPACK_BUFFER, (unsigned int)state->unpack_buffer);
		}
		if (state->guard_mode >= 2) {
			gl->bind_buffer((unsigned int)RGL_ARRAY_BUFFER, (unsigned int)state->array_buffer);
			gl->bind_vertex_array((unsigned int)state->vertex_array);
			gl->bind_buffer((unsigned int)RGL_ELEMENT_ARRAY_BUFFER, (unsigned int)state->element_buffer);
		} else {
			gl->bind_vertex_array((unsigned int)state->vertex_array);
		}
		if (state->guard_mode >= 1) {
			for (int unit = 0; unit < state->guarded_units; unit++) {
				gl->active_texture((unsigned int)(RGL_TEXTURE0 + unit));
				gl->bind_texture((unsigned int)RGL_TEXTURE_2D, (unsigned int)state->textures[unit]);
				gl->bind_sampler((unsigned int)unit, (unsigned int)state->samplers[unit]);
			}
			gl->active_texture((unsigned int)state->active_texture);
		} else {
			gl->active_texture((unsigned int)(RGL_TEXTURE0 + 3));
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, (unsigned int)state->textures[3]);
			gl->bind_sampler(3u, (unsigned int)state->samplers[3]);
			gl->active_texture((unsigned int)state->active_texture);
		}
		if (state->guard_mode >= 2) {
			for (int index = 0; index < BTREMU_RENDER_GUARDED_UNIFORM_BUFFERS; index++) {
				unsigned int buffer = (unsigned int)state->uniform_buffers[index];
				if (buffer != 0u && state->uniform_buffer_sizes[index] > 0) {
					gl->bind_buffer_range((unsigned int)RGL_UNIFORM_BUFFER, (unsigned int)index, buffer, (long)state->uniform_buffer_starts[index], (long)state->uniform_buffer_sizes[index]);
				} else {
					gl->bind_buffer_base((unsigned int)RGL_UNIFORM_BUFFER, (unsigned int)index, buffer);  // size 0: the whole buffer was bound
				}
			}
			gl->bind_buffer((unsigned int)RGL_UNIFORM_BUFFER, (unsigned int)state->uniform_buffer);
			gl->clear_color(state->clear_color[0], state->clear_color[1], state->clear_color[2], state->clear_color[3]);
			gl->scissor(state->scissor[0], state->scissor[1], state->scissor[2], state->scissor[3]);
		}
		gl->use_program((unsigned int)state->program);
		gl->viewport(state->viewport[0], state->viewport[1], state->viewport[2], state->viewport[3]);
		unsigned int capabilities[7] = {
			(unsigned int)RGL_DEPTH_TEST, (unsigned int)RGL_BLEND,
			(unsigned int)RGL_SCISSOR_TEST, (unsigned int)RGL_CULL_FACE,
			(unsigned int)RGL_STENCIL_TEST, (unsigned int)RGL_MULTISAMPLE,
			(unsigned int)RGL_FRAMEBUFFER_SRGB
		};
		for (int index = 0; index < 7; index++) {
			RendererGlStateGuard_restoreCapability(gl, capabilities[index], state->enables[index]);
		}
		state->valid = 0;
	}


