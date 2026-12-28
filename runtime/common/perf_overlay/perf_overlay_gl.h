/* perf_overlay_gl.h -- draws the overlay's picture with OpenGL 3.3. Included by
 * the OpenGL backend after its function loader, and used on its thread. */
#ifndef SONIC4_PERF_OVERLAY_GL_H
#define SONIC4_PERF_OVERLAY_GL_H

#include "perf_overlay.h"
#include "settings_menu.h"

#ifndef GL_PIXEL_UNPACK_BUFFER          /* not in the gl.h of Windows */
#define GL_PIXEL_UNPACK_BUFFER 0x88EC
#endif

static struct { GLuint prog, tex, vao; GLint rect, origin; int state; int w, h, out_w, out_h; perf_picture shown; } s_po;

static GLuint perf_overlay_gl_shader(GLenum type, const char* src)
{
    GLuint sh = glCreateShader(type);
    GLint ok = 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (ok) return sh;
    glDeleteShader(sh);
    return 0;
}

static void perf_overlay_gl_init(void)
{
    static const char* const vs =
        "#version 330 core\nuniform vec4 r;\n"
        "void main(){ gl_Position=vec4((gl_VertexID&1)!=0?r.z:r.x,(gl_VertexID&2)!=0?r.w:r.y,0,1); }\n";
    static const char* const fs =
        "#version 330 core\nuniform sampler2D t; uniform vec4 o; out vec4 c;\n"      /* o: left, top from the bottom */
        "void main(){ c=texelFetch(t,ivec2(int(gl_FragCoord.x)-int(o.x),int(o.y)-1-int(gl_FragCoord.y)),0); }\n";
    const GLuint v = perf_overlay_gl_shader(GL_VERTEX_SHADER, vs), f = perf_overlay_gl_shader(GL_FRAGMENT_SHADER, fs);
    GLint ok = 0;
    s_po.state = -1;
    if (v && f) {
        s_po.prog = glCreateProgram();
        glAttachShader(s_po.prog, v);
        glAttachShader(s_po.prog, f);
        glLinkProgram(s_po.prog);
        glGetProgramiv(s_po.prog, GL_LINK_STATUS, &ok);
    }
    if (v) glDeleteShader(v);
    if (f) glDeleteShader(f);
    if (!ok) { fprintf(stderr, "[overlay] OpenGL: the shader failed; the performance overlay is off\n"); return; }
    s_po.rect = glGetUniformLocation(s_po.prog, "r");
    s_po.origin = glGetUniformLocation(s_po.prog, "o");
    glGenVertexArrays(1, &s_po.vao);
    glGenTextures(1, &s_po.tex);
    s_po.state = 1;
}

/* The window's framebuffer is bound, its viewport covers it and scissoring is off. */
static void perf_overlay_gl_draw(int width, int height, int render_width, int render_height, float hz)
{
    perf_picture pic;
    GLfloat r[4], o[4];
    if (width <= 0 || height <= 0 || s_po.state < 0) return;
    if (width != s_po.out_w || height != s_po.out_h) {
        s_po.out_w = width; s_po.out_h = height;
        s_po.shown.w = 0;
        perf_overlay_set_output(width, height, render_width, render_height, hz);
    }
    if (settings_menu_open()) {
        settings_menu_picture menu;
        if (!s_po.state) { perf_overlay_gl_init(); if (s_po.state < 0) return; }
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, s_po.tex);
        if (settings_menu_acquire(width, height, &menu)) {
            pic.rgba = menu.rgba; pic.x = menu.x; pic.y = menu.y; pic.w = menu.w; pic.h = menu.h;
            pic.version = menu.version;
            if (!s_po.shown.w || pic.version != s_po.shown.version) {
                glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
                if (pic.w != s_po.w || pic.h != s_po.h) {
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pic.w, pic.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic.rgba);
                    s_po.w = pic.w; s_po.h = pic.h;
                } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pic.w, pic.h, GL_RGBA, GL_UNSIGNED_BYTE, pic.rgba);
                s_po.shown = pic; s_po.shown.rgba = NULL;
            }
            settings_menu_release();
        }
        if (!s_po.shown.w) return;
        r[0] = 2.0f * (GLfloat)s_po.shown.x / (GLfloat)width - 1.0f;
        r[1] = 1.0f - 2.0f * (GLfloat)s_po.shown.y / (GLfloat)height;
        r[2] = r[0] + 2.0f * (GLfloat)s_po.shown.w / (GLfloat)width;
        r[3] = r[1] - 2.0f * (GLfloat)s_po.shown.h / (GLfloat)height;
        o[0] = (GLfloat)s_po.shown.x; o[1] = (GLfloat)(height - s_po.shown.y); o[2] = o[3] = 0.0f;
        glDisable(GL_CULL_FACE); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
        glEnable(GL_BLEND); glBlendEquation(GL_FUNC_ADD); glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glUseProgram(s_po.prog); glUniform4fv(s_po.rect, 1, r); glUniform4fv(s_po.origin, 1, o);
        glBindVertexArray(s_po.vao); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glBindVertexArray(0); glUseProgram(0); glDisable(GL_BLEND);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        return;
    }
    if (!perf_overlay_visible()) { s_po.shown.w = 0; return; }
    if (!s_po.state) { perf_overlay_gl_init(); if (s_po.state < 0) return; }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_po.tex);
    if (perf_overlay_acquire(width, height, &pic)) {
        if (!s_po.shown.w || pic.version != s_po.shown.version) {
            glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
            glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
            if (pic.w != s_po.w || pic.h != s_po.h) {
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, pic.w, pic.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, pic.rgba);
                s_po.w = pic.w; s_po.h = pic.h;
            } else glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, pic.w, pic.h, GL_RGBA, GL_UNSIGNED_BYTE, pic.rgba);
            s_po.shown = pic;
            s_po.shown.rgba = NULL;
        }
        perf_overlay_release();
    }
    if (!s_po.shown.w || s_po.shown.x + s_po.shown.w > width || s_po.shown.y + s_po.shown.h > height) return;
    r[0] = 2.0f * (GLfloat)s_po.shown.x / (GLfloat)width - 1.0f;
    r[1] = 1.0f - 2.0f * (GLfloat)s_po.shown.y / (GLfloat)height;
    r[2] = r[0] + 2.0f * (GLfloat)s_po.shown.w / (GLfloat)width;
    r[3] = r[1] - 2.0f * (GLfloat)s_po.shown.h / (GLfloat)height;
    o[0] = (GLfloat)s_po.shown.x;
    o[1] = (GLfloat)(height - s_po.shown.y);
    o[2] = o[3] = 0.0f;
    glDisable(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glEnable(GL_BLEND);
    glBlendEquation(GL_FUNC_ADD);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(s_po.prog);
    glUniform4fv(s_po.rect, 1, r);
    glUniform4fv(s_po.origin, 1, o);
    glBindVertexArray(s_po.vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
}

/* The context is about to be destroyed, and its objects with it. */
static void perf_overlay_gl_reset(void) { memset(&s_po, 0, sizeof s_po); }

#endif
