/* OpenGL renderer (GL 3.3 core) for the DS 3D engine, plus the final
 * composition of 3D with the 2D layers and presentation.
 *
 *  - The geometry engine (gpu3d.c) hands over each frame's polygons, already
 *    clipped and in drawing order; they are drawn at `scale` x the DS
 *    resolution into a framebuffer with color (premultiplied alpha),
 *    attributes (polygon id, fog, edge flags) and depth.
 *  - Textures are decoded once and cached; a texture is re-decoded only when
 *    the bytes it is made from (texels, palette) change.
 *  - A post pass applies edge marking and fog.
 *  - The 2D engines still run on the CPU at 256x192. For engine A they mark
 *    where the 3D layer shows and how it blends (gpu2d.c); the composition
 *    pass samples the high-resolution 3D there.
 * Everything is loaded through SDL_GL_GetProcAddress (no link-time GL). */
#include "SDL.h"
#include "SDL_opengl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nds.h"
#include "gpu3d.h"
#include "gl_render.h"
#include "text_hd.h"
#include "text_hd_glyphs.h"
#include "smooth3d.h"
#include "place.h"
#include "pivot.h"
void gpu3d_texel(uint32_t param, uint32_t pal, int s, int t, uint16_t* color, uint8_t* alpha);

/* ---------------------------------------------------------------- GL functions */
#define GL_FUNCS(X) \
    X(const GLubyte*, glGetString, (GLenum)) \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei)) \
    X(void, glClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glClear, (GLbitfield)) \
    X(void, glClearBufferfv, (GLenum, GLint, const GLfloat*)) \
    X(void, glClearBufferfi, (GLenum, GLint, GLfloat, GLint)) \
    X(void, glStencilFunc, (GLenum, GLint, GLuint)) \
    X(void, glStencilOp, (GLenum, GLenum, GLenum)) \
    X(void, glStencilMask, (GLuint)) \
    X(void, glClearBufferiv, (GLenum, GLint, const GLint*)) \
    X(void, glGetIntegerv, (GLenum, GLint*)) \
    X(void, glEnable, (GLenum)) \
    X(void, glDisable, (GLenum)) \
    X(void, glEnablei, (GLenum, GLuint)) \
    X(void, glDisablei, (GLenum, GLuint)) \
    X(void, glBlendFuncSeparate, (GLenum, GLenum, GLenum, GLenum)) \
    X(void, glBlendEquationSeparate, (GLenum, GLenum)) \
    X(void, glDepthFunc, (GLenum)) \
    X(void, glDepthMask, (GLboolean)) \
    X(void, glColorMaski, (GLuint, GLboolean, GLboolean, GLboolean, GLboolean)) \
    X(void, glGenTextures, (GLsizei, GLuint*)) \
    X(void, glDeleteTextures, (GLsizei, const GLuint*)) \
    X(void, glBindTexture, (GLenum, GLuint)) \
    X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*)) \
    X(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void*)) \
    X(void, glTexParameteri, (GLenum, GLenum, GLint)) \
    X(void, glGenerateMipmap, (GLenum)) \
    X(void, glActiveTexture, (GLenum)) \
    X(void, glPixelStorei, (GLenum, GLint)) \
    X(void, glGenFramebuffers, (GLsizei, GLuint*)) \
    X(void, glDeleteFramebuffers, (GLsizei, const GLuint*)) \
    X(void, glBindFramebuffer, (GLenum, GLuint)) \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(GLenum, glCheckFramebufferStatus, (GLenum)) \
    X(void, glDrawBuffers, (GLsizei, const GLenum*)) \
    X(void, glReadBuffer, (GLenum)) \
    X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*)) \
    X(GLuint, glCreateShader, (GLenum)) \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar* const*, const GLint*)) \
    X(void, glCompileShader, (GLuint)) \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint*)) \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei*, GLchar*)) \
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
    X(void, glUniform4i, (GLint, GLint, GLint, GLint, GLint)) \
    X(void, glUniform2f, (GLint, GLfloat, GLfloat)) \
    X(void, glUniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, glUniform1fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, glUniform3fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, glUniform4fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, glUniform2fv, (GLint, GLsizei, const GLfloat*)) \
    X(void, glGenVertexArrays, (GLsizei, GLuint*)) \
    X(void, glBindVertexArray, (GLuint)) \
    X(void, glGenBuffers, (GLsizei, GLuint*)) \
    X(void, glBindBuffer, (GLenum, GLuint)) \
    X(void, glBufferData, (GLenum, GLsizeiptr, const void*, GLenum)) \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void*)) \
    X(void, glEnableVertexAttribArray, (GLuint)) \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei)) \
    X(void, glGenSamplers, (GLsizei, GLuint*)) \
    X(void, glSamplerParameteri, (GLuint, GLenum, GLint)) \
    X(void, glBindSampler, (GLuint, GLuint)) \
    X(void, glLineWidth, (GLfloat)) \
    X(GLenum, glGetError, (void)) \
    X(void, glFinish, (void))

#define X(ret, name, args) static ret (APIENTRY* p_##name) args;
GL_FUNCS(X)
#undef X

/* (OpenGL ES 3.1 has glEnablei and the like as extensions, under these names) */
static void* gl_proc(const char* name) {
    void* p = SDL_GL_GetProcAddress(name);
    static const char* const END[] = { "OES", "EXT" };
    for (int i = 0; i < 2 && !p; i++) { char t[64]; snprintf(t, sizeof t, "%s%s", name, END[i]); p = SDL_GL_GetProcAddress(t); }
    return p;
}
static int load_gl(void) {
#define X(ret, name, args) p_##name = (ret (APIENTRY*) args)gl_proc(#name); if (!p_##name) { fprintf(stderr, "GL: missing %s\n", #name); return 0; }
    GL_FUNCS(X)
#undef X
    return 1;
}
/* Where a uniform is: asked once per program and name (the names are all literals), not hundreds of times a picture. */
static GLint uniform_at(GLuint prog, const char* name) {
    static struct { const char* name; GLuint prog; GLint at; } seen[1024];
    unsigned h = (unsigned)(((uintptr_t)name >> 1) * 31 + prog * 977u) & 1023;
    for (int i = 0; i < 1024; i++, h = (h + 1) & 1023) {
        if (seen[h].name == name && seen[h].prog == prog) return seen[h].at;
        if (!seen[h].name) { seen[h].name = name; seen[h].prog = prog; return seen[h].at = p_glGetUniformLocation(prog, name); }
    }
    return p_glGetUniformLocation(prog, name);
}

/* What the graphics chip itself needs for a picture (its own clock, where it has one): g_gl_gpu_ms, below 0 if not known. */
float g_gl_gpu_ms = -1;
static struct { int ok; void (APIENTRY* gen)(GLsizei, GLuint*); void (APIENTRY* begin)(GLenum, GLuint); void (APIENTRY* end)(GLenum);
                void (APIENTRY* get)(GLuint, GLenum, GLuint*); GLuint q[2][8]; uint8_t out[2][8]; int at[2], open; float ms[2]; } gt;
static void gpu_clock_init(void) {
    if (!SDL_GL_ExtensionSupported("GL_EXT_disjoint_timer_query") && !SDL_GL_ExtensionSupported("GL_ARB_timer_query")) return;
    gt.gen = (void (APIENTRY*)(GLsizei, GLuint*))gl_proc("glGenQueries"); gt.begin = (void (APIENTRY*)(GLenum, GLuint))gl_proc("glBeginQuery");
    gt.end = (void (APIENTRY*)(GLenum))gl_proc("glEndQuery"); gt.get = (void (APIENTRY*)(GLuint, GLenum, GLuint*))gl_proc("glGetQueryObjectuiv");
    if (!gt.gen || !gt.begin || !gt.end || !gt.get) return;
    gt.gen(16, gt.q[0]); gt.ok = p_glGetError() == GL_NO_ERROR; gt.open = -1;
}
#define GL_TIME_ELAPSED_ 0x88BF
static void gpu_clock(int what) {                               /* 0: the 3D, 1: putting it on the screen; -1: done */
    if (!gt.ok) return;
    if (gt.open >= 0) { gt.end(GL_TIME_ELAPSED_); gt.out[gt.open][gt.at[gt.open]] = 1; gt.at[gt.open] = (gt.at[gt.open] + 1) & 7; gt.open = -1; }
    if (what < 0) return;
    for (int i = 0; i < 8; i++) {                               /* (the oldest first; never waits for one) */
        int k = (gt.at[what] + i) & 7; GLuint done = 0, ns = 0;
        if (!gt.out[what][k]) continue;
        gt.get(gt.q[what][k], 0x8867 /* available */, &done); if (!done) break;
        gt.get(gt.q[what][k], 0x8866 /* result */, &ns); gt.out[what][k] = 0; gt.ms[what] = (float)ns / 1e6f; g_gl_gpu_ms = gt.ms[0] + gt.ms[1];
    }
    if (gt.out[what][gt.at[what]]) return;                      /* all under way */
    gt.begin(GL_TIME_ELAPSED_, gt.q[what][gt.at[what]]); gt.open = what;
}
/* A picture about to be drawn over whole: a phone's chip then needn't fetch the old one first. */
static void (APIENTRY* p_invalidate)(GLenum, GLsizei, const GLenum*);
static void drawn_over(int n) { static const GLenum A[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 }; if (p_invalidate) p_invalidate(GL_FRAMEBUFFER, n, A); }

#define VTX_FLOATS 18                    /* floats per vertex sent to the GPU */

/* ---------------------------------------------------------------- shaders */
static const char* VS_POLY =
    "#version 330 core\n"
    "in vec4 a_pos; in vec4 a_color; in vec2 a_tex; in vec4 a_attr; in vec4 a_edge;\n"
    "out vec4 v_color; out vec2 v_tex; flat out vec4 v_attr; SCREEN_LINEAR out vec3 v_bary; flat out int v_ext;\n"
    "uniform vec2 u_texsize;\n"
    "void main() { gl_Position = a_pos; v_color = a_color; v_tex = a_tex / u_texsize; v_attr = a_attr;\n"
    "  v_bary = a_edge.xyz * SL_OUT; v_ext = int(a_edge.w + 0.5); }\n";

/* DS pixel pipeline, in 5-bit color steps like the hardware. */
static const char* FS_POLY =
    "#version 330 core\n"
    "in vec4 v_color; in vec2 v_tex; flat in vec4 v_attr; SCREEN_LINEAR in vec3 v_bary; flat in int v_ext;\n"
    "layout(location = 0) out vec4 o_color;\n"
    "layout(location = 1) out vec4 o_attr;\n"
    "uniform sampler2D u_tex; uniform sampler2D u_texn; uniform int u_softa; uniform vec2 u_texsize;\n"
    "uniform int u_highlight; uniform int u_alphatest; uniform float u_aref; uniform int u_wbuf; uniform float u_edgew;\n"
    "uniform int u_part; uniform int u_scene;\n"
    "uniform int u_cuts; uniform vec4 u_cut;\n"       /* see-through: this polygon may be cut away before the hero: his place, how far round it, his distance */
    "uniform int u_sharpa;\n"                    /* smooth textures: a texture whose texels are see-through or not (no alpha levels): cut at half */                       /* 0 every pixel; 1 only solid ones (alpha 31); 2 only see-through ones */
    "uniform vec3 u_toon[32];\n"
    "uniform int u_toonsoft; uniform vec3 u_toons[32];\n"   /* smooth shading: the toon table blurred, read between its entries */
    "void main() {\n"
    "  if (u_cuts == 2 && 1.0 / gl_FragCoord.w >= u_cut.w) discard;\n"      /* 2: only what is cut away, far behind it all: it stays where there is nothing behind */
    "  if (u_cuts != 0 && 1.0 / gl_FragCoord.w < u_cut.w) { vec2 q = gl_FragCoord.xy - u_cut.xy; float r = length(vec2(q.x, q.y * 0.86)) / u_cut.z;\n"
    "    ivec2 g = ivec2(gl_FragCoord.xy) & 3; if ((r < 0.72 + 0.28 * (float((g.x * 5 + g.y * 9 + g.x * g.y * 2) & 15) + 0.5) / 16.0) == (u_cuts == 1)) discard; }\n"
    /* distance (in pixels) to each of the triangle's edges that is also an edge of
     * the DS polygon: pixels within one DS pixel of one are edge-marking candidates */
    "  vec3 bary = v_bary * SL_IN, gx = dFdx(bary), gy = dFdy(bary);\n"
    "  vec3 dist = bary / max(sqrt(gx * gx + gy * gy), vec3(1e-6));\n"
    "  float eflag = 0.0;\n"
    "  for (int k = 0; k < 3; k++) if (((v_ext >> k) & 1) != 0 && dist[k] < u_edgew) eflag = 1.0;\n"
    "  ivec3 vc = ivec3(clamp(floor(v_color.rgb + 0.5), 0.0, 31.0));\n"
    "  int pa = int(v_color.a + 0.5);\n"
    "  int mode = int(v_attr.x + 0.5); bool textured = v_attr.y > 0.5;\n"
    "  if (mode == 2) { ivec3 t = ivec3(u_toon[vc.r] * 31.0 + 0.5);\n"
    "    if (u_toonsoft != 0 && u_highlight == 0) { float r = clamp(v_color.r, 0.0, 31.0); int i0 = int(floor(r)); int i1 = min(i0 + 1, 31);\n"
    "      t = ivec3(mix(u_toons[i0], u_toons[i1], r - float(i0)) * 31.0 + 0.5); }\n"
    "    if (u_highlight == 0) vc = t; else vc = ivec3(vc.r); }\n"
    "  ivec3 c = vc; int a = pa;\n"
    "  if (textured) {\n"
    "    vec4 t = texture(u_tex, v_tex);\n"
    "    if (u_sharpa != 0) t.a = t.a >= 0.5 ? 1.0 : 0.0;\n"
    /* alpha levels drawn smooth: the four texels around the pixel (the sharp sampler wraps them as
     * the DS would), each colour weighted by its alpha, so a nearly invisible texel adds almost
     * nothing; with the alpha test on, a texel it hides counts as invisible (v34.2) */
    "    if (u_softa != 0) {\n"
    "      vec2 p = v_tex * u_texsize - 0.5, f = fract(p), b = (floor(p) + 0.5) / u_texsize, d = 1.0 / u_texsize;\n"
    "      vec4 q[4]; q[0] = texture(u_texn, b); q[1] = texture(u_texn, b + vec2(d.x, 0.0));\n"
    "      q[2] = texture(u_texn, b + vec2(0.0, d.y)); q[3] = texture(u_texn, b + d);\n"
    "      float w[4]; w[0] = (1.0 - f.x) * (1.0 - f.y); w[1] = f.x * (1.0 - f.y); w[2] = (1.0 - f.x) * f.y; w[3] = f.x * f.y;\n"
    "      vec3 rgb = vec3(0.0); float al = 0.0;\n"
    "      for (int k = 0; k < 4; k++) { float qa = q[k].a; if (u_alphatest != 0 && qa * 31.0 <= u_aref + 0.5) qa = 0.0;\n"
    "        rgb += q[k].rgb * qa * w[k]; al += qa * w[k]; }\n"
    "      t = vec4(al > 0.0 ? rgb / al : q[0].rgb, al);\n"
    /* and only where the DS draws: a pixel whose own texel is invisible (or hidden by the alpha test)
     * stays undrawn, or the fog and the outlines turn the smoothed fringe into bright rims */
    "      vec4 n = texture(u_texn, v_tex); if (n.a == 0.0 || (u_alphatest != 0 && n.a * 31.0 <= u_aref + 0.5)) discard;\n"
    "      t.a = max(t.a, n.a); }\n"                 /* (and never fainter than the DS's own texel: a fainter fringe takes the fog's colour) */
    "    ivec3 tc = ivec3(t.rgb * 31.0 + 0.5); int ta = int(t.a * 31.0 + 0.5);\n"
    "    if (mode == 1) { c = (tc * ta + vc * (31 - ta)) / 31; a = pa; }\n"
    "    else { c = ((tc + 1) * (vc + 1) - 1) >> 5; a = ((ta + 1) * (pa + 1) - 1) >> 5; }\n"
    "  }\n"
    "  if (mode == 2 && u_highlight != 0) { ivec3 t = ivec3(u_toon[int(v_color.r + 0.5)] * 31.0 + 0.5); c = min(c + t, ivec3(31)); }\n"
    "  if (a == 0) discard;\n"
    "  if (u_alphatest != 0 && float(a) <= u_aref) discard;\n"
    "  if ((u_part == 1 && a < 31) || (u_part == 2 && a >= 31)) discard;\n"
    "  float fa = a >= 31 ? 1.0 : float(a) / 31.0;\n"
    "  o_color = vec4(vec3(c) / 31.0, fa);\n"                  /* straight colour and alpha, like the DS's buffer */
    "  o_attr = vec4(v_attr.z, v_attr.w, eflag, u_scene == 6 ? 0.94 : float(u_scene) * 0.2);\n"   /* alpha: over half: something is here; 1 scenery, 0.94 water, 0.8 a cel-shaded model, 0.6 flat (FS_AO) */
    "  gl_FragDepth = u_wbuf != 0 ? clamp((1.0 / gl_FragCoord.w) / 4096.0, 0.0, 1.0) : gl_FragCoord.z;\n"
    "  if (u_cuts == 2) gl_FragDepth = 0.99998 + gl_FragDepth * 5e-6;\n"
    "}\n";

static const char* VS_QUAD =
    "#version 330 core\n"
    "in vec2 a_pos; out vec2 v_uv;\n"
    "uniform vec4 u_rect;\n"                         /* x, y, w, h in NDC */
    "uniform vec4 u_uv;\n"                           /* texture offset, scale */
    "void main() { v_uv = u_uv.xy + a_pos * u_uv.zw; gl_Position = vec4(u_rect.xy + a_pos * u_rect.zw, 0.0, 1.0); }\n";

/* Edge marking and fog on the finished 3D frame. */
static const char* FS_POST =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color;\n"
    "uniform sampler2D u_color; uniform sampler2D u_attr; uniform sampler2D u_depth;\n"
    "uniform int u_edge; uniform vec3 u_edgecol[8]; uniform int u_scale; uniform int u_aa;\n"
    "uniform float u_ow;\n"                       /* outline width in pixels of this picture; 0: the DS's own rule */
    "uniform int u_fog; uniform int u_fog_alpha_only; uniform vec4 u_fogcol; uniform float u_fogtab[32];\n"
    "uniform int u_fogoff; uniform int u_fogshift; uniform int u_wbuf;\n"
    "uniform sampler2D u_ao; uniform int u_shade, u_div; uniform float u_hd, u_bright, u_most;\n"
    "uniform vec3 u_cshade, u_clit, u_cbeam; uniform vec4 u_how; uniform int u_inside; uniform sampler2D u_lamps; uniform float u_lampk;\n"   /* how: the shadows' depth, the relief's, and where it is lit from (x) */
    "void main() {\n"
    "  ivec2 p = ivec2(gl_FragCoord.xy);\n"
    "  vec4 c = texelFetch(u_color, p, 0); vec4 at = texelFetch(u_attr, p, 0);\n"
    /* scenery shading: the 4x4 pattern averaged away, without reaching over to something nearer or farther */
    "  if (u_shade != 0 && at.a > (u_hd > 0.0 ? 0.7 : 0.9)) {\n"
    "    ivec2 hs = textureSize(u_ao, 0), fs = textureSize(u_depth, 0); float d0 = texelFetch(u_depth, p, 0).r, w = 0.0; vec4 s = vec4(0.0); vec3 fire = vec3(0.0);\n"
    "    float slope = fwidth(d0) * float(3 * u_div) + 1e-6 + (1.0 - d0) * (u_wbuf != 0 ? 0.0 : 0.02) + (u_wbuf != 0 ? d0 * 0.02 : 0.0);\n"
    "    vec2 at2 = vec2(p) / float(u_div); ivec2 h = ivec2(floor(at2)); vec2 fr = at2 - vec2(h);\n"   /* (its pixel q is this picture's q * u_div) */
    "    for (int i = 0; i < 4; i++) { ivec2 o = ivec2(i & 1, i >> 1), q = min(h + o, hs - 1); vec2 g = mix(1.0 - fr, fr, vec2(o));\n"
    "      float k = g.x * g.y * (max(1.0 - abs(texelFetch(u_depth, min(q * u_div, fs - 1), 0).r - d0) / slope, 0.0) + 1e-3);\n"
    "      s += texelFetch(u_ao, q, 0) * k; fire += texelFetch(u_lamps, q, 0).rgb * k; w += k; }\n"
    "    if (w < 1e-6) { s = texelFetch(u_ao, h, 0); fire = texelFetch(u_lamps, h, 0).rgb; w = 1.0; }\n"
    "    s /= w; float me = at.a > 0.9 ? 1.0 : 0.45;\n"
    "    c.rgb *= mix(1.0, s.r, me);\n"
    "    vec3 raw = c.rgb;\n"
    "    if (u_hd > 0.0) {\n"
    /* the HD-2D look's sun: warm where it reaches, cool where not; and the textures in relief, lit from the same side */
    "      float lit = clamp(s.b * 2.0 - 1.0, 0.0, 1.0); lit = smoothstep(-0.05, 0.7, lit) * mix(1.0, s.g, u_how.x);\n"
    "      if (u_inside != 0) lit = s.b * mix(0.45, 1.0, s.g);\n"
    "      vec3 sun = mix(u_cshade, u_clit, lit);\n"
    "      float own = dot(c.rgb, vec3(0.299, 0.587, 0.114)); sun = mix(sun, max(sun, vec3(1.0)), smoothstep(0.78, 0.92, own) * (1.0 - u_bright));\n"   /* what is nearly white glows by itself: lit windows, lamps */
    "      c.rgb *= mix(vec3(1.0), sun, u_hd * me);\n"
    "      if (at.a > 0.97) { ivec2 q = clamp(p + ivec2(u_how.z < 0.0 ? -1 : u_how.z > 0.0 ? 1 : 0, 1) * max(u_scale * 5 / 8, 1), ivec2(0), fs - 1);\n"
    "        if (texelFetch(u_attr, q, 0).a > 0.9 && abs(texelFetch(u_depth, q, 0).r - d0) < slope * 2.0) {\n"
    "          vec3 l3 = vec3(0.299, 0.587, 0.114); float up = dot(texelFetch(u_color, p, 0).rgb - texelFetch(u_color, q, 0).rgb, l3);\n"
    "          c.rgb *= 1.0 + clamp(up * 1.3, -0.22, 0.22) * u_hd * u_how.y; } }\n"
    "      vec3 lamp = raw * fire * (2.0 / w) * u_lampk * (at.a > 0.9 ? 1.0 : 0.8); lamp *= 1.0 - smoothstep(0.62, 0.85, dot(raw, vec3(0.299, 0.587, 0.114)));\n"
    "      float lm = max(lamp.r, max(lamp.g, lamp.b)); if (lm > 0.002) { c.rgb += lamp / (1.0 + lm * 0.6); float top = max(c.r, max(c.g, c.b)); if (top > 0.72) c.rgb *= (0.72 + 0.23 * (1.0 - exp(-(top - 0.72) * 2.5))) / top; }\n"   /* lamps and fires, on top */
    "      c.rgb += u_cbeam * s.a * (u_inside != 0 ? 0.20 : 1.0) * u_hd * (1.0 - c.rgb * 0.7);\n"
    /* no light burns a surface out: near white it only comes closer to white, in its own colour */
    "      float t0 = max(raw.r, max(raw.g, raw.b)), t1 = max(c.r, max(c.g, c.b)), knee = 0.80;\n"
/* ...and however much light comes together, a surface only gets so much brighter than it is painted (u_most) */
    "      float cap = 1.0 - pow(1.0 - min(t0, 0.999), u_most), soft0 = cap * 0.75;\n"
    "      if (t1 > soft0) { float t3 = soft0 + (cap - soft0) * (1.0 - exp(-(t1 - soft0) / (cap - soft0 + 1e-4))); c.rgb *= t3 / t1; t1 = t3; }\n"
    "      if (t1 > knee) { float t2 = knee + 0.19 * (1.0 - exp(-(t1 - knee) / 0.30)); c.rgb *= max(t2, min(t0, t1)) / t1; }\n"
    "      c.rgb = min(c.rgb, vec3(1.0));\n"
    "    }\n"
    "  }\n"
    /* Above 1x: an even line u_ow pixels wide inside the silhouette of every
     * object (where a nearby pixel belongs to another polygon id and lies
     * behind), fading out over its last pixel, so it doesn't follow the
     * polygons' corners in steps and notches. Only near a polygon's own edge
     * (the edge flag, in a band a little wider than the line), like the DS:
     * the see-through parts of a texture (fire, sprites, letters) get none. */
    "  if (u_edge != 0 && u_ow > 0.0 && at.b > 0.5 && at.a > 0.5) {\n"
    "    float id = at.r; float d = texelFetch(u_depth, p, 0).r;\n"
    "    ivec2 sz = textureSize(u_color, 0);\n"
    "    int R = int(ceil(u_ow)) + 1; float best = 1e9;\n"
    "    for (int y = -R; y <= R; y++) for (int x = -R; x <= R; x++) {\n"
    "      float dist = length(vec2(x, y));\n"
    "      if ((x == 0 && y == 0) || dist >= best || dist > float(R)) continue;\n"
    "      ivec2 q = p + ivec2(x, y);\n"
    "      if (q.x < 0 || q.y < 0 || q.x >= sz.x || q.y >= sz.y) continue;\n"
    "      vec4 an = texelFetch(u_attr, q, 0);\n"
    "      if (abs(an.r - id) > 0.004 && d < texelFetch(u_depth, q, 0).r) best = dist;\n"
    "    }\n"
    "    float k = clamp(u_ow + 0.5 - best, 0.0, 1.0);\n"
    "    if (k > 0.0) { int i = int(id * 63.0 + 0.5) >> 3; c = vec4(mix(c.rgb, u_edgecol[i], k), c.a); }\n"
    "  } else\n"
    "  if (u_edge != 0 && at.b > 0.5 && at.a > 0.5) {\n"
    "    float id = at.r; float d = texelFetch(u_depth, p, 0).r;\n"
    "    ivec2 sz = textureSize(u_color, 0);\n"
    "    ivec2 o[4] = ivec2[4](ivec2(-u_scale, 0), ivec2(u_scale, 0), ivec2(0, -u_scale), ivec2(0, u_scale));\n"
    "    for (int k = 0; k < 4; k++) {\n"
    "      ivec2 q = p + o[k];\n"
    "      if (q.x < 0 || q.y < 0 || q.x >= sz.x || q.y >= sz.y) continue;\n"
    "      vec4 an = texelFetch(u_attr, q, 0);\n"
    "      if (abs(an.r - id) > 0.004 && d < texelFetch(u_depth, q, 0).r) { int i = int(id * 63.0 + 0.5) >> 3;\n"
    /* with anti-aliasing on, the DS blends a marked edge half and half with what is behind it
     * (the soft outlines of DQIX's characters); the farther neighbour stands in for that */
    "        if (u_aa != 0) { vec4 b = texelFetch(u_color, q, 0); c = vec4(b.a > 0.0 ? mix(b.rgb, u_edgecol[i], 17.0 / 32.0) : u_edgecol[i], b.a > 0.0 ? max(c.a, b.a) : c.a); }\n"
    "        else c = vec4(u_edgecol[i], c.a);\n"
    "        break; }\n"
    "    }\n"
    "  }\n"
    "  if (u_fog != 0 && at.g > 0.5) {\n"
    "    float d = texelFetch(u_depth, p, 0).r;\n"
    "    int z15 = u_wbuf != 0 ? int(d * 4096.0 * 4096.0) >> 9 : int(d * 16777215.0) >> 9;\n"
    "    int step = 0x400 >> u_fogshift; float dens;\n"
    "    if (step <= 0) dens = u_fogtab[31];\n"
    "    else { int i = (z15 - u_fogoff) / step;\n"
    /* like the DS: step i blends table entries i-1 and i (entry -1 = entry 0) */
    "      if (z15 - u_fogoff < 0) dens = u_fogtab[0]; else if (i >= 32) dens = u_fogtab[31];\n"
    "      else { float f = float((z15 - u_fogoff) - i * step) / float(step); dens = mix(u_fogtab[max(i - 1, 0)], u_fogtab[i], f); } }\n"
    "    if (dens >= 127.0) dens = 128.0; dens /= 128.0;\n"
    "    float a = c.a; vec3 rgb = c.rgb;\n"
    "    if (u_fog_alpha_only == 0) rgb = mix(rgb, u_fogcol.rgb, dens);\n"
    "    a = mix(a, u_fogcol.a, dens);\n"
    "    c = vec4(rgb, a);\n"
    "  }\n"
    "  o_color = c;\n"
    "}\n";

/* Scenery shading and the HD-2D look (Enhanced; Graphics): the DS's scenery has no light of its own, so it looks flat. From
 * the finished depth alone, at half the size: r how open a place is (corners and the ground under things are not: ambient
 * occlusion), g whether the sun reaches it (a short walk towards the sun), b how much the surface faces the sun. The post
 * pass blurs it and puts it under the fog and the outlines. All its lengths are a fixed part of the picture.
 * The attributes' alpha says what a pixel is: 1 scenery, 0.8 a cel-shaded model, 0.6 flat (windows, pictures), 0 nothing. */
/* The light's 4x4 pattern averaged away (at its own, smaller size), without reaching over to something nearer or farther. */
static const char* FS_AOB =
    "#version 330 core\n"
    "in vec2 v_uv; layout(location = 0) out vec4 o_color; layout(location = 1) out vec4 o_lamp;\n"
    "uniform sampler2D u_ao; uniform sampler2D u_lamps; uniform sampler2D u_depth; uniform int u_wbuf, u_div, u_lit;\n"
    "void main() {\n"
    "  ivec2 p = ivec2(gl_FragCoord.xy), hs = textureSize(u_ao, 0) - 1, fs = textureSize(u_depth, 0) - 1; float d0 = texelFetch(u_depth, min(p * u_div, fs), 0).r, w = 0.0;\n"
    "  o_color = vec4(1.0, 1.0, 0.75, 0.0); o_lamp = vec4(0.0); if (d0 >= 0.99999) return;\n"
    "  float dx = min(abs(texelFetch(u_depth, min((p + ivec2(1, 0)) * u_div, fs), 0).r - d0), abs(d0 - texelFetch(u_depth, max(p - ivec2(1, 0), ivec2(0)) * u_div, 0).r));\n"
    "  float dy = min(abs(texelFetch(u_depth, min((p + ivec2(0, 1)) * u_div, fs), 0).r - d0), abs(d0 - texelFetch(u_depth, max(p - ivec2(0, 1), ivec2(0)) * u_div, 0).r));\n"
    "  float slope = (dx + dy) * 3.0 + 1e-6 + (1.0 - d0) * (u_wbuf != 0 ? 0.0 : 0.02) + (u_wbuf != 0 ? d0 * 0.02 : 0.0); vec4 s = vec4(0.0); vec3 fire = vec3(0.0);\n"
    "  for (int y = -2; y < 2; y++) for (int x = -2; x < 2; x++) {\n"
    "    ivec2 q = clamp(p + ivec2(x, y), ivec2(0), hs);\n"
    "    float k = max(1.0 - abs(texelFetch(u_depth, min(q * u_div, fs), 0).r - d0) / slope, 0.0) + 1e-4;\n"
    "    s += texelFetch(u_ao, q, 0) * k; if (u_lit != 0) fire += texelFetch(u_lamps, q, 0).rgb * k; w += k; }\n"
    "  o_color = s / w; o_lamp = vec4(fire / w, 1.0); }\n";
static const char* FS_AO =
    "#version 330 core\n"
    "in vec2 v_uv; layout(location = 0) out vec4 o_color; layout(location = 1) out vec4 o_lamp;\n"
    "uniform sampler2D u_attr; uniform sampler2D u_depth; uniform int u_wbuf, u_div; uniform ivec4 u_steps; uniform float u_px;\n"
    "uniform vec2 u_zw; uniform vec2 u_xy; uniform vec4 u_sun; uniform float u_rim;\n"
    "uniform int u_inside, u_nwin; uniform vec4 u_wc[6]; uniform vec3 u_wh[6], u_wv[6], u_wn[6], u_wb[6];\n"   /* a room's windows: middle and strength, half width, half height, into the room, their light's way */
    /* z = zw.x * w + zw.y; x, y = ndc * w * xy; sun: towards it (x right, y up, z away), w 1: wanted */
    "uniform int u_nl; uniform vec4 u_lp[8], u_lc[8];\n"      /* flames and lamps: where and how far they reach; their colour, and 1: things stand in its light */
    "uniform vec4 u_cx, u_cz, u_cloud;\n"                       /* the ground's x and z from here (in clouds); cloud: how dark, how far they have drifted */
    "uniform sampler2D u_noise; float soft(vec2 p) { vec2 i = floor(p), f = p - i; return texture(u_noise, (i + f * f * (3.0 - 2.0 * f) + 0.5) / 256.0).r; }\n"   /* (random dots, blended by the chip: one look instead of four sums) */
    "uniform vec4 u_rx, u_rz, u_ry; uniform float u_rays;\n"      /* light in shafts: a place across the light's way (x, z: the same all along a ray of it), its height, how strong */
    "float dist(ivec2 q) { float d = texelFetch(u_depth, q, 0).r; if (u_wbuf != 0) return d * 4096.0;\n"
    "  float k = d * 2.0 - 1.0 - u_zw.x; return u_zw.y / (abs(k) < 1e-7 ? -1e-7 : k); }\n"
    "vec3 at(ivec2 q, vec2 sz) { float w = dist(q); vec2 n = (vec2(q) + 0.5) / sz * 2.0 - 1.0; return vec3(n * u_xy * w, w); }\n"
    "void main() {\n"
    "  ivec2 p = ivec2(gl_FragCoord.xy) * u_div, isz = textureSize(u_depth, 0); vec2 sz = vec2(isz); p = min(p, isz - 1);\n"
    "  vec4 a = texelFetch(u_attr, p, 0); o_color = vec4(1.0, 1.0, 0.75, 0.0); o_lamp = vec4(0.0);\n"
    "  if (a.a < (u_sun.w > 0.5 ? 0.7 : 0.9) || texelFetch(u_depth, p, 0).r >= 0.99999) return;\n"
    "  vec3 c = at(p, sz);\n"
    "  if (!(c.z > 0.0)) return;\n"
    /* the surface's direction: on each axis from the neighbour that is nearer in depth, so not across an edge */
    "  vec3 r = at(min(p + ivec2(2, 0), isz - 1), sz) - c, l = c - at(max(p - ivec2(2, 0), ivec2(0)), sz);\n"
    "  vec3 u = at(min(p + ivec2(0, 2), isz - 1), sz) - c, d = c - at(max(p - ivec2(0, 2), ivec2(0)), sz);\n"
    "  bool gr = p.x < 2 || (abs(r.z) < abs(l.z) && p.x < isz.x - 2), gu = p.y < 2 || (abs(u.z) < abs(d.z) && p.y < isz.y - 2);\n"
    "  vec3 n = cross(gr ? r : l, gu ? u : d);\n"
    "  float nl = length(n); if (!(nl > 0.0)) return; n /= nl; if (dot(n, c) > 0.0) n = -n;\n"
    "  float R = u_px * 2.0 / sz.y * u_xy.y * c.z;\n"      /* the reach, in the game's own units there */
    "  ivec2 g = ivec2(gl_FragCoord.xy) & 3; float turn = float((g.x * 5 + g.y * 9 + g.x * g.y * 2) & 15) / 16.0;\n"
    "  float occ = 0.0;\n"
    "  for (int i = 0; i < u_steps.x; i++) {\n"
    "    float t = (float(i) + turn) / float(u_steps.x), an = (float(i) + turn) * 2.39996;\n"
    "    ivec2 q = p + ivec2(vec2(cos(an), sin(an)) * u_px * sqrt(t) + 0.5);\n"
    "    if (q.x < 0 || q.y < 0 || q.x >= isz.x || q.y >= isz.y) continue;\n"
    "    vec3 v = at(q, sz) - c; float vv = dot(v, v), f = max(1.0 - vv / (R * R), 0.0);\n"
    "    occ += f * max(dot(v, n) / sqrt(vv + 1e-12) - 0.15, 0.0);\n"
    "  }\n"
    "  o_color.r = clamp(1.0 - occ / float(u_steps.x) * 2.6, 0.45, 1.0);\n"
    "  if (u_sun.w < 0.5) return;\n"
    "  for (int i = 0; i < u_nl; i++) {\n"
    "    vec3 d = u_lp[i].xyz - c; float far = length(d), k = far / u_lp[i].w; if (k >= 1.0) continue;\n"
    "    d /= far + 1e-6; k = 1.0 - k * k; k = k * k * (0.25 + 0.75 * max(dot(n, d) * 0.75 + 0.25, 0.0)) * (0.35 + 0.65 / (1.0 + 6.0 * far * far / (u_lp[i].w * u_lp[i].w)));\n"
    "    if (u_lc[i].w > 0.5 && dot(n, d) > 0.05) {\n"           /* something between here and the flame */
    "      float len = min(far * 0.8, R * 4.0); vec3 o = c + n * R * 0.08;\n"
    "      for (int j = 0; j < u_steps.y; j++) { vec3 v = o + d * len * (float(j) + 0.3 + turn) / float(u_steps.y); if (v.z <= 0.0) break;\n"
    "        ivec2 q = ivec2(floor((v.xy / (u_xy * v.z) * 0.5 + 0.5) * sz)); if (q.x < 0 || q.y < 0 || q.x >= isz.x || q.y >= isz.y) break;\n"
    "        float gap = v.z - dist(q); if (gap > R * 0.06 && gap < len * 0.5 && texelFetch(u_attr, q, 0).a > 0.7) { k *= 0.35; break; } }\n"
    "    }\n"
    "    o_lamp.rgb += u_lc[i].rgb * k;\n"
    "  }\n"
    "  o_lamp.rgb /= 1.0 + 0.9 * max(max(o_lamp.r, max(o_lamp.g, o_lamp.b)) - 0.7, 0.0); o_lamp = vec4(min(o_lamp.rgb * 0.5, vec3(1.0)), 1.0);\n"
    "  float shaft = 0.0;\n"
    "  if (u_rays > 0.0) { for (int i = 0; i < u_steps.z; i++) {\n"
    "      vec4 s = vec4(c * (0.45 + 0.55 * (float(i) + turn) / float(u_steps.z)), 1.0); vec2 g2 = vec2(dot(u_rx, s), dot(u_rz, s)); float h = dot(u_ry, s);\n"
    "      shaft += smoothstep(0.55, 0.74, soft(g2) * 0.72 + soft(g2 * 2.7 + 11.0) * 0.28) * (1.0 - smoothstep(0.30, 0.75, h)) * smoothstep(-0.25, 0.0, h); }\n"
    "    shaft *= u_rays / float(u_steps.z); }\n"
    "  if (u_cloud.x > 0.0) {\n"
    "    vec2 g2 = vec2(dot(u_cx, vec4(c, 1.0)), dot(u_cz, vec4(c, 1.0))) + u_cloud.yz;\n"
    "    float m = soft(g2) * 0.62 + soft(g2 * 2.3 + 7.0) * 0.27 + soft(g2 * 5.1 + 3.0) * 0.11; o_color.g = 1.0 - u_cloud.x * smoothstep(0.50, 0.68, m);\n"
    "  }\n"
    /* a room: light only from its windows. Each throws its own shape on the floor and the walls, softer the farther it goes, and
     * a little light around; and its beams show in the air between here and the eye */
    "  vec3 sun = u_sun.xyz;\n"
    "  if (u_inside != 0) {\n"
    "    float sum = 0.0, most = 0.0, air = 0.0; sun = vec3(0.0);\n"
    "    for (int i = 0; i < u_nwin; i++) {\n"
    "      vec3 d = c - u_wc[i].xyz, h = u_wh[i], v = u_wv[i], b = u_wb[i]; float hh = dot(h, h), vv = dot(v, v), size = sqrt(sqrt(hh * vv)), bn = dot(b, u_wn[i]);\n"
    "      float t = dot(d, u_wn[i]) / bn;\n"
    "      if (t > size * 0.02) {\n"
    "        vec3 q = d - b * t; float e = min(0.06 + 0.05 * t / size, 0.6);\n"
    "        float m = (1.0 - smoothstep(1.0 - e, 1.0 + e, abs(dot(q, h) / hh))) * (1.0 - smoothstep(1.0 - e, 1.0 + e, abs(dot(q, v) / vv)));\n"
    "        m *= smoothstep(0.0, 0.35, -dot(n, b)) * exp(-t / (size * 14.0)) * u_wc[i].w;\n"
    "        if (m > most) { most = m; sun = -b; }\n"
    "        sum += m;\n"
    "        float far = dot(d, d); vec3 to = -d / sqrt(far + 1e-9);\n"
    "        sum += 0.80 * u_wc[i].w * max(dot(n, to) * 0.8 + 0.2, 0.0) * max(-dot(u_wn[i], to), 0.0) * size * size * 5.0 / (far + size * size * 5.0);\n"
    "      }\n"
    "      for (int k = 0; k < 10; k++) {\n"
    "        vec3 s = c * (0.55 + 0.45 * (float(k) + turn) / 10.0) - u_wc[i].xyz; float ts = dot(s, u_wn[i]) / bn; if (ts <= 0.0) continue;\n"
    "        vec3 q = s - b * ts; air += (1.0 - smoothstep(0.7, 1.15, abs(dot(q, h) / hh))) * (1.0 - smoothstep(0.7, 1.15, abs(dot(q, v) / vv))) * exp(-ts / (size * 7.0)) * u_wc[i].w / 10.0;\n"
    "      }\n"
    "    }\n"
    "    o_color.b = clamp(sum * 0.8, 0.0, 1.0); o_color.a = clamp(air * 1.9, 0.0, 1.0);\n"
    "    if (most < 0.03) return;\n"
    "  }\n"
    "  float face = dot(n, sun); if (u_inside == 0) { o_color.b = face * 0.5 + 0.5;\n"
    "    float gl = 1.0 - abs(dot(n, normalize(c))); o_color.a = min(shaft + u_rim * gl * gl * gl * smoothstep(-0.2, 0.5, dot(n, vec3(sun.xy, 0.0))), 1.0); }\n"
    "  if (face <= 0.02) return;\n"
    "  float len = R * 3.5; vec3 o = c + n * R * 0.06;\n"
    "  for (int i = 0; i < 16; i++) {\n"
    "    float t = (float(i) + 0.3 + turn) / 16.0; vec3 v = o + sun * len * t; if (v.z <= 0.0) break;\n"
    "    vec2 s = (v.xy / (u_xy * v.z) * 0.5 + 0.5) * sz; ivec2 q = ivec2(floor(s));\n"
    "    if (q.x < 0 || q.y < 0 || q.x >= isz.x || q.y >= isz.y) break;\n"
    "    if (texelFetch(u_attr, q, 0).a < 0.7) continue;\n"
    "    float gap = v.z - dist(q);\n"
    "    if (gap > R * 0.05 && gap < len * 0.45) { o_color.g *= smoothstep(0.55, 1.0, t); break; }\n"
    "  }\n"
    "}\n";

/* Water: the finished picture goes through once more, and where there is water it gets waves, what it mirrors (looked for along
 * the reflected ray in the picture itself; past that, the sky), the light's glitter, the lamps' trails, and foam at its edges. */
static const char* FS_WATER =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color; uniform sampler2D u_src; uniform sampler2D u_attr; uniform sampler2D u_depth; uniform int u_wbuf; uniform vec2 u_zw; uniform vec2 u_xy;\n"
    "uniform vec4 u_wx, u_wz; uniform vec3 u_ax, u_ay, u_az;\n"   /* the world's x and z of a place (in units, and off by the drift), and its axes, as seen */
    "uniform float u_time, u_unit, u_amount, u_px; uniform vec3 u_sky, u_shine, u_shinec; uniform int u_nl; uniform vec4 u_lp[8], u_lc[8]; uniform int u_far, u_foam;\n"
    "float dist(ivec2 q) { float d = texelFetch(u_depth, q, 0).r; if (d >= 0.99999) return 1e6; if (u_wbuf != 0) return d * 4096.0;\n"
    "  float k = d * 2.0 - 1.0 - u_zw.x; return u_zw.y / (abs(k) < 1e-7 ? -1e-7 : k); }\n"
    "float hash(vec2 p) { vec3 q = fract(vec3(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }\n"
    "float soft(vec2 p) { vec2 i = floor(p), f = p - i; f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), f.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), f.x), f.y); }\n"
    "float wave(vec2 g) { return soft(g * 13.0 + vec2(u_time * 0.9, u_time * 0.35)) * 0.55 + soft(g * 21.0 - vec2(u_time * 0.6, -u_time * 0.8)) * 0.30 + soft(g * 41.0 + vec2(-u_time * 1.3, u_time * 1.1)) * 0.15; }\n"
    "void main() {\n"
    "  ivec2 p = ivec2(gl_FragCoord.xy), isz = textureSize(u_src, 0); vec2 sz = vec2(isz); vec4 c0 = texelFetch(u_src, p, 0); o_color = c0;\n"
    "  float k = texelFetch(u_attr, p, 0).a; if (k < 0.92 || k > 0.96) return;\n"
    "  float w = dist(p); if (w > 1e5 || !(w > 0.0)) return;\n"
    "  vec3 c = vec3(((vec2(p) + 0.5) / sz * 2.0 - 1.0) * u_xy * w, w); vec4 c1 = vec4(c, 1.0); vec2 g = vec2(dot(u_wx, c1), dot(u_wz, c1));\n"
    "  float calm = 1.0 / (1.0 + 0.55 * w / u_unit), e = 0.012, h0 = wave(g);\n"      /* far away the waves are finer than a pixel */
    "  vec2 s = vec2(wave(g + vec2(e, 0.0)) - h0, wave(g + vec2(0.0, e)) - h0) / e;\n"
    "  vec3 n = normalize(u_ay - (u_ax * s.x + u_az * s.y) * 0.055 * calm), v = normalize(c); if (dot(n, v) > 0.0) n = normalize(n - v * dot(n, v) * 1.02);\n"
    /* a little of what lies under it, bent */
    "  ivec2 b = clamp(p + ivec2(vec2(dot(n, vec3(1.0, 0.0, 0.0)) - dot(u_ay, vec3(1.0, 0.0, 0.0)), s.y * 0.05 * calm) * u_px * 5.0), ivec2(0), isz - 1);\n"
    "  float kb = texelFetch(u_attr, b, 0).a; vec3 x = kb > 0.92 && kb < 0.96 ? texelFetch(u_src, b, 0).rgb : c0.rgb;\n"
    "  x *= mix(vec3(0.80, 0.90, 0.97), vec3(1.12), smoothstep(0.35, 0.72, h0));\n"
    "  vec3 r = reflect(v, normalize(mix(u_ay, n, 0.55))), r1 = reflect(v, n); float f = 0.20 + 0.75 * pow(1.0 - max(-dot(v, n), 0.0), 2.4);\n"
    "  vec3 m = u_sky; float hit = 0.0, len = u_unit * 0.05;\n"
    "  vec3 q = c + u_ay * u_unit * 0.006; float step0 = u_unit * 0.018 * 26.0 / float(u_far);\n"
    "  for (int i = 0; i < u_far; i++) { q += r * step0 * 1.0; step0 *= 1.13; if (q.z <= 0.0) break;\n"
    "    vec2 u = q.xy / (u_xy * q.z) * 0.5 + 0.5; if (u.x < 0.0 || u.y < 0.0 || u.x > 1.0 || u.y > 1.0) break;\n"
    "    ivec2 t = min(ivec2(u * sz), isz - 1); float kt = texelFetch(u_attr, t, 0).a; if (kt < 0.7) continue; float gap = q.z - dist(t);\n"
    "    if (gap > 0.0 && gap < step0 * 2.2 + u_unit * 0.02 && !(kt > 0.92 && kt < 0.96)) { vec2 ed = min(u, 1.0 - u); \n"
    "      vec3 lo = q - r * step0 / 1.13, hi = q; for (int j = 0; j < 4; j++) { vec3 mi = (lo + hi) * 0.5; ivec2 tm = clamp(ivec2((mi.xy / (u_xy * mi.z) * 0.5 + 0.5) * sz), ivec2(0), isz - 1); if (mi.z > dist(tm)) { hi = mi; t = tm; } else lo = mi; }\n"
    "      hit = smoothstep(0.0, 0.07, min(ed.x, ed.y)) * (1.0 - float(i) / float(u_far) * 0.65); m = mix(u_sky, texelFetch(u_src, t, 0).rgb, hit); break; } }\n"
    "  x = mix(x, m, clamp(f * (hit > 0.0 ? 1.25 : 0.85), 0.0, 0.85));\n"
    /* glitter: only the waves that happen to face the right way; and each lamp's own trail */
    "  float gl = pow(max(dot(r1, u_shine), 0.0), 26.0) * smoothstep(0.55, 0.80, soft(g * 58.0 + vec2(u_time * 2.1, -u_time * 1.6))) * smoothstep(0.42, 0.7, h0); x += u_shinec * gl * calm * 1.7;\n"
    "  for (int i = 0; i < u_nl; i++) { vec3 d = u_lp[i].xyz - c; float far = length(d); x += u_lc[i].rgb * pow(max(dot(r1, d / far), 0.0), 34.0) * 0.55 / (1.0 + far * far / (u_unit * u_unit) * 3.0); }\n"
    /* foam where it meets the land */
    "  float land = 0.0, all = 0.0; float rad = u_px * u_unit / w * 0.55;\n"
    "  for (int i = 0; i < u_foam; i++) { float a = float(i) * 2.39996; ivec2 t = clamp(p + ivec2(vec2(cos(a), sin(a)) * rad * sqrt((float(i) + 0.5) / float(u_foam))), ivec2(0), isz - 1);\n"
    "    all += 1.0; if (texelFetch(u_attr, t, 0).a > 0.97 && abs(dist(t) - w) < u_unit * 0.09) land += 1.0; }\n"
    "  land /= all; float lace = soft(g * 34.0 + vec2(u_time * 0.5, u_time * 0.3)), foam = smoothstep(0.02, 0.42, land) * smoothstep(0.30, 0.62, lace * 0.6 + land * 0.55 + 0.10 * sin(u_time * 1.6 + land * 9.0));\n"
    "  x = mix(x, mix(u_sky, vec3(1.0), 0.55) * clamp(dot(u_shinec, vec3(0.34)), 0.45, 1.0), foam * 0.62);\n"
    "  o_color = vec4(mix(c0.rgb, clamp(x, 0.0, 1.0), u_amount), c0.a); }\n";

/* What floats in the air (motes, fireflies, leaves, embers) and the shine round a flame: small squares, soft where they meet
 * things, on the picture before its glow. kind (uv's third): 0 a soft dot, 1 a leaf. */
static const char* VS_BIT =
    "#version 330 core\n"
    "layout(location = 0) in vec4 a_at; layout(location = 1) in vec4 a_uv; layout(location = 2) in vec4 a_col; out vec4 v_uv; out vec4 v_col; out float v_w;\n"
    "void main() { v_uv = a_uv; v_col = a_col; v_w = a_at.w; gl_Position = vec4(a_at.xy, 0.0, 1.0); }\n";
static const char* FS_BIT =
    "#version 330 core\n"
    "in vec4 v_uv; in vec4 v_col; in float v_w; out vec4 o_color; uniform sampler2D u_attr; uniform sampler2D u_depth; uniform int u_wbuf; uniform vec2 u_zw;\n"
    "void main() { ivec2 p = ivec2(gl_FragCoord.xy); float k = texelFetch(u_attr, p, 0).a; if (k > 0.5 && k < 0.7) discard;\n"
    "  float d = texelFetch(u_depth, p, 0).r, w; if (u_wbuf != 0) w = d * 4096.0; else { float t = d * 2.0 - 1.0 - u_zw.x; w = u_zw.y / (abs(t) < 1e-7 ? -1e-7 : t); }\n"
    "  if (!(w > 0.0) || d >= 0.99999) w = 1e6;\n"
    "  float r = length(v_uv.xy), a = v_uv.z > 0.5 ? 1.0 - smoothstep(0.75, 1.0, abs(v_uv.x) * 1.9 + v_uv.y * v_uv.y) : (1.0 - smoothstep(0.0, 1.0, r)); if (v_uv.z < 0.5) a *= a;\n"
    "  a *= clamp((w - v_w) / v_uv.w + 1.0, 0.0, 1.0) * v_col.a; if (a <= 0.002) discard;\n"
    "  o_color = vec4(v_col.rgb * a, v_uv.z > 0.5 ? a : 0.0); }\n";

/* What the light is like (light_now): one of a few, or on the way from one to the next. */
typedef struct {
    float shade[3], lit[3], beam[3];        /* where it doesn't reach, where it does; a beam of it in the air (a room), an edge of it (the moon) */
    float side, high, front;                /* where it comes from: -1 left, 1 right; how high; how far on the player's side */
    float shadow, relief, edge;             /* how dark its shadows, how deep the textures, how much light along the edges */
    float sat, glow, vignette, low[3], high_c[3];   /* the finished picture: colours, glow, corners, the tints of dark and bright */
} Light;
static const Light LIGHTS[5] = {
    /* night: the moon, from the right: silver on blue, soft shadows, pale colours; lamps and windows glow against it */
    { { 0.56f, 0.66f, 0.96f }, { 0.92f, 1.06f, 1.30f }, { 0.55f, 0.72f, 1.0f }, 0.55f, 0.85f, 0.30f, 0.65f, 0.75f, 0.55f, 0.80f, 1.05f, 0.95f, { 0.88f, 0.96f, 1.16f }, { 1.02f, 1.02f, 1.02f } },
    { { 0.66f, 0.66f, 0.84f }, { 1.18f, 1.06f, 0.90f }, { 1.0f, 0.82f, 0.54f }, -0.70f, 0.60f, 0.42f, 1, 1.05f, 0, 1.02f, 0.65f, 0.55f, { 0.97f, 0.96f, 1.05f }, { 1.06f, 1.01f, 0.93f } },   /* morning */
    { { 0.62f, 0.68f, 0.84f }, { 1.15f, 1.09f, 0.97f }, { 1.0f, 0.95f, 0.80f }, -0.50f, 0.80f, 0.42f, 1, 1, 0, 1.05f, 0.60f, 0.55f, { 0.95f, 0.97f, 1.06f }, { 1.05f, 1.01f, 0.94f } },   /* day */
    { { 0.60f, 0.54f, 0.74f }, { 1.26f, 0.98f, 0.72f }, { 1.0f, 0.62f, 0.34f }, -0.85f, 0.48f, 0.42f, 1, 1.1f, 0, 1.08f, 0.80f, 0.70f, { 0.98f, 0.93f, 1.05f }, { 1.08f, 0.99f, 0.88f } },   /* evening: low, orange */
    /* inside: no sun at all; the windows' light is set by the hour (light_now) */
    { { 0.74f, 0.74f, 0.82f }, { 1.22f, 1.14f, 0.98f }, { 1.0f, 0.92f, 0.72f }, 0, 1, 0, 1, 0.45f, 0, 1.0f, 0.85f, 0.75f, { 0.97f, 0.97f, 1.02f }, { 1.05f, 1.01f, 0.95f } },
};
#define MAX_WINDOWS 6

/* The HD-2D look, after the outlines and the fog: glow round bright things, a miniature's blur in front of and behind the
 * hero, richer colours. Its blurs work at a quarter of the size; flat things (windows, letters) take no part in them. */
static const char* FS_HDOWN =                                  /* the picture at a quarter, and only what is bright in it */
    "#version 330 core\n"
    "in vec2 v_uv; layout(location = 0) out vec4 o_color; layout(location = 1) out vec4 o_glow; uniform sampler2D u_src; uniform sampler2D u_attr;\n"
    "void main() { ivec2 p = ivec2(gl_FragCoord.xy) * 4, sz = textureSize(u_src, 0) - 1; vec4 s = vec4(0.0);\n"
    "  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) { ivec2 q = min(p + ivec2(x, y), sz);\n"
    "    float k = texelFetch(u_attr, q, 0).a; vec4 c = texelFetch(u_src, q, 0); k = (k > 0.5 && k < 0.7) ? 0.0 : c.a; s += vec4(c.rgb * k, k); }\n"
    "  s /= 16.0; o_color = s; o_glow = vec4(s.rgb * smoothstep(0.62, 1.0, max(s.r, max(s.g, s.b))), 1.0); }\n";
static const char* FS_HBLUR =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color; uniform sampler2D u_src; uniform vec2 u_dir;\n"
    "void main() { vec2 px = u_dir / vec2(textureSize(u_src, 0)); vec4 s = texture(u_src, v_uv) * 0.15284;\n"
    "  s += (texture(u_src, v_uv + px * 1.4467) + texture(u_src, v_uv - px * 1.4467)) * 0.25716;\n"
    "  s += (texture(u_src, v_uv + px * 3.3780) + texture(u_src, v_uv - px * 3.3780)) * 0.12911;\n"
    "  s += (texture(u_src, v_uv + px * 5.3134) + texture(u_src, v_uv - px * 5.3134)) * 0.03731;\n"
    "  o_color = s; }\n";
static const char* FS_HD =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color;\n"
    "uniform sampler2D u_src; uniform sampler2D u_attr; uniform sampler2D u_depth; uniform sampler2D u_soft; uniform sampler2D u_glow;\n"
    "uniform int u_wbuf; uniform vec2 u_zw; uniform float u_focus; uniform float u_blur; uniform float u_amount;\n"
    "uniform vec4 u_mist; uniform vec3 u_mistc; uniform vec2 u_xy; uniform vec4 u_wx, u_wy, u_wz; uniform float u_time;\n"   /* mist: far away, near the ground; the hero's distance */
    "uniform sampler2D u_noise; float soft(vec2 p) { vec2 i = floor(p), f = p - i; return texture(u_noise, (i + f * f * (3.0 - 2.0 * f) + 0.5) / 256.0).r; }\n"   /* (random dots, blended by the chip: one look instead of four sums) */
    "uniform vec3 u_grade, u_tlow, u_thigh;\n"         /* grade: colours, glow, corners */
    "void main() {\n"
    "  ivec2 p = ivec2(gl_FragCoord.xy); vec4 c = texelFetch(u_src, p, 0); float k = texelFetch(u_attr, p, 0).a;\n"
    "  o_color = c; if (c.a <= 0.0 || (k > 0.5 && k < 0.7)) return;\n"
    "  float d = texelFetch(u_depth, p, 0).r, w;\n"
    "  if (u_wbuf != 0) w = d * 4096.0; else { float t = d * 2.0 - 1.0 - u_zw.x; w = u_zw.y / (abs(t) < 1e-7 ? -1e-7 : t); }\n"
    "  if (!(w > 0.0) || d >= 0.99999) w = 1e6;\n"
    /* out of focus: by distance, and a little towards the top and the bottom */
    "  float off = u_focus > 0.0 ? abs(1.0 - u_focus / w) : 0.0;\n"
    "  float band = smoothstep(0.62, 1.0, abs(v_uv.y - 0.47) * 2.0);\n"
    "  float coc = clamp(smoothstep(0.12, 0.62, off) + band * 0.45, 0.0, 1.0) * u_blur;\n"
    "  vec4 s = texture(u_soft, v_uv); vec3 x = c.rgb;\n"
    "  if (s.a > 0.05) x = mix(x, s.rgb / s.a, coc);\n"
    "  if (u_mist.x + u_mist.y > 0.0 && w < 1e5) {\n"
    "    float a = w / u_mist.z, m = u_mist.x * smoothstep(1.25, 4.5, a) * (1.0 - 0.75 * smoothstep(12.0, 30.0, a));\n"
    "    if (u_mist.y > 0.0) { vec4 v = vec4((v_uv * 2.0 - 1.0) * u_xy * w, w, 1.0); vec2 g = vec2(dot(u_wx, v), dot(u_wz, v)); float h = dot(u_wy, v);\n"
    "      float n = soft(g * 2.2 + vec2(u_time * 0.05, u_time * 0.02)) * 0.65 + soft(g * 5.3 - vec2(u_time * 0.07, 0.0)) * 0.35;\n"
    "      m += u_mist.y * exp(-max(h + 0.05, 0.0) * 8.0) * smoothstep(0.30, 0.72, n) * smoothstep(0.85, 1.35, a); }\n"
    "    x = mix(x, u_mistc, clamp(m, 0.0, 0.7)); }\n"
    "  vec3 y = x + texture(u_glow, v_uv).rgb * u_grade.y * (1.0 - x * 0.6) * (1.0 - 0.75 * smoothstep(0.45, 0.85, max(x.r, max(x.g, x.b))));\n"
    "  float l = dot(y, vec3(0.299, 0.587, 0.114)); y = mix(vec3(l), y, u_grade.x);\n"
    "  y = clamp(y, 0.0, 1.0); y = mix(y, y * y * (3.0 - 2.0 * y), 0.35);\n"
    "  y *= mix(u_tlow, u_thigh, l);\n"         /* shadows cool, lights warm */
    "  vec2 e = v_uv - 0.5; y *= 1.0 - dot(e, e) * u_grade.z;\n"
    "  o_color = vec4(clamp(mix(x, y, u_amount), 0.0, 1.0), c.a);\n"
    "}\n";

/* Final picture of one screen: 2D layers (CPU, 256x192) + the 3D layer. */
static const char* FS_COMP =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color;\n"
    "uniform sampler2D u_col; uniform sampler2D u_c2; uniform usampler2D u_info; uniform sampler2D u_3d;\n"
    "uniform int u_has3d; uniform vec2 u_outsize;\n"
    "uniform int u_wide; uniform float u_wtot, u_wside;\n"   /* widescreen: DS pixels across, added each side */
    "uniform int u_bars;\n"                       /* a scene made only for the DS's width: black sides */
    /* dynamic widescreen: the game's 2D windows moved right by u_shift DS pixels
     * (u_move: per 8x8 cell, 1 = its 2D moves); the 3D-drawn ones move in gpu3d.c */
    "uniform int u_shift; uniform usampler2D u_move; uniform usampler2D u_layer; uniform int u_split;\n"
    /* (u_move: per cell, bit 0 its background layers move, bit 1 its sprites; u_layer: the layer on top) */
    "bool moves(int x, int y) { if (u_shift <= 0 || x < 0 || x >= 256) return false;\n"
    "  uint m = texelFetch(u_move, ivec2(x >> 3, y >> 3), 0).r; if (m == 0u) return false;\n"
    "  if ((texelFetch(u_info, ivec2(x, y), 0).r & 3u) == 1u) return false;\n"
    "  uint l = texelFetch(u_layer, ivec2(x, y), 0).r;\n"
    "  if (l == 4u && (m & 4u) != 0u && y < u_split) return true;\n"
    "  return (m & (l == 4u ? 2u : l < 4u ? 1u : 0u)) != 0u; }\n"
    /* HD text (text_hd.h): over each pixel up to 4 letters (u_slot: their entries
     * in u_inst + 1: top left in DS pixels, atlas cell, colour), and the picture
     * without them (u_notext). The letters come from the atlas (8 pixels per DS
     * pixel, mipmapped) and go over the 2D picture, before the 3D is blended in. */
    "uniform int u_hd, u_eng; uniform usampler2D u_slot; uniform sampler2D u_notext; uniform isampler2D u_inst; uniform sampler2D u_atlas;\n"
    "vec3 q5(vec3 c) { return floor(c * 31.0 + 0.5); }\n"
    "void main() {\n"
    "  vec2 uv = vec2(v_uv.x, 1.0 - v_uv.y);\n"                  /* row 0 = top line */
    "  float dsx = u_wide != 0 ? uv.x * u_wtot - u_wside : uv.x * 256.0;\n"
    "  vec2 dsp = vec2(dsx, uv.y * 192.0);\n"
    "  vec2 gdx = dFdx(dsp) * 8.0, gdy = dFdy(dsp) * 8.0;\n"
    "  ivec2 p2 = ivec2(min(vec2(dsx, uv.y * 192.0), vec2(255.0, 191.0)));\n"
    "  bool side = u_wide != 0 && (dsx < 0.0 || dsx >= 256.0);\n"
    "  bool gone = false;\n"                      /* this pixel's 2D moved away: the 3D shows here */
    "  if (u_wide != 0 && u_shift > 0) {\n"
    "    int ox = int(floor(dsx)), y = p2.y;\n"
    "    if (moves(ox - u_shift, y)) { p2 = ivec2(ox - u_shift, y); side = false; dsp.x -= float(u_shift); }\n"
    "    else if (moves(ox, y)) gone = true;\n"
    "  }\n"
    "  if (side && u_bars != 0) {\n"
    "    int mb0 = int(texelFetch(u_c2, ivec2(dsx < 0.0 ? 0 : 255, p2.y), 0).a * 255.0 + 0.5);\n"
    "    vec3 o0 = vec3(0.0); if ((mb0 >> 5) == 1) o0 = vec3(float(mb0 & 31) / 16.0);\n"
    "    o_color = vec4(o0, 1.0); return;\n"
    "  }\n"
    "  if (side) {\n"
    /* Beyond the DS's picture there are no 2D layers: show the 3D there on lines
     * where the edge of the DS's picture shows it (the field), with that
     * pixel's effects (fades); elsewhere (2D menus, text boxes at the edge) black. */
    "    int found = -1;\n"
    "    for (int k = 0; k < 8; k++) { int x = dsx < 0.0 ? k : 255 - k;\n"
    "      if ((texelFetch(u_info, ivec2(x, p2.y), 0).r & 3u) != 0u || moves(x, p2.y)) { found = x; break; } }\n"
    "    if (found < 0) {\n"
    "      int mb0 = int(texelFetch(u_c2, ivec2(dsx < 0.0 ? 0 : 255, p2.y), 0).a * 255.0 + 0.5);\n"
    "      vec3 o0 = vec3(0.0); if ((mb0 >> 5) == 1) o0 = vec3(float(mb0 & 31) / 16.0);\n"
    "      o_color = vec4(o0, 1.0); return;\n"
    "    }\n"
    "    p2.x = found;\n"
    "    if (moves(found, p2.y)) gone = true;\n"
    /* a 2D layer blended over the whole picture (the sepia of memories, GitHub #18):
     * continue it into the sides as its mirror image, not its edge column in streaks */
    "    int mx = clamp(dsx < 0.0 ? int(-dsx) : 511 - int(dsx), 0, 255);\n"
    "    uint mi = texelFetch(u_info, ivec2(mx, p2.y), 0).r & 3u;\n"
    "    if (mi >= 2u && (texelFetch(u_info, ivec2(found, p2.y), 0).r & 3u) >= 2u) p2.x = mx;\n"
    "  }\n"
    "  if (gone) {\n"                                /* the 3D alone (with the screen's fade) */
    "    ivec2 sz0 = textureSize(u_3d, 0);\n"
    "    vec4 s0 = texelFetch(u_3d, min(ivec2(v_uv * vec2(sz0)), sz0 - 1), 0);\n"
    "    int mbg = int(texelFetch(u_c2, p2, 0).a * 255.0 + 0.5); vec3 og = s0.a > 0.0 ? s0.rgb : vec3(0.0);\n"
    "    float fg = float(mbg & 31) / 16.0; if ((mbg >> 5) == 1) og = og + (1.0 - og) * fg; else if ((mbg >> 5) == 2) og = og - og * fg;\n"
    "    o_color = vec4(og, 1.0); return;\n"
    "  }\n"
    "  vec3 col = texelFetch(u_col, p2, 0).rgb;\n"
    /* bare: under the letters there is no 2D, only the 3D (a message box
     * blended over the field): the letters are blended over the 3D on their
     * own, and where they don't cover the pixel the 3D shows as it is */
    "  bool bare = false; float hdA = 0.0; vec3 hdL = vec3(0.0), nt = vec3(0.0);\n"
    "  if (u_hd != 0 && !side) {\n"
    "    uvec4 sl = texelFetch(u_slot, p2, 0);\n"
    "    if (sl.x != 0u) {\n"
    "      vec4 ntt = texelFetch(u_notext, p2, 0); nt = ntt.rgb; bare = ntt.a > 0.002 && ntt.a < 0.01;\n"
    "      col = nt;\n"
    "      vec2 asz = vec2(textureSize(u_atlas, 0));\n"
    "      vec3 P = vec3(0.0); float A = 0.0;\n"
    "      for (int k = 0; k < 4; k++) {\n"
    "        uint s = sl[k];\n"
    "        if (s == 0u) break;\n"
    "        ivec4 g = texelFetch(u_inst, ivec2(int(s) - 1, u_eng), 0);\n"
    "        vec2 org = vec2(float(g.z & 0xFFFF), float(g.z >> 16));\n"
    "        vec2 a = org + (dsp - vec2(g.xy) + 1.0) * 8.0;\n"
    "        float al = textureGrad(u_atlas, a / asz, gdx / asz, gdy / asz).r;\n"
    "        vec3 ink = vec3(float((g.w >> 16) & 255), float((g.w >> 8) & 255), float(g.w & 255)) / 255.0;\n"
    "        P = P * (1.0 - al) + ink * al; A = A * (1.0 - al) + al;\n"
    "      }\n"
    "      col = col * (1.0 - A) + P;\n"
    "      hdA = A; if (A > 0.0) hdL = P / A;\n"
    "    }\n"
    "  }\n"
    "  if (u_has3d == 0) { o_color = vec4(col, 1.0); return; }\n"
    "  uvec4 info = texelFetch(u_info, p2, 0);\n"
    "  int mode = int(info.r & 3u);\n"

    "  if (mode == 0 && !bare) { o_color = vec4(col, 1.0); return; }\n"
    "  if (bare) col = hdL;\n"
    /* the 2D picture behind the 3D (a menu's background, the title screen's
     * picture): beyond the edge it continues as its own mirror image, not as
     * its edge column stretched into stripes */
    "  ivec2 p2b = p2;\n"
    "  if (side) { int mx = dsx < 0.0 ? int(-dsx) : 511 - int(dsx); p2b.x = clamp(mx, 0, 255); }\n"
    "  vec4 c2t = texelFetch(u_c2, p2b, 0);\n"
    "  vec3 c2 = c2t.rgb; int mb = int(c2t.a * 255.0 + 0.5);\n"
    "  ivec2 sz = textureSize(u_3d, 0);\n"
    "  vec4 s = texelFetch(u_3d, min(ivec2(v_uv * vec2(sz)), sz - 1), 0);\n"
    "  float A = s.a; vec3 c3 = s.rgb;\n"
    "  if (mode == 0) {\n"                                    /* bare letters over the 3D, not blended: with the master brightness */
    "    vec3 o0 = mix(A > 0.0 ? c3 : nt, hdL, hdA); int m0 = mb >> 5; float f0 = float(mb & 31) / 16.0;\n"
    "    if (m0 == 1) o0 = o0 + (1.0 - o0) * f0; else if (m0 == 2) o0 = o0 - o0 * f0;\n"
    "    o_color = vec4(o0, 1.0); return;\n"
    "  }\n"
    "  float eva = float(info.g) / 16.0, evb = float(info.b) / 16.0, evy = float(info.a) / 16.0;\n"
    "  vec3 o;\n"
    "  if (mode == 1) {\n"
    "    bool sec = (info.r & 4u) != 0u; int eff = int((info.r >> 3) & 3u);\n"
    /* The 3D layer over a 2nd blend target: the DS blends by the 3D pixel's own
     * alpha, never by EVA/EVB (solid models stay solid: the equipment screen
     * asks for 10/16 over its background), whatever the effect is set to */
    "    if (A <= 0.0) o = col;\n"
    "    else if (sec) o = A < 0.999 ? c3 * A + c2 * (1.0 - A) : c3;\n"
    "    else if (eff == 2) o = c3 + (1.0 - c3) * evy;\n"
    "    else if (eff == 3) o = c3 - c3 * evy;\n"
    "    else o = c3;\n"
    "  } else {\n"
    "    vec3 under = A > 0.0 ? c3 : c2;\n"
    "    o = min(col * eva + under * evb, vec3(1.0));\n"
    "  }\n"
    "  if (bare) o = mix(A > 0.0 ? c3 : nt, o, hdA);\n"
    "  int mbm = mb >> 5; float mbf = float(mb & 31) / 16.0;\n"
    "  if (mbm == 1) o = o + (1.0 - o) * mbf; else if (mbm == 2) o = o - o * mbf;\n"
    "  o_color = vec4(o, 1.0);\n"
    "}\n";

/* Fast forward's sign: three arrows (in a quad, v_uv 0..1), white with a dark rim */
/* The in-game menu's layer, as it is (straight alpha). */
static const char* FS_OVL =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color; uniform sampler2D u_src;\n"
    "void main() { o_color = texture(u_src, v_uv); }\n";

static const char* FS_FF =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color;\n"
    "void main() {\n"
    "  float f = fract(v_uv.x * 3.0), y = abs(v_uv.y - 0.5) * 2.0;\n"
    "  float e = (1.0 - y) * 0.9 - f;\n"
    "  float a = clamp(e * 14.0, 0.0, 1.0), rim = clamp((e + 0.14) * 14.0, 0.0, 1.0);\n"
    "  o_color = vec4(vec3(a), max(a, rim * 0.7) * 0.9);\n"
    "}\n";

/* A piece of a screen over the canvas: see-through (u_see: how solid) but for
 * its white frame lines and letters, which stay solid */
static const char* FS_PIECE =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color; uniform sampler2D u_src; uniform float u_see;\n"
    "uniform vec4 u_uv, u_ds;                // the piece in the composed picture; ...in the screen's DS pixels\n"
    "uniform int u_mode;                     // 0: all of it; 1: its sprites only; 2: no parchment at its edges; 3: none of it (gl_set_piece_mask)\n"
    "uniform sampler2D u_mask;               // the bottom screen: 1 sprite, 2 parchment's colour\n"
    "void main() { vec3 c = texture(u_src, v_uv).rgb;\n"
    "  float a = 1.0; if (u_see > 0.0) a = mix(u_see, 1.0, smoothstep(0.80, 0.92, min(c.r, min(c.g, c.b))));\n"
    "  if (u_mode != 0) {\n"
    "    vec2 t = (v_uv - u_uv.xy) / u_uv.zw;\n"
    "    vec2 ds = vec2(u_ds.x + t.x * u_ds.z, u_ds.y + u_ds.w - t.y * u_ds.w);\n"
    "    ivec2 q = clamp(ivec2(floor(ds)), ivec2(0), ivec2(255, 191));\n"
    "    int m = int(texelFetch(u_mask, q, 0).r * 255.0 + 0.5);\n"
    "    if (u_mode == 1 && (m & 1) == 0) a = 0.0;\n"
    "    if (u_mode == 3 && m == 2) a = 0.0;                // the parchment's colour, all of it (but sprites)\n"
    "    if (u_mode == 2 && (m & 2) != 0) {\n"
    "      vec2 e = min(ds - u_ds.xy, u_ds.xy + u_ds.zw - ds);\n"
    "      if (min(e.x, e.y) < 4.0 || (m & 4) != 0) a = 0.0;   // (the rounded corners, the shadow; rows of it between buttons)\n"
    "    }\n"
    "  }\n"
    "  o_color = vec4(c, a); }\n";

static const char* FS_COPY =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color; uniform sampler2D u_src;\n"
    "void main() { o_color = vec4(texture(u_src, v_uv).rgb, 1.0); }\n";

/* Showing the screens in the window: exact pixels, or the DS Lite screen
 * (its LCD colours, pixel grid, backlight), optionally inside a drawn DS Lite.
 * The colour profile is Pokefan531's DS Lite measurement (public domain,
 * libretro "dslite-color"). Canvas units are DS pixels. */
static const char* FS_SCREEN =
    "#version 330 core\n"
    "out vec4 o_color;\n"
    "uniform sampler2D u_src;\n"
    "uniform int u_src_linear;        // source holds linear light (motion-blur buffer)\n"
    "uniform vec2 u_win;              // drawable size\n"
    "uniform vec3 u_view;             // canvas -> window: window = xy + canvas * z\n"
    "uniform vec2 u_canvas;\n"
    "uniform vec2 u_bclip;            // the bottom screen only between these canvas rows (y 0: all of it)\n"
    "uniform vec4 u_top, u_bot;       // screen rects (canvas units = DS pixels)\n"
    "uniform vec2 u_topx, u_botx;     // each screen in the source texture: x offset, width (DS pixels)\n"
    "uniform float u_texw;            // the source texture's width (DS pixels)\n"
    "uniform int u_front;             // where the screens overlap: 1 = the bottom one in front\n"
    "uniform float u_alpha;           // ...and how solid the one in front is (1 = hides the other)\n"
    "uniform vec4 u_ctop, u_cbot;     // the console's upper and lower screen windows (the screens may be swapped)\n"
    "uniform int u_lcd, u_lcdcolor, u_grid;\n"
    "uniform float u_backlight;\n"
    "uniform int u_shell;\n"
    "uniform vec3 u_lid, u_base, u_btn, u_hinge;\n"
    "uniform int u_skinmode;               // 1: a console photo (u_skintex) instead of the drawn one\n"
    "uniform sampler2D u_skintex;\n"
    "uniform sampler2D u_bdtex;            // a backdrop picture behind the screens\n"
    "uniform vec4 u_bdrect;                // ...where on the canvas\n"
    "uniform float u_bdalpha, u_bdwhite;   // ...how much of it (0: none); how white\n"
    "uniform vec2 u_bdalpha2, u_bdwhite2;  // ...beside the top screen, the bottom one: art * alpha + white\n"
    "uniform vec4 u_bdscr;                 // ...the screen it continues\n"
    "uniform float u_bdpix;                // ...how far from the screens it is drawn in DS pixels (fading to smooth)\n"
    "uniform vec2 u_skinscale;             // canvas units -> skin texture coordinates\n"
    "uniform int u_fillon;                 // around the screens: the colour of their outer edges (left: the top screen's)\n"
    "\n"
    "const mat3 DSL = mat3(0.93, 0.025, 0.008,  0.14, 0.90, -0.03,  -0.07, 0.075, 1.022);\n"
    "const float DSL_LUM = 0.935;\n"
    "\n"
    "float px;                        // one window pixel in canvas units (for anti-aliasing)\n"
    "\n"
    "float cover(float d) { return clamp(0.5 - d / px, 0.0, 1.0); }      // signed distance -> coverage\n"
    "float sd_box(vec2 p, vec2 c, vec2 h, vec4 r) {                     // r: radii (tl, tr, br, bl)\n"
    "    p -= c;\n"
    "    float rr = p.x < 0.0 ? (p.y < 0.0 ? r.x : r.w) : (p.y < 0.0 ? r.y : r.z);\n"
    "    vec2 q = abs(p) - h + rr;\n"
    "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - rr;\n"
    "}\n"
    "float sd_circle(vec2 p, vec2 c, float r) { return length(p - c) - r; }\n"
    "\n"
    "/* --- the screens ------------------------------------------------------- */\n"
    "vec3 to_lin(vec3 c) { return pow(max(c, 0.0), vec3(2.2)); }\n"
    "\n"
    /* Both screens are one texture (top screen in the upper half, and with
     * widescreen a screen may use only the middle). Keep each screen's samples
     * inside its own part, so filtering or a smaller mipmap never mixes in the
     * other screen (a line of the top screen along the bottom one's edge). */
    "vec2 u_lo, u_hi;                 // the current screen's part of the texture (set in main)\n"
    /* How far one window pixel moves in the texture (and in DS pixels), worked
     * out from the layout. Not from the GPU's derivatives: on a screen's edge
     * row they compare with pixels of the console around it, which picked the
     * blurriest mipmap (a line of one flat colour along the edge). */
    "vec2 g_duv; float g_dp;\n"
    "vec2 keep_in(vec2 uv, vec2 duv) {\n"
    "    vec2 tsz = vec2(textureSize(u_src, 0));\n"
    "    float f = max(abs(duv.x) * tsz.x, abs(duv.y) * tsz.y);      // texels per window pixel\n"
    "    vec2 m = 0.5 * (f <= 1.001 ? 1.0 : exp2(ceil(log2(f) - 0.001))) / tsz;   // half a texel of the mipmap used\n"
    "    return clamp(uv, u_lo + m, u_hi - m);\n"
    "}\n"
    "vec3 fetch(vec2 uv) {            // uv in texture space\n"
    "    vec3 c = textureGrad(u_src, keep_in(uv, g_duv), vec2(g_duv.x, 0.0), vec2(0.0, g_duv.y)).rgb;\n"
    "    return u_src_linear != 0 ? c : to_lin(c);\n"
    "}\n"
    "\n"
    "vec3 screen(vec2 p, int bottom) {                    // p: DS pixels inside the screen\n"
    "    vec2 tsz = vec2(textureSize(u_src, 0));\n"
    "    vec2 uv = vec2((p.x + (bottom != 0 ? u_botx.x : u_topx.x)) / u_texw, (bottom != 0 ? 0.5 : 1.0) - p.y / 384.0);\n"
    "    vec3 lin;\n"
    "    {\n"
    "        vec2 t = uv * tsz - 0.5;                     // sharp bilinear: crisp pixels, even at any size\n"
    "        vec2 i = floor(t), f = t - i;\n"
    "        vec2 s = 1.0 / max(g_duv * tsz, vec2(1e-4));\n"
    "        f = clamp((f - 0.5) * s + 0.5, 0.0, 1.0);\n"
    "        lin = fetch((i + 0.5 + f) / tsz);\n"
    "    }\n"
    "    if (u_lcdcolor != 0) lin = clamp(DSL * lin * DSL_LUM, 0.0, 1.0);\n"
    "    if (u_grid != 0) {\n"
    "        float strength = clamp((u_view.z - 1.5) / 2.0, 0.0, 1.0);   // fades in from 1.5x, full at 3.5x\n"
    "        if (strength > 0.0) {\n"
    "            vec2 fp = fract(p);\n"
    "            float w = clamp(g_dp * 0.75, 0.0, 0.3);\n"
    "            vec3 sub;\n"
    "            for (int k = 0; k < 3; k++) {            // red, green, blue stripes\n"
    "                float d = abs(fp.x - (float(k) + 0.5) / 3.0);\n"
    "                float m = 1.0 - smoothstep(1.0 / 6.0 - w, 1.0 / 6.0 + w, d);\n"
    "                sub[k] = mix(0.62, 1.0, m);\n"
    "            }\n"
    "            float gx = min(fp.x, 1.0 - fp.x), gy = min(fp.y, 1.0 - fp.y);\n"
    "            float line = mix(0.55, 1.0, smoothstep(0.035 - w, 0.035 + w, gx)) * mix(0.45, 1.0, smoothstep(0.06 - w, 0.06 + w, gy));\n"
    "            vec3 mask = sub * line;\n"
    "            mask /= 0.74;                            // keep the average brightness\n"
    "            lin *= mix(vec3(1.0), mask, strength);\n"
    "        }\n"
    "    }\n"
    "    lin = lin * u_backlight;\n"
    "    lin = lin * (1.0 - 0.002) + 0.002 * u_backlight;              // LCD black is never fully black\n"
    "    return lin;\n"
    "}\n"
    "\n"
    "/* --- the DS Lite ---------------------------------------------------------- */\n"
    "vec3 shade_plastic(vec3 col, float d, vec2 p, float glossy) {\n"
    "    // d: distance inside the part (negative inside); soft bevel near the edge\n"
    "    float in_ = -d;\n"
    "    float bevel = smoothstep(0.0, 7.0, in_);\n"
    "    vec3 c = col * mix(0.78, 1.0, bevel);\n"
    "    c += (1.0 - smoothstep(4.0, 9.0, abs(in_ - 5.0))) * 0.04;      // highlight along the bevel\n"
    "    float g = glossy * smoothstep(0.0, 1.0, 1.0 - abs((p.x - p.y * 0.6) / u_canvas.x - 0.2) * 2.5) * 0.06;\n"
    "    return c + g;\n"
    "}\n"
    "\n"
    "vec4 dslite(vec2 p) {\n"
    "    vec3 bg = vec3(0.055, 0.058, 0.065) * (1.0 - 0.35 * length((p - u_canvas * 0.5) / u_canvas));\n"
    "    vec3 col = bg;\n"
    "    float W = u_canvas.x;\n"
    "    float hingeY = u_ctop.y + u_ctop.w + 40.0;\n"
    "    // soft shadow of the console\n"
    "    float sh = sd_box(p, vec2(W * 0.5, u_canvas.y * 0.5 + 6.0), vec2(W * 0.5 - 4.0, u_canvas.y * 0.5 - 8.0), vec4(40.0));\n"
    "    col *= mix(0.55, 1.0, smoothstep(-4.0, 22.0, sh));\n"
    "    // base (bottom half)\n"
    "    float dbase = sd_box(p, vec2(W * 0.5, (hingeY + u_canvas.y) * 0.5), vec2(W * 0.5 - 2.0, (u_canvas.y - hingeY) * 0.5 - 2.0), vec4(10.0, 10.0, 38.0, 38.0));\n"
    "    col = mix(col, shade_plastic(u_base, dbase, p, 0.6), cover(dbase));\n"
    "    // lid (top half)\n"
    "    float dlid = sd_box(p, vec2(W * 0.5, hingeY * 0.5), vec2(W * 0.5 - 2.0, hingeY * 0.5 - 2.0), vec4(38.0, 38.0, 10.0, 10.0));\n"
    "    col = mix(col, shade_plastic(u_lid, dlid, p, 1.0), cover(dlid));\n"
    "    // hinge\n"
    "    float dh = sd_box(p, vec2(W * 0.5, hingeY), vec2(W * 0.5 - 18.0, 9.0), vec4(9.0));\n"
    "    float hy = clamp((p.y - hingeY) / 9.0, -1.0, 1.0);\n"
    "    vec3 hc = u_hinge * (0.75 + 0.35 * sqrt(max(1.0 - hy * hy, 0.0)));\n"
    "    col = mix(col, hc, cover(dh));\n"
    "    col = mix(col, u_hinge * 0.35, cover(sd_box(p, vec2(W * 0.5, hingeY), vec2(1.2, 7.0), vec4(1.0))) * 0.6);   // seam\n"
    "    col = mix(col, vec3(0.08), cover(sd_circle(p, vec2(W * 0.5 + 24.0, hingeY), 2.4)));                        // microphone\n"
    "    float led = sd_circle(p, vec2(W - 46.0, hingeY), 3.0);\n"
    "    col = mix(col, vec3(0.25, 0.95, 0.35), cover(led));\n"
    "    col += vec3(0.1, 0.5, 0.15) * exp(-max(led, 0.0) / 4.0) * 0.35;                                       // LED glow\n"
    "    // speakers beside the top screen\n"
    "    for (int s = 0; s < 2; s++) {\n"
    "        float cx = s == 0 ? u_ctop.x * 0.5 : W - u_ctop.x * 0.5;\n"
    "        float cy = u_ctop.y + u_ctop.w * 0.5;\n"
    "        for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) {\n"
    "            vec2 hc2 = vec2(cx + (float(c) - 1.0) * 9.0, cy + (float(r) - 2.0) * 9.0);\n"
    "            col = mix(col, u_lid * 0.25, cover(sd_circle(p, hc2, 2.4)));\n"
    "        }\n"
    "    }\n"
    "    // screen windows (black glass around each LCD)\n"
    "    for (int s = 0; s < 2; s++) {\n"
    "        vec4 r = s == 0 ? u_ctop : u_cbot;\n"
    "        float m = s == 0 ? 13.0 : 9.0;\n"
    "        float dw = sd_box(p, r.xy + r.zw * 0.5, r.zw * 0.5 + m, vec4(s == 0 ? 7.0 : 4.0));\n"
    "        if (s == 1) {   // raised lip around the touch screen\n"
    "            float dl = sd_box(p, r.xy + r.zw * 0.5, r.zw * 0.5 + m + 5.0, vec4(8.0));\n"
    "            col = mix(col, u_base * 0.86, cover(dl));\n"
    "        }\n"
    "        vec3 glass = vec3(0.045, 0.047, 0.05) + 0.03 * smoothstep(0.0, 1.0, 1.0 - (p.y - r.y) / r.w);\n"
    "        col = mix(col, glass, cover(dw));\n"
    "    }\n"
    "    // D-pad\n"
    "    vec2 dp = vec2(u_cbot.x * 0.5, u_cbot.y + 58.0);\n"
    "    col = mix(col, u_base * 0.8, cover(min(sd_box(p, dp, vec2(45.0, 16.0), vec4(6.0)), sd_box(p, dp, vec2(16.0, 45.0), vec4(6.0)))) * 0.6);\n"
    "    float darm = min(sd_box(p, dp, vec2(42.0, 13.0), vec4(4.0)), sd_box(p, dp, vec2(13.0, 42.0), vec4(4.0)));\n"
    "    vec3 btn = shade_plastic(u_btn, darm, p, 0.5);\n"
    "    btn *= 1.0 - 0.18 * smoothstep(10.0, 0.0, length(p - dp));          // dimple in the middle\n"
    "    col = mix(col, btn, cover(darm));\n"
    "    // A B X Y\n"
    "    vec2 ab = vec2(W - u_cbot.x * 0.5, u_cbot.y + 58.0);\n"
    "    vec2 offs[4] = vec2[4](vec2(30.0, 0.0), vec2(0.0, 30.0), vec2(0.0, -30.0), vec2(-30.0, 0.0));\n"
    "    for (int k = 0; k < 4; k++) {\n"
    "        vec2 c = ab + offs[k];\n"
    "        col = mix(col, u_base * 0.75, cover(sd_circle(p, c, 15.5)) * 0.6);\n"
    "        float db = sd_circle(p, c, 13.0);\n"
    "        vec3 bc = u_btn * (1.0 + 0.12 * clamp(-(p.y - c.y + p.x - c.x) / 18.0, -1.0, 1.0));\n"
    "        col = mix(col, shade_plastic(bc, db, p, 0.3), cover(db));\n"
    "    }\n"
    "    // START / SELECT\n"
    "    for (int k = 0; k < 2; k++) {\n"
    "        vec2 c = ab + vec2(4.0, 78.0 + 26.0 * float(k));\n"
    "        col = mix(col, u_base * 0.75, cover(sd_circle(p, c, 8.5)) * 0.6);\n"
    "        float db = sd_circle(p, c, 6.5);\n"
    "        col = mix(col, shade_plastic(u_btn, db, p, 0.3), cover(db));\n"
    "    }\n"
    "    return vec4(col, 1.0);\n"
    "}\n"
    "\n"
    "vec3 shade(bool in_bot, vec2 p) {                 // one screen at canvas point p (gamma-encoded)\n"
    "    vec4 r = in_bot ? u_bot : u_top;\n"
    "    vec2 tx = in_bot ? u_botx : u_topx;\n"
    "    u_lo = vec2(tx.x / u_texw, in_bot ? 0.0 : 0.5); u_hi = vec2((tx.x + tx.y) / u_texw, in_bot ? 0.5 : 1.0);\n"
    "    g_duv = vec2(tx.y / (r.z * u_view.z * u_texw), 192.0 / (r.w * u_view.z * 384.0)); g_dp = tx.y / (r.z * u_view.z);\n"
    "    vec2 sp = (p - r.xy) * vec2(tx.y, 192.0) / r.zw;          // DS pixels\n"
    "    if (u_lcd == 0) {                             // sharp bilinear: exact pixels, even edges at any size\n"
    "        vec2 tsz = vec2(textureSize(u_src, 0));\n"
    "        vec2 t = vec2((sp.x + tx.x) / u_texw, (in_bot ? 0.5 : 1.0) - sp.y / 384.0) * tsz - 0.5;\n"
    "        vec2 i = floor(t), f = t - i;\n"
    "        vec2 s = 1.0 / max(g_duv * tsz, vec2(1e-4));\n"
    "        f = clamp((f - 0.5) * s + 0.5, 0.0, 1.0);\n"
    "        return textureGrad(u_src, keep_in((i + 0.5 + f) / tsz, g_duv), vec2(g_duv.x, 0.0), vec2(0.0, g_duv.y)).rgb;\n"
    "    }\n"
    "    return pow(clamp(screen(sp, in_bot ? 1 : 0), 0.0, 1.0), vec3(1.0 / 2.2));\n"
    "}\n"
    "\n"
    "vec3 edgecol(int bottom, float ox) {            // a screen's outer edge (top and bottom rows, column ox), linear, as composed\n"
    "    vec3 sum = vec3(0.0);\n"
    "    float dx = bottom != 0 ? u_botx.x : u_topx.x, y0 = bottom != 0 ? 0.5 : 1.0;\n"
    "    for (int i = 0; i < 20; i++) {                // (few: drawn for every pixel around the screens)\n"
    "        vec2 q = i < 16 ? vec2((float(i & 7) + 0.5) * 32.0, i < 8 ? 0.5 : 191.5) : vec2(ox, (float(i - 16) + 0.5) * 48.0);\n"
    "        vec3 c = textureLod(u_src, vec2((q.x + dx) / u_texw, y0 - q.y / 384.0), 0.0).rgb;\n"
    "        sum += u_src_linear != 0 ? c : to_lin(c);\n"
    "    }\n"
    "    return sum / 20.0;\n"
    "}\n"
    "\n"
    "vec3 bdcol(vec2 p) {                              // the backdrop at canvas point p, as shown (with the game's fades)\n"
    "    vec2 uv = clamp((p - u_bdrect.xy) / u_bdrect.zw, 0.0, 1.0);\n"
    "    vec3 c = texture(u_bdtex, uv).rgb;\n"
    "    // next to the screens, the art in DS pixels like theirs (the same grid), smooth further out\n"
    "    float d = max(u_bdscr.x - p.x, p.x - (u_bdscr.x + u_bdscr.z));   // (DS pixels from the screen(s))\n"
    "    if (u_bdpix > 0.0 && d < u_bdpix) {\n"
    "        vec2 q = (floor(p - u_bdscr.xy) + 0.5 + u_bdscr.xy - u_bdrect.xy) / u_bdrect.zw;\n"
    "        float lod = log2(max(1.0, float(textureSize(u_bdtex, 0).x) / u_bdrect.z));\n"
    "        c = mix(textureLod(u_bdtex, clamp(q, 0.0, 1.0), lod).rgb, c, smoothstep(0.0, u_bdpix, d));\n"
    "    }\n"
    "    float t = smoothstep(190.0, 194.0, p.y);       // (top screen's rows, bottom screen's rows)\n"
    "    return clamp(c * mix(u_bdalpha2.x, u_bdalpha2.y, t) + mix(u_bdwhite2.x, u_bdwhite2.y, t), 0.0, 1.0);\n"
    "}\n"
    "\n"
    "void main() {\n"
    "    vec2 wp = vec2(gl_FragCoord.x, u_win.y - gl_FragCoord.y);\n"
    "    vec2 p = (wp - u_view.xy) / u_view.z;\n"
    "    px = 1.0 / u_view.z;\n"
    "    vec3 outc;                                       // gamma-encoded result\n"
    "    bool in_top = all(greaterThanEqual(p, u_top.xy)) && all(lessThan(p, u_top.xy + u_top.zw));\n"
    "    bool in_bot = all(greaterThanEqual(p, u_bot.xy)) && all(lessThan(p, u_bot.xy + u_bot.zw));\n"
    "    if (u_bclip.y > 0.0) in_bot = in_bot && p.y >= u_bclip.x && p.y < u_bclip.y;\n"
    "    if (in_top || in_bot) {\n"
    "        bool both = in_top && in_bot;\n"
    "        bool fb = both ? u_front != 0 : in_bot;      // the screen in front\n"
    "        outc = shade(fb, p);\n"
    "        if (both && u_alpha < 0.999) outc = mix(shade(!fb, p), outc, u_alpha);   // see-through: the other one behind it\n"
    "    } else if (u_fillon != 0) {\n"
    "        vec3 lin = mix(edgecol(0, 0.5), edgecol(1, 255.5), smoothstep(-24.0, 24.0, p.x - u_canvas.x * 0.5));\n"
    "        if (u_lcd != 0) {                            // (as screen() shows a colour; without the LCD look the screens are the picture as it is)\n"
    "            if (u_lcdcolor != 0) lin = clamp(DSL * lin * DSL_LUM, 0.0, 1.0);\n"
    "            lin = lin * u_backlight; lin = lin * (1.0 - 0.002) + 0.002 * u_backlight;\n"
    "        }\n"
    "        outc = pow(clamp(lin, 0.0, 1.0), vec3(1.0 / 2.2));\n"
    "    } else if (u_bdalpha > 0.0 || u_bdwhite > 0.0) {\n"
    "        outc = bdcol(p);\n"
    "    } else if (u_shell != 0 && u_skinmode != 0) {\n"
    "        vec3 bg = vec3(0.055, 0.058, 0.065) * (1.0 - 0.35 * length((p - u_canvas * 0.5) / u_canvas));\n"
    "        vec4 c = texture(u_skintex, p * u_skinscale);\n"
    "        bool inside = all(greaterThanEqual(p, vec2(0.0))) && all(lessThan(p, u_canvas));\n"
    "        outc = inside ? mix(bg, c.rgb, c.a) : bg;\n"
    "    } else if (u_shell != 0) {\n"
    "        outc = dslite(p).rgb;\n"
    "    } else {\n"
    "        outc = vec3(0.0);\n"
    "    }\n"
    "    o_color = vec4(outc, 1.0);\n"
    "}\n";

/* LCD motion blur: each frame is mixed with what the screen still shows
 * from the previous ones (kept in linear light). */
static const char* FS_GHOST =
    "#version 330 core\n"
    "in vec2 v_uv; out vec4 o_color; uniform sampler2D u_cur, u_prev; uniform float u_keep;\n"
    "void main() { vec3 c = pow(texture(u_cur, v_uv).rgb, vec3(2.2)); vec3 p = texture(u_prev, v_uv).rgb;\n"
    "  o_color = vec4(mix(c, p, u_keep), 1.0); }\n";

/* OpenGL ES (phones) speaks nearly the same language: another version line, number sizes said, and no
 * "noperspective": the same straight-line interpolation is had by multiplying with w before and 1/w after. */
static int g_gles;
void gl_render_set_es(int on) { g_gles = on; }
static const char HEAD_GL[] = "#version 330 core\n#define SCREEN_LINEAR noperspective\n#define SL_OUT 1.0\n#define SL_IN 1.0\n";
static const char HEAD_ES[] = "#version 310 es\nprecision highp float; precision highp int; precision highp sampler2D; precision highp usampler2D; "
                              "precision highp isampler2D;\n#define SCREEN_LINEAR\n#define SL_OUT gl_Position.w\n#define SL_IN gl_FragCoord.w\n";
static GLuint compile(GLenum type, const char* src) {
    GLuint s = p_glCreateShader(type);
    static const char VER[] = "#version 330 core\n";
    if (!strncmp(src, VER, sizeof VER - 1)) src += sizeof VER - 1;
    const char* parts[2] = { g_gles ? HEAD_ES : HEAD_GL, src };
    p_glShaderSource(s, 2, parts, NULL);
    p_glCompileShader(s);
    GLint ok; p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char log[2048]; p_glGetShaderInfoLog(s, sizeof log, NULL, log); fprintf(stderr, "GL shader error:\n%s\n", log); return 0; }
    return s;
}

static GLuint program(const char* vs, const char* fs, int poly) {
    GLuint p = p_glCreateProgram();
    GLuint a = compile(GL_VERTEX_SHADER, vs), b = compile(GL_FRAGMENT_SHADER, fs);
    if (!a || !b) return 0;
    p_glAttachShader(p, a); p_glAttachShader(p, b);
    if (poly) {
        p_glBindAttribLocation(p, 0, "a_pos"); p_glBindAttribLocation(p, 1, "a_color");
        p_glBindAttribLocation(p, 2, "a_tex"); p_glBindAttribLocation(p, 3, "a_attr"); p_glBindAttribLocation(p, 4, "a_edge");
    } else p_glBindAttribLocation(p, 0, "a_pos");
    p_glLinkProgram(p);
    GLint ok; p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[2048]; p_glGetProgramInfoLog(p, sizeof log, NULL, log); fprintf(stderr, "GL link error:\n%s\n", log); return 0; }
    return p;
}

/* ---------------------------------------------------------------- state */
static int g_scale = 2;
static GLuint tex_move, tex_layer;
static GLuint prog_aob, prog_poly, prog_post, prog_ao, prog_hdown, prog_hblur, prog_hd, prog_comp, prog_copy, prog_piece, prog_screen, prog_ghost, prog_ff, prog_ovl;
static GLuint ovl_tex; static int ovl_w, ovl_h;                 /* the in-game menu (gl_set_overlay) */
static GLuint chat_tex; static int chat_w, chat_h;              /* the chat box (gl_set_chat) */
static GLuint info_tex; static int info_w, info_h;              /* the enemy info panel (gl_set_info) */
static GLuint log_tex; static int log_w, log_h;                 /* the battle log (gl_set_log) */
static GLuint ghost_tex[2], ghost_fbo[2]; static int ghost_cur = -1, ghost_w, ghost_h;
static GLuint bd_tex[GL_MAX_BACKDROPS];                     /* the main menu's art, one per time of day */
static GLuint skin_tex; static int skin_w, skin_h;          /* console photo (View > Console colour) */
static GLuint vao_poly, vbo_poly, vao_quad, vbo_quad, vao_bit, vbo_bit, prog_bit, prog_water;
static GLuint samplers[18];                                   /* [s_mode * 3 + t_mode]: clamp, repeat, mirror; +9: filtered (HD text textures) */
/* ...always smooth: above 1x, textures with alpha levels (A3I5, A5I3: shadows,
 * glows, light) are drawn filtered, so their soft edges stay a gradient; at
 * the DS's blocky texels they turned into rings of flat steps */
static GLuint samplers_soft[9];
int g_gl_soft_alpha = 1;
int g_gl_bars;                                                 /* widescreen: black sides for this scene */
int g_gl_soft_shade;                                           /* smooth shading: the toon table's steps as a ramp */
static GLuint white_tex;

typedef struct {
    GLuint fbo, color, attr, depth;                            /* polygon pass */
    GLuint aob_fbo, aob, lampb;                                /* ...smoothed */
    GLuint ao_fbo, ao, lamp;                                         /* scenery shading, at half the size */
    GLuint post_fbo, post;                                     /* after edge marking / fog */
    int valid;
} Fb3D;
static Fb3D g_fb[2];
static GLuint noise_tex, hd_both;                            /* random dots, 256 x 256; the two quarter-size ones together */
static GLuint hd_tex[6], hd_fbo[6];                          /* the HD-2D look: the picture before it; at a quarter: blurred (2), glow (2); the picture with its water */
int g_hd2d =
#ifdef DQIX_MOBILE
    2;
#else
    0;
#endif
int g_hd2d_water = 1, g_hd2d_mist = 1, g_hd2d_battle = 1;            /* its water, its mist and light in shafts, its light from spells */
int g_see_through =                                            /* what hides the hero is cut away before him */
#ifdef DQIX_MOBILE
    1;
#else
    0;
#endif
int g_hd2d_lamps = 1, g_hd2d_motes = 1, g_hd2d_clouds = 1;           /* its fire and lamp light, its things in the air, its clouds' shadows */
int g_hd2d_blur = 1;                                           /* HD-2D look: 0 off, 1 soft, 2 full; and its miniature blur */
static int g_fb_latest = -1, g_fb_shown = -1;                  /* rendered last / visible this frame */
static int g_calm, g_ao_div = 2, g_ao_w, g_ao_h;               /* how much is left out to be quick (gl_render_calm); the light's size: a part of the picture's */
static int g_fb_w, g_fb_h;                                     /* one DS screen at scale */
static int g_wside, g_fb3_w;                                   /* widescreen: DS pixels added each side; 3D / final width at scale */
static int g_wide_shown = -1;                                  /* the screen composed wide last: 0 top, 1 bottom, -1 none */
static float g_half_w = 128.0f;                                /* the frame being drawn: half its width (DS pixels) */

static GLuint tex_col[2], tex_c2, tex_info;                   /* 2D inputs (per engine color; engine A extras) */
static GLuint tex_tx_notext[2], tex_tx_slot[2], tex_tx_inst, tex_atlas;   /* HD text */
static uint8_t g_atlas_made[TXG_NCELLS];
static GLuint final_fbo, final_tex;                            /* both screens, stacked, at scale */
static GLuint held_fbo, held_tex; static int held_w, held_h;   /* gl_hold(): a picture kept for later */
static int g_ready;

const int* g_gl_scale = &g_scale;

/* ---------------------------------------------------------------- textures */
typedef struct { uint32_t ti, pl; uint64_t hash; GLuint tex; int w, h; uint64_t checked, used; int live, hd; int lab, lbx, lby, labok; GLuint up, pk; int alt; } TexEntry;   /* alt: 1 a texture pack's picture (pk), 2 upscaled (up) */
#define TEXCACHE 4096
static TexEntry g_texcache[TEXCACHE];
static int g_smooth;                                           /* smooth textures (bilinear filtering) */
int g_gl_outline = 1;                                          /* above 1x: 1 thin, 2 medium, 0 the DS's rule */
static uint64_t g_frameno;
static uint8_t* g_decode;

static TexEntry* tex_lookup(uint32_t ti, uint32_t pl) {
    uint32_t key = (ti & 0x3FF0FFFFu);                        /* without repeat/flip/transform bits */
    uint32_t h = (key * 2654435761u) ^ (pl * 40503u);
    TexEntry* free_slot = NULL;
    for (int k = 0; k < 16; k++) {
        TexEntry* e = &g_texcache[(h + (uint32_t)k) & (TEXCACHE - 1)];
        if (e->live && e->ti == key && e->pl == pl) return e;
        if (!e->live && !free_slot) free_slot = e;
    }
    if (!free_slot) {                                          /* evict the least recently used in the probe window */
        TexEntry* lru = NULL;
        for (int k = 0; k < 16; k++) { TexEntry* e = &g_texcache[(h + (uint32_t)k) & (TEXCACHE - 1)]; if (!lru || e->used < lru->used) lru = e; }
        p_glDeleteTextures(1, &lru->tex);
        if (lru->up) { p_glDeleteTextures(1, &lru->up); lru->up = 0; }
        lru->pk = 0; lru->alt = 0;
        lru->live = 0;
        free_slot = lru;
    }
    memset(free_slot, 0, sizeof *free_slot);
    free_slot->ti = key; free_slot->pl = pl; free_slot->live = 1; free_slot->checked = 0;
    p_glGenTextures(1, &free_slot->tex);
    return free_slot;
}

/* Performance counters, read and reset by the frontend each frame (bug reports). */
GlStats g_gl_stats;
static char g_gl_name[300];
const char* gl_renderer_name(void) { return g_gl_name; }
static int g_scale_set = 2;
int gl_render_scale(void) { return g_scale_set; }                /* as set */
int gl_render_scale_now(void) { return g_scale; }
static double perf_ms(void) { return (double)SDL_GetPerformanceCounter() * 1000.0 / (double)SDL_GetPerformanceFrequency(); }

/* Smooth textures: a see-through texel's colour is never shown, but filtering
 * mixes it into its neighbours' (a dark fringe around every cut-out). Give
 * each one the average colour of the solid texels around it (two rounds, so
 * thin gaps fill too). Harmless without filtering: it stays see-through. */
static void bleed(uint8_t* px, int w, int h) {
    for (int round = 0; round < 2; round++) {
        int changed = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint8_t* p = px + ((size_t)y * w + x) * 4;
                if (p[3]) continue;                                   /* solid (or already filled: alpha 1) */
                int r = 0, g = 0, b = 0, n = 0;
                for (int dy = -1; dy <= 1; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int xx = (x + dx + w) % w, yy = (y + dy + h) % h;   /* textures usually repeat */
                        const uint8_t* q = px + ((size_t)yy * w + xx) * 4;
                        if (q[3]) { r += q[0]; g += q[1]; b += q[2]; n++; }
                    }
                if (n) { p[0] = (uint8_t)(r / n); p[1] = (uint8_t)(g / n); p[2] = (uint8_t)(b / n); p[3] = 1; changed = 1; }   /* alpha 1 for now: counts as solid next round */
            }
        if (!changed) break;
    }
    for (size_t i = 0; i < (size_t)w * h; i++) if (px[i * 4 + 3] == 1) px[i * 4 + 3] = 0;
}

/* ---------------------------------------------------------------- Mods: texture packs, upscaled textures
 * From romusan495's PR #8 (texture packs, dumping, xBR upscaling), adapted:
 * the game's own texture is always kept too (held compare key, Mods menu). */
/* Upscaled textures: xBR's corner rule (Hyllian's xBR, level 1) at f times
 * the size. Each texel's four corners look at the texels around them: where
 * those form an edge across the corner, the corner takes the neighbour's
 * colour along a 45-degree line, smoothed over one sub-texel. Then the GPU
 * filters the result (HD sampler), so slopes and curves stay clean instead of
 * turning into blurred blocks. Textures repeat, so the neighbours wrap. */
static uint8_t* g_upbuf;
static int xdist(const uint8_t* a, const uint8_t* b) {
    int dr = a[0] - b[0], dg = a[1] - b[1], db = a[2] - b[2], da = a[3] - b[3];
    int y = (299 * dr + 587 * dg + 114 * db) / 1000, u = (-169 * dr - 331 * dg + 500 * db) / 1000, v = (500 * dr - 419 * dg - 81 * db) / 1000;
    return 48 * abs(y) + 7 * abs(u) + 6 * abs(v) + 48 * abs(da);
}
static void xbr_upscale(const uint8_t* src, int w, int h, int f, uint8_t* dst) {
#define XP(ox, oy) (src + ((size_t)(((y + (oy) * sy) % h + h) % h) * w + (size_t)(((x + (ox) * sx) % w + w) % w)) * 4)
    int ow = w * f;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t* E = src + ((size_t)y * w + x) * 4;
            const uint8_t* N[4] = { 0 };                       /* per corner (sx, sy): the colour it takes, or none */
            for (int q = 0; q < 4; q++) {
                int sx = q & 1 ? 1 : -1, sy = q & 2 ? 1 : -1;
                const uint8_t *F = XP(1, 0), *H = XP(0, 1), *I = XP(1, 1), *B = XP(0, -1), *D = XP(-1, 0), *C = XP(1, -1), *G = XP(-1, 1);
                const uint8_t *F4 = XP(2, 0), *H5 = XP(0, 2), *I4 = XP(2, 1), *I5 = XP(1, 2);
                int wd1 = xdist(E, C) + xdist(E, G) + xdist(I, F4) + xdist(I, H5) + 4 * xdist(H, F);
                int wd2 = xdist(H, D) + xdist(H, I5) + xdist(F, I4) + xdist(F, B) + 4 * xdist(E, I);
                int eF = xdist(E, F), eH = xdist(E, H);
                if (wd1 < wd2 && eF > 0 && eH > 0) N[q] = eF <= eH ? F : H;
            }
            for (int j = 0; j < f; j++)
                for (int i = 0; i < f; i++) {
                    float fx = ((float)i + 0.5f) / (float)f - 0.5f, fy = ((float)j + 0.5f) / (float)f - 0.5f;
                    int q = (fx >= 0) | (fy >= 0) << 1;
                    uint8_t* o = dst + ((size_t)(y * f + j) * ow + (size_t)(x * f + i)) * 4;
                    float a = 0;
                    if (N[q]) { float t = (fabsf(fx) + fabsf(fy) - 0.5f) * (float)f * 0.5f + 0.5f; a = t < 0 ? 0 : t > 1 ? 1 : t; }
                    for (int c = 0; c < 4; c++) o[c] = (uint8_t)((float)E[c] + ((N[q] ? (float)N[q][c] : 0) - (float)E[c]) * a + 0.5f);
                }
        }
#undef XP
}

/* ---------------------------------------------------------------- HD texture packs
 * Each texture the game uses is known by a name made from what it looks like
 * (a hash of its size and decoded pixels: the same picture has the same name
 * wherever the game puts it in VRAM). textures/<name>.png (in any folder
 * under textures/) is drawn instead, at its own size, filtered and mipmapped.
 * "Dump textures" writes every new one to textures/dump/<name>.png, the
 * starting point for making a pack. */
#include "stb_image_write.h"
#include "stb_image.h"                                         /* implemented in frontend_sdl.c */
#ifdef _WIN32
#include <io.h>
#include <direct.h>
#define mkdir_one(p) _mkdir(p)
#else
#include <dirent.h>
#include <sys/stat.h>
#define mkdir_one(p) mkdir(p, 0777)
#endif

#define PACK_DIR "textures"
typedef struct { uint64_t key; char* path; GLuint tex; int w, h; uint64_t used; } PackTex;
static PackTex* g_pack;                                        /* open addressing, g_pack_cap a power of two */
static int g_pack_n, g_pack_cap, g_pack_on = 1, g_dump_on, g_pack_loaded;
static int g_texup;                                            /* Mods > Upscale 3D textures (xbr_upscale) */
int g_tex_compare;                                             /* held: the game's own textures, to compare */
static int g_pack_live;                                        /* HD textures in the GPU */
#define PACK_LIVE_MAX 3000
static uint64_t* g_dumped; static int g_dumped_n, g_dumped_cap;

static uint64_t tex_key(const uint8_t* rgba, int w, int h) {   /* FNV-1a 64 of w, h and the pixels (see-through ones as 0) */
    uint64_t k = 0xCBF29CE484222325ull;
    uint32_t wh[2] = { (uint32_t)w, (uint32_t)h };
    const uint8_t* b = (const uint8_t*)wh;
    for (int i = 0; i < 8; i++) k = (k ^ b[i]) * 0x100000001B3ull;
    for (size_t i = 0; i < (size_t)w * h; i++) {
        const uint8_t* p = rgba + i * 4;
        uint32_t v = p[3] ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24 : 0;
        for (int j = 0; j < 4; j++, v >>= 8) k = (k ^ (v & 0xFF)) * 0x100000001B3ull;
    }
    return k;
}

static PackTex* pack_find(uint64_t key, int add) {
    if (add && (g_pack_n + 1) * 2 > g_pack_cap) {               /* grow */
        int ncap = g_pack_cap ? g_pack_cap * 2 : 1024;
        PackTex* n = calloc((size_t)ncap, sizeof *n);
        for (int i = 0; i < g_pack_cap; i++) if (g_pack[i].path) {
            uint32_t j = (uint32_t)(g_pack[i].key ^ g_pack[i].key >> 32) & (uint32_t)(ncap - 1);
            while (n[j].path) j = (j + 1) & (uint32_t)(ncap - 1);
            n[j] = g_pack[i];
        }
        free(g_pack); g_pack = n; g_pack_cap = ncap;
    }
    if (!g_pack_cap) return NULL;
    uint32_t j = (uint32_t)(key ^ key >> 32) & (uint32_t)(g_pack_cap - 1);
    while (g_pack[j].path) { if (g_pack[j].key == key) return &g_pack[j]; j = (j + 1) & (uint32_t)(g_pack_cap - 1); }
    if (!add) return NULL;
    g_pack[j].key = key; g_pack_n++;
    return &g_pack[j];
}

static void pack_add_file(const char* dir, const char* name) {  /* <16 hex digits>.png */
    size_t n = strlen(name);
    if (n != 20 || strcmp(name + 16, ".png") != 0) return;
    uint64_t key = 0;
    for (int i = 0; i < 16; i++) {
        char c = name[i]; int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return;
        key = key << 4 | (uint64_t)v;
    }
    PackTex* t = pack_find(key, 1);
    if (t->path) return;                                       /* the first one found wins */
    size_t len = strlen(dir) + n + 2;
    t->path = malloc(len); snprintf(t->path, len, "%s/%s", dir, name);
}

static void pack_scan(const char* dir, int depth) {             /* every folder under textures/ except dump/ */
    if (depth > 8) return;
#ifdef _WIN32
    char pat[1024]; snprintf(pat, sizeof pat, "%s/*", dir);
    struct _finddata_t fd; intptr_t h = _findfirst(pat, &fd);
    if (h == -1) return;
    do {
        if (fd.name[0] == '.') continue;
        if (fd.attrib & _A_SUBDIR) {
            if (depth == 0 && !strcmp(fd.name, "dump")) continue;
            char sub[1024]; snprintf(sub, sizeof sub, "%s/%s", dir, fd.name); pack_scan(sub, depth + 1);
        } else pack_add_file(dir, fd.name);
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
#else
    DIR* d = opendir(dir);
    if (!d) return;
    struct dirent* e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char sub[1024]; snprintf(sub, sizeof sub, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(sub, &st) == 0 && S_ISDIR(st.st_mode)) { if (!(depth == 0 && !strcmp(e->d_name, "dump"))) pack_scan(sub, depth + 1); }
        else pack_add_file(dir, e->d_name);
    }
    closedir(d);
#endif
}

static void pack_unload(void) {
    for (int i = 0; i < g_pack_cap; i++) { if (g_pack[i].tex) p_glDeleteTextures(1, &g_pack[i].tex); free(g_pack[i].path); }
    free(g_pack); g_pack = NULL; g_pack_n = g_pack_cap = g_pack_live = 0; g_pack_loaded = 0;
}

static void pack_load_list(void) {
    if (g_pack_loaded) return;
    g_pack_loaded = 1;
    pack_scan(PACK_DIR, 0);
    if (g_pack_n) fprintf(stderr, "HD textures: %d in %s/\n", g_pack_n, PACK_DIR);
}

/* The HD texture for this picture, loaded into the GPU the first time (0 if none). */
static GLuint pack_texture(uint64_t key) {
    PackTex* t = pack_find(key, 0);
    if (!t) return 0;
    t->used = g_frameno;
    if (t->tex) return t->tex;
    if (t->w < 0) return 0;                                    /* couldn't be read */
    int w, h, ch;
    uint8_t* px = stbi_load(t->path, &w, &h, &ch, 4);
    if (!px) { fprintf(stderr, "HD textures: can't read %s\n", t->path); t->w = -1; return 0; }
    if (g_pack_live >= PACK_LIVE_MAX) {                        /* too many in the GPU: let the least recently used one go */
        PackTex* lru = NULL;
        for (int i = 0; i < g_pack_cap; i++) if (g_pack[i].tex && g_pack[i].used != g_frameno && (!lru || g_pack[i].used < lru->used)) lru = &g_pack[i];
        if (lru) {
            for (int i = 0; i < TEXCACHE; i++) if (g_texcache[i].live && g_texcache[i].pk == lru->tex) { g_texcache[i].w = 0; g_texcache[i].pk = 0; g_texcache[i].alt = 0; }   /* those decode again */
            p_glDeleteTextures(1, &lru->tex); lru->tex = 0; g_pack_live--;
        }
    }
    p_glGenTextures(1, &t->tex);
    p_glBindTexture(GL_TEXTURE_2D, t->tex);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    p_glGenerateMipmap(GL_TEXTURE_2D);
    stbi_image_free(px);
    t->w = w; t->h = h; g_pack_live++;
    return t->tex;
}

static void dump_texture(uint64_t key, const uint8_t* rgba, int w, int h) {
    for (int i = 0; i < g_dumped_n; i++) if (g_dumped[i] == key) return;   /* (few thousand at most) */
    if (g_dumped_n == g_dumped_cap) { g_dumped_cap = g_dumped_cap ? g_dumped_cap * 2 : 1024; g_dumped = realloc(g_dumped, sizeof *g_dumped * (size_t)g_dumped_cap); }
    g_dumped[g_dumped_n++] = key;
    char path[64]; snprintf(path, sizeof path, PACK_DIR "/dump/%016llx.png", (unsigned long long)key);
    FILE* f = fopen(path, "rb");
    if (f) { fclose(f); return; }                              /* dumped in an earlier run */
    mkdir_one(PACK_DIR); mkdir_one(PACK_DIR "/dump");
    stbi_write_png(path, w, h, 4, rgba, w * 4);
}

static void texcache_redo(void) { for (int i = 0; i < TEXCACHE; i++) g_texcache[i].w = 0; }   /* every texture decodes again */

void gl_set_texture_pack(int on) { g_pack_on = on != 0; if (!g_pack_on) pack_unload(); texcache_redo(); }
void gl_set_tex_upscale(int on) { on = on != 0; if (on != g_texup) { g_texup = on; texcache_redo(); } }
void gl_set_texture_dump(int on) { g_dump_on = on != 0; texcache_redo(); }
int gl_reload_texture_pack(void) { pack_unload(); texcache_redo(); if (g_pack_on) pack_load_list(); return g_pack_n; }

static int g_hd_text = 0;
int tx_tex_tagged(uint32_t teximg);

static GLuint texture_for(uint32_t ti, uint32_t pl, int* w, int* h, int* hd) {
    TexEntry* e = tex_lookup(ti, pl);
    gpu3d_tex_size(ti, w, h);
    e->used = g_frameno;
    if (e->checked != g_frameno) {
        e->checked = g_frameno;
        uint64_t hs = gpu3d_texture_hash(ti, pl);
        int small16 = g_hd_text && ((ti >> 26) & 7) == 3 && *w <= 64 && *h <= 64;
        int want_hd = small16 && g_tx_any && tx_tex_any(ti);
        int lbx = e->lbx, lby = e->lby, lab = e->lab;               /* a label as a texture: looked up when its contents change */
        if (small16 && !want_hd && (hs != e->hash || !e->labok)) { lab = tx_label_texture(ti, &lbx, &lby); e->lab = lab; e->lbx = lbx; e->lby = lby; e->labok = 1; }
        if (!small16 || want_hd) lab = -1;
        if (lab >= 0) want_hd = 2 + lab;
        if (hs != e->hash || e->w != *w || e->h != *h || want_hd != e->hd) {
            double t0 = perf_ms();
            e->hash = hs; e->w = *w; e->h = *h;
            gpu3d_decode_texture(ti, pl, g_decode);
            e->hd = 0;
            if (want_hd) {                                       /* HD text: a texture with letters, made larger with them sharp */
                static uint8_t big[64 * TXG_S * 64 * TXG_S * 4];
                if (want_hd >= 2 ? txg_texture_label(ti, pl, g_decode, *w, *h, lab, lbx, lby, big) : txg_texture_hd(ti, pl, g_decode, *w, *h, big)) {
                    e->hd = want_hd;
                    bleed(big, *w * TXG_S, *h * TXG_S);
                    p_glBindTexture(GL_TEXTURE_2D, e->tex);
                    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, *w * TXG_S, *h * TXG_S, 0, GL_RGBA, GL_UNSIGNED_BYTE, big);
                    p_glGenerateMipmap(GL_TEXTURE_2D);
                }
            }
            e->alt = 0; e->pk = 0;
            if (!e->hd && (g_pack_on || g_dump_on)) {              /* Mods: a texture pack's picture for it, and dumping */
                if (g_pack_on) pack_load_list();
                uint64_t key = tex_key(g_decode, *w, *h);
                if (g_dump_on) dump_texture(key, g_decode, *w, *h);
                if (g_pack_on && g_pack_n && (e->pk = pack_texture(key))) e->alt = 1;
            }
            if (!e->hd && !e->alt && g_texup && *w * *h <= 256 * 256) {   /* Mods: upscaled, 4x (2x for the big ones) */
                static uint8_t up_src[256 * 256 * 4];
                int f = *w * *h <= 128 * 128 ? 4 : 2;
                memcpy(up_src, g_decode, (size_t)*w * *h * 4);
                bleed(up_src, *w, *h);
                if (!g_upbuf) g_upbuf = malloc((size_t)512 * 512 * 16);
                xbr_upscale(up_src, *w, *h, f, g_upbuf);
                if (!e->up) p_glGenTextures(1, &e->up);
                p_glBindTexture(GL_TEXTURE_2D, e->up);
                p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, *w * f, *h * f, 0, GL_RGBA, GL_UNSIGNED_BYTE, g_upbuf);
                p_glGenerateMipmap(GL_TEXTURE_2D);
                e->alt = 2;
            }
            if (g_smooth && !e->hd) bleed(g_decode, *w, *h);
            if (!e->hd) {                                        /* the game's own (also kept for the compare key) */
            p_glBindTexture(GL_TEXTURE_2D, e->tex);
            p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, *w, *h, 0, GL_RGBA, GL_UNSIGNED_BYTE, g_decode);
            }
            g_gl_stats.uploads++; g_gl_stats.upload_texels += *w * *h; g_gl_stats.upload_ms += perf_ms() - t0;
        }
    }
    if (e->alt && !e->hd && !g_tex_compare) { if (hd) *hd = 1; return e->alt == 1 ? e->pk : e->up; }
    if (hd) *hd = e->hd;
    return e->tex;
}

/* ---------------------------------------------------------------- setup */
static GLuint new_tex(GLint ifmt, int w, int h, GLenum fmt, GLenum type, GLint filter) {
    GLuint t; p_glGenTextures(1, &t);
    p_glBindTexture(GL_TEXTURE_2D, t);
    p_glTexImage2D(GL_TEXTURE_2D, 0, ifmt, w, h, 0, fmt, type, NULL);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static void make_fbs(void) {
    g_fb_w = 256 * g_scale; g_fb_h = 192 * g_scale;
    g_fb3_w = (256 + 2 * g_wside) * g_scale;
    /* the light is soft: half the size does up to 4x, about 400 rows at any scale; fewer when it has to be quick */
    g_ao_div = (g_scale + 1) / 2 < 2 ? 2 : (g_scale + 1) / 2; g_ao_div += g_calm > 1 ? 2 : g_calm;
    if (g_ao_div > g_scale && g_scale > 1) g_ao_div = g_scale;
    g_ao_w = (g_fb3_w + g_ao_div - 1) / g_ao_div; g_ao_h = (g_fb_h + g_ao_div - 1) / g_ao_div;
    for (int i = 0; i < 2; i++) {
        Fb3D* f = &g_fb[i];
        f->color = new_tex(GL_RGBA8, g_fb3_w, g_fb_h, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
        f->attr  = new_tex(GL_RGBA8, g_fb3_w, g_fb_h, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
        f->depth = new_tex(GL_DEPTH24_STENCIL8, g_fb3_w, g_fb_h, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, GL_NEAREST);   /* stencil: the DS's per-pixel flags (see the drawing) */
        p_glGenFramebuffers(1, &f->fbo);
        p_glBindFramebuffer(GL_FRAMEBUFFER, f->fbo);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, f->color, 0);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, f->attr, 0);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, f->depth, 0);
        GLenum bufs[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
        p_glDrawBuffers(2, bufs);
        if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) fprintf(stderr, "GL: 3D framebuffer incomplete\n");
        f->post = new_tex(GL_RGBA8, g_fb3_w, g_fb_h, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
        p_glGenFramebuffers(1, &f->post_fbo);
        p_glBindFramebuffer(GL_FRAMEBUFFER, f->post_fbo);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, f->post, 0);
        for (int k = 0; k < 2; k++) {
            GLuint t[2]; for (int j = 0; j < 2; j++) t[j] = new_tex(GL_RGBA8, g_ao_w, g_ao_h, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
            p_glGenFramebuffers(1, k ? &f->aob_fbo : &f->ao_fbo);
            p_glBindFramebuffer(GL_FRAMEBUFFER, k ? f->aob_fbo : f->ao_fbo);
            for (int j = 0; j < 2; j++) p_glFramebufferTexture2D(GL_FRAMEBUFFER, j ? GL_COLOR_ATTACHMENT1 : GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t[j], 0);
            p_glDrawBuffers(2, bufs);
            if (k) { f->aob = t[0]; f->lampb = t[1]; } else { f->ao = t[0]; f->lamp = t[1]; }
        }
        f->valid = 0;
    }
    for (int i = 0; i < 6; i++) {
        int q = i >= 1 && i <= 4;
        hd_tex[i] = new_tex(GL_RGBA8, q ? (g_fb3_w + 3) / 4 : g_fb3_w, q ? (g_fb_h + 3) / 4 : g_fb_h, GL_RGBA, GL_UNSIGNED_BYTE, q ? GL_LINEAR : GL_NEAREST);
        p_glGenFramebuffers(1, &hd_fbo[i]);
        p_glBindFramebuffer(GL_FRAMEBUFFER, hd_fbo[i]);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hd_tex[i], 0);
    }
    p_glGenFramebuffers(1, &hd_both); p_glBindFramebuffer(GL_FRAMEBUFFER, hd_both);
    for (int j = 0; j < 2; j++) p_glFramebufferTexture2D(GL_FRAMEBUFFER, j ? GL_COLOR_ATTACHMENT1 : GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, hd_tex[1 + 2 * j], 0);
    { GLenum two[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 }; p_glDrawBuffers(2, two); }
    if (!noise_tex) {
        static uint8_t dots[256 * 256 * 4]; uint32_t x = 2463534242u;
        for (int i = 0; i < 256 * 256; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; memset(dots + i * 4, (int)(x >> 24), 4); }
        noise_tex = new_tex(GL_RGBA8, 256, 256, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 256, GL_RGBA, GL_UNSIGNED_BYTE, dots);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT); p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    final_tex = new_tex(GL_RGBA8, g_fb3_w, g_fb_h * 2, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    p_glGenFramebuffers(1, &final_fbo);
    p_glBindFramebuffer(GL_FRAMEBUFFER, final_fbo);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, final_tex, 0);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    g_fb_latest = g_fb_shown = -1;
}

static void free_fbs(void) {
    for (int i = 0; i < 2; i++) {
        Fb3D* f = &g_fb[i];
        GLuint t[8] = { f->color, f->attr, f->depth, f->post, f->ao, f->lamp, f->aob, f->lampb }, b[4] = { f->fbo, f->post_fbo, f->ao_fbo, f->aob_fbo };
        p_glDeleteTextures(8, t); p_glDeleteFramebuffers(4, b);
    }
    p_glDeleteTextures(6, hd_tex); p_glDeleteFramebuffers(6, hd_fbo); p_glDeleteFramebuffers(1, &hd_both);
    p_glDeleteTextures(1, &final_tex); p_glDeleteFramebuffers(1, &final_fbo);
    if (held_tex) { p_glDeleteTextures(1, &held_tex); p_glDeleteFramebuffers(1, &held_fbo); held_tex = held_fbo = 0; held_w = held_h = 0; }
}

/* The largest 3D resolution this GPU can hold: widescreen up to 512 DS
 * pixels across, both screens 384 high in one texture. */
static int max_scale(void) {
    GLint m = 4096; p_glGetIntegerv(GL_MAX_TEXTURE_SIZE, &m);
    int s = (int)m / 512;
    return s < 1 ? 1 : s > GL_MAX_SCALE ? GL_MAX_SCALE : s;
}
int gl_render_max_scale(void) { return g_ready ? max_scale() : GL_MAX_SCALE; }

int gl_render_init(int scale) {
    if (!load_gl()) return 0;
    gpu_clock_init(); p_invalidate = (void (APIENTRY*)(GLenum, GLsizei, const GLenum*))gl_proc("glInvalidateFramebuffer");
    g_scale = g_scale_set = scale < 1 ? 1 : scale > max_scale() ? max_scale() : scale;
    prog_poly = program(VS_POLY, FS_POLY, 1);
    prog_post = program(VS_QUAD, FS_POST, 0);
    prog_bit = program(VS_BIT, FS_BIT, 0); prog_water = program(VS_QUAD, FS_WATER, 0);
    prog_ao = program(VS_QUAD, FS_AO, 0); prog_aob = program(VS_QUAD, FS_AOB, 0);
    prog_hdown = program(VS_QUAD, FS_HDOWN, 0); prog_hblur = program(VS_QUAD, FS_HBLUR, 0); prog_hd = program(VS_QUAD, FS_HD, 0);
    prog_comp = program(VS_QUAD, FS_COMP, 0);
    prog_copy = program(VS_QUAD, FS_COPY, 0);
    prog_piece = program(VS_QUAD, FS_PIECE, 0);
    prog_screen = program(VS_QUAD, FS_SCREEN, 0);
    prog_ghost = program(VS_QUAD, FS_GHOST, 0);
    prog_ff = program(VS_QUAD, FS_FF, 0);
    prog_ovl = program(VS_QUAD, FS_OVL, 0);
    if (!prog_poly || !prog_post || !prog_ao || !prog_aob || !prog_bit || !prog_water || !prog_hdown || !prog_hblur || !prog_hd || !prog_comp || !prog_copy || !prog_screen || !prog_ghost) return 0;
    p_glGenVertexArrays(1, &vao_poly); p_glBindVertexArray(vao_poly);
    p_glGenBuffers(1, &vbo_poly); p_glBindBuffer(GL_ARRAY_BUFFER, vbo_poly);
    GLsizei stride = VTX_FLOATS * sizeof(float);
    p_glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, stride, (void*)0);
    p_glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride, (void*)(4 * sizeof(float)));
    p_glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (void*)(8 * sizeof(float)));
    p_glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride, (void*)(10 * sizeof(float)));
    p_glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, stride, (void*)(14 * sizeof(float)));
    for (int i = 0; i < 5; i++) p_glEnableVertexAttribArray((GLuint)i);
    static const float quad[12] = { 0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1 };
    p_glGenVertexArrays(1, &vao_bit); p_glBindVertexArray(vao_bit);
    p_glGenBuffers(1, &vbo_bit); p_glBindBuffer(GL_ARRAY_BUFFER, vbo_bit);
    for (int i = 0; i < 3; i++) { p_glEnableVertexAttribArray((GLuint)i); p_glVertexAttribPointer((GLuint)i, 4, GL_FLOAT, GL_FALSE, 48, (void*)(size_t)(16 * i)); }
    p_glGenVertexArrays(1, &vao_quad); p_glBindVertexArray(vao_quad);
    p_glGenBuffers(1, &vbo_quad); p_glBindBuffer(GL_ARRAY_BUFFER, vbo_quad);
    p_glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    p_glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), (void*)0);
    p_glEnableVertexAttribArray(0);
    p_glGenSamplers(18, samplers);
    p_glGenSamplers(9, samplers_soft);
    static const GLint wrap[3] = { GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT };
    for (int i = 0; i < 9; i++) {
        p_glSamplerParameteri(samplers_soft[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        p_glSamplerParameteri(samplers_soft[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        p_glSamplerParameteri(samplers_soft[i], GL_TEXTURE_WRAP_S, wrap[i / 3]);
        p_glSamplerParameteri(samplers_soft[i], GL_TEXTURE_WRAP_T, wrap[i % 3]);
        p_glSamplerParameteri(samplers[i], GL_TEXTURE_MIN_FILTER, g_smooth ? GL_LINEAR : GL_NEAREST);
        p_glSamplerParameteri(samplers[i], GL_TEXTURE_MAG_FILTER, g_smooth ? GL_LINEAR : GL_NEAREST);
        p_glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_S, wrap[i / 3]);
        p_glSamplerParameteri(samplers[i], GL_TEXTURE_WRAP_T, wrap[i % 3]);
        p_glSamplerParameteri(samplers[9 + i], GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        p_glSamplerParameteri(samplers[9 + i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        if (SDL_GL_ExtensionSupported("GL_EXT_texture_filter_anisotropic") || SDL_GL_ExtensionSupported("GL_ARB_texture_filter_anisotropic"))
            p_glSamplerParameteri(samplers[9 + i], 0x84FE /* GL_TEXTURE_MAX_ANISOTROPY_EXT */, 8);   /* upscaled ground stays sharp into the distance */
        p_glSamplerParameteri(samplers[9 + i], GL_TEXTURE_WRAP_S, wrap[i / 3]);
        p_glSamplerParameteri(samplers[9 + i], GL_TEXTURE_WRAP_T, wrap[i % 3]);
    }
    static const uint8_t white[4] = { 255, 255, 255, 255 };
    white_tex = new_tex(GL_RGBA8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, white);
    tex_col[0] = new_tex(GL_RGBA8, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    tex_col[1] = new_tex(GL_RGBA8, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    tex_c2 = new_tex(GL_RGBA8, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    tex_info = new_tex(GL_RGBA8UI, 256, 192, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, GL_NEAREST);
    tex_move = new_tex(GL_R8UI, 32, 24, GL_RED_INTEGER, GL_UNSIGNED_BYTE, GL_NEAREST);
    tex_layer = new_tex(GL_R8UI, 256, 192, GL_RED_INTEGER, GL_UNSIGNED_BYTE, GL_NEAREST);
    for (int i = 0; i < 2; i++) {
        tex_tx_notext[i] = new_tex(GL_RGBA8, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
        tex_tx_slot[i] = new_tex(GL_RGBA16UI, 256, 192, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, GL_NEAREST);
    }
    tex_tx_inst = new_tex(GL_RGBA32I, TX_LIST_MAX, 2, GL_RGBA_INTEGER, GL_INT, GL_NEAREST);
    tex_atlas = new_tex(GL_R8, TXG_W, TXG_H, GL_RED, GL_UNSIGNED_BYTE, GL_LINEAR);
    {   /* the atlas starts empty (cells are drawn as letters show up), with mipmaps */
        uint8_t* z = calloc((size_t)TXG_W * TXG_H, 1);
        if (z) { p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, TXG_W, TXG_H, GL_RED, GL_UNSIGNED_BYTE, z); free(z); }
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 3);
        p_glGenerateMipmap(GL_TEXTURE_2D);
    }
    g_decode = malloc(1024 * 1024 * 4);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glPixelStorei(GL_PACK_ALIGNMENT, 1);
    make_fbs();
    g_ready = 1;
    snprintf(g_gl_name, sizeof g_gl_name, "%s / %s / OpenGL %s", (const char*)p_glGetString(GL_VENDOR),
             (const char*)p_glGetString(GL_RENDERER), (const char*)p_glGetString(GL_VERSION));
    fprintf(stderr, "GL renderer: %s, 3D at %dx\n", g_gl_name, g_scale);
    return 1;
}

/* Smooth textures: filter the DS's textures (the DS shows each texel as a
 * block). The textures are decoded again (see bleed). */
void gl_set_smooth(int on) {
    on = on != 0;
    if (!g_ready) { g_smooth = on; return; }
    if (on == g_smooth) return;
    g_smooth = on;
    for (int i = 0; i < 9; i++) {
        p_glSamplerParameteri(samplers[i], GL_TEXTURE_MIN_FILTER, on ? GL_LINEAR : GL_NEAREST);
        p_glSamplerParameteri(samplers[i], GL_TEXTURE_MAG_FILTER, on ? GL_LINEAR : GL_NEAREST);
    }
    for (int i = 0; i < TEXCACHE; i++) g_texcache[i].hash = 0;   /* decode again */
}

/* 0: everything. 1, 2: the light and the water worked out in fewer steps; 3, 4: the 3D's resolution three quarters, half of
 * what is set as well (never below 2x, or what is set). */
static void full_pass(GLuint prog, GLuint fbo, int w, int h); static void bind_at(GLuint prog, const char* name, int unit, GLuint tex);
static void rescale(void) {
    int s = g_scale_set, c = g_calm == 3 ? (s * 3 + 3) / 4 : g_calm > 3 ? (s + 1) / 2 : s;
    if (g_calm == 3 && c == s) c--;
    if (c < 2) c = s < 2 ? s : 2;
    static int calm; if (c == g_scale && calm == g_calm) return;
    GLuint keep = 0; int from = g_fb_shown >= 0 ? g_fb_shown : g_fb_latest;
    if (g_fb_latest >= 0) from = g_fb_latest;
    if (from >= 0 && g_fb[from].valid) { keep = g_fb[from].post; g_fb[from].post = 0; }   /* (0 is not deleted) */
    free_fbs(); g_scale = c; calm = g_calm; make_fbs();
    if (keep) {                                                 /* the last picture, in the new size: until the next is drawn */
        p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_BLEND); p_glDisable(GL_STENCIL_TEST); p_glColorMaski(0, 1, 1, 1, 1);
        p_glUseProgram(prog_copy); bind_at(prog_copy, "u_src", 0, keep);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        full_pass(prog_copy, g_fb[0].post_fbo, g_fb3_w, g_fb_h);
        p_glBindFramebuffer(GL_FRAMEBUFFER, 0); p_glDeleteTextures(1, &keep);
        g_fb[0].valid = 1; g_fb_latest = g_fb_shown = 0;
    }
    fprintf(stderr, "3D at %dx%s, effects' detail %d of 2\n", g_scale, c < s ? " (lowered to keep up)" : "", 2 - (g_calm > 2 ? 2 : g_calm));
}
void gl_render_calm(int level) { if (level == g_calm) return; g_calm = level; if (g_ready) rescale(); }
void gl_render_set_scale(int scale) {
    if (scale < 1) scale = 1;
    if (g_ready && scale > max_scale()) scale = max_scale();
    if (!g_ready || scale == g_scale_set) return;
    g_scale_set = scale; rescale();
}

/* ---------------------------------------------------------------- 3D frame */
#define IO16_(o) (*(uint16_t*)&g_io[o])
#define IO32_(o) (*(uint32_t*)&g_io[o])

static float* g_verts;
static int g_vcap;

/* corner: which corner of its triangle this vertex is (0-2); ext: bit k set if the
 * triangle edge opposite corner k is an edge of the DS polygon (not a diagonal
 * added to split the polygon into triangles). */
static void push_vertex(int* nv, const SVtx* v, float alpha, const Poly* p, float textured, int corner, int ext) {
    if (*nv + 1 > g_vcap) { g_vcap = g_vcap ? g_vcap * 2 : 16384; g_verts = realloc(g_verts, sizeof(float) * VTX_FLOATS * (size_t)g_vcap); }
    float* o = g_verts + (size_t)*nv * VTX_FLOATS;
    float w = v->iw > 1e-12f ? 1.0f / v->iw : 1e12f;
    float nx = v->x / g_half_w - 1.0f, ny = 1.0f - v->y / 96.0f, nz = v->zn * 2.0f - 1.0f;
    o[0] = nx * w; o[1] = ny * w; o[2] = nz * w; o[3] = w;
    o[4] = v->r; o[5] = v->g; o[6] = v->b; o[7] = alpha;
    o[8] = v->s; o[9] = v->t;
    o[10] = (float)((p->attr >> 4) & 3); o[11] = textured;
    o[12] = (float)((p->attr >> 24) & 63) / 63.0f; o[13] = (float)((p->attr >> 15) & 1);
    o[14] = corner == 0; o[15] = corner == 1; o[16] = corner == 2;       /* lines: all 0 = always an edge */
    o[17] = (float)ext;
    (*nv)++;
}

/* Smooth models: p as many small curved triangles; 0: nothing of it curves, draw it as it is. */
static int push_smooth(int* nv, const Poly* p, int bank, float alpha, float textured) {
    static SmVtx sv[SMOOTH_MAX_VTX];
    int n = smooth_polygon(bank, p->sm, g_scale >= 4 ? 4 : 3, g_half_w, g_half_w - 128.0f, sv);
    for (int i = 0; i < n; i++) {
        const SmVtx* q = &sv[i];
        SVtx m = { .iw = 1, .r = q->at[0], .g = q->at[1], .b = q->at[2], .s = q->at[3], .t = q->at[4] };
        push_vertex(nv, &m, alpha, p, textured, 0, q->ext);
        float* o = g_verts + (size_t)(*nv - 1) * VTX_FLOATS;
        memcpy(o, q->pos, sizeof q->pos); memcpy(o + 14, q->bary, sizeof q->bary);
    }
    return n;
}

#define ST_SOLID 0x80                    /* stencil: the pixel has a colour (alpha > 0) */
#define ST_TRANS 0x40                    /* a translucent polygon is on it (its id: bits 0-4, of the DS's 0-5) */
#define ST_MASKBIT 0x20                  /* marked by the latest shadow mask */
#define ST_ID 0x1F
typedef struct { int first, count; GLuint tex; int sampler; float tw, th; int translucent, depth_write, depth_eq, lines, pid, shadow, fog, alpha1, hd, scene, cut; } Batch;
static Batch* g_batches; static int g_bcap;

static void gl_vblank(void) {
    g_fb_shown = g_fb_latest;                                  /* what was rendered last is visible now */
}

static void gl_render_(const Frame3D* f);
static void gl_render(const Frame3D* f) {
    double t0 = perf_ms();
    gpu_clock(0);
    gl_render_(f);
    gpu_clock(-1);
    g_gl_stats.render_ms += perf_ms() - t0;
    g_gl_stats.polys += f->n;
}
/* Outlines above 1x: thin (half a DS pixel), medium (three quarters), or 0:
 * the DS's own rule. */
static float gl_outline_width(void) {
    if (g_scale < 2) return 0;
    return g_gl_outline == 1 ? fmaxf(1.0f, (float)g_scale * 0.5f) : g_gl_outline == 2 ? fmaxf(1.5f, (float)g_scale * 0.75f) : 0.0f;
}
/* The light for where the player is and the hour there. It eases from one to the next; when it has to come from another side
 * (the sun gives way to the moon) it goes out in between, so shadows don't sweep across. Another place: at once. */
static const Light* light_now(int* fresh) {
    static Light now; static int was = -1; static char map[8]; static float dip = 1;
    const Place* p = place_now();
    int want = p->inside ? 4 : p->time;
    Light t = LIGHTS[want];
    if (p->inside) {                                            /* the windows by the hour (a cave has none) */
        static const float LIT[4][3] = { { 0.98f, 1.20f, 1.62f }, { 1.46f, 1.40f, 1.24f }, { 1.42f, 1.42f, 1.34f }, { 1.72f, 1.40f, 1.06f } };
        static const float BEAM[4][3] = { { 0.45f, 0.62f, 1.0f }, { 1.0f, 0.86f, 0.62f }, { 1.0f, 0.93f, 0.76f }, { 1.0f, 0.66f, 0.36f } };
        for (int k = 0; k < 3; k++) { t.lit[k] = LIT[p->time][k]; t.beam[k] = BEAM[p->time][k] * (p->time == TOD_NIGHT ? 0.7f : 1.0f); }
        if (p->time == TOD_NIGHT) { t.shade[0] = 0.68f; t.shade[1] = 0.70f; t.shade[2] = 0.84f; t.glow = 1.05f; }
        if (p->timeless) for (int k = 0; k < 3; k++) t.shade[k] = 0.86f;
    }
    int cut = was < 0 || (was == 4) != (want == 4) || strcmp(map, p->map);
    *fresh = strcmp(map, p->map) != 0;
    snprintf(map, sizeof map, "%s", p->map);
    if (cut) { now = t; dip = 1; }
    else {
        const float* a = (const float*)&t; float* b = (float*)&now; float side = now.side;
        for (size_t i = 0; i < sizeof t / sizeof(float); i++) b[i] += (a[i] - b[i]) * 0.02f;
        if (side * t.side < 0) { now.side = side; dip -= 0.02f; if (dip <= 0) { dip = 0; now.side = t.side; } }   /* out, then from the other side */
        else if (dip < 1) dip = fminf(1, dip + 0.02f);
    }
    was = want;
    static Light out; out = now;
    for (int k = 0; k < 3; k++) out.lit[k] = now.shade[k] + (now.lit[k] - now.shade[k]) * (0.35f + 0.65f * dip);
    out.edge *= dip; out.shadow *= dip;
    return &out;
}
typedef struct { float zw[2], xy[2], sun[3], up[3]; float x[4], y[4], w[4]; } View;   /* x, y, w: from the eye's space to the picture's */
static void view_point(const View* v, const float* e, float one, float out[3]) {
    const float* r[3] = { v->x, v->y, v->w };
    for (int i = 0; i < 3; i++) out[i] = r[i][0] * e[0] + r[i][1] * e[1] + r[i][2] * e[2] + r[i][3] * one;
}
/* The view, from the projection most of the picture uses (whatever part of the camera is in it): how depth gives the distance w
 * (z = zw[0] * w + zw[1]), how wide the picture is at distance 1, and where the HD-2D look's sun or moon is. */
static int view_of(const Frame3D* f, View* o, const Light* li) {
    float *zw = o->zw, *xy = o->xy, *sun = o->sun;
    float m[16], vp[4], up[3];
    if (!smooth_view(f->sm_bank, m, vp) || !(vp[2] > 0) || !(vp[3] > 0)) return 0;
    float c[4][3], ww, len[2];
    for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) c[i][k] = m[4 * k + i];
#define D3(a, b) ((a)[0] * (b)[0] + (a)[1] * (b)[1] + (a)[2] * (b)[2])
    ww = D3(c[3], c[3]);
    if (!(ww > 0)) return 0;
    for (int k = 0; k < 4; k++) { o->x[k] = m[4 * k]; o->y[k] = m[4 * k + 1]; o->w[k] = m[4 * k + 3]; }
    for (int i = 0; i < 2; i++) {                               /* (a shift of the picture's middle is left out: it leans everything alike) */
        float s = D3(c[i], c[3]) / ww;
        for (int k = 0; k < 3; k++) c[i][k] -= s * c[3][k];
        len[i] = sqrtf(D3(c[i], c[i]) / ww);
        if (!(len[i] > 1e-4f)) return 0;
    }
    for (int k = 0; k < 4; k++) { o->x[k] /= len[0]; o->y[k] /= len[1]; }
    zw[0] = D3(c[2], c[3]) / ww; zw[1] = m[14] - zw[0] * m[15];
    if (!f->wbuf && fabsf(zw[1]) < 1e-9f) return 0;
    xy[0] = g_half_w * 2.0f / vp[2] / len[0]; xy[1] = 192.0f / vp[3] / len[1];
    static float u[3] = { 0, 0.8f, -0.6f };                     /* which way is up; eased, so nothing jumps */
    float v[3] = { 0, 0.8f, -0.6f };
    if (smooth_up(f->sm_bank, up)) {
        float t[3] = { D3(up, c[0]) / len[0], D3(up, c[1]) / len[1], D3(up, c[3]) }, l = sqrtf(D3(t, t));
        if (l > 0 && t[1] / l > 0.15f) for (int k = 0; k < 3; k++) v[k] = t[k] / l;
    }
    for (int k = 0; k < 3; k++) u[k] += (v[k] - u[k]) * 0.2f;
    memcpy(o->up, u, sizeof u);
    sun[0] = u[0] * li->high + li->side; sun[1] = u[1] * li->high; sun[2] = u[2] * li->high - 0.2f;
    {   /* from a little in front, so what faces the player is lit: towards the player along the ground */
        float g[3] = { -u[2] * u[0], -u[2] * u[1], 1 - u[2] * u[2] };
        for (int k = 0; k < 3; k++) sun[k] -= li->front * g[k];
    }
    float l = sqrtf(D3(sun, sun));
    if (!(l > 0.1f)) return 0;
    for (int k = 0; k < 3; k++) sun[k] /= l;
#undef D3
    return 1;
}
/* How far away the hero is: the middle of the picture, cel-shaded models first; eased. */
static float focus_of(const Frame3D* f) {
    static float at = 0; double s = 0, n = 0;
    for (int i = 0; i < f->n; i++) {
        const Poly* p = f->order[i];
        if (!p->sm || !smooth_in_view(f->sm_bank, p->sm)) continue;
        float x = 0, y = 0, w = 0;
        for (int k = 0; k < p->n; k++) { x += p->v[k].x; y += p->v[k].y; w += 1.0f / p->v[k].iw; }
        x = x / (float)p->n - g_half_w; y = y / (float)p->n - 104; w /= (float)p->n;
        double k = exp(-(double)(x * x + y * y) / (2 * 22 * 22)) * (((p->attr >> 4) & 3) == 2 ? 6 : 1);
        s += k / w; n += k;                                     /* (1 / w: near things count) */
    }
    if (n > 1e-3) { float w = (float)(n / s); at = at > 0 && w < at * 3 && w > at / 3 ? at + (w - at) * 0.12f : w; }
    return at;
}
/* ---------------------------------------------------------------- lamps, clouds, things in the air
 * All of it stays where it is in the world while the camera moves: the world's space is the camera's undone (turned and
 * moved, not stretched: lengths are the eye's). */
typedef struct {
    int ok; float unit;                     /* the camera is known; about the height of the picture where the hero is, steady */
    float eye[12], back[9], mid[3];         /* the world to the eye; the picture's space to the world (after mid); the hero, in the world */
    float off[3];
} World;
static void world_view(const World* o, const View* v, const float* w, float out[3]) {
    float e[3]; for (int k = 0; k < 3; k++) e[k] = w[0] * o->eye[k] + w[1] * o->eye[3 + k] + w[2] * o->eye[6 + k] + o->eye[9 + k];
    view_point(v, e, 1, out);
}
static void view_world(const World* o, const float* p, float out[3]) {
    for (int i = 0; i < 3; i++) out[i] = o->back[3 * i] * (p[0] - o->off[0]) + o->back[3 * i + 1] * (p[1] - o->off[1]) + o->back[3 * i + 2] * (p[2] - o->off[2]);
}
static World world_of(const Frame3D* f, const View* v, float focus, int fresh) {
    World o; memset(&o, 0, sizeof o); static float unit; static int odd;
    float h = 2 * v->xy[1] * focus;
    if (!(focus > 0)) return o;
    if (fresh || !(unit > 0)) { unit = h; odd = 0; }
    else if (h > unit * 1.7f || h < unit / 1.7f) { if (++odd > 45) { unit = h; odd = 0; } } else odd = 0;
    o.unit = unit;
    if (!smooth_camera(f->sm_bank, o.eye)) return o;
    float a[9], zero[3] = { 0, 0, 0 };                         /* columns: the world's axes in the picture's space */
    world_view(&o, v, zero, o.off);
    for (int i = 0; i < 3; i++) { float x[3]; view_point(v, o.eye + 3 * i, 0, x); for (int k = 0; k < 3; k++) a[3 * k + i] = x[k]; }
    float d = a[0] * (a[4] * a[8] - a[5] * a[7]) - a[1] * (a[3] * a[8] - a[5] * a[6]) + a[2] * (a[3] * a[7] - a[4] * a[6]);
    if (!(fabsf(d) > 1e-6f)) return o;
    o.back[0] = (a[4] * a[8] - a[5] * a[7]) / d; o.back[1] = (a[2] * a[7] - a[1] * a[8]) / d; o.back[2] = (a[1] * a[5] - a[2] * a[4]) / d;
    o.back[3] = (a[5] * a[6] - a[3] * a[8]) / d; o.back[4] = (a[0] * a[8] - a[2] * a[6]) / d; o.back[5] = (a[2] * a[3] - a[0] * a[5]) / d;
    o.back[6] = (a[3] * a[7] - a[4] * a[6]) / d; o.back[7] = (a[1] * a[6] - a[0] * a[7]) / d; o.back[8] = (a[0] * a[4] - a[1] * a[3]) / d;
    float me[3] = { 0, -0.12f * v->xy[1] * focus, focus };
    view_world(&o, me, o.mid);
    o.ok = 1;
    return o;
}

#define MAX_LAMPS 8
typedef struct { float at[3], size, col[3], w, phase; int flame, seen; } Lamp;     /* at: in the world */
static Lamp g_lamp[48]; static int g_nlamp;
static void lamp_seen(const float* at, float size, const float* col, int flame, float unit) {
    int best = -1; float near = 0.10f * unit + size;
    for (int i = 0; i < g_nlamp; i++) { float a = g_lamp[i].at[0] - at[0], b = g_lamp[i].at[1] - at[1], c = g_lamp[i].at[2] - at[2], d = sqrtf(a * a + b * b + c * c); if (d < near) { near = d; best = i; } }
    if (best < 0) {
        if (g_nlamp >= 48) return;
        best = g_nlamp++; memset(&g_lamp[best], 0, sizeof g_lamp[best]); memcpy(g_lamp[best].at, at, 12); g_lamp[best].size = size; g_lamp[best].phase = (float)(best * 37 % 17);
    }
    Lamp* l = &g_lamp[best];
    if (l->seen) return;
    for (int k = 0; k < 3; k++) { l->at[k] += (at[k] - l->at[k]) * 0.3f; l->col[k] = col[k]; }
    l->size += (size - l->size) * 0.1f; l->flame = flame; l->seen = 1;
}
/* The flames and lamps of the place, kept from picture to picture so they come and go softly; the ones nearest the hero into p, c. */
static int lamps_now(const Frame3D* f, const View* v, const World* o, int fresh, const Place* place, float p[MAX_LAMPS][4], float c[MAX_LAMPS][4]) {
    if (fresh) g_nlamp = 0;
    if (!o->ok || !g_hd2d_lamps) { g_nlamp = 0; return 0; }
    SmLamp sl[48]; int n = smooth_lamps(f->sm_bank, sl, 48, o->unit * 0.16f);
    for (int i = 0; i < g_nlamp; i++) g_lamp[i].seen = 0;
    { static uint32_t told[64]; static int nt; for (int i = 0; i < n; i++) { int k = 0; while (k < nt && told[k] != sl[i].tex) k++;
        if (k == nt && nt < 64) { told[nt++] = sl[i].tex; fprintf(stderr, "light: %s %s, texture %08x, size %.3f of the picture\n", place->map[0] ? place->map : "?", sl[i].flame ? "a flame" : "a lamp", sl[i].tex, sl[i].size / o->unit); } } }
    for (int i = 0; i < n; i++) { float a[3], w[3]; view_point(v, sl[i].c, 1, a); view_world(o, a, w); lamp_seen(w, sl[i].size, sl[i].col, sl[i].flame, o->unit); }
    int dusk = place->time == TOD_NIGHT || place->time == TOD_EVENING;
    if (!place->inside && dusk) {                               /* lit windows, from the street */
        SmWindow sw[16]; float me[3]; int m = smooth_windows(f->sm_bank, sw, 16, me, fresh);
        for (int i = 0; i < m; i++) {
            if (sw[i].col[0] - sw[i].col[2] < 0.12f || sw[i].w < 0.3f) continue;
            float a[3], h[3], q[3], g[3], w[3], l, size; view_point(v, sw[i].c, 1, a); view_point(v, sw[i].h, 0, h); view_point(v, sw[i].v, 0, q);
            g[0] = h[1] * q[2] - h[2] * q[1]; g[1] = h[2] * q[0] - h[0] * q[2]; g[2] = h[0] * q[1] - h[1] * q[0];
            l = sqrtf(g[0] * g[0] + g[1] * g[1] + g[2] * g[2]); size = sqrtf(l);
            if (!(l > 0) || size > o->unit * 0.16f) continue;
            float s = g[0] * a[0] + g[1] * a[1] + g[2] * a[2] > 0 ? -1 : 1;   /* out, to the side that is seen */
            for (int k = 0; k < 3; k++) a[k] += g[k] * s / l * size * 1.5f;
            float col[3] = { 1, 0.70f, 0.36f };
            view_world(o, a, w); lamp_seen(w, size, col, 0, o->unit);
        }
    }
    for (int i = 0; i < g_nlamp; i++) { Lamp* l = &g_lamp[i]; l->w += ((l->seen ? 1.0f : 0.0f) - l->w) * 0.12f; if (!l->seen && l->w < 0.03f) { g_lamp[i--] = g_lamp[--g_nlamp]; } }
    int trim = 0; for (int i = 0; i < g_nlamp; i++) trim += !g_lamp[i].flame && g_lamp[i].seen;
    float few = trim > 5 ? 5.0f / (float)trim : 1;              /* a dozen bright yellow things in one place are its trim, not lamps */
    float by = place->inside ? place->timeless || place->time == TOD_NIGHT ? 1.0f : 0.40f : place->time == TOD_NIGHT ? 1.0f : place->time == TOD_EVENING ? 0.6f : place->time == TOD_MORNING ? 0.25f : 0.10f;
    int used[48] = { 0 }, no = 0; float t = (float)(g_frame % 360000) / 60.0f;
    for (; no < MAX_LAMPS; no++) {
        int best = -1; float score = 0;
        for (int i = 0; i < g_nlamp; i++) if (!used[i]) {
            float d[3] = { g_lamp[i].at[0] - o->mid[0], g_lamp[i].at[1] - o->mid[1], g_lamp[i].at[2] - o->mid[2] }, q = g_lamp[i].w / (1 + (d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) / (o->unit * o->unit));
            if (q > score) { score = q; best = i; }
        }
        if (best < 0) break;
        used[best] = 1;
        const Lamp* l = &g_lamp[best]; float a[3], u = t + l->phase * 3.1f;
        float flick = l->flame ? 0.86f + 0.08f * sinf(u * 11.0f) + 0.06f * sinf(u * 17.3f + 1.3f) + 0.05f * sinf(u * 5.1f + 0.7f) : 0.98f + 0.02f * sinf(u * 2.0f);
        world_view(o, v, l->at, a);
        for (int k = 0; k < 3; k++) { p[no][k] = a[k]; c[no][k] = l->col[k] * l->w * by * flick * (l->flame ? 1.15f : 0.55f * few * few); }
        p[no][3] = fminf(fmaxf(l->size * (l->flame ? 11 : 7), o->unit * 0.20f), o->unit * 0.50f);
        c[no][3] = no < 2;
    }
    return no;
}

/* ---- the air. Each mote's place follows from its number and the time, wrapped round the hero, so there is always the same
 * number about, none has to be made or kept, and they stay put as the camera moves. */
typedef struct { float at[4], uv[4], col[4]; } BitVtx;
#define MAX_BITS 700
static BitVtx g_bit[MAX_BITS * 6]; static int g_nbit;
static float rnd(int i, int k) { uint32_t h = (uint32_t)i * 2654435761u ^ (uint32_t)k * 0x9E3779B9u; h ^= h >> 15; h *= 0x85EBCA6Bu; h ^= h >> 13; return (float)(h & 0xFFFFFF) / 16777216.0f; }
static void bit_view(const View* v, const float* a, float size, float turn, float flat, int leaf, float soft, const float* col, float alpha) {
    if (g_nbit >= MAX_BITS || !(a[2] > size) || !(alpha > 0.004f)) return;
    float cx = a[0] / (v->xy[0] * a[2]), cy = a[1] / (v->xy[1] * a[2]), sx = size / (v->xy[0] * a[2]), sy = size / (v->xy[1] * a[2]);
    if (fabsf(cx) > 1 + sx || fabsf(cy) > 1 + sy) return;
    static const float Q[6][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { -1, 1 } };
    float cs = cosf(turn), sn = sinf(turn);
    for (int k = 0; k < 6; k++) {
        BitVtx* q = &g_bit[g_nbit * 6 + k]; float x = Q[k][0], y = Q[k][1] * flat;
        *q = (BitVtx){ { cx + (x * cs - y * sn) * sx, cy + (x * sn + y * cs) * sy, 0, a[2] }, { Q[k][0], Q[k][1], (float)leaf, soft }, { col[0], col[1], col[2], alpha } };
    }
    g_nbit++;
}
static float near_edge(float x) { x = 1 - fabsf(x); return x <= 0 ? 0 : x >= 0.25f ? 1 : x * 4; }
static void air_now(const View* v, const World* o, const Place* place, const Light* li, int nwin, float wc[][4], float wh[][3], float wv[][3], float wn[][3], float wb[][3]) {
    g_nbit = 0;
    if (!o->ok) return;
    float t = (float)(g_frame % 360000) / 60.0f, U = o->unit;
    int night = place->time == TOD_NIGHT, inside = place->inside;
    if (g_hd2d_lamps) for (int i = 0; i < g_nlamp; i++) {       /* the shine round a flame, and its embers */
        const Lamp* l = &g_lamp[i]; float a[3], by = inside || night ? 1.0f : place->time == TOD_EVENING ? 0.6f : 0.25f, col[3] = { l->col[0], l->col[1], l->col[2] };
        world_view(o, v, l->at, a);
        float s = l->size * (l->flame ? 4.5f : 3.0f);
        a[2] -= l->size * 0.5f; bit_view(v, a, s, 0, 1, 0, s, col, (l->flame ? 0.30f : 0.16f) * l->w * by); a[2] += l->size * 0.5f;
        if (!l->flame || !g_hd2d_motes) continue;
        for (int k = 0; k < 7; k++) {
            float life = 1.6f + rnd(k, 1), q = t / life + rnd(k + i * 7, 2), age = q - floorf(q); int n = (int)floorf(q) * 7 + k;
            float w[3] = { l->at[0] + ((rnd(n, 3) - 0.5f) * 1.2f + sinf(t * 2 + (float)k) * 0.5f * age) * l->size, l->at[1] + (0.2f + age * 5.0f) * l->size, l->at[2] + (rnd(n, 4) - 0.5f) * 1.2f * l->size };
            float c[3] = { 1, 0.62f - 0.3f * age, 0.20f - 0.12f * age };
            world_view(o, v, w, a); bit_view(v, a, U * 0.0045f, 0, 1, 0, l->size, c, (1 - age) * fminf(1, age * 8) * l->w * 0.95f);
        }
    }
    if (!g_hd2d_motes || place->battle) return;
    int kinds = inside ? 1 : night ? 2 : 3;
    int count = kinds == 1 ? 260 : kinds == 2 ? 46 : 120;
    float box[3] = { U * 1.7f, U * (kinds == 2 ? 0.30f : 0.75f), U * 1.5f }, mid[3] = { o->mid[0], o->mid[1] + (kinds == 2 ? 0.17f : 0.28f) * U, o->mid[2] };
    for (int i = 0; i < count; i++) {
        int leaf = kinds == 3 && i < 16; float drift[3], w[3], fade = 1, a[3], wob = t * (0.3f + 0.4f * rnd(i, 7)) + 6.283f * rnd(i, 8);
        if (kinds == 2) { drift[0] = drift[1] = drift[2] = 0; }
        else if (leaf) { drift[0] = 0.10f * t; drift[1] = -0.055f * t * (0.7f + 0.6f * rnd(i, 5)); drift[2] = 0.03f * t; }
        else { float sp = kinds == 1 ? 0.008f : 0.030f; drift[0] = sp * t * (0.6f + rnd(i, 4)); drift[1] = (kinds == 1 ? -0.006f : 0.004f) * t * (0.5f + rnd(i, 5)); drift[2] = sp * 0.4f * t; }
        float sway = kinds == 2 ? 0.055f : leaf ? 0.05f : 0.012f;
        for (int k = 0; k < 3; k++) {
            float q = rnd(i, k) + drift[k] * U / box[k] - mid[k] / box[k] + 0.5f; q -= floorf(q); q -= 0.5f;
            w[k] = mid[k] + box[k] * q + U * sway * sinf(wob * (k == 1 ? 1.3f : 1.0f) * (kinds == 2 ? 2.2f : 1.0f) + (float)k * 2.1f);
            fade *= near_edge(q * 2);
        }
        world_view(o, v, w, a);
        if (kinds == 1) {                                       /* dust: hardly there, until a window's beam catches it */
            float lit = 0;
            for (int j = 0; j < nwin; j++) {
                float d[3], bn = 0, dn = 0, hh = 0, vv = 0, qh = 0, qv = 0;
                for (int k = 0; k < 3; k++) { d[k] = a[k] - wc[j][k]; bn += wb[j][k] * wn[j][k]; dn += d[k] * wn[j][k]; hh += wh[j][k] * wh[j][k]; vv += wv[j][k] * wv[j][k]; }
                float s = dn / bn; if (s <= 0) continue;
                for (int k = 0; k < 3; k++) { float q = d[k] - wb[j][k] * s; qh += q * wh[j][k]; qv += q * wv[j][k]; }
                if (fabsf(qh) < hh * 1.05f && fabsf(qv) < vv * 1.05f) lit = fmaxf(lit, wc[j][3]);
            }
            bit_view(v, a, U * (0.0032f + 0.003f * rnd(i, 6)), 0, 1, 0, U * 0.02f, li->beam, fade * (0.05f + 0.75f * lit) * (0.6f + 0.4f * sinf(wob * 3)));
        } else if (kinds == 2) {
            float on = sinf(wob * 2.6f); on = on > 0 ? on * on : 0; float c[3] = { 0.78f, 1.0f, 0.36f };
            bit_view(v, a, U * 0.024f, 0, 1, 0, U * 0.03f, c, fade * on * 0.30f); bit_view(v, a, U * 0.0062f, 0, 1, 0, U * 0.02f, c, fade * on);
        } else if (leaf) {
            static const float C[4][3] = { { 0.42f, 0.62f, 0.20f }, { 0.60f, 0.68f, 0.24f }, { 0.80f, 0.56f, 0.20f }, { 0.52f, 0.70f, 0.28f } };
            bit_view(v, a, U * 0.0105f, wob * 1.4f, 0.55f + 0.4f * sinf(wob * 2.3f), 1, U * 0.01f, C[i & 3], fade * 0.9f);
        } else {
            float c[3] = { 1.0f, 0.97f, 0.84f };
            if (place->time == TOD_EVENING) { c[1] = 0.80f; c[2] = 0.52f; }
            bit_view(v, a, U * (0.004f + 0.004f * rnd(i, 6)), 0, 1, 0, U * 0.02f, c, fade * (0.22f + 0.25f * sinf(wob * 2)));
        }
    }
}
/* ---- the light of a spell: whatever flares up in a battle (see-through, bright, more of it than there was) lights the ground
 * and everybody near it in its own colour. Into l, c (as a lamp); how strong it is. */
static float spell_now(const Frame3D* f, const View* v, const World* o, const Place* place, float l[4], float c[4]) {
    static float base, now, at[3], col[3];
    if (!place->battle || !o->ok || !g_hd2d_battle) { base = now = 0; return 0; }
    double sum = 0, p3[3] = { 0, 0, 0 }, c3[3] = { 0, 0, 0 };
    for (int i = f->n_opaque; i < f->n; i++) {
        const Poly* p = f->order[i]; float t[4], x0 = 1e9f, x1 = -1e9f, x = 0, y = 0, w = 0;
        if (!p->sm || ((p->attr >> 4) & 3) == 3 || !smooth_in_view(f->sm_bank, p->sm) || smooth_is_water(f->sm_bank, p->sm) || !smooth_tint(f->sm_bank, p->sm, t)) continue;
        float lum = t[0] * 0.30f + t[1] * 0.55f + t[2] * 0.15f, top = fmaxf(t[0], fmaxf(t[1], t[2]));
        if (top < 0.42f) continue;                              /* a shadow, smoke */
        for (int k = 0; k < p->n; k++) { x0 = fminf(x0, p->v[k].x); x1 = fmaxf(x1, p->v[k].x); x += p->v[k].x; y += p->v[k].y; w += 1.0f / p->v[k].iw; }
        x /= (float)p->n; y /= (float)p->n; w /= (float)p->n;
        double k = (double)(x1 - x0) * (double)(p->ymax - p->ymin + 1) / (g_half_w * 2.0 * 192.0) * t[3] * (0.4 * top + 0.6 * lum);
        sum += k; for (int j = 0; j < 3; j++) c3[j] += k * t[j];
        p3[0] += k * (x / g_half_w - 1) * v->xy[0] * w; p3[1] += k * (1 - y / 96) * v->xy[1] * w; p3[2] += k * w;
    }
    float s = (float)sum, want = fminf(1, fmaxf(0, s - base * 1.25f) * 45);
    base += (s - base) * (s < base ? 0.05f : 0.004f);           /* what is always there (a veil of light in the scene) is no spell */
    if (sum > 1e-6 && want > 0.02f) {
        float top = 1e-3f, k = now > 0.05f ? 0.35f : 1.0f;
        for (int j = 0; j < 3; j++) top = fmaxf(top, (float)(c3[j] / sum));
        for (int j = 0; j < 3; j++) { float q = (float)(c3[j] / sum) / top; at[j] += ((float)(p3[j] / sum) - at[j]) * k; col[j] += (q * q - col[j]) * k; }   /* (squared: more of its own colour) */
    }
    now += (want - now) * (want > now ? 0.5f : 0.14f);
    if (now < 0.01f) return 0;
    float t = (float)(g_frame % 360000) / 60.0f, flick = 0.90f + 0.10f * sinf(t * 23);
    for (int j = 0; j < 3; j++) { l[j] = at[j] + v->up[j] * o->unit * 0.06f; c[j] = col[j] * now * flick * 1.7f; }
    l[2] -= o->unit * 0.04f; l[3] = o->unit * (0.45f + 0.45f * now); c[3] = 1;
    return now;
}
/* See-through: how far what hides the hero is cut away (0 to 1), eased. The drawn polygons between the camera and him count. */
static float cut_now(const Frame3D* f, const Place* place, float unit) {
    static float now; float cam[3], pt[4][3], up[3]; int hid[4] = { 0 }, any = 0;
    /* only for the hero, in the middle where the game keeps him while he walks. In a scene the camera looks at others, or he
     * stands elsewhere: nothing is cut then (what is open already stays open while he talks where he stood) */
    static int kept; int there = pivot_base() ? smooth_hero_there(f->sm_bank, pivot_base()) : 0, play = pivot_play();
    int his = play ? there != 0 : kept && there == 1;
    if (his && g_see_through && !place->battle && pivot_base() && g_pivot_dist > 0 && smooth_up(f->sm_bank, up)) {
        pivot_eye(cam, pt[0]); smooth_texel = gpu3d_texel;
        static const float H[4] = { 0, 0.045f, 0.085f, -0.03f };
        for (int i = 3; i >= 0; i--) for (int k = 0; k < 3; k++) pt[i][k] = pt[0][k] + up[k] * H[i] * unit;
        for (int i = 0; i < f->n; i++) if (f->order[i]->sm) for (int j = 0; j < 4; j++) if (!hid[j]) hid[j] = smooth_hides(f->sm_bank, f->order[i]->sm, cam, (const float (*)[3])&pt[j], 1, unit) > 0;
        any = hid[0] + hid[1] + hid[2] + hid[3] >= 2;
    }
    kept = play ? any : kept && his;
    now += ((any ? 1.0f : 0.0f) - now) * (any ? 0.22f : his ? 0.10f : 0.35f);
    if (!any && now < 0.02f) now = 0;
    return now;
}
static void full_pass(GLuint prog, GLuint fbo, int w, int h) {
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo); drawn_over(1);
    p_glViewport(0, 0, w, h);
    p_glUniform4f(uniform_at(prog, "u_rect"), -1, -1, 2, 2);
    p_glUniform4f(uniform_at(prog, "u_uv"), 0, 0, 1, 1);
    p_glBindVertexArray(vao_quad);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
}
static void bind_at(GLuint prog, const char* name, int unit, GLuint tex) {
    p_glActiveTexture(GL_TEXTURE0 + (GLenum)unit); p_glBindTexture(GL_TEXTURE_2D, tex); p_glBindSampler((GLuint)unit, 0);
    p_glUniform1i(uniform_at(prog, name), unit);
}
static void gl_render_(const Frame3D* f) {
    g_frameno++;
    {   /* tests: DQIX_GL_PROBE="f,x,y": on the first 3D frame from frame f, list the polygons over DS pixel x,y */
        static int pn = -2, px, py; const char* e;
        if (pn == -2) { pn = -1; if ((e = getenv("DQIX_GL_PROBE"))) sscanf(e, "%d,%d,%d", &pn, &px, &py); }
        static int done; if (pn >= 0 && (int)g_frame >= pn && !done && (done = 1)) {
            fprintf(stderr, "probe: frame %llu disp3d %04x wbuf %d bldcnt %04x bldalpha %04x clear %08x fogcol %04x/%02x fogoff %04x fogtab", (unsigned long long)g_frame, IO16_(0x060), f->wbuf, IO16_(0x050), IO16_(0x052), IO32_(0x350), IO16_(0x358), g_io[0x35A], IO16_(0x35C));
            for (int k = 0; k < 32; k++) fprintf(stderr, " %d", g_io[0x360 + k] & 127);
            fprintf(stderr, "\n");
        }
        if (pn >= 0 && done == 1 && (done = 2)) for (int i = 0; i < f->n; i++) {
            const Poly* p = f->order[i]; float x0 = 1e9f, x1 = -1e9f;
            for (int k = 0; k < p->n; k++) { if (p->v[k].x < x0) x0 = p->v[k].x; if (p->v[k].x > x1) x1 = p->v[k].x; }
            if (px < x0 || px > x1 || py < p->ymin || py > p->ymax) continue;
            fprintf(stderr, "probe %d: %s attr %08x alpha %u mode %u id %u fmt %u tex %08x pal %04x n %d col %.0f,%.0f,%.0f z %.4f\n", i,
                    i < f->n_opaque ? "opaque" : "transl", p->attr, (p->attr >> 16) & 31, (p->attr >> 4) & 3, (p->attr >> 24) & 63,
                    (p->teximg >> 26) & 7, p->teximg, p->pltt, p->n, p->v[0].r, p->v[0].g, p->v[0].b, p->v[0].zn);
        }
    }
    int side = f->width > 256 ? (f->width - 256) / 2 : 0;
    if (side != g_wside) { free_fbs(); g_wside = side; make_fbs(); }   /* widescreen on/off: buffers of the new width */
    g_half_w = (float)(256 + 2 * side) / 2.0f;
    uint16_t disp3d = IO16_(0x060);
    int textures_on = disp3d & 1;
    View vw = { .zw = { 0, 0 }, .xy = { 1, 1 }, .sun = { 0, 1, 0 } }; int fresh = 0;
    const Light* li = light_now(&fresh); const Place* place = place_now();
    int persp = view_of(f, &vw, li);
    float *zw = vw.zw, *xy = vw.xy, *sun = vw.sun;
    int hd = persp && g_scale >= 2 ? g_hd2d : 0, shade = persp && g_scale >= 2 && (g_scene_shade || hd);
    float focus = hd ? focus_of(f) : 0;
    if ((g_freecam || g_see_through) && pivot_base()) {                            /* what the free camera goes round */
        float d = smooth_hero(f->sm_bank, pivot_base());
        if (d > 0) g_pivot_dist = g_pivot_dist > 0 && d < g_pivot_dist * 2 && d > g_pivot_dist / 2 ? g_pivot_dist + (d - g_pivot_dist) * 0.12f : d;
    }
    float wc[MAX_WINDOWS][4], wh[MAX_WINDOWS][3], wv[MAX_WINDOWS][3], wn[MAX_WINDOWS][3], wb[MAX_WINDOWS][3]; int nwin = 0;
    if (hd && place->inside) {                                   /* the room's windows */
        SmWindow sw[MAX_WINDOWS]; float me[3], mid[3];
        smooth_texel = gpu3d_texel; smooth_window_name = place_window_texture;
        int n = smooth_windows(f->sm_bank, sw, MAX_WINDOWS, me, fresh);
        view_point(&vw, me, 1, mid);
        for (int i = 0; i < n; i++) {
            float *c = wc[nwin], *h = wh[nwin], *v = wv[nwin], *q = wn[nwin], *b = wb[nwin], s = 0, l;
            view_point(&vw, sw[i].c, 1, c); view_point(&vw, sw[i].h, 0, h); view_point(&vw, sw[i].v, 0, v); c[3] = sw[i].w;
            q[0] = h[1] * v[2] - h[2] * v[1]; q[1] = h[2] * v[0] - h[0] * v[2]; q[2] = h[0] * v[1] - h[1] * v[0];
            l = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
            if (!(l > 1e-9f)) continue;
            for (int k = 0; k < 3; k++) s += q[k] * (mid[k] - c[k]);
            for (int k = 0; k < 3; k++) q[k] *= (s < 0 ? -1 : 1) / l;          /* into the room */
            for (int k = 0; k < 3; k++) b[k] = q[k] * 0.80f - vw.up[k] * 0.75f;   /* down and in */
            l = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
            for (int k = 0; k < 3; k++) b[k] /= l;
            if (q[0] * b[0] + q[1] * b[1] + q[2] * b[2] > 0.2f) nwin++;
        }
    }
    float lp[MAX_LAMPS][4], lc[MAX_LAMPS][4]; int nl = 0; World wo; memset(&wo, 0, sizeof wo);
    static Light lit; float bright = 0, mean = -1, most = 3;
    if (hd) {
        smooth_texel = gpu3d_texel; smooth_window_name = place_window_texture; smooth_fire_name = place_fire_texture;
        wo = world_of(f, &vw, focus, fresh);
        {   /* a place that is bright by itself needs little of all this: lamps, sun and glow would only burn it out */
            static float is = -1; static int wait, first = 1;     /* (as in the last place until its textures are there) */
            if (fresh) { first = 1; wait = 0; }
            if (--wait < 0) { float b = smooth_bright(f->sm_bank); wait = b < 0 ? 1 : 5; if (b >= 0) { is = first ? b : is + (b - is) * 0.10f; first = 0; } }
            bright = is < 0 ? 0 : fmaxf(0, fminf(1, (is - 0.50f) / 0.22f)); bright = bright * bright * (3 - 2 * bright); mean = is;
        }
        nl = lamps_now(f, &vw, &wo, fresh, place, lp, lc);
        /* the same light at any hour: a cave, where fires are all there is, or a hall that is always lit (the Observatory)? A
         * dungeon is a cave; anywhere else its own colours tell */
        static float lit_hall = 0; float hall = !place->inside || !place->timeless || place->map[0] == 'D' ? 0 : mean < 0 ? 0.6f : fmaxf(0, fminf(1, (mean - 0.24f) / 0.12f));
        lit_hall += (hall - lit_hall) * (fresh ? 1 : 0.04f); most = 3.0f - 1.3f * lit_hall;
        for (int i = 0; i < nl; i++) for (int k = 0; k < 3; k++) lc[i][k] *= (1 - 0.75f * bright) * (1 - 0.6f * lit_hall);
        /* where there is fire to see by, the dark is darker */
        static float fires; float top = 0;
        for (int i = 0; i < nl; i++) top = fmaxf(top, lc[i][0]);
        fires += (fminf(top, 1) - fires) * (fresh ? 1 : 0.05f);
        lit = *li; li = &lit;
        for (int k = 0; k < 3; k++) {
            lit.shade[k] += (0.97f - lit.shade[k]) * bright * (place->inside ? 0.75f : 0.25f);
            lit.lit[k] += (1.03f - lit.lit[k]) * bright * 0.7f; lit.beam[k] *= 1 - 0.55f * bright;
        }
        lit.glow *= 1 - 0.65f * bright;
        {   /* a room by day with hardly a window to be seen isn't left in the dark: its own colours, then */
            static float dim = 0; float want = !place->inside || place->timeless || place->time == TOD_NIGHT ? 0 : nwin == 0 ? 1 : nwin == 1 ? 0.6f : 0;
            dim += (want - dim) * (fresh ? 1 : 0.02f);
            for (int k = 0; k < 3; k++) lit.shade[k] += (0.95f - lit.shade[k]) * dim * 0.7f;
        }
        if (place->inside) for (int k = 0; k < 3; k++) lit.shade[k] *= 1 - fires * (place->timeless ? 0.34f - 0.24f * lit_hall : 0.16f);
        float sl[4], sc[4], spell = spell_now(f, &vw, &wo, place, sl, sc);
        if (spell > 0) {                                        /* first in the row: things stand in its light; all else is a little darker */
            if (nl == MAX_LAMPS) nl--;
            memmove(lp[1], lp[0], sizeof lp[0] * (size_t)nl); memmove(lc[1], lc[0], sizeof lc[0] * (size_t)nl);
            memcpy(lp[0], sl, sizeof sl); memcpy(lc[0], sc, sizeof sc); nl++;
            for (int k = 0; k < 3; k++) { lit.shade[k] *= 1 - 0.32f * spell; lit.lit[k] *= 1 - 0.22f * spell; }
        }
        air_now(&vw, &wo, place, li, nwin, wc, wh, wv, wn, wb);
    }
    int water = 0;
    if (hd && g_hd2d_water && wo.ok) { smooth_water_name = place_water_texture; water = smooth_water_look(f->sm_bank, !place->inside); }
    float cut = 0;
    if (persp && pivot_base()) { const int32_t* q = pivot_base(); cut = cut_now(f, place, 2 * g_pivot_dist * -(float)q[11] / (float)q[5]); }
    {   /* the log: what the settings have to work with */
        static int said = 0; static uint64_t next = 0; static int was = -1;
        int now = g_smooth_models | g_smooth_scenery << 1 | g_scene_shade << 2 | g_hd2d << 3 | g_hd2d_blur << 5 | place->inside << 7 | place->time << 8 | nwin << 10 | nl << 14 | wo.ok << 18 | g_hd2d_lamps << 19 | g_hd2d_motes << 20 | g_hd2d_clouds << 21 | (water > 0) << 22 | (cut > 0.5f) << 23;
        if (said < 120 && f->n > 60 && (now != was || g_frameno >= next)) {
            int st[6]; smooth_stats(f->sm_bank, st);
            fprintf(stderr, "3D look: settings %02x, %dx, %d polygons, noted %d (perspective %d, round scenery %d, models %d, cel %d, projections %d), view %d, depth %s, focus %.2f, light %.2f %.2f %.2f; place %s %s%s, time %d, lighting %d%s, brightness %.2f, windows %d, lamps %d, motes %d, camera %d, unit %.2f, water %d, hidden %d\n",
                    now, g_scale, f->n, st[0], st[1], st[2], st[3], st[4], st[5], persp, f->wbuf ? "w" : "z", focus, sun[0], sun[1], sun[2],
                    place->map[0] ? place->map : "?", place->inside ? "inside" : "outside", place->battle ? " (battle)" : "", place->time, place->known ? place->mode : 0, place->timeless ? " timeless" : "", mean, nwin, nl, g_nbit, wo.ok, wo.unit, water, cut > 0.5f);
            said++; was = now; next = g_frameno + 1800;
        }
    }
    /* vertices + batches */
    int nv = 0, nb = 0;
    for (int i = 0; i < f->n; i++) {
        const Poly* p = f->order[i];
        int fmt = (p->teximg >> 26) & 7;
        int textured = textures_on && fmt != 0;
        int alpha = (p->attr >> 16) & 31;
        int wire = alpha == 0;
        Batch b;
        memset(&b, 0, sizeof b);
        b.tex = white_tex; b.tw = 1; b.th = 1;
        if (textured) {
            int w, h;
            b.tex = texture_for(p->teximg, p->pltt, &w, &h, &b.hd);
            b.tw = (float)w; b.th = (float)h;
            int sm = (p->teximg >> 16) & 1 ? ((p->teximg >> 18) & 1 ? 2 : 1) : 0;
            int tm = (p->teximg >> 17) & 1 ? ((p->teximg >> 19) & 1 ? 2 : 1) : 0;
            b.sampler = sm * 3 + tm + (b.hd ? 9 : 0);
            b.alpha1 = fmt != 1 && fmt != 6;                      /* no alpha levels (only A3I5 and A5I3 have them) */
        }
        b.translucent = i >= f->n_opaque;
        b.depth_write = !b.translucent || (p->attr & 0x800);
        b.depth_eq = (p->attr >> 14) & 1;
        b.lines = wire;
        b.pid = (p->attr >> 24) & 63;
        b.fog = (p->attr >> 15) & 1;
        b.shadow = ((p->attr >> 4) & 3) == 3 ? (b.pid == 0 ? 1 : 2) : 0;   /* 1 the shadow's mask, 2 the shadow */
        b.scene = p->sm && smooth_in_view(f->sm_bank, p->sm) ? smooth_is_scene(f->sm_bank, p->sm) ? 5 : 4 : 3;
        if (!p->sm) {                                           /* (one cut by the screen's edge, or moved by the widescreen: by its own corners) */
            for (int k = 1; k < p->n; k++) if (fabsf(p->v[k].iw - p->v[0].iw) > 0.002f * p->v[0].iw) b.scene = ((p->attr >> 4) & 3) == 2 ? 4 : 5;
        }
        if (b.scene == 3 && b.translucent) {                    /* a veil over the whole picture (a fade): what is under it stays what it was */
            float x0 = 1e9f, x1 = -1e9f;
            for (int k = 0; k < p->n; k++) { x0 = fminf(x0, p->v[k].x); x1 = fmaxf(x1, p->v[k].x); }
            if (x1 - x0 > 240 && p->ymax - p->ymin > 180) b.scene = 0;
        }
        if (water && b.scene == 5 && smooth_is_water(f->sm_bank, p->sm)) { b.scene = 6; b.depth_write = 1; }   /* (the water needs its own depth, not its bed's) */
        if (cut > 0 && b.scene == 5 && p->sm) {
            float cam[3], h[1][3]; pivot_eye(cam, h[0]); const int32_t* q = pivot_base();
            b.cut = smooth_hides(f->sm_bank, p->sm, cam, (const float (*)[3])h, 1, 2 * g_pivot_dist * -(float)q[11] / (float)q[5]) >= 0;
        }
        b.first = nv;
        float a = wire ? 31.0f : (float)alpha;
        if (wire) {
            for (int k = 0; k < p->n; k++) { push_vertex(&nv, &p->v[k], a, p, (float)textured, -1, 7); push_vertex(&nv, &p->v[(k + 1) % p->n], a, p, (float)textured, -1, 7); }
        } else if (!(p->sm && (g_smooth_models || g_smooth_scenery) && push_smooth(&nv, p, f->sm_bank, a, (float)textured))) {
            for (int k = 1; k + 1 < p->n; k++) {                  /* fan: (v0, vk, vk+1) */
                int ext = 1 | (k + 2 == p->n ? 2 : 0) | (k == 1 ? 4 : 0);
                push_vertex(&nv, &p->v[0], a, p, (float)textured, 0, ext);
                push_vertex(&nv, &p->v[k], a, p, (float)textured, 1, ext);
                push_vertex(&nv, &p->v[k + 1], a, p, (float)textured, 2, ext);
            }
        }
        b.count = nv - b.first;
        if (nb > 0) {
            Batch* l = &g_batches[nb - 1];
            if (l->tex == b.tex && l->sampler == b.sampler && l->translucent == b.translucent && l->depth_write == b.depth_write &&
                l->depth_eq == b.depth_eq && l->lines == b.lines && l->first + l->count == b.first &&
                (!b.translucent || (l->pid == b.pid && l->fog == b.fog)) && l->shadow == b.shadow && !b.shadow && l->scene == b.scene && l->cut == b.cut) { l->count += b.count; continue; }
        }
        if (nb == g_bcap) { g_bcap = g_bcap ? g_bcap * 2 : 1024; g_batches = realloc(g_batches, sizeof(Batch) * (size_t)g_bcap); }
        g_batches[nb++] = b;
    }

    int target = g_fb_latest < 0 ? 0 : (g_fb_latest ^ 1);
    if (target == g_fb_shown) target ^= 1;
    Fb3D* fb = &g_fb[target];
    p_glBindFramebuffer(GL_FRAMEBUFFER, fb->fbo);
    p_glViewport(0, 0, g_fb3_w, g_fb_h);

    /* clear: color (straight), attributes (clear polygon id, fog), depth and the per-pixel flags */
    uint32_t clear = IO32_(0x350);
    uint16_t cdepth = IO16_(0x354) & 0x7FFF;
    float ca = (float)((clear >> 16) & 31) / 31.0f;
    float cc[4] = { (float)(clear & 31) / 31.0f, (float)((clear >> 5) & 31) / 31.0f, (float)((clear >> 10) & 31) / 31.0f, ca };
    float cattr[4] = { (float)((clear >> 24) & 63) / 63.0f, (float)((clear >> 15) & 1), 0.0f, 0.0f };
    uint32_t d24 = (uint32_t)cdepth * 0x200 + ((cdepth + 1) / 0x8000) * 0x1FF;
    float cd = cdepth == 0x7FFF ? 1.0f : f->wbuf ? fminf((float)d24 / 4096.0f / 4096.0f, 1.0f) : (float)d24 / 16777215.0f;
    p_glColorMaski(0, 1, 1, 1, 1); p_glColorMaski(1, 1, 1, 1, 1);
    p_glDepthMask(GL_TRUE);
    p_glClearBufferfv(GL_COLOR, 0, cc);
    p_glClearBufferfv(GL_COLOR, 1, cattr);
    p_glStencilMask(0xFF);
    p_glClearBufferfi(GL_DEPTH_STENCIL, 0, cd, ca > 0.0f ? ST_SOLID : 0);

    p_glBindVertexArray(vao_poly);
    p_glBindBuffer(GL_ARRAY_BUFFER, vbo_poly);
    p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(float) * VTX_FLOATS * (size_t)nv), g_verts, GL_STREAM_DRAW);
    p_glUseProgram(prog_poly);
    { static float ew = -1; if (ew < 0) { const char* e = getenv("DQIX_EDGEW"); ew = e ? (float)atof(e) : 0; }
      /* outlines: one DS pixel wide at 1x; above that half of one, so a thin leg or
       * arm keeps its colour inside the outline instead of becoming all outline */
      /* with the even outline (above 1x) the band of pixels that may take it is
       * a little wider than the line, so it reaches round the models' corners */
      float ow = gl_outline_width();
      p_glUniform1f(uniform_at(prog_poly, "u_edgew"), ew > 0 ? ew : ow > 0 ? ow + 1.5f : g_scale >= 2 ? (float)g_scale * 0.5f : 1.0f); }
    p_glUniform1i(uniform_at(prog_poly, "u_tex"), 0);
    p_glUniform1i(uniform_at(prog_poly, "u_texn"), 5);
    p_glUniform1i(uniform_at(prog_poly, "u_highlight"), (disp3d >> 1) & 1);
    p_glUniform1i(uniform_at(prog_poly, "u_alphatest"), (disp3d >> 2) & 1);
    p_glUniform1f(uniform_at(prog_poly, "u_aref"), (float)(IO16_(0x340) & 31));
    p_glUniform1i(uniform_at(prog_poly, "u_wbuf"), f->wbuf);
    float toon[96];
    for (int i = 0; i < 32; i++) { uint16_t c = IO16_(0x380 + i * 2); toon[i * 3] = (float)(c & 31) / 31.0f; toon[i * 3 + 1] = (float)((c >> 5) & 31) / 31.0f; toon[i * 3 + 2] = (float)((c >> 10) & 31) / 31.0f; }
    p_glUniform3fv(uniform_at(prog_poly, "u_toon"), 32, toon);
    {   /* smooth shading (Enhanced, above 1x): the table's steps softened into a ramp */
        float soft[96];
        static const float wt[5] = { 1, 2, 3, 2, 1 };
        for (int i = 0; i < 32; i++) for (int c = 0; c < 3; c++) {
            float sum = 0, ws = 0;
            for (int k = -2; k <= 2; k++) { int j = i + k; if (j < 0) j = 0; if (j > 31) j = 31; sum += toon[j * 3 + c] * wt[k + 2]; ws += wt[k + 2]; }
            soft[i * 3 + c] = sum / ws;
        }
        p_glUniform3fv(uniform_at(prog_poly, "u_toons"), 32, soft);
        p_glUniform1i(uniform_at(prog_poly, "u_toonsoft"), g_gl_soft_shade && g_scale >= 2);
    }
    GLint loc_texsize = uniform_at(prog_poly, "u_texsize");
    GLint loc_sharpa = uniform_at(prog_poly, "u_sharpa");
    GLint loc_softa = uniform_at(prog_poly, "u_softa");
    GLint loc_part = uniform_at(prog_poly, "u_part");
    p_glUniform1i(loc_part, 0);
    GLint loc_scene = uniform_at(prog_poly, "u_scene"), loc_cuts = uniform_at(prog_poly, "u_cuts");
    p_glUniform4f(uniform_at(prog_poly, "u_cut"), (float)g_fb3_w * 0.5f, (float)g_fb_h * 0.478f, 31.0f * (float)g_scale * cut + 0.01f,
                  pivot_base() ? g_pivot_dist * -(float)pivot_base()[11] / 4096 * 0.965f : 0);
    p_glEnable(GL_DEPTH_TEST);
    p_glActiveTexture(GL_TEXTURE0);
    int blend_on = (disp3d >> 3) & 1;
    /* The DS's rules for translucent pixels, kept per pixel in the stencil buffer:
     *   ST_SOLID  the pixel has a colour (alpha > 0): opaque, or the clear colour
     *   ST_TRANS  a translucent polygon is on it, with its id in the low 6 bits
     * - onto a pixel with no colour yet, a translucent polygon is written as it is
     *   (its own colour and alpha: nothing to blend with);
     * - onto any other pixel it is blended, and alpha becomes the larger of the two;
     * - never onto a pixel already covered by a translucent polygon with the same
     *   id (one mesh doesn't blend over itself: layered clouds, glows, water).
     * Shadows: the mask (id 0) marks where it is hidden (depth test fails); the
     * shadow then darkens only those pixels, and not the object of its own id. */
    p_glEnable(GL_STENCIL_TEST);
    int in_mask = 0;
    for (int i = 0; i < nb; i++) {
        Batch* b = &g_batches[i];
        p_glBindTexture(GL_TEXTURE_2D, b->tex);
        int softa = !b->alpha1 && g_gl_soft_alpha && g_scale >= 2 && b->sampler < 9;
        p_glBindSampler(0, (softa ? samplers_soft : samplers)[b->sampler]);
        p_glUniform1i(loc_softa, softa);
        if (softa) { p_glActiveTexture(GL_TEXTURE5); p_glBindTexture(GL_TEXTURE_2D, b->tex); p_glBindSampler(5, samplers[b->sampler]); p_glActiveTexture(GL_TEXTURE0); }
        p_glUniform2f(loc_texsize, b->tw, b->th);
        p_glUniform1i(loc_scene, b->scene ? b->scene : 3);
        p_glUniform1i(loc_cuts, b->cut);
        p_glUniform1i(loc_sharpa, (g_smooth || b->hd) && b->alpha1);
        p_glDepthFunc(b->depth_eq ? GL_EQUAL : GL_LESS);
        p_glDepthMask(b->depth_write ? GL_TRUE : GL_FALSE);
        GLenum prim = b->lines ? GL_LINES : GL_TRIANGLES;
        if (b->shadow == 1) {                                   /* shadow mask: no colour; mark where it fails the depth test */
            p_glColorMaski(0, 0, 0, 0, 0); p_glColorMaski(1, 0, 0, 0, 0);
            p_glDepthMask(GL_FALSE);
            p_glStencilMask(ST_MASKBIT);
            if (!in_mask) { GLint zero = 0; p_glClearBufferiv(GL_STENCIL, 0, &zero); }   /* a new mask: the old marks go */
            in_mask = 1;
            p_glStencilFunc(GL_ALWAYS, ST_MASKBIT, ST_MASKBIT);
            p_glStencilOp(GL_KEEP, GL_REPLACE, GL_KEEP);
            p_glDrawArrays(prim, b->first, b->count);
            p_glColorMaski(0, 1, 1, 1, 1);
            continue;
        }
        in_mask = 0;
        if (!b->translucent && !b->shadow) {
            p_glDisablei(GL_BLEND, 0);
            p_glColorMaski(1, 1, 1, 1, 1);
            p_glStencilMask(0xFF);
            p_glStencilFunc(GL_ALWAYS, ST_SOLID, 0xFF);
            p_glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            p_glDrawArrays(prim, b->first, b->count);
            if (b->cut && !b->depth_eq) {                       /* see-through never opens onto nothing (black): there the wall stays */
                p_glUniform1i(loc_cuts, 2);
                p_glDrawArrays(prim, b->first, b->count);
                p_glUniform1i(loc_cuts, b->cut);
            }
            continue;
        }
        /* a translucent polygon's solid pixels (alpha 31: most of a textured model with
         * see-through edges) are drawn like an opaque polygon's on the DS: they hide
         * what's behind, write depth, and aren't see-through pixels for the id rule */
        if (b->shadow != 2) {
            p_glUniform1i(loc_part, 1);
            p_glDisablei(GL_BLEND, 0);
            p_glColorMaski(1, 1, 1, 1, 1);
            p_glDepthMask(GL_TRUE);
            p_glStencilMask(0xFF);
            p_glStencilFunc(GL_ALWAYS, ST_SOLID, 0xFF);
            p_glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            p_glDrawArrays(prim, b->first, b->count);
            p_glDepthMask(b->depth_write ? GL_TRUE : GL_FALSE);
            p_glUniform1i(loc_part, 2);
        }
        GLint ref = ST_SOLID | ST_TRANS | (b->pid & ST_ID);
        /* translucent pixels keep the opaque polygon id; their fog flag is the pixel's AND the
         * polygon's (the DS): a polygon with fog leaves it as it was, one without clears it */
        p_glColorMaski(1, 0, b->fog ? 0 : 1, 0, b->scene == 3 || b->scene == 6);   /* (and a see-through window is a window, whatever is under it) */
        if (b->shadow == 2) {                                   /* the shadow: only on marked pixels; clears the marks */
            if (blend_on) { p_glEnablei(GL_BLEND, 0); p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_MAX); }
            else p_glDisablei(GL_BLEND, 0);
            p_glStencilMask(0xFF);
            p_glStencilFunc(GL_EQUAL, ref | ST_MASKBIT, ST_MASKBIT);   /* the marks stay for the next shadow, like the DS */
            p_glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            p_glDrawArrays(prim, b->first, b->count);
            p_glUniform1i(loc_part, 0);
            continue;
        }
        p_glStencilMask(0xFF);
        p_glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        /* 1: pixels with no colour yet: the polygon as it is */
        p_glDisablei(GL_BLEND, 0);
        p_glStencilFunc(GL_GREATER, ref, ST_SOLID);
        p_glDrawArrays(prim, b->first, b->count);
        /* 2: the others, except where this id already is (or 1 just drew) */
        if (blend_on) {
            p_glEnablei(GL_BLEND, 0);
            p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
            p_glBlendEquationSeparate(GL_FUNC_ADD, GL_MAX);
        } else {                                                /* blending off: the colour replaces, alpha still the larger */
            p_glEnablei(GL_BLEND, 0);
            p_glBlendFuncSeparate(GL_ONE, GL_ZERO, GL_ONE, GL_ONE);
            p_glBlendEquationSeparate(GL_FUNC_ADD, GL_MAX);
        }
        p_glStencilFunc(GL_NOTEQUAL, ref, ST_SOLID | ST_TRANS | ST_ID);
        p_glDrawArrays(prim, b->first, b->count);
        p_glUniform1i(loc_part, 0);
    }
    p_glDisable(GL_STENCIL_TEST);
    p_glStencilMask(0xFF);
    p_glDisablei(GL_BLEND, 0);

    p_glDisable(GL_DEPTH_TEST);
    p_glDepthMask(GL_TRUE);

    if (shade) {                                                 /* scenery shading, from the depth */
        p_glBindFramebuffer(GL_FRAMEBUFFER, fb->ao_fbo);
        p_glColorMaski(1, 1, 1, 1, 1);                          /* (the see-through polygons left only the fog's part on) */
        drawn_over(2);
        p_glViewport(0, 0, g_ao_w, g_ao_h);
        p_glUseProgram(prog_ao);
        p_glUniform1i(uniform_at(prog_ao, "u_div"), g_ao_div);
        { static const GLint N[3][3] = { { 12, 8, 10 }, { 8, 5, 6 }, { 6, 4, 4 } }; const GLint* n = N[g_calm > 2 ? 2 : g_calm]; p_glUniform4i(uniform_at(prog_ao, "u_steps"), n[0], n[1], n[2], 0); }
        p_glBindSampler(0, 0); p_glBindSampler(1, 0);
        p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, fb->attr);
        p_glActiveTexture(GL_TEXTURE1); p_glBindTexture(GL_TEXTURE_2D, fb->depth);
        bind_at(prog_ao, "u_noise", 2, noise_tex);
        p_glUniform1i(uniform_at(prog_ao, "u_attr"), 0);
        p_glUniform1i(uniform_at(prog_ao, "u_depth"), 1);
        p_glUniform1i(uniform_at(prog_ao, "u_wbuf"), f->wbuf);
        p_glUniform1f(uniform_at(prog_ao, "u_px"), 9.0f * (float)g_scale);
        p_glUniform2f(uniform_at(prog_ao, "u_zw"), zw[0], zw[1]);
        p_glUniform2f(uniform_at(prog_ao, "u_xy"), xy[0], xy[1]);
        p_glUniform4f(uniform_at(prog_ao, "u_sun"), sun[0], sun[1], sun[2], hd ? 1.0f : 0.0f);
        p_glUniform1f(uniform_at(prog_ao, "u_rim"), li->edge);
        p_glUniform1i(uniform_at(prog_ao, "u_nl"), nl);
        if (nl) { p_glUniform4fv(uniform_at(prog_ao, "u_lp"), nl, lp[0]); p_glUniform4fv(uniform_at(prog_ao, "u_lc"), nl, lc[0]); }
        {   /* light in shafts: the same all along its way, so it falls slanting; wide, slow patches of it */
            float rx[4] = { 0 }, rz[4] = { 0 }, ry[4] = { 0 }, how = 0, sw[3] = { 0 };
            if (hd && wo.ok && g_hd2d_mist && !place->inside) {
                for (int i = 0; i < 3; i++) for (int k = 0; k < 3; k++) sw[i] += wo.back[3 * i + k] * sun[k];
                if (sw[1] > 0.2f) {
                    float k = 6.0f / wo.unit, t = (float)(g_frame % 3600000) / 60.0f, a = fmaxf(-1.6f, fminf(1.6f, sw[0] / sw[1])), b = fmaxf(-1.6f, fminf(1.6f, sw[2] / sw[1]));
                    for (int i = 0; i < 3; i++) { rx[i] = (wo.back[i] - wo.back[3 + i] * a) * k; rz[i] = (wo.back[6 + i] - wo.back[3 + i] * b) * k; ry[i] = wo.back[3 + i] / wo.unit; }
                    for (int i = 0; i < 3; i++) { rx[3] -= rx[i] * wo.off[i]; rz[3] -= rz[i] * wo.off[i]; ry[3] -= ry[i] * wo.off[i]; }
                    ry[3] -= wo.mid[1] / wo.unit; rx[3] += fmodf(t * 0.05f, 1000); rz[3] += fmodf(t * 0.02f, 1000);
                    static const float H[4] = { 0.20f, 0.60f, 0.36f, 0.58f }; how = H[place->time] * (place->battle ? 0.5f : 1);
                }
            }
            p_glUniform4fv(uniform_at(prog_ao, "u_rx"), 1, rx); p_glUniform4fv(uniform_at(prog_ao, "u_rz"), 1, rz); p_glUniform4fv(uniform_at(prog_ao, "u_ry"), 1, ry);
            p_glUniform1f(uniform_at(prog_ao, "u_rays"), how);
        }
        {   /* the clouds' shadows: patches a bit bigger than the picture is high, drifting; weaker under the moon */
            float cx[4] = { 0 }, cz[4] = { 0 }, how[4] = { 0 };
            if (hd && wo.ok && g_hd2d_clouds && !place->inside) {
                float k = 1 / (wo.unit * 0.85f), t = (float)(g_frame % 3600000) / 60.0f;
                for (int i = 0; i < 3; i++) { cx[i] = (wo.back[i] - wo.back[3 + i] * 0.5f) * k; cz[i] = (wo.back[6 + i] + wo.back[3 + i] * 0.3f) * k; }   /* (a hill's or a roof's: along the light's way) */
                for (int i = 0; i < 3; i++) { cx[3] -= cx[i] * wo.off[i]; cz[3] -= cz[i] * wo.off[i]; }
                how[0] = place->time == TOD_NIGHT ? 0.55f : 0.80f; how[1] = fmodf(t * 0.035f, 1000); how[2] = fmodf(t * 0.014f, 1000);
            }
            p_glUniform4fv(uniform_at(prog_ao, "u_cx"), 1, cx); p_glUniform4fv(uniform_at(prog_ao, "u_cz"), 1, cz); p_glUniform4fv(uniform_at(prog_ao, "u_cloud"), 1, how);
        }
        p_glUniform1i(uniform_at(prog_ao, "u_inside"), hd && place->inside);
        p_glUniform1i(uniform_at(prog_ao, "u_nwin"), nwin);
        if (nwin) {
            p_glUniform4fv(uniform_at(prog_ao, "u_wc"), nwin, wc[0]);
            p_glUniform3fv(uniform_at(prog_ao, "u_wh"), nwin, wh[0]); p_glUniform3fv(uniform_at(prog_ao, "u_wv"), nwin, wv[0]);
            p_glUniform3fv(uniform_at(prog_ao, "u_wn"), nwin, wn[0]); p_glUniform3fv(uniform_at(prog_ao, "u_wb"), nwin, wb[0]);
        }
        p_glUniform4f(uniform_at(prog_ao, "u_rect"), -1, -1, 2, 2);
        p_glUniform4f(uniform_at(prog_ao, "u_uv"), 0, 0, 1, 1);
        p_glBindVertexArray(vao_quad);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
        p_glUseProgram(prog_aob);
        bind_at(prog_aob, "u_ao", 0, fb->ao); bind_at(prog_aob, "u_lamps", 1, fb->lamp); bind_at(prog_aob, "u_depth", 2, fb->depth);
        p_glUniform1i(uniform_at(prog_aob, "u_wbuf"), f->wbuf); p_glUniform1i(uniform_at(prog_aob, "u_div"), g_ao_div); p_glUniform1i(uniform_at(prog_aob, "u_lit"), hd && nl);
        p_glBindFramebuffer(GL_FRAMEBUFFER, fb->aob_fbo); drawn_over(2);
        full_pass(prog_aob, fb->aob_fbo, g_ao_w, g_ao_h);
    }

    /* edge marking + fog -> post */
    p_glBindFramebuffer(GL_FRAMEBUFFER, hd ? hd_fbo[0] : fb->post_fbo);
    drawn_over(1);
    p_glViewport(0, 0, g_fb3_w, g_fb_h);
    p_glUseProgram(prog_post);
    p_glBindSampler(5, 0);                                       /* (unit 5: the smooth alpha's sharp twin, not left for the picture's letters) */
    p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, fb->color); p_glBindSampler(0, 0);
    p_glActiveTexture(GL_TEXTURE1); p_glBindTexture(GL_TEXTURE_2D, fb->attr);
    p_glActiveTexture(GL_TEXTURE2); p_glBindTexture(GL_TEXTURE_2D, fb->depth);
    p_glActiveTexture(GL_TEXTURE3); p_glBindTexture(GL_TEXTURE_2D, fb->aob); p_glBindSampler(3, 0);
    p_glUniform1i(uniform_at(prog_post, "u_ao"), 3);
    p_glActiveTexture(GL_TEXTURE4); p_glBindTexture(GL_TEXTURE_2D, fb->lampb); p_glBindSampler(4, 0);
    p_glUniform1i(uniform_at(prog_post, "u_div"), g_ao_div); p_glUniform1f(uniform_at(prog_post, "u_bright"), hd ? bright : 0);
    p_glUniform1f(uniform_at(prog_post, "u_most"), place->timeless ? most : place->time == TOD_NIGHT ? 3.0f : 1.7f);
    p_glUniform1i(uniform_at(prog_post, "u_lamps"), 4);
    p_glUniform1f(uniform_at(prog_post, "u_lampk"), place->inside ? 1.5f : place->time == TOD_NIGHT ? 0.62f : 0.85f);
    p_glUniform1i(uniform_at(prog_post, "u_shade"), shade);
    p_glUniform1f(uniform_at(prog_post, "u_hd"), hd == 2 ? 1.0f : hd ? 0.55f : 0.0f);
    p_glUniform3fv(uniform_at(prog_post, "u_cshade"), 1, li->shade); p_glUniform3fv(uniform_at(prog_post, "u_clit"), 1, li->lit);
    p_glUniform3fv(uniform_at(prog_post, "u_cbeam"), 1, li->beam);
    p_glUniform4f(uniform_at(prog_post, "u_how"), li->shadow, li->relief, li->side, 0);
    p_glUniform1i(uniform_at(prog_post, "u_inside"), place->inside);
    p_glUniform1i(uniform_at(prog_post, "u_color"), 0);
    p_glUniform1i(uniform_at(prog_post, "u_attr"), 1);
    p_glUniform1i(uniform_at(prog_post, "u_depth"), 2);
    p_glUniform1i(uniform_at(prog_post, "u_edge"), (disp3d >> 5) & 1);
    /* the DS's half-and-half outlines (anti-aliasing) only at 1x: at higher resolutions
     * they turn into a see-through band around characters */
    { static int eb = -2; if (eb == -2) eb = getenv("DQIX_EDGEBLEND") ? atoi(getenv("DQIX_EDGEBLEND")) : -1;
      p_glUniform1i(uniform_at(prog_post, "u_aa"), (eb < 0 ? g_scale == 1 : eb) && ((disp3d >> 4) & 1)); }
    p_glUniform1i(uniform_at(prog_post, "u_scale"), g_scale);
    p_glUniform1f(uniform_at(prog_post, "u_ow"), gl_outline_width());
    float ec[24];
    for (int i = 0; i < 8; i++) { uint16_t c = IO16_(0x330 + i * 2); ec[i * 3] = (float)(c & 31) / 31.0f; ec[i * 3 + 1] = (float)((c >> 5) & 31) / 31.0f; ec[i * 3 + 2] = (float)((c >> 10) & 31) / 31.0f; }
    p_glUniform3fv(uniform_at(prog_post, "u_edgecol"), 8, ec);
    p_glUniform1i(uniform_at(prog_post, "u_fog"), (disp3d >> 7) & 1);
    p_glUniform1i(uniform_at(prog_post, "u_fog_alpha_only"), (disp3d >> 6) & 1);
    uint16_t fcol = IO16_(0x358);
    p_glUniform4f(uniform_at(prog_post, "u_fogcol"), (float)(fcol & 31) / 31.0f, (float)((fcol >> 5) & 31) / 31.0f,
                  (float)((fcol >> 10) & 31) / 31.0f, (float)(g_io[0x35A] & 31) / 31.0f);
    float ft[32]; for (int i = 0; i < 32; i++) ft[i] = (float)(g_io[0x360 + i] & 127);
    p_glUniform1fv(uniform_at(prog_post, "u_fogtab"), 32, ft);
    p_glUniform1i(uniform_at(prog_post, "u_fogoff"), IO16_(0x35C) & 0x7FFF);
    p_glUniform1i(uniform_at(prog_post, "u_fogshift"), (disp3d >> 8) & 15);
    p_glUniform1i(uniform_at(prog_post, "u_wbuf"), f->wbuf);
    p_glUniform4f(uniform_at(prog_post, "u_rect"), -1, -1, 2, 2);
    p_glUniform4f(uniform_at(prog_post, "u_uv"), 0, 0, 1, 1);
    p_glBindVertexArray(vao_quad);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
    if (hd) {                                                    /* the HD-2D look: glow, the miniature blur, colours */
        int qw = (g_fb3_w + 3) / 4, qh = (g_fb_h + 3) / 4;
        /* the world's ground and height from the picture's space, in units, from the hero (steady under a moving camera) */
        float gx[4] = { 0 }, gy[4] = { 0 }, gz[4] = { 0 }, clock = (float)(g_frame % 216000) / 60.0f; int pic = 0;
        if (wo.ok) {
            for (int i = 0; i < 3; i++) { gx[i] = wo.back[i] / wo.unit; gy[i] = wo.back[3 + i] / wo.unit; gz[i] = wo.back[6 + i] / wo.unit; }
            for (int i = 0; i < 3; i++) { gx[3] -= gx[i] * wo.off[i]; gy[3] -= gy[i] * wo.off[i]; gz[3] -= gz[i] * wo.off[i]; }
            gy[3] -= wo.mid[1] / wo.unit;
        }
        if (water) {
            static const float SKY[4][3] = { { 0.10f, 0.16f, 0.32f }, { 0.86f, 0.78f, 0.72f }, { 0.62f, 0.80f, 0.96f }, { 0.72f, 0.52f, 0.54f } };
            static const float SHINE[4][3] = { { 0.62f, 0.76f, 1.0f }, { 1.0f, 0.86f, 0.58f }, { 1.0f, 0.97f, 0.86f }, { 1.0f, 0.70f, 0.34f } };
            float ax[3], az[3], none[3] = { 0.10f, 0.12f, 0.16f }, sh[3], l;
            view_point(&vw, wo.eye, 0, ax); view_point(&vw, wo.eye + 6, 0, az);
            for (int k = 0; k < 3; k++) sh[k] = vw.up[k] * 0.62f;
            sh[0] += li->side * 0.55f; sh[2] += 0.75f;           /* the glitter lies towards the far side, where it can be seen */
            l = sqrtf(sh[0] * sh[0] + sh[1] * sh[1] + sh[2] * sh[2]); for (int k = 0; k < 3; k++) sh[k] /= l;
            p_glUseProgram(prog_water);
            bind_at(prog_water, "u_src", 0, hd_tex[0]); bind_at(prog_water, "u_attr", 1, fb->attr); bind_at(prog_water, "u_depth", 2, fb->depth);
            p_glUniform1i(uniform_at(prog_water, "u_wbuf"), f->wbuf);
            p_glUniform2f(uniform_at(prog_water, "u_zw"), zw[0], zw[1]); p_glUniform2f(uniform_at(prog_water, "u_xy"), xy[0], xy[1]);
            p_glUniform4fv(uniform_at(prog_water, "u_wx"), 1, gx); p_glUniform4fv(uniform_at(prog_water, "u_wz"), 1, gz);
            p_glUniform3fv(uniform_at(prog_water, "u_ax"), 1, ax); p_glUniform3fv(uniform_at(prog_water, "u_ay"), 1, vw.up); p_glUniform3fv(uniform_at(prog_water, "u_az"), 1, az);
            p_glUniform1f(uniform_at(prog_water, "u_time"), clock); p_glUniform1f(uniform_at(prog_water, "u_unit"), wo.unit);
            p_glUniform1f(uniform_at(prog_water, "u_amount"), hd == 2 ? 1.0f : 0.65f); p_glUniform1f(uniform_at(prog_water, "u_px"), 9.0f * (float)g_scale);
            p_glUniform3fv(uniform_at(prog_water, "u_sky"), 1, place->inside ? none : SKY[place->time]); p_glUniform3fv(uniform_at(prog_water, "u_shine"), 1, sh);
            float dark[3] = { 0, 0, 0 }; p_glUniform3fv(uniform_at(prog_water, "u_shinec"), 1, place->inside ? dark : SHINE[place->time]);
            p_glUniform1i(uniform_at(prog_water, "u_nl"), nl);
            if (nl) { p_glUniform4fv(uniform_at(prog_water, "u_lp"), nl, lp[0]); p_glUniform4fv(uniform_at(prog_water, "u_lc"), nl, lc[0]); }
            { static const GLint N[3][2] = { { 26, 26 }, { 18, 16 }, { 12, 10 } }; const GLint* n = N[g_calm > 2 ? 2 : g_calm]; p_glUniform1i(uniform_at(prog_water, "u_far"), n[0]); p_glUniform1i(uniform_at(prog_water, "u_foam"), n[1]); }
            full_pass(prog_water, hd_fbo[5], g_fb3_w, g_fb_h); pic = 5;
        }
        if (g_nbit) {                                           /* what is in the air, before the glow */
            p_glUseProgram(prog_bit);
            bind_at(prog_bit, "u_attr", 0, fb->attr); bind_at(prog_bit, "u_depth", 1, fb->depth);
            p_glUniform1i(uniform_at(prog_bit, "u_wbuf"), f->wbuf);
            p_glUniform2f(uniform_at(prog_bit, "u_zw"), zw[0], zw[1]);
            p_glBindFramebuffer(GL_FRAMEBUFFER, hd_fbo[pic]); p_glViewport(0, 0, g_fb3_w, g_fb_h);
            p_glBindVertexArray(vao_bit); p_glBindBuffer(GL_ARRAY_BUFFER, vbo_bit);
            p_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(sizeof(BitVtx) * 6 * (size_t)g_nbit), g_bit, GL_STREAM_DRAW);
            p_glEnablei(GL_BLEND, 0); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD); p_glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
            p_glDrawArrays(GL_TRIANGLES, 0, g_nbit * 6);
            p_glDisablei(GL_BLEND, 0);
        }
        p_glUseProgram(prog_hdown);
        bind_at(prog_hdown, "u_src", 0, hd_tex[pic]); bind_at(prog_hdown, "u_attr", 1, fb->attr);
        full_pass(prog_hdown, hd_both, qw, qh);
        for (int g = 0; g < 2; g++) {                           /* 0: the blurred picture (hd_tex[1]), 1: what glows (hd_tex[3]) */
            p_glUseProgram(prog_hblur);
            float r = (float)g_scale / 4.0f * (g ? 1.6f : 0.42f);   /* (in quarter-size pixels; the same part of the picture at any scale) */
            for (int k = 0; k < 2; k++) {
                bind_at(prog_hblur, "u_src", 0, hd_tex[1 + 2 * g + k]);
                p_glUniform2f(uniform_at(prog_hblur, "u_dir"), k ? 0 : r, k ? r : 0);
                full_pass(prog_hblur, hd_fbo[1 + 2 * g + (k ^ 1)], qw, qh);
            }
        }
        p_glUseProgram(prog_hd);
        bind_at(prog_hd, "u_src", 0, hd_tex[pic]); bind_at(prog_hd, "u_attr", 1, fb->attr); bind_at(prog_hd, "u_depth", 2, fb->depth);
        bind_at(prog_hd, "u_noise", 5, noise_tex); bind_at(prog_hd, "u_soft", 3, hd_tex[1]); bind_at(prog_hd, "u_glow", 4, hd_tex[3]);
        p_glUniform1i(uniform_at(prog_hd, "u_wbuf"), f->wbuf);
        p_glUniform2f(uniform_at(prog_hd, "u_zw"), zw[0], zw[1]);
        p_glUniform1f(uniform_at(prog_hd, "u_focus"), focus);
        {   /* mist: in the distance, and low over the ground in the morning, at night and in caves */
            static const float FAR_[4] = { 0.46f, 0.46f, 0.34f, 0.42f }, LOW[4] = { 0.46f, 0.50f, 0, 0.16f };
            static const float C[4][3] = { { 0.26f, 0.34f, 0.56f }, { 0.96f, 0.86f, 0.76f }, { 0.76f, 0.86f, 0.96f }, { 0.94f, 0.68f, 0.52f } }, CAVE[3] = { 0.36f, 0.38f, 0.46f };
            float q[4] = { 0, 0, focus, 0 };
            if (g_hd2d_mist && wo.ok && focus > 0) { if (!place->inside) { q[0] = FAR_[place->time]; q[1] = LOW[place->time]; } else if (place->timeless) { q[0] = 0.16f; q[1] = 0.40f; } if (place->battle) { q[0] *= 0.5f; q[1] *= 0.5f; } }
            p_glUniform4fv(uniform_at(prog_hd, "u_mist"), 1, q); p_glUniform3fv(uniform_at(prog_hd, "u_mistc"), 1, place->inside ? CAVE : C[place->time]);
            p_glUniform2f(uniform_at(prog_hd, "u_xy"), xy[0], xy[1]); p_glUniform1f(uniform_at(prog_hd, "u_time"), clock);
            p_glUniform4fv(uniform_at(prog_hd, "u_wx"), 1, gx); p_glUniform4fv(uniform_at(prog_hd, "u_wy"), 1, gy); p_glUniform4fv(uniform_at(prog_hd, "u_wz"), 1, gz);
        }
        { float g[3] = { li->sat, li->glow, li->vignette }; p_glUniform3fv(uniform_at(prog_hd, "u_grade"), 1, g); }
        p_glUniform3fv(uniform_at(prog_hd, "u_tlow"), 1, li->low); p_glUniform3fv(uniform_at(prog_hd, "u_thigh"), 1, li->high_c);
        p_glUniform1f(uniform_at(prog_hd, "u_blur"), !g_hd2d_blur ? 0.0f : hd == 2 ? 1.0f : 0.6f);
        p_glUniform1f(uniform_at(prog_hd, "u_amount"), hd == 2 ? 1.0f : 0.55f);
        full_pass(prog_hd, fb->post_fbo, g_fb3_w, g_fb_h);
    }
    p_glActiveTexture(GL_TEXTURE0);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    fb->valid = 1;
    g_fb_latest = target;
}

static const Renderer3D g_gl_renderer = { gl_vblank, gl_render };
const Renderer3D* gl_renderer3d(void) { return &g_gl_renderer; }

/* ---------------------------------------------------------------- composition */
extern uint32_t g_engine_out[2][256 * 192];
extern uint32_t g_comp_c2[256 * 192];
extern uint8_t g_comp_info[256 * 192 * 4];
extern int g_comp_has3d;

static void upload_rgb(GLuint tex, const uint32_t* src) {
    static uint8_t buf[256 * 192 * 4];
    for (int i = 0; i < 256 * 192; i++) { uint32_t c = src[i]; buf[i * 4] = (uint8_t)(c >> 16); buf[i * 4 + 1] = (uint8_t)(c >> 8); buf[i * 4 + 2] = (uint8_t)c; buf[i * 4 + 3] = (uint8_t)(c >> 24); }
    p_glBindTexture(GL_TEXTURE_2D, tex);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, buf);
}

/* HD text: the letters seen this frame (their atlas cells drawn when first
 * needed), the picture without them, and which are over each pixel. */
void gl_set_hd_text(int on) { g_hd_text = on != 0; g_tx_active = g_hd_text; }
void gl_hd_fonts(const char* dir) { txg_load_fonts(dir); txg_forget_cells(); memset(g_atlas_made, 0, sizeof g_atlas_made); }
static int hd_upload(int eng) {
    int n = g_tx_n[eng];
    { static int lg = -1; if (lg < 0) lg = getenv("DQIX_TXLOG") != NULL;
      if (lg && n) fprintf(stderr, "[f%llu] HD text: engine %d, %d letters (on %d)\n", (unsigned long long)g_frame, eng, n, g_hd_text); }
    if (!g_hd_text || !n) return 0;
    static int32_t inst[TX_LIST_MAX * 4];
    static uint8_t cell[TXG_CELLMAX];
    int drawn = 0;
    p_glBindTexture(GL_TEXTURE_2D, tex_atlas);
    for (int i = 0; i < n; i++) {
        TxInst* in = tx_inst_at(g_tx_list[eng][i]);
        int c = txg_cell(in->font, in->index), cx = 0, cy = 0, cw = 0, ch = 0;
        if (c >= 0) txg_cell_rect(c, &cx, &cy, &cw, &ch);
        if (c >= 0 && !g_atlas_made[c] && txg_render(in->font, in->index, cell)) {
            g_atlas_made[c] = 1; drawn = 1;
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, cx, cy, cw, ch, GL_RED, GL_UNSIGNED_BYTE, cell);
        }
        inst[i * 4] = in->ox[eng]; inst[i * 4 + 1] = in->oy[eng]; inst[i * 4 + 2] = cx | cy << 16;   /* the cell's atlas position */ inst[i * 4 + 3] = (int32_t)(in->ink[eng] & 0xFFFFFF);
    }
    if (drawn) p_glGenerateMipmap(GL_TEXTURE_2D);
    p_glBindTexture(GL_TEXTURE_2D, tex_tx_inst);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, eng, n, 1, GL_RGBA_INTEGER, GL_INT, inst);
    upload_rgb(tex_tx_notext[eng], g_tx_notext[eng]);
    p_glBindTexture(GL_TEXTURE_2D, tex_tx_slot[eng]);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, g_tx_slot[eng]);
    return 1;
}

/* Build both screens into final_tex (top screen in the upper half). */
/* Dynamic widescreen, the windows the game draws on its 2D layers (some menus;
 * the 3D-drawn ones move in gpu3d.c): cut into pieces (8x8 cells with 2D shown,
 * joined to their neighbours); a piece moves right unless it is the dialogue
 * box (wide, low: it stays in the middle) or covers most of the screen (a
 * card, a curtain). In battles only the battle messages at the bottom move. */
static uint8_t g_move[24][32];
static int g_ui_shift, g_ui_battle, g_ui_hold2, g_ui_area, g_ui_shift_now, g_ui_split;   /* split: cells with bit 2, their sprites move above this line */   /* shift_now: this frame's (battles: clear of the panels) */
void gl_set_ui_shift(int px, int battle) { g_ui_shift = px; g_ui_battle = battle; }
void gl_set_ui_hold(int on) { g_ui_hold2 = on; }   /* a submenu: work out the windows, but move none */
int gl_ui_area(void) { return g_ui_area; }
int gl_ui_unshift(int* x, int y) {           /* a point on the 3D screen where a moved 2D window shows: where it really is */
    int sx = *x - g_ui_shift_now;
    if (!g_ui_shift_now || g_ui_hold2 || sx < 0 || sx > 255 || y < 0 || y > 191 || !g_move[y >> 3][sx >> 3] || (g_comp_info[(y * 256 + sx) * 4] & 3) == 1) return 0;
    {   extern uint8_t g_comp_layer[256 * 192]; int l = g_comp_layer[y * 256 + sx];
        if (!(g_move[y >> 3][sx >> 3] & (l == 4 ? 2 : l < 4 ? 1 : 0))) return 0; }
    *x = sx; return 1;
}
extern int gl_ui_dump_frame(void);
int g_ui_bg2d;   /* 8x8 cells outside the 3D scene with a 2D picture there (not black): a menu screen's own background */
int g_ui_all3d;  /* the 3D layer over (nearly) the whole screen (v34.2) */
int g_ui_flat2d; /* the 2D picture is one colour all over (a white or coloured transition screen, v34.2) */
static int ui_classify(void) {
    memset(g_move, 0, sizeof g_move); g_ui_area = 0; g_ui_bg2d = 0; g_ui_shift_now = g_ui_shift; g_ui_split = 0; g_ui_all3d = 0; g_ui_flat2d = 0;
    if (g_ui_shift <= 0) return 0;
    {   /* one colour all over (2D): the white of a transition, not a menu screen's background (v34.2) */
        uint32_t c0 = g_engine_out[0][256 * 96 + 128] & 0xF8F8F8; long same = 0, n = 0;
        for (int i = 0; i < 256 * 192; i += 7) { same += (g_engine_out[0][i] & 0xF8F8F8) == c0; n++; }
        g_ui_flat2d = same * 100 >= n * 97;
    }
    {   /* the 3D layer over (nearly) the whole screen: a flash or a fade drawn in 3D (a few big
         * polygons), not a menu screen's own 2D background (v34.2) */
        long k1 = 0, n = 0;
        for (int i = 0; i < 256 * 192; i += 5) { k1 += (g_comp_info[i * 4] & 3) == 1; n++; }
        g_ui_all3d = k1 * 100 >= n * 95;
    }
    static uint8_t cell[24][32]; static int16_t comp[24][32];
    extern uint8_t g_ui_field[24][32];
    static char litmap[24][33];
    int any = 0;
    for (int cy = 0; cy < 24; cy++) for (int cx = 0; cx < 32; cx++) {
        int n = 0, lit = 0;
        for (int y = cy * 8; y < cy * 8 + 8; y++) for (int x = cx * 8; x < cx * 8 + 8; x++) {
            int i = y * 256 + x, k = g_comp_info[i * 4] & 3;
            n += k != 1;
            uint32_t c = k == 1 ? g_comp_c2[i] : g_engine_out[0][i];
            /* (for the 3D's pixels, before the master brightness: a menu screen fading in counts from its first frame) */
            c &= 0xFFFFFF;                                               /* (pure white: the screen turned off) */
            lit += c != 0xFFFFFF && (((c >> 16) & 0xFF) > 0x20 || ((c >> 8) & 0xFF) > 0x20 || (c & 0xFF) > 0x20);
        }
        cell[cy][cx] = n >= 2; comp[cy][cx] = -1; any |= cell[cy][cx];
        if (!g_ui_field[cy][cx] && lit >= 40) g_ui_bg2d++;
        litmap[cy][cx] = g_ui_field[cy][cx] ? 'F' : lit >= 40 ? 'L' : (char)('0' + lit / 7);
    }
    if (gl_ui_dump_frame()) {                                            /* tests: the cell map */
        {
            fprintf(stderr, "cells f%llu bg2d %d\n", (unsigned long long)g_frame, g_ui_bg2d);
            for (int cy = 0; cy < 24; cy++) { litmap[cy][32] = 0; fprintf(stderr, " L%s\n", litmap[cy]); }
            {   extern uint8_t g_comp_layer[256 * 192];
                for (int cy = 0; cy < 24; cy++) { char row[40]; for (int cx = 0; cx < 32; cx++) {
                    int h[7] = {0}; for (int y = cy * 8; y < cy * 8 + 8; y++) for (int x = cx * 8; x < cx * 8 + 8; x++) h[g_comp_layer[y * 256 + x] % 7]++;
                    int b = 0; for (int k = 0; k < 6; k++) if (h[k] > h[b]) b = k;
                    row[cx] = h[b] < 2 ? '.' : (char)('0' + b); } row[32] = 0; fprintf(stderr, " Y%s\n", row); } }
            for (int cy = 0; cy < 24; cy++) { char row[40]; for (int cx = 0; cx < 32; cx++) {
                int n0 = 0, n2 = 0; for (int y = cy * 8; y < cy * 8 + 8; y++) for (int x = cx * 8; x < cx * 8 + 8; x++) { int v = g_comp_info[(y * 256 + x) * 4] & 3; n0 += v == 0; n2 += v == 2; }
                int t = n0 + n2; row[cx] = t < 2 ? '.' : t >= 60 ? (n2 > n0 ? 'B' : '#') : (char)((n2 > n0 ? 'a' : '0') + t / 7); } row[32] = 0; fprintf(stderr, "  %s\n", row); }
        }
    }
    if (!any) return g_ui_shift;
    /* by layer: the game's background layers (its windows) and its sprites (often the dialogue box,
     * the pointers) are found apart, so a window and the box it overlaps never share a decision */
    static uint8_t gcell[2][24][32];
    {   extern uint8_t g_comp_layer[256 * 192];
        for (int cy = 0; cy < 24; cy++) for (int cx = 0; cx < 32; cx++) {
            int n0 = 0, n1 = 0;
            for (int y = cy * 8; y < cy * 8 + 8; y++) for (int x = cx * 8; x < cx * 8 + 8; x++) {
                int i = y * 256 + x; if ((g_comp_info[i * 4] & 3) == 1) continue;
                int l = g_comp_layer[i]; n0 += l < 4; n1 += l == 4;
            }
            gcell[0][cy][cx] = n0 >= 2; gcell[1][cy][cx] = n1 >= 2;
        }
    }
    static int16_t qx[768], qy[768];
    static uint8_t mark[24][32];
    int battle_sh = 0;                                                   /* how far the battle messages move */
    int bands[2] = { 99, 99 };                                           /* each layer group's dialogue box: its top row, rows */
    for (int g = 0; g < 2 && !g_ui_battle; g++) {                        /* low on the screen from (nearly) edge to edge, at least 3 */
        int top = 99, bot = -1;
        for (int ry = 23; ry >= 0; ry--) {
            int n = 0; for (int cx = 0; cx < 32; cx++) n += gcell[g][ry][cx];
            int wide = gcell[g][ry][1] && gcell[g][ry][30] && n >= 26;
            if (wide) { top = ry; if (bot < 0) bot = ry; }
            else if (bot >= 0) break;
        }
        int above = 0, run = 0;                                          /* the widest window in the row above (a name tag and a Yes/No: small ones) */
        if (top > 0) for (int cx = 0; cx < 32; cx++) { run = gcell[g][top - 1][cx] ? run + 1 : 0; if (run > above) above = run; }
        if (bot >= 0 && top >= 12 && bot - top >= 2 && above <= 12) bands[g] = top;   /* (a big window reaching higher, or sitting on it, is no dialogue box) */
    }
    int band_any = bands[0] < bands[1] ? bands[0] : bands[1];
    int tags[16][5], ntag = 0;                                           /* the dialogue box's small windows (for after) */
    for (int g = 0; g < 2; g++) {
    int band = bands[g];
    uint8_t (*cell)[32] = gcell[g];
    memset(comp, 0xFF, sizeof comp);
    for (int cy = 0; cy < 24; cy++) for (int cx = 0; cx < 32; cx++) {
        if (!cell[cy][cx] || comp[cy][cx] >= 0) continue;
        int h = 0, t = 0, x0 = cx, x1 = cx, y0 = cy, y1 = cy;
        qx[t] = (int16_t)cx; qy[t] = (int16_t)cy; t++; comp[cy][cx] = 1;
        while (h < t) {
            int x = qx[h], y = qy[h]; h++;
            if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
            static const int d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
            for (int k = 0; k < 4; k++) {
                int nx = x + d[k][0], ny = y + d[k][1];
                if (nx < 0 || nx > 31 || ny < 0 || ny > 23 || !cell[ny][nx] || comp[ny][nx] >= 0) continue;
                comp[ny][nx] = 1; qx[t] = (int16_t)nx; qy[t] = (int16_t)ny; t++;
            }
        }
        int hh = y1 - y0 + 1;
        if (g_ui_battle) {                                               /* battles: the messages at the bottom, */
            if (y0 >= 12 && hh <= 10 && !g_ui_hold2) {                   /* clear of the party's panels as far as the right edge allows */
                for (int k = 0; k < t; k++) g_move[qy[k]][qx[k]] |= (uint8_t)(1 << g);
                extern int g_ui_battle_left;
                int need = g_ui_battle_left - x0 * 8, room = 255 + g_ui_shift - (x1 * 8 + 7), sh = g_ui_shift;
                if (need > sh) sh = need;
                if (sh > room) sh = room < g_ui_shift ? g_ui_shift : room;
                if (sh > battle_sh) battle_sh = sh;
            }
            continue;
        }
        if (t >= 32 * 24 * 9 / 10) continue;                             /* over the whole screen: a fade, a card, the sepia of memories */
        /* the dialogue box stays in the middle, with the small windows sitting on it (its name tag, its Yes/No) */
        int inband = 0; for (int k = 0; k < t; k++) inband += qy[k] >= band;
        g_ui_area += inband;
        /* the rest (all of it, without a dialogue box): its windows, each on its own */
        memset(mark, 0, sizeof mark);
        for (int k = 0; k < t; k++) if (qy[k] < band) mark[qy[k]][qx[k]] = 1;
        static int16_t sx[768], sy[768];
        for (int k0 = 0; k0 < t; k0++) {
            if (mark[qy[k0]][qx[k0]] != 1) continue;
            int sh = 0, st = 0, a0 = qx[k0], a1 = qx[k0], b0 = qy[k0], b1 = qy[k0];
            sx[st] = qx[k0]; sy[st] = qy[k0]; st++; mark[qy[k0]][qx[k0]] = 2;
            while (sh < st) {
                int x = sx[sh], y = sy[sh]; sh++;
                if (x < a0) a0 = x; if (x > a1) a1 = x; if (y < b0) b0 = y; if (y > b1) b1 = y;
                static const int d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
                for (int k = 0; k < 4; k++) {
                    int nx = x + d[k][0], ny = y + d[k][1];
                    if (nx < 0 || nx > 31 || ny < 0 || ny > 23 || mark[ny][nx] != 1) continue;
                    mark[ny][nx] = 2; sx[st] = (int16_t)nx; sy[st] = (int16_t)ny; st++;
                }
            }
            int sw = a1 - a0 + 1, shh = b1 - b0 + 1;
            int tag = band_any != 99 && b1 >= band_any - 2 && sw <= 12 && shh <= 7;   /* on the dialogue box: its name tag, its Yes/No */
            extern int gpu3d_ui_near_moved(int, int, int, int);
            int box = sw >= 30 && shh <= 8 && b0 < band_any;             /* a message box across the screen on its own (an accolade): it stays in the middle */
            if (box) tag = 1;
            int move = !tag && sw >= 5 && (shh >= 2 || sw >= 8);         /* windows at least 40 pixels wide (not the field's marks; a wide strip: a window's edge) */
            if (move && g == 1) {                                        /* sprites: a window has its white frame line across its top */
                extern uint8_t g_comp_layer[256 * 192];                  /* (the items flying into the Krak Pot are sprites that size) */
                int framed = 0;
                for (int y = b0 * 8; y < b0 * 8 + 12 && y < 192 && !framed; y++) {
                    int n = 0;
                    for (int x = a0 * 8; x <= a1 * 8 + 7; x++) { uint32_t c = g_engine_out[0][y * 256 + x];
                        n += g_comp_layer[y * 256 + x] == 4 && ((c >> 16) & 0xFF) >= 0xD0 && ((c >> 8) & 0xFF) >= 0xD0 && (c & 0xFF) >= 0xD0; }
                    framed = n * 10 >= sw * 8 * 6;
                }
                if (!framed) move = 0;
            }
            if (!move && !tag && sw <= 4 && shh <= 3 && gpu3d_ui_near_moved(a0 * 8, b0 * 8, a1 * 8 + 7, b1 * 8 + 7)) move = 1;   /* a pointer by a moved 3D window */
            if (!move && !tag && g == 1) {                               /* sprites on a moved window (its icons) or just left of it (its pointer) */
                int l = sw <= 4 && shh <= 3 ? 3 : 1;
                for (int k = 0; k < st && !move; k++)
                    for (int x = sx[k] - l < 0 ? 0 : sx[k] - l; x <= (sx[k] + 1 > 31 ? 31 : sx[k] + 1); x++) if (g_move[sy[k]][x] & 1) { move = 1; break; }
            }
            if (tag && ntag < 16) { int* q = tags[ntag++]; q[0] = g; q[1] = a0; q[2] = b0; q[3] = a1; q[4] = b1; }
            if (move) g_ui_area += st;
            if (gl_ui_dump_frame()) fprintf(stderr, "piece g%d %d,%d-%d,%d band %d/%d tag %d move %d hold %d\n", g, a0, b0, a1, b1, band, band_any, tag, move, g_ui_hold2);
            if (move && !g_ui_hold2) for (int k = 0; k < st; k++) g_move[sy[k]][sx[k]] |= (uint8_t)(1 << g);
        }
    }
    }
    /* a small window on the dialogue box that a moved window would now cover (the quick save's Yes/No,
     * beside the help text) moves too */
    for (int i = 0; i < ntag && !g_ui_hold2; i++) {
        int g = tags[i][0], a0 = tags[i][1], b0 = tags[i][2], a1 = tags[i][3], b1 = tags[i][4], hit = 0;
        for (int y = b0; y <= b1 && !hit; y++) for (int x = a0 - 6 < 0 ? 0 : a0 - 6; x < a0; x++) if (g_move[y][x] & 3) { hit = 1; break; }
        if (!hit) continue;
        for (int y = b0; y <= b1; y++) for (int x = a0; x <= a1; x++) if (gcell[g][y][x]) g_move[y][x] |= (uint8_t)(1 << g);
        if (g == 1 && b1 + 1 < 24) {                                     /* its bottom edge, in the cells of the box's top line: */
            extern uint8_t g_comp_layer[256 * 192];                      /* the sprite pixels above that line go too */
            int split = -1;
            for (int y = (b1 + 1) * 8 - 4; y < (b1 + 1) * 8 + 8 && y < 192 && split < 0; y++) {
                int n = 0;
                for (int x = 16; x < 200; x++) { uint32_t c = g_engine_out[0][y * 256 + x];
                    n += g_comp_layer[y * 256 + x] == 4 && ((c >> 16) & 0xFF) > 0xC0 && ((c >> 8) & 0xFF) > 0xC0 && (c & 0xFF) > 0xC0; }
                if (n > 150) split = y;
            }
            if (split > (b1 + 1) * 8) {
                g_ui_split = split;
                for (int x = a0; x <= a1; x++) g_move[b1 + 1][x] |= 4;
            }
        }
        for (int y = b0; y <= b1; y++) for (int x = a0 - 3 < 0 ? 0 : a0 - 3; x <= a1; x++) if (gcell[1][y][x] && !(g_move[y][x] & 2)) {   /* (and its pointer) */
            int ok = 0; for (int xx = x; xx <= a1 && !ok; xx++) ok = gcell[g][y][xx] != 0;
            if (ok) g_move[y][x] |= 2; }
    }
    g_ui_shift_now = battle_sh ? battle_sh : g_ui_shift;
    return g_ui_shift_now;
}

void gl_compose(int a_on_top, int lcd_on) {
    int hd[2] = { hd_upload(0), hd_upload(1) };
    upload_rgb(tex_col[0], g_engine_out[0]);
    upload_rgb(tex_col[1], g_engine_out[1]);
    int has3d = g_comp_has3d && g_fb_shown >= 0 && g_fb[g_fb_shown].valid;
    if (has3d) {
        upload_rgb(tex_c2, g_comp_c2);
        p_glBindTexture(GL_TEXTURE_2D, tex_info);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, g_comp_info);
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER, final_fbo);
    p_glViewport(0, 0, g_fb3_w, g_fb_h * 2);
    p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_BLEND);
    p_glClearColor(0, 0, 0, 1); p_glClear(GL_COLOR_BUFFER_BIT);
    g_wide_shown = -1;
    if (!lcd_on) { g_ui_bg2d = 0; g_ui_area = 0; p_glBindFramebuffer(GL_FRAMEBUFFER, 0); return; }   /* (screens off: no menu screen either) */
    float W = (float)(256 + 2 * g_wside);
    p_glUseProgram(prog_comp);
    p_glUniform1i(uniform_at(prog_comp, "u_col"), 0);
    p_glUniform1i(uniform_at(prog_comp, "u_c2"), 1);
    p_glUniform1i(uniform_at(prog_comp, "u_info"), 2);
    p_glUniform1i(uniform_at(prog_comp, "u_3d"), 3);
    GLint loc_rect = uniform_at(prog_comp, "u_rect"), loc_has3d = uniform_at(prog_comp, "u_has3d");
    GLint loc_wide = uniform_at(prog_comp, "u_wide");
    p_glUniform1f(uniform_at(prog_comp, "u_wtot"), W);
    p_glUniform1f(uniform_at(prog_comp, "u_wside"), (float)g_wside);
    p_glUniform1i(uniform_at(prog_comp, "u_bars"), g_gl_bars);
    {   /* dynamic widescreen: which of the 3D screen's 2D windows move right */
        int sh = has3d && g_wside > 0 ? ui_classify() : 0;
        if (!(has3d && g_wside > 0)) { g_ui_bg2d = 0; g_ui_area = 0; g_ui_all3d = 0; g_ui_flat2d = 0; memset(g_move, 0, sizeof g_move); }
        p_glUniform1i(uniform_at(prog_comp, "u_shift"), sh);
        p_glUniform1i(uniform_at(prog_comp, "u_move"), 8);
        p_glActiveTexture(GL_TEXTURE8); p_glBindTexture(GL_TEXTURE_2D, tex_move);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 32, 24, GL_RED_INTEGER, GL_UNSIGNED_BYTE, g_move);
        p_glUniform1i(uniform_at(prog_comp, "u_layer"), 9);
        p_glUniform1i(uniform_at(prog_comp, "u_split"), g_ui_split);
        {   extern uint8_t g_comp_layer[256 * 192];
            p_glActiveTexture(GL_TEXTURE9); p_glBindTexture(GL_TEXTURE_2D, tex_layer);
            if (sh) p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RED_INTEGER, GL_UNSIGNED_BYTE, g_comp_layer); }
        p_glActiveTexture(GL_TEXTURE0);
    }
    p_glUniform4f(uniform_at(prog_comp, "u_uv"), 0, 0, 1, 1);
    p_glUniform1i(uniform_at(prog_comp, "u_notext"), 4);
    p_glUniform1i(uniform_at(prog_comp, "u_slot"), 5);
    p_glUniform1i(uniform_at(prog_comp, "u_inst"), 6);
    p_glUniform1i(uniform_at(prog_comp, "u_atlas"), 7);
    GLint loc_hd = uniform_at(prog_comp, "u_hd"), loc_eng = uniform_at(prog_comp, "u_eng");
    p_glActiveTexture(GL_TEXTURE6); p_glBindTexture(GL_TEXTURE_2D, tex_tx_inst);
    p_glActiveTexture(GL_TEXTURE7); p_glBindTexture(GL_TEXTURE_2D, tex_atlas);
    p_glBindVertexArray(vao_quad);
    for (int eng = 0; eng < 2; eng++) {
        int top = eng == 0 ? a_on_top : !a_on_top;
        p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, tex_col[eng]);
        p_glActiveTexture(GL_TEXTURE1); p_glBindTexture(GL_TEXTURE_2D, tex_c2);
        p_glActiveTexture(GL_TEXTURE2); p_glBindTexture(GL_TEXTURE_2D, tex_info);
        p_glActiveTexture(GL_TEXTURE3); p_glBindTexture(GL_TEXTURE_2D, has3d ? g_fb[g_fb_shown].post : white_tex);
        p_glActiveTexture(GL_TEXTURE4); p_glBindTexture(GL_TEXTURE_2D, tex_tx_notext[eng]);
        p_glActiveTexture(GL_TEXTURE5); p_glBindTexture(GL_TEXTURE_2D, tex_tx_slot[eng]);
        p_glUniform1i(loc_hd, hd[eng]); p_glUniform1i(loc_eng, eng);
        p_glUniform1i(loc_has3d, eng == 0 && has3d);
        int wide = eng == 0 && has3d && g_wside > 0;                 /* the 3D screen, widened; the other in the middle */
        p_glUniform1i(loc_wide, wide);
        if (wide) g_wide_shown = top ? 0 : 1;
        if (wide) p_glUniform4f(loc_rect, -1.0f, top ? 0.0f : -1.0f, 2.0f, 1.0f);   /* top screen = upper half of NDC */
        else p_glUniform4f(loc_rect, -1.0f + 2.0f * (float)g_wside / W, top ? 0.0f : -1.0f, 2.0f * 256.0f / W, 1.0f);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    p_glActiveTexture(GL_TEXTURE0);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* Motion blur buffer: mix this frame into what the LCD shows (linear light). */
static GLuint ghost_step(float keep) {
    if (ghost_w != g_fb3_w || ghost_h != g_fb_h * 2) {
        for (int i = 0; i < 2; i++) {
            if (ghost_tex[i]) { p_glDeleteTextures(1, &ghost_tex[i]); p_glDeleteFramebuffers(1, &ghost_fbo[i]); }
            ghost_tex[i] = new_tex(GL_RGBA16F, g_fb3_w, g_fb_h * 2, GL_RGBA, GL_FLOAT, GL_LINEAR);
            p_glGenFramebuffers(1, &ghost_fbo[i]);
            p_glBindFramebuffer(GL_FRAMEBUFFER, ghost_fbo[i]);
            p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ghost_tex[i], 0);
        }
        ghost_w = g_fb3_w; ghost_h = g_fb_h * 2; ghost_cur = -1;
    }
    int prev = ghost_cur, cur = ghost_cur < 0 ? 0 : ghost_cur ^ 1;
    p_glBindFramebuffer(GL_FRAMEBUFFER, ghost_fbo[cur]);
    p_glViewport(0, 0, ghost_w, ghost_h);
    p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_BLEND);
    p_glUseProgram(prog_ghost);
    p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, final_tex);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glActiveTexture(GL_TEXTURE1); p_glBindTexture(GL_TEXTURE_2D, prev < 0 ? final_tex : ghost_tex[prev]);
    p_glUniform1i(uniform_at(prog_ghost, "u_cur"), 0);
    p_glUniform1i(uniform_at(prog_ghost, "u_prev"), 1);
    p_glUniform1f(uniform_at(prog_ghost, "u_keep"), prev < 0 ? 0.0f : keep);
    p_glUniform4f(uniform_at(prog_ghost, "u_rect"), -1, -1, 2, 2);
    p_glUniform4f(uniform_at(prog_ghost, "u_uv"), 0, 0, 1, 1);
    p_glBindVertexArray(vao_quad);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
    p_glActiveTexture(GL_TEXTURE0);
    ghost_cur = cur;
    return ghost_tex[cur];
}

/* Keep this frame's picture (both screens) to show later: the map window
 * keeps the last map while a battle shows its commands on that screen. */
void gl_hold(void) {
    if (held_w != g_fb3_w || held_h != g_fb_h * 2) {
        if (held_tex) { p_glDeleteTextures(1, &held_tex); p_glDeleteFramebuffers(1, &held_fbo); }
        held_tex = new_tex(GL_RGBA8, g_fb3_w, g_fb_h * 2, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
        p_glGenFramebuffers(1, &held_fbo);
        p_glBindFramebuffer(GL_FRAMEBUFFER, held_fbo);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, held_tex, 0);
        held_w = g_fb3_w; held_h = g_fb_h * 2;
    }
    p_glBindFramebuffer(GL_FRAMEBUFFER, held_fbo);
    p_glViewport(0, 0, held_w, held_h);
    p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_BLEND);
    p_glUseProgram(prog_copy);
    p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, final_tex); p_glBindSampler(0, 0);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glUniform1i(uniform_at(prog_copy, "u_src"), 0);
    p_glUniform4f(uniform_at(prog_copy, "u_rect"), -1, -1, 2, 2);
    p_glUniform4f(uniform_at(prog_copy, "u_uv"), 0, 0, 1, 1);
    p_glBindVertexArray(vao_quad);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* Widescreen battle HUD: parts of a screen (the party's panels, the commands)
 * drawn over the picture just shown, each where the layout puts it. */
static GLuint piece_mask_tex;
void gl_set_piece_mask(const uint8_t* m) {                        /* 256x192, one byte a pixel */
    if (!piece_mask_tex) {
        p_glGenTextures(1, &piece_mask_tex);
        p_glBindTexture(GL_TEXTURE_2D, piece_mask_tex);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 256, 192, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    }
    p_glBindTexture(GL_TEXTURE_2D, piece_mask_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RED, GL_UNSIGNED_BYTE, m);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}
static void draw_pieces(const GlPresent* v, GLuint src) {
    float W = (float)(256 + 2 * g_wside);
    GLuint prog_copy = prog_piece;                                /* (see-through pieces) */
    p_glUseProgram(prog_copy);
    p_glEnable(GL_BLEND); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD); p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ZERO);
    GLint loc_see = uniform_at(prog_copy, "u_see");
    p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, src); p_glBindSampler(0, 0);
    p_glGenerateMipmap(GL_TEXTURE_2D);                           /* drawn smaller than rendered: averaged, not shimmering */
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glUniform1i(uniform_at(prog_copy, "u_src"), 0);
    GLint loc_rect = uniform_at(prog_copy, "u_rect"), loc_uv = uniform_at(prog_copy, "u_uv");
    GLint loc_mode = uniform_at(prog_copy, "u_mode"), loc_ds = uniform_at(prog_copy, "u_ds");
    p_glUniform1i(uniform_at(prog_copy, "u_mask"), 3);
    p_glActiveTexture(GL_TEXTURE3); p_glBindTexture(GL_TEXTURE_2D, piece_mask_tex); p_glBindSampler(3, 0);
    p_glActiveTexture(GL_TEXTURE0);
    p_glBindVertexArray(vao_quad);
    for (int i = 0; i < v->npiece && i < GL_MAX_PIECES; i++) {
        const float* q = v->piece[i];
        if (q[2] <= 0 || q[3] <= 0) continue;
        /* canvas (DS pixels, y down) -> window pixels -> NDC (y up); the rect's origin is its bottom left */
        float x0 = v->ox + q[0] * v->sc, y1 = v->oy + (q[1] + q[3]) * v->sc;
        p_glUniform4f(loc_rect, x0 / (float)v->win_w * 2 - 1, 1 - y1 / (float)v->win_h * 2,
                      q[2] * v->sc / (float)v->win_w * 2, q[3] * v->sc / (float)v->win_h * 2);
        /* the screen in the composed picture: the top one in the upper half, the DS's 256 columns after the sides */
        float vtop = q[4] < 0.5f ? 1.0f : 0.5f;
        p_glUniform4f(loc_uv, ((float)g_wside + q[5]) / W, vtop - (q[6] + q[8]) / 384.0f, q[7] / W, q[8] / 384.0f);
        p_glUniform1f(loc_see, q[9]);
        p_glUniform1i(loc_mode, piece_mask_tex ? v->piece_mode[i] : 0);
        p_glUniform4f(loc_ds, q[5], q[6], q[7], q[8]);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
    }
    p_glDisable(GL_BLEND);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
}

/* Draw the screens (and the console, if chosen) into the window. Call once
 * per emulated frame: the motion blur advances with every call. */
static void present_menu_layer(const GlPresent* v);
static void gl_present_(const GlPresent* v);
void gl_present(const GlPresent* v) { gpu_clock(1); gl_present_(v); gpu_clock(-1); }
static void gl_present_(const GlPresent* v) {
    if (v->held && !held_tex) {                                   /* nothing kept yet: black */
        p_glBindFramebuffer(GL_FRAMEBUFFER, 0); p_glViewport(0, 0, v->win_w, v->win_h);
        p_glClearColor(0, 0, 0, 1); p_glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    int ghost = v->lcd && v->ghost;
    GLuint src = v->held ? held_tex : final_tex;
    if (v->held) ghost = 0;
    else if (ghost && v->again && ghost_cur >= 0) src = ghost_tex[ghost_cur];   /* a second window: this frame's blur as it is */
    else if (ghost) src = ghost_step(0.35f);
    else if (!v->again) ghost_cur = -1;
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glViewport(0, 0, v->win_w, v->win_h);
    p_glDisable(GL_DEPTH_TEST); p_glDisable(GL_BLEND);
    p_glUseProgram(prog_screen);
    p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, src); p_glBindSampler(0, 0);
    /* Shown smaller than it was rendered (3D resolution above the window size):
     * average with mipmaps so the extra detail becomes smooth edges, not shimmer.
     * Shown larger: linear, and the shader keeps the pixels sharp (sharp
     * bilinear: every pixel the same size even at an uneven scale, where
     * nearest made some rows and columns wider than others). */
    float px_top = v->sc * v->top[2] / (v->topx[1] * (float)g_scale), px_bot = v->sc * v->bot[2] / (v->botx[1] * (float)g_scale);
    float px_per_texel = px_top > px_bot ? px_top : px_bot;                 /* the bigger screen */
    int minify = px_per_texel < 0.99f;
    if (minify) p_glGenerateMipmap(GL_TEXTURE_2D);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minify ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);   /* the shader keeps pixels sharp */
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    GLuint P = prog_screen;
    p_glUniform1i(uniform_at(P, "u_src"), 0);
    p_glUniform1i(uniform_at(P, "u_src_linear"), ghost);
    p_glUniform2f(uniform_at(P, "u_win"), (float)v->win_w, (float)v->win_h);
    p_glUniform3fv(uniform_at(P, "u_view"), 1, (const float[3]){ v->ox, v->oy, v->sc });
    p_glUniform2f(uniform_at(P, "u_canvas"), v->cw, v->ch);
    p_glUniform2f(uniform_at(P, "u_bclip"), v->bclip[0], v->bclip[1]);
    p_glUniform4f(uniform_at(P, "u_top"), v->top[0], v->top[1], v->top[2], v->top[3]);
    p_glUniform4f(uniform_at(P, "u_bot"), v->bot[0], v->bot[1], v->bot[2], v->bot[3]);
    p_glUniform2f(uniform_at(P, "u_topx"), v->topx[0], v->topx[1]);
    p_glUniform2f(uniform_at(P, "u_botx"), v->botx[0], v->botx[1]);
    p_glUniform1f(uniform_at(P, "u_texw"), (float)(256 + 2 * g_wside));
    p_glUniform1i(uniform_at(P, "u_front"), v->front);
    p_glUniform1f(uniform_at(P, "u_alpha"), v->alpha > 0 ? v->alpha : 1.0f);
    {   /* the console's windows: upper and lower, wherever each screen is shown */
        const float* up = v->top[1] <= v->bot[1] ? v->top : v->bot, *lo = up == v->top ? v->bot : v->top;
        p_glUniform4f(uniform_at(P, "u_ctop"), up[0], up[1], up[2], up[3]);
        p_glUniform4f(uniform_at(P, "u_cbot"), lo[0], lo[1], lo[2], lo[3]);
    }
    p_glUniform1i(uniform_at(P, "u_lcd"), v->lcd);
    p_glUniform1i(uniform_at(P, "u_lcdcolor"), v->lcd_color);
    p_glUniform1i(uniform_at(P, "u_grid"), v->grid);
    p_glUniform1f(uniform_at(P, "u_backlight"), v->backlight);
    p_glUniform1i(uniform_at(P, "u_shell"), v->shell);
    p_glUniform3fv(uniform_at(P, "u_lid"), 1, v->lid);
    p_glUniform3fv(uniform_at(P, "u_base"), 1, v->base);
    p_glUniform3fv(uniform_at(P, "u_btn"), 1, v->btn);
    p_glUniform3fv(uniform_at(P, "u_hinge"), 1, v->hinge);
    int skin = v->shell && v->skin && skin_tex;
    p_glUniform1i(uniform_at(P, "u_skinmode"), skin);
    p_glUniform1i(uniform_at(P, "u_skintex"), 1);
    if (skin) {
        p_glActiveTexture(GL_TEXTURE1); p_glBindTexture(GL_TEXTURE_2D, skin_tex);
        p_glUniform2f(uniform_at(P, "u_skinscale"), v->skin_k / (float)skin_w, v->skin_k / (float)skin_h);
        p_glActiveTexture(GL_TEXTURE0);
    }
    {   int bi = v->bd_which >= 0 && v->bd_which < GL_MAX_BACKDROPS ? v->bd_which : 0;
        int bd = bd_tex[bi] && (v->bd_alpha > 0 || v->bd_white > 0) && v->bd[2] > 0 && v->bd[3] > 0;
        p_glUniform1i(uniform_at(P, "u_fillon"), v->fill_on);
        p_glUniform1i(uniform_at(P, "u_bdtex"), 2);
        p_glUniform1f(uniform_at(P, "u_bdalpha"), bd ? v->bd_alpha : 0.0f);
        p_glUniform1f(uniform_at(P, "u_bdwhite"), bd ? v->bd_white : 0.0f);
        p_glUniform2f(uniform_at(P, "u_bdalpha2"), v->bd_alpha2[0], v->bd_alpha2[1]);
        p_glUniform2f(uniform_at(P, "u_bdwhite2"), v->bd_white2[0], v->bd_white2[1]);
        p_glUniform1f(uniform_at(P, "u_bdpix"), bd ? v->bd_pix : 0.0f);
        p_glUniform4f(uniform_at(P, "u_bdscr"), v->bd_scr[0], v->bd_scr[1], v->bd_scr[2], v->bd_scr[3]);
        if (bd) {
            p_glUniform4f(uniform_at(P, "u_bdrect"), v->bd[0], v->bd[1], v->bd[2], v->bd[3]);
            p_glActiveTexture(GL_TEXTURE2); p_glBindTexture(GL_TEXTURE_2D, bd_tex[bi]); p_glBindSampler(2, 0);
            p_glActiveTexture(GL_TEXTURE0);
        }
    }
    p_glUniform4f(uniform_at(P, "u_rect"), -1, -1, 2, 2);
    p_glUniform4f(uniform_at(P, "u_uv"), 0, 0, 1, 1);
    p_glBindVertexArray(vao_quad);
    p_glDrawArrays(GL_TRIANGLES, 0, 6);
    if (v->npiece) draw_pieces(v, final_tex);
    if (v->badge[2] > 0 && prog_ff && v->win_w > 0 && v->win_h > 0) {   /* fast forward is on */
        p_glEnable(GL_BLEND); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD); p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glUseProgram(prog_ff);
        float W = (float)v->win_w, H = (float)v->win_h;
        p_glUniform4f(uniform_at(prog_ff, "u_rect"), v->badge[0] / W * 2 - 1, 1 - (v->badge[1] + v->badge[3]) / H * 2,
                      v->badge[2] / W * 2, v->badge[3] / H * 2);
        p_glUniform4f(uniform_at(prog_ff, "u_uv"), 0, 0, 1, 1);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
        p_glDisable(GL_BLEND);
    }
    present_menu_layer(v);
    for (int k = 0; k < 2; k++) {                                 /* the enemy info panel, the battle log: over the game, under the menu's... */
        const float* r = k ? v->log : v->info;
        GLuint tex = k ? log_tex : info_tex; int tw = k ? log_w : info_w;
        if (!(r[2] > 0 && tex && prog_ovl && tw > 0)) continue;
        float W = (float)v->win_w, H = (float)v->win_h;
        p_glEnable(GL_BLEND); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD); p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glUseProgram(prog_ovl);
        p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, tex); p_glBindSampler(0, 0);
        p_glUniform1i(uniform_at(prog_ovl, "u_src"), 0);
        p_glUniform4f(uniform_at(prog_ovl, "u_rect"), r[0] / W * 2 - 1, 1 - (r[1] + r[3]) / H * 2,
                      r[2] / W * 2, r[3] / H * 2);
        p_glUniform4f(uniform_at(prog_ovl, "u_uv"), 0, 1, 1, -1);   /* (rows top-down) */
        p_glBindVertexArray(vao_quad);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
        p_glDisable(GL_BLEND);
    }
    if (v->chat[2] > 0 && chat_tex && prog_ovl && chat_w > 0) {    /* the chat box: over the game and the in-game menu */
        float W = (float)v->win_w, H = (float)v->win_h;
        p_glEnable(GL_BLEND); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD); p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glUseProgram(prog_ovl);
        p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, chat_tex); p_glBindSampler(0, 0);
        p_glUniform1i(uniform_at(prog_ovl, "u_src"), 0);
        p_glUniform4f(uniform_at(prog_ovl, "u_rect"), v->chat[0] / W * 2 - 1, 1 - (v->chat[1] + v->chat[3]) / H * 2,
                      v->chat[2] / W * 2, v->chat[3] / H * 2);
        p_glUniform4f(uniform_at(prog_ovl, "u_uv"), 0, 1, 1, -1);   /* (rows top-down) */
        p_glBindVertexArray(vao_quad);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
        p_glDisable(GL_BLEND);
    }
}
static void present_menu_layer(const GlPresent* v) {
    if (v->overlay && ovl_tex && prog_ovl && ovl_w == v->win_w && ovl_h == v->win_h) {   /* the in-game menu */
        p_glEnable(GL_BLEND); p_glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD); p_glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
        p_glUseProgram(prog_ovl);
        p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, ovl_tex); p_glBindSampler(0, 0);
        p_glUniform1i(uniform_at(prog_ovl, "u_src"), 0);
        p_glUniform4f(uniform_at(prog_ovl, "u_rect"), -1, -1, 2, 2);
        p_glUniform4f(uniform_at(prog_ovl, "u_uv"), 0, 1, 1, -1);   /* (rows top-down) */
        p_glBindVertexArray(vao_quad);
        p_glDrawArrays(GL_TRIANGLES, 0, 6);
        p_glDisable(GL_BLEND);
    }
}

void gl_set_chat(const uint8_t* rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) { chat_w = chat_h = 0; return; }
    if (!chat_tex) p_glGenTextures(1, &chat_tex);
    p_glBindTexture(GL_TEXTURE_2D, chat_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    chat_w = w; chat_h = h;
}
void gl_set_info(const uint8_t* rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) { info_w = info_h = 0; return; }
    if (!info_tex) p_glGenTextures(1, &info_tex);
    p_glBindTexture(GL_TEXTURE_2D, info_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    info_w = w; info_h = h;
}
void gl_set_log(const uint8_t* rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) { log_w = log_h = 0; return; }
    if (!log_tex) p_glGenTextures(1, &log_tex);
    p_glBindTexture(GL_TEXTURE_2D, log_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    log_w = w; log_h = h;
}
void gl_set_overlay(const uint8_t* rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) { ovl_w = ovl_h = 0; return; }
    if (!ovl_tex) p_glGenTextures(1, &ovl_tex);
    p_glBindTexture(GL_TEXTURE_2D, ovl_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    ovl_w = w; ovl_h = h;
}

/* A console photo (RGBA, rows top-down), drawn around the screens. */
void gl_set_backdrop(int i, const uint8_t* rgba, int w, int h) {
    if (i < 0 || i >= GL_MAX_BACKDROPS) return;
    if (!bd_tex[i]) p_glGenTextures(1, &bd_tex[i]);
    p_glBindTexture(GL_TEXTURE_2D, bd_tex[i]);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glGenerateMipmap(GL_TEXTURE_2D);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
void gl_set_skin(const uint8_t* rgba, int w, int h) {
    if (!skin_tex) p_glGenTextures(1, &skin_tex);
    p_glBindTexture(GL_TEXTURE_2D, skin_tex);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    p_glGenerateMipmap(GL_TEXTURE_2D);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    skin_w = w; skin_h = h;
}

/* The window as shown (for tests): top-down RGB, caller frees. */
uint8_t* gl_read_window(int w, int h) {
    uint8_t* buf = malloc((size_t)w * h * 4), *rgb = malloc((size_t)w * h * 3);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    p_glReadBuffer(GL_BACK);
    p_glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const uint8_t* q = buf + ((size_t)(h - 1 - y) * w + x) * 4; uint8_t* o = rgb + ((size_t)y * w + x) * 3;
        o[0] = q[0]; o[1] = q[1]; o[2] = q[2];
    }
    free(buf);
    return rgb;
}

/* For screenshots/reports: read the composed screens at 256x384 (nearest). */
/* Both screens at the rendering resolution, top-down RGB (caller frees). */
uint8_t* gl_read_full(int* out_w, int* out_h) {
    int w = g_fb3_w, h = g_fb_h * 2;
    uint8_t* buf = malloc((size_t)w * h * 4);
    uint8_t* rgb = malloc((size_t)w * h * 3);
    p_glBindFramebuffer(GL_FRAMEBUFFER, final_fbo);
    p_glReadBuffer(GL_COLOR_ATTACHMENT0);
    p_glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const uint8_t* p = buf + ((size_t)(h - 1 - y) * w + x) * 4;
            uint8_t* q = rgb + ((size_t)y * w + x) * 3;
            q[0] = p[0]; q[1] = p[1]; q[2] = p[2];
        }
    free(buf);
    *out_w = w; *out_h = h;
    return rgb;
}

void gl_read_screens(uint32_t out[2][256 * 192]) {
    int w = g_fb3_w, h = g_fb_h * 2;
    uint8_t* buf = malloc((size_t)w * h * 4);
    p_glBindFramebuffer(GL_FRAMEBUFFER, final_fbo);
    p_glReadBuffer(GL_COLOR_ATTACHMENT0);
    p_glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    for (int sc = 0; sc < 2; sc++)
        for (int y = 0; y < 192; y++)
            for (int x = 0; x < 256; x++) {
                int gy = h - 1 - ((sc * 192 + y) * g_scale + g_scale / 2), gx = (x + g_wside) * g_scale + g_scale / 2;   /* the DS's picture */
                const uint8_t* p = buf + ((size_t)gy * w + gx) * 4;
                out[sc][y * 256 + x] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
            }
    free(buf);
}

/* For tests: the 3D layer as rendered (premultiplied RGBA8, bottom-up rows). */
int gl_read_3d(uint8_t* out, int* w, int* h) {
    if (g_fb_latest < 0) return 0;
    *w = g_fb3_w; *h = g_fb_h;
    p_glBindFramebuffer(GL_FRAMEBUFFER, g_fb[g_fb_latest].post_fbo);
    p_glReadBuffer(GL_COLOR_ATTACHMENT0);
    p_glReadPixels(0, 0, g_fb3_w, g_fb_h, GL_RGBA, GL_UNSIGNED_BYTE, out);
    p_glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return 1;
}

/* Widescreen: which screen was composed wide last (0 top, 1 bottom, -1
 * none) and the DS pixels added each side. */
int gl_wide_shown(int* side) { *side = g_wside; return g_wide_shown; }
