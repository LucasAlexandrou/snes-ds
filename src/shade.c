/* snes-ds (github.com/LucasAlexandrou/snes-ds), GPL-3.0.
 * Changed in December 2026 from GBA DS (github.com/kyannon/gba-ds, by kyannon and contributors). */
/* The picture's way to the screen; see shade.h.
 *
 * SDL2's renderer has no way to run a shader of our own, so this draws with
 * OpenGL ES 2 directly, on the renderer's own context, between its draws, and
 * puts back every piece of GL state SDL keeps track of. The GL plumbing is
 * GBA DS's upscale.c (GPL-3.0, kyannon and contributors).
 *
 * The sampling is the method of Woohyun Kang's Sharp-Shimmerless shader (CC0):
 * a screen pixel and a game pixel are both rectangles, and a screen pixel gets
 * each game pixel's colour in proportion to the area it covers. Every game
 * pixel then has the same size and brightness wherever it lands, at 2.5x and
 * 2.14x too, with at most one blended screen pixel between two of them.
 * The patterns (grid, scanlines, subpixels) are worked out the same way, as the
 * share of the screen pixel they cover, so they don't beat against the
 * screen's own pixels. One pass, one texture read (three for subpixels). */
#include "shade.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char* const fsHeader =
	"#version 100\n"
	"#ifdef GL_FRAGMENT_PRECISION_HIGH\n"
	"precision highp float;\n"
	"#else\n"
	"precision mediump float;\n"
	"#endif\n"
	"uniform sampler2D tex;\n"
	"uniform vec2 texSize;\n"
	"uniform vec2 outputSize;\n"
	"uniform float strength;\n"
	/* the game pixels [s0, s1) this screen pixel covers, and the place to read
	 * so that the GPU's linear filter mixes the two it lies on by area */
	"vec2 s0, s1, len;\n"
	"void place() {\n"
	"	vec2 inv = texSize / outputSize, p = floor(gl_FragCoord.xy);\n"
	"	s0 = p * inv;\n"
	"	s1 = s0 + inv;\n"
	"	len = inv;\n"
	"}\n"
	"vec3 area() {\n"
	"	vec2 t = floor(s1 - 0.0005);\n"
	"	vec2 w = clamp((s1 - t) / len, 0.0, 1.0);\n"
	"	return texture2D(tex, (t - 0.5 + w) / texSize).rgb;\n"
	"}\n"
	/* how much of [s0, s1) lies in the part of a game pixel from `from` to its end */
	"float upto(float x, float from) { return floor(x) * (1.0 - from) + max(fract(x) - from, 0.0); }\n"
	"float cover(float a, float b, float from) { return (upto(b, from) - upto(a, from)) / (b - a); }\n"
	/* the average over [a, b) of a wave that is 1 between two game pixels and 0 in a pixel's middle */
	"float wave(float a, float b) { return 0.5 + (sin(6.2831853 * b) - sin(6.2831853 * a)) / (12.5663706 * (b - a)); }\n";

/* each shader's main(); NULL: drawn by SDL (nearest or linear) */
static const char* const bodies[SH_COUNT] = {
	[SH_SHARP] = "void main() { place(); gl_FragColor = vec4(area(), 1.0); }\n",
	[SH_GRID] =
		"void main() {\n"
		"	place();\n"
		"	float gx = 1.0 - strength * cover(s0.x, s1.x, 0.7), gy = 1.0 - strength * cover(s0.y, s1.y, 0.7);\n"
		"	gl_FragColor = vec4(area() * gx * gy, 1.0);\n"
		"}\n",
	[SH_SCANLINES] =
		"void main() {\n"
		"	place();\n"
		"	gl_FragColor = vec4(area() * (1.0 - strength * cover(s0.y, s1.y, 0.55)), 1.0);\n"
		"}\n",
	[SH_LCD] =
		"void main() {\n"
		"	place();\n"
		"	float d = max(wave(s0.x, s1.x), wave(s0.y, s1.y));\n"
		"	gl_FragColor = vec4(area() * (1.0 - strength * d), 1.0);\n"
		"}\n",
	/* a third of the game pixel's width for each of red, green and blue: what
	 * the stripes take from one screen pixel they give to its neighbour */
	[SH_SUBPIXEL] =
		"void main() {\n"
		"	place();\n"
		"	float r = 1.0 - cover(s0.x, s1.x, 0.33333), b = cover(s0.x, s1.x, 0.66667);\n"
		"	vec3 stripe = 3.0 * vec3(r, 1.0 - r - b, b);\n"
		"	float gy = 1.0 - strength * 0.6 * cover(s0.y, s1.y, 0.7);\n"
		"	gl_FragColor = vec4(area() * mix(vec3(1.0), stripe, strength) * gy, 1.0);\n"
		"}\n",
	/* a tube's beam: narrower, so with darker gaps, where the picture is dark */
	[SH_CRT] =
		"void main() {\n"
		"	place();\n"
		"	vec3 c = area();\n"
		"	float gap = wave(s0.y, s1.y) * (1.3 - 0.8 * max(c.r, max(c.g, c.b)));\n"
		"	gl_FragColor = vec4(c * (1.0 + 0.25 * strength) * (1.0 - min(strength * 1.4, 1.0) * gap), 1.0);\n"
		"}\n",
};

static const char* const plainVs =
	"attribute vec4 position;\n"
	"void main() { gl_Position = position; }\n";

/* --- the OpenGL ES 2 entry points, from SDL_GL_GetProcAddress (no GL
 * headers or library at build time: SDL has loaded the driver) */
typedef unsigned int GLenum;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLboolean;
typedef char GLchar;
typedef float GLfloat;
typedef ptrdiff_t GLsizeiptr;

#define GL_TRIANGLE_STRIP 0x0005
#define GL_RENDERER 0x1F01
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_VIEWPORT 0x0BA2
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_BINDING_2D 0x8069
#define GL_FLOAT 0x1406
#define GL_ARRAY_BUFFER 0x8892
#define GL_ARRAY_BUFFER_BINDING 0x8894
#define GL_STATIC_DRAW 0x88E4
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_VERTEX_SHADER 0x8B31
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_CURRENT_PROGRAM 0x8B8D
#define GL_FRAMEBUFFER 0x8D40
#define GL_FRAMEBUFFER_BINDING 0x8CA6
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5

#define GLFUNCS(X) \
	X(const unsigned char*, glGetString, (GLenum)) \
	X(void, glGetIntegerv, (GLenum, GLint*)) \
	X(GLboolean, glIsEnabled, (GLenum)) \
	X(void, glEnable, (GLenum)) \
	X(void, glDisable, (GLenum)) \
	X(void, glViewport, (GLint, GLint, GLsizei, GLsizei)) \
	X(GLuint, glCreateShader, (GLenum)) \
	X(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
	X(void, glCompileShader, (GLuint)) \
	X(void, glGetShaderiv, (GLuint, GLenum, GLint*)) \
	X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
	X(void, glDeleteShader, (GLuint)) \
	X(GLuint, glCreateProgram, (void)) \
	X(void, glAttachShader, (GLuint, GLuint)) \
	X(void, glBindAttribLocation, (GLuint, GLuint, const GLchar*)) \
	X(void, glLinkProgram, (GLuint)) \
	X(void, glGetProgramiv, (GLuint, GLenum, GLint*)) \
	X(void, glGetProgramInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
	X(void, glUseProgram, (GLuint)) \
	X(GLint, glGetUniformLocation, (GLuint, const GLchar*)) \
	X(void, glUniform1i, (GLint, GLint)) \
	X(void, glUniform1f, (GLint, GLfloat)) \
	X(void, glUniform2f, (GLint, GLfloat, GLfloat)) \
	X(void, glGenBuffers, (GLsizei, GLuint*)) \
	X(void, glBindBuffer, (GLenum, GLuint)) \
	X(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
	X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
	X(void, glEnableVertexAttribArray, (GLuint)) \
	X(void, glGenFramebuffers, (GLsizei, GLuint*)) \
	X(void, glBindFramebuffer, (GLenum, GLuint)) \
	X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
	X(GLenum, glCheckFramebufferStatus, (GLenum)) \
	X(void, glDrawArrays, (GLenum, GLint, GLsizei))

#define DECL(ret, name, args) ret(SDLCALL* name) args;
static struct {
	GLFUNCS(DECL)
} gl;
#undef DECL

static bool load_gl(void) {
#define LOAD(ret, name, args) \
	if (!(*(void**) &gl.name = SDL_GL_GetProcAddress(#name))) { \
		fprintf(stderr, "shade: no %s\n", #name); \
		return false; \
	}
	GLFUNCS(LOAD)
#undef LOAD
	return true;
}

/* --- what's made per renderer (on BananaOS's two windows, each has its own) */

typedef struct {
	bool tried;
	GLuint prog;
	GLint locTexSize, locOutputSize, locStrength;
} Prog;

typedef struct {
	SDL_Renderer* ren;
	bool tried, ok; /* the context: GL loaded, buffer and framebuffer made */
	GLuint vbo, fbo;
	Prog progs[SH_COUNT];
	SDL_Texture* out[SHADE_SLOTS];
	int outW[SHADE_SLOTS], outH[SHADE_SLOTS];
} Ctx;

static Ctx ctxs[4];
static bool glLoaded, glFailed;

static Ctx* ctx_for(SDL_Renderer* ren) {
	for (int i = 0; i < 4; ++i) {
		if (ctxs[i].ren == ren) return &ctxs[i];
	}
	for (int i = 0; i < 4; ++i) {
		if (!ctxs[i].ren) {
			memset(&ctxs[i], 0, sizeof(ctxs[i]));
			ctxs[i].ren = ren;
			return &ctxs[i];
		}
	}
	return NULL;
}

/* (quiet: the log is kept in *err, for when no version builds) */
static GLuint compile(GLenum type, const char* header, const char* src, char* err, size_t errSize) {
	GLuint sh = gl.glCreateShader(type);
	const char* parts[2] = { header, src };
	gl.glShaderSource(sh, 2, parts, NULL);
	gl.glCompileShader(sh);
	GLint ok = 0;
	gl.glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[768] = "";
		gl.glGetShaderInfoLog(sh, sizeof(log), NULL, log);
		snprintf(err, errSize, "%s shader: %s", type == GL_VERTEX_SHADER ? "vertex" : "fragment", log);
		gl.glDeleteShader(sh);
		return 0;
	}
	return sh;
}

/* Saved and put back around our drawing: what SDL's GLES2 renderer assumes
 * is still as it left it. */
typedef struct {
	GLint prog, fbo, buf, viewport[4];
	GLboolean blend, scissor;
} GlState;

static void save_state(GlState* s) {
	gl.glGetIntegerv(GL_CURRENT_PROGRAM, &s->prog);
	gl.glGetIntegerv(GL_FRAMEBUFFER_BINDING, &s->fbo);
	gl.glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &s->buf);
	gl.glGetIntegerv(GL_VIEWPORT, s->viewport);
	s->blend = gl.glIsEnabled(GL_BLEND);
	s->scissor = gl.glIsEnabled(GL_SCISSOR_TEST);
}

static void restore_state(const GlState* s) {
	gl.glUseProgram((GLuint) s->prog);
	gl.glBindFramebuffer(GL_FRAMEBUFFER, (GLuint) s->fbo);
	gl.glBindBuffer(GL_ARRAY_BUFFER, (GLuint) s->buf);
	gl.glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
	if (s->blend) gl.glEnable(GL_BLEND);
	else gl.glDisable(GL_BLEND);
	if (s->scissor) gl.glEnable(GL_SCISSOR_TEST);
	else gl.glDisable(GL_SCISSOR_TEST);
}

/* the GL name of an SDL texture; leaves it bound (SDL knows) */
static GLuint gl_name(SDL_Texture* t) {
	if (SDL_GL_BindTexture(t, NULL, NULL) != 0) return 0;
	GLint id = 0;
	gl.glGetIntegerv(GL_TEXTURE_BINDING_2D, &id);
	return (GLuint) id;
}

/* Make ren's context current the way SDL does (through a texture of its own),
 * run fn, put SDL's state back. */
static bool with_context(Ctx* c, bool (*fn)(Ctx*, void*), void* arg) {
	SDL_RenderFlush(c->ren);
	SDL_Texture* probe = SDL_CreateTexture(c->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, 1, 1);
	if (!probe || SDL_GL_BindTexture(probe, NULL, NULL) != 0) {
		fprintf(stderr, "shade: no GL context (%s)\n", SDL_GetError());
		if (probe) SDL_DestroyTexture(probe);
		return false;
	}
	GlState st;
	save_state(&st);
	bool ok = fn(c, arg);
	restore_state(&st);
	SDL_GL_UnbindTexture(probe);
	SDL_DestroyTexture(probe);
	return ok;
}

static bool make_context(Ctx* c, void* arg) {
	(void) arg;
	static const GLfloat quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
	gl.glGenBuffers(1, &c->vbo);
	gl.glBindBuffer(GL_ARRAY_BUFFER, c->vbo);
	gl.glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
	gl.glGenFramebuffers(1, &c->fbo);
	const unsigned char* g = gl.glGetString(GL_RENDERER);
	fprintf(stderr, "shade: OpenGL ES 2, GPU %s\n", g ? (const char*) g : "?");
	return c->vbo && c->fbo;
}

/* the program, or 0 (err says why) */
static GLuint build_prog(const char* vsSrc, const char* fsSrc, char* err, size_t errSize) {
	GLuint vs = compile(GL_VERTEX_SHADER, "#version 100\n", vsSrc, err, errSize);
	GLuint fs = vs ? compile(GL_FRAGMENT_SHADER, fsHeader, fsSrc, err, errSize) : 0;
	GLuint prog = 0;
	if (vs && fs) {
		prog = gl.glCreateProgram();
		gl.glAttachShader(prog, vs);
		gl.glAttachShader(prog, fs);
		gl.glBindAttribLocation(prog, 0, "position"); /* SDL's position attribute, always enabled */
		gl.glLinkProgram(prog);
		GLint linked = 0;
		gl.glGetProgramiv(prog, GL_LINK_STATUS, &linked);
		if (!linked) {
			char log[768] = "";
			gl.glGetProgramInfoLog(prog, sizeof(log), NULL, log);
			snprintf(err, errSize, "link: %s", log);
			prog = 0;
		}
	}
	if (vs) gl.glDeleteShader(vs);
	if (fs) gl.glDeleteShader(fs);
	return prog;
}

static bool make_prog(Ctx* c, void* arg) {
	int sh = *(int*) arg;
	Prog* pr = &c->progs[sh];
	char err[800] = "";
	pr->prog = build_prog(plainVs, bodies[sh], err, sizeof(err));
	if (!pr->prog) {
		fprintf(stderr, "shade: %s didn't build: %s\n", shaderNames[sh], err);
		return false;
	}
	gl.glUseProgram(pr->prog);
	gl.glUniform1i(gl.glGetUniformLocation(pr->prog, "tex"), 0);
	pr->locTexSize = gl.glGetUniformLocation(pr->prog, "texSize");
	pr->locOutputSize = gl.glGetUniformLocation(pr->prog, "outputSize");
	pr->locStrength = gl.glGetUniformLocation(pr->prog, "strength");
	return true;
}

/* ren's context, made the first time (an OpenGL ES 2 renderer only) */
static Ctx* ready_ctx(SDL_Renderer* ren) {
	Ctx* c = ctx_for(ren);
	if (!c) return NULL;
	if (!c->tried) {
		c->tried = true;
		SDL_RendererInfo ri;
		if (SDL_GetRendererInfo(ren, &ri) != 0 || strcmp(ri.name, "opengles2")) {
			fprintf(stderr, "shade: no shaders on this renderer\n");
		} else {
			if (!glLoaded && !glFailed) {
				glLoaded = load_gl();
				glFailed = !glLoaded;
			}
			c->ok = glLoaded && with_context(c, make_context, NULL);
		}
	}
	return c->ok ? c : NULL;
}

bool shade_ready(SDL_Renderer* ren) {
	return ready_ctx(ren) != NULL;
}

/* the slot's target, made when its size changes */
static SDL_Texture* out_tex(Ctx* c, int slot, int w, int h) {
	SDL_Texture** t = &c->out[slot];
	if (*t && c->outW[slot] == w && c->outH[slot] == h) return *t;
	if (*t) SDL_DestroyTexture(*t);
	*t = SDL_CreateTexture(c->ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h);
	c->outW[slot] = w, c->outH[slot] = h;
	if (*t) {
		SDL_SetTextureBlendMode(*t, SDL_BLENDMODE_NONE);
		SDL_SetTextureScaleMode(*t, SDL_ScaleModeNearest);
	}
	return *t;
}

SDL_Texture* shade_run(SDL_Renderer* ren, SDL_Texture* src, int w, int h, int dw, int dh, int shader, int strength, int slot) {
	if (shader < 0 || shader >= SH_COUNT || !bodies[shader] || dw < w || dh < h) return NULL;
	Ctx* c = ready_ctx(ren);
	if (!c) return NULL;
	Prog* pr = &c->progs[shader];
	if (!pr->tried) {
		pr->tried = true;
		with_context(c, make_prog, &shader);
	}
	if (!pr->prog) return NULL;
	if (slot < 0 || slot >= SHADE_SLOTS) slot = 0;
	SDL_Texture* out = out_tex(c, slot, dw, dh);
	GLuint name = out ? gl_name(out) : 0; /* (makes the renderer's context current) */
	if (!name) return NULL;
	SDL_SetTextureScaleMode(src, SDL_ScaleModeLinear);
	SDL_RenderFlush(ren);
	if (!gl_name(src)) {
		SDL_GL_UnbindTexture(src);
		return NULL;
	}
	GlState st;
	save_state(&st);
	gl.glUseProgram(pr->prog);
	gl.glDisable(GL_BLEND);
	gl.glDisable(GL_SCISSOR_TEST);
	gl.glBindBuffer(GL_ARRAY_BUFFER, c->vbo);
	gl.glEnableVertexAttribArray(0);
	gl.glVertexAttribPointer(0, 2, GL_FLOAT, 0, 0, NULL);
	gl.glBindFramebuffer(GL_FRAMEBUFFER, c->fbo);
	gl.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, name, 0);
	bool ok = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	if (ok) {
		gl.glViewport(0, 0, dw, dh);
		if (pr->locTexSize >= 0) gl.glUniform2f(pr->locTexSize, (GLfloat) w, (GLfloat) h);
		if (pr->locOutputSize >= 0) gl.glUniform2f(pr->locOutputSize, (GLfloat) dw, (GLfloat) dh);
		if (pr->locStrength >= 0) gl.glUniform1f(pr->locStrength, (GLfloat) strength / 100);
		gl.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	}
	restore_state(&st);
	SDL_GL_UnbindTexture(src); /* SDL binds its next texture again */
	return ok ? out : NULL;
}

void shade_forget(SDL_Renderer* ren) {
	for (int i = 0; i < 4; ++i) {
		/* (the textures and GL objects go with the renderer) */
		if (ctxs[i].ren == ren) memset(&ctxs[i], 0, sizeof(ctxs[i]));
	}
}
