// A live switch never cuts: the last frame of the old look is kept as a texture and fades out over the new
// one for BTREMU_RENDER_FADE_MS. One blit to keep it, one full-screen draw a frame while it fades.

#include <string.h>
long long BTREMU_RENDER_FADE_MS = 150LL;

struct RendererFadeFrame {
	unsigned int program;  // 0: the fade could not compile and a switch cuts
	unsigned int texture;
	unsigned int framebuffer;
	int width;
	int height;
	int uniform_picture;
	int uniform_alpha;
	long long started_ms;  // 0 when nothing fades
};


/* BTREMU_STRUCT_FWDS */
struct RendererFadeFrame;
struct RendererGlApi;
struct RendererGlAtomicTarget;
/* BTREMU_PROTOS */
void RendererCrossFade_create(struct RendererGlApi* gl, struct RendererFadeFrame* fade);
void RendererCrossFade_discard(struct RendererGlApi* gl, struct RendererFadeFrame* fade);
bool RendererCrossFade_hold(struct RendererGlApi* gl, struct RendererFadeFrame* fade, struct RendererGlAtomicTarget* composed);
bool RendererCrossFade_fading(struct RendererFadeFrame* fade);
void RendererCrossFade_draw(struct RendererGlApi* gl, struct RendererFadeFrame* fade, int width, int height);

void RendererCrossFade_create(struct RendererGlApi* gl, struct RendererFadeFrame* fade) {  // once per context; a failure leaves the switch a cut
		memset(fade, 0, sizeof(struct RendererFadeFrame));
		const char* vertexSource = "#version 330 core\nvoid main(){vec2 p=vec2((gl_VertexID==1)?3.0:-1.0,(gl_VertexID==2)?3.0:-1.0);gl_Position=vec4(p,0.0,1.0);}\n";
		const char* fragmentSource = "#version 330 core\nuniform sampler2D uPicture;uniform float uAlpha;out vec4 frag;\nvoid main(){frag=vec4(texelFetch(uPicture,ivec2(gl_FragCoord.xy),0).rgb,uAlpha);}\n";
		unsigned int vertex = RendererGlShader_compile(gl, (unsigned int)RGL_VERTEX_SHADER, vertexSource);
		unsigned int fragment = vertex == 0u ? 0u : RendererGlShader_compile(gl, (unsigned int)RGL_FRAGMENT_SHADER, fragmentSource);
		if (vertex == 0u || fragment == 0u) {
			if (vertex != 0u) { gl->delete_shader(vertex); }
			RendererGlErrors_clear(gl);
			return;
		}
		unsigned int program = gl->create_program();
		gl->attach_shader(program, vertex);
		gl->attach_shader(program, fragment);
		gl->link_program(program);
		gl->delete_shader(vertex);
		gl->delete_shader(fragment);
		int linked = 0;
		gl->get_program_integer(program, (unsigned int)RGL_LINK_STATUS, &linked);
		if (linked == 0 || !RendererGlErrors_none(gl)) {
			gl->delete_program(program);
			RendererGlErrors_clear(gl);
			return;
		}
		fade->program = program;
		fade->uniform_picture = gl->uniform_location(program, "uPicture");
		fade->uniform_alpha = gl->uniform_location(program, "uAlpha");
	}


void RendererCrossFade_discard(struct RendererGlApi* gl, struct RendererFadeFrame* fade) {  // with the context that made it current
		if (fade->program != 0u) { gl->delete_program(fade->program); }
		if (fade->texture != 0u) { gl->delete_textures(1, &fade->texture); }
		if (fade->framebuffer != 0u) { gl->delete_framebuffers(1, &fade->framebuffer); }
		memset(fade, 0, sizeof(struct RendererFadeFrame));
	}


bool RendererCrossFade_hold(struct RendererGlApi* gl, struct RendererFadeFrame* fade, struct RendererGlAtomicTarget* composed) {  // the last composed frame, before the new look draws over it
		if (fade->program == 0u || !RendererGlAtomicComposition_allocated(composed) || composed->complete == 0 || composed->width < 1 || composed->height < 1) { return false; }
		RendererGlErrors_clear(gl);
		if (fade->texture == 0u) { gl->gen_textures(1, &fade->texture); }
		if (fade->framebuffer == 0u) { gl->gen_framebuffers(1, &fade->framebuffer); }
		if (fade->texture == 0u || fade->framebuffer == 0u) { return false; }
		if (fade->width != composed->width || fade->height != composed->height) {
			gl->active_texture((unsigned int)RGL_TEXTURE0);
			gl->bind_texture((unsigned int)RGL_TEXTURE_2D, fade->texture);
			gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAX_LEVEL, 0);
			gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MIN_FILTER, RGL_NEAREST);
			gl->texture_parameter((unsigned int)RGL_TEXTURE_2D, (unsigned int)RGL_TEXTURE_MAG_FILTER, RGL_NEAREST);
			RendererGlStateGuard_saveUnpack(gl);
			gl->bind_buffer((unsigned int)RGL_PIXEL_UNPACK_BUFFER, 0);
			gl->texture_image_2d((unsigned int)RGL_TEXTURE_2D, 0, RGL_RGBA8, composed->width, composed->height, 0, (unsigned int)RGL_RGBA, (unsigned int)RGL_UNSIGNED_BYTE, NULL);
			gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, fade->framebuffer);
			gl->framebuffer_texture_2d((unsigned int)RGL_DRAW_FRAMEBUFFER, (unsigned int)RGL_COLOR_ATTACHMENT0, (unsigned int)RGL_TEXTURE_2D, fade->texture, 0);
			if (gl->check_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER) != (unsigned int)RGL_FRAMEBUFFER_COMPLETE) { return false; }
			fade->width = composed->width;
			fade->height = composed->height;
		}
		gl->bind_framebuffer((unsigned int)RGL_READ_FRAMEBUFFER, composed->framebuffer);
		gl->read_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
		gl->bind_framebuffer((unsigned int)RGL_DRAW_FRAMEBUFFER, fade->framebuffer);
		gl->draw_buffer((unsigned int)RGL_COLOR_ATTACHMENT0);
		gl->disable((unsigned int)RGL_SCISSOR_TEST);
		gl->blit_framebuffer(0, 0, fade->width, fade->height, 0, 0, fade->width, fade->height, (unsigned int)RGL_COLOR_BUFFER_BIT, (unsigned int)RGL_NEAREST);
		if (!RendererGlErrors_none(gl)) { return false; }
		fade->started_ms = RendererClock_milliseconds();
		return true;
	}


bool RendererCrossFade_fading(struct RendererFadeFrame* fade) { return fade->started_ms != 0LL; }


void RendererCrossFade_draw(struct RendererGlApi* gl, struct RendererFadeFrame* fade, int width, int height) {  // over the composed frame, into the bound composition target
		if (fade->started_ms == 0LL) { return; }
		long long elapsed = RendererClock_milliseconds() - fade->started_ms;
		if (elapsed >= BTREMU_RENDER_FADE_MS || fade->width != width || fade->height != height) {
			fade->started_ms = 0LL;
			return;
		}
		float alpha = 1.0f - (float)elapsed / (float)BTREMU_RENDER_FADE_MS;
		alpha = alpha * alpha * (3.0f - 2.0f * alpha);  // smoothstep: no visible step at either end
		gl->use_program(fade->program);
		gl->active_texture((unsigned int)RGL_TEXTURE0);
		gl->bind_sampler(0, 0);
		gl->bind_texture((unsigned int)RGL_TEXTURE_2D, fade->texture);
		if (fade->uniform_picture >= 0) { gl->uniform_1i(fade->uniform_picture, 0); }
		if (fade->uniform_alpha >= 0) { gl->uniform_1f(fade->uniform_alpha, alpha); }
		gl->enable((unsigned int)RGL_BLEND);
		gl->blend_function_separate((unsigned int)RGL_SRC_ALPHA, (unsigned int)RGL_ONE_MINUS_SRC_ALPHA, (unsigned int)RGL_ZERO, (unsigned int)RGL_ONE);
		gl->blend_equation_separate((unsigned int)RGL_FUNC_ADD, (unsigned int)RGL_FUNC_ADD);
		gl->draw_arrays((unsigned int)RGL_TRIANGLES, 0, 3);
		gl->disable((unsigned int)RGL_BLEND);
	}


