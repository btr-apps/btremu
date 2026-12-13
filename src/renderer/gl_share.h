/* A GL context that shares objects with the emulator's, for a worker thread that builds shader chains
 * while the emulator's thread keeps drawing. Made on the emulator's render thread while its context is
 * current (EGL, GLX or CGL, whichever that context is), then bound on the worker with no surface.
 * Every window-system call is looked up at run time, so the renderer links none of them, and the
 * worker makes no window-system protocol request: GLX binds a direct context with no drawable.
 * btremu_gl_share_create returns 0 when the current context is none of the three or cannot share; the
 * caller then builds on its own thread as before. */
#ifndef BTREMU_GL_SHARE_H
#define BTREMU_GL_SHARE_H

#include <dlfcn.h>
#include <string.h>

#define BTREMU_GL_SHARE_NONE 0
#define BTREMU_GL_SHARE_EGL 1
#define BTREMU_GL_SHARE_GLX 2
#define BTREMU_GL_SHARE_CGL 3

struct BtrEmuGlShare {
    int kind;
    void *display;
    void *context;
    void *bind;    /* eglMakeCurrent, glXMakeContextCurrent or CGLSetCurrentContext */
    void *destroy; /* eglDestroyContext, glXDestroyContext or CGLDestroyContext */
    void *bindApi; /* eglBindAPI: the worker's thread binds desktop GL before it binds the context */
};

static inline void *btremu_gl_share_symbol(const char *name) { return dlsym(RTLD_DEFAULT, name); }

static inline int btremu_gl_share_egl(struct BtrEmuGlShare *share) {
    typedef void *(*Current)(void);
    typedef void *(*CurrentDisplay)(void);
    typedef unsigned int (*QueryContext)(void *, void *, int, int *);
    typedef unsigned int (*ChooseConfig)(void *, const int *, void **, int, int *);
    typedef void *(*CreateContext)(void *, void *, void *, const int *);
    typedef unsigned int (*BindApi)(unsigned int);
    typedef unsigned int (*QueryApi)(void);
    typedef const char *(*QueryString)(void *, int);
    Current current = (Current)btremu_gl_share_symbol("eglGetCurrentContext");
    CurrentDisplay currentDisplay = (CurrentDisplay)btremu_gl_share_symbol("eglGetCurrentDisplay");
    QueryContext queryContext = (QueryContext)btremu_gl_share_symbol("eglQueryContext");
    ChooseConfig chooseConfig = (ChooseConfig)btremu_gl_share_symbol("eglChooseConfig");
    CreateContext createContext = (CreateContext)btremu_gl_share_symbol("eglCreateContext");
    BindApi bindApi = (BindApi)btremu_gl_share_symbol("eglBindAPI");
    QueryApi queryApi = (QueryApi)btremu_gl_share_symbol("eglQueryAPI");
    QueryString queryString = (QueryString)btremu_gl_share_symbol("eglQueryString");
    void *makeCurrent = btremu_gl_share_symbol("eglMakeCurrent");
    void *destroy = btremu_gl_share_symbol("eglDestroyContext");
    if (!current || !currentDisplay || !queryContext || !chooseConfig || !createContext || !bindApi || !queryApi || !queryString || !makeCurrent || !destroy) return 0;
    void *context = current();
    void *display = currentDisplay();
    if (!context || !display) return 0;
    const char *extensions = queryString(display, 0x3055 /* EGL_EXTENSIONS */);
    if (!extensions || !strstr(extensions, "EGL_KHR_surfaceless_context")) return 0;
    int id = 0;
    if (!queryContext(display, context, 0x3028 /* EGL_CONFIG_ID */, &id)) return 0;
    int byId[] = { 0x3028, id, 0x3038 /* EGL_NONE */ };
    int anyGl[] = { 0x3040 /* EGL_RENDERABLE_TYPE */, 0x0008 /* EGL_OPENGL_BIT */, 0x3038 };
    const int *wanted = id > 0 ? byId : anyGl; /* a context made with no config (EGL_KHR_no_config_context) */
    void *config = 0;
    int found = 0;
    if (!chooseConfig(display, wanted, &config, 1, &found) || found < 1) return 0;
    unsigned int api = queryApi();
    if (api != 0x30A2 /* EGL_OPENGL_API */) return 0; /* the renderer draws desktop GL only */
    int low = strstr(extensions, "EGL_IMG_context_priority") != 0; /* the GPU runs the emulator's frames first */
    int core[] = { 0x3098, 3, 0x30FB, 3, 0x30FD, 1, low ? 0x3100 : 0x3038, 0x3103, 0x3038 }; /* 3.3 core, low priority; then whatever the driver gives */
    void *made = createContext(display, config, context, core);
    if (!made) made = createContext(display, config, context, (const int *)0);
    if (!made) return 0;
    share->kind = BTREMU_GL_SHARE_EGL;
    share->display = display;
    share->context = made;
    share->bind = makeCurrent;
    share->destroy = destroy;
    share->bindApi = (void *)bindApi;
    return 1;
}

static inline int btremu_gl_share_glx(struct BtrEmuGlShare *share) {
    typedef void *(*Current)(void);
    typedef void *(*CurrentDisplay)(void);
    typedef int (*QueryContext)(void *, void *, int, int *);
    typedef void **(*ChooseConfig)(void *, int, const int *, int *);
    typedef int (*IsDirect)(void *, void *);
    typedef void *(*ProcAddress)(const unsigned char *);
    typedef void *(*CreateAttribs)(void *, void *, void *, int, const int *);
    typedef int (*Free)(void *);
    Current current = (Current)btremu_gl_share_symbol("glXGetCurrentContext");
    CurrentDisplay currentDisplay = (CurrentDisplay)btremu_gl_share_symbol("glXGetCurrentDisplay");
    QueryContext queryContext = (QueryContext)btremu_gl_share_symbol("glXQueryContext");
    ChooseConfig chooseConfig = (ChooseConfig)btremu_gl_share_symbol("glXChooseFBConfig");
    IsDirect isDirect = (IsDirect)btremu_gl_share_symbol("glXIsDirect");
    ProcAddress procAddress = (ProcAddress)btremu_gl_share_symbol("glXGetProcAddressARB");
    Free xFree = (Free)btremu_gl_share_symbol("XFree");
    void *makeCurrent = btremu_gl_share_symbol("glXMakeContextCurrent");
    void *destroy = btremu_gl_share_symbol("glXDestroyContext");
    if (!current || !currentDisplay || !queryContext || !chooseConfig || !isDirect || !procAddress || !xFree || !makeCurrent || !destroy) return 0;
    void *context = current();
    void *display = currentDisplay();
    if (!context || !display || !isDirect(display, context)) return 0; /* an indirect context would talk to the server from the worker */
    CreateAttribs createAttribs = (CreateAttribs)procAddress((const unsigned char *)"glXCreateContextAttribsARB");
    if (!createAttribs) return 0;
    int id = 0, screen = 0;
    if (queryContext(display, context, 0x8013 /* GLX_FBCONFIG_ID */, &id) != 0) return 0;
    if (queryContext(display, context, 0x800C /* GLX_SCREEN */, &screen) != 0) screen = 0;
    int wanted[] = { 0x8013, id, 0 };
    int found = 0;
    void **configs = chooseConfig(display, screen, wanted, &found);
    if (!configs || found < 1) { if (configs) xFree(configs); return 0; }
    int core[] = { 0x2091, 3, 0x2092, 3, 0x9126, 1, 0 }; /* 3.3 core: a context GL 3 binds with no drawable */
    void *made = createAttribs(display, configs[0], context, 1, core);
    xFree(configs);
    if (!made) return 0;
    share->kind = BTREMU_GL_SHARE_GLX;
    share->display = display;
    share->context = made;
    share->bind = makeCurrent;
    share->destroy = destroy;
    return 1;
}

static inline int btremu_gl_share_cgl(struct BtrEmuGlShare *share) {
    typedef void *(*Current)(void);
    typedef void *(*PixelFormat)(void *);
    typedef int (*Create)(void *, void *, void **);
    Current current = (Current)btremu_gl_share_symbol("CGLGetCurrentContext");
    PixelFormat pixelFormat = (PixelFormat)btremu_gl_share_symbol("CGLGetPixelFormat");
    Create create = (Create)btremu_gl_share_symbol("CGLCreateContext");
    void *setCurrent = btremu_gl_share_symbol("CGLSetCurrentContext");
    void *destroy = btremu_gl_share_symbol("CGLDestroyContext");
    if (!current || !pixelFormat || !create || !setCurrent || !destroy) return 0;
    void *context = current();
    if (!context) return 0;
    void *format = pixelFormat(context);
    void *made = 0;
    if (!format || create(format, context, &made) != 0 || !made) return 0;
    share->kind = BTREMU_GL_SHARE_CGL;
    share->context = made;
    share->bind = setCurrent;
    share->destroy = destroy;
    return 1;
}

/* On the render thread, with the emulator's context current. */
static inline int btremu_gl_share_create(struct BtrEmuGlShare *share) {
    memset(share, 0, sizeof(*share));
#if defined(__APPLE__)
    return btremu_gl_share_cgl(share);
#else
    return btremu_gl_share_egl(share) || btremu_gl_share_glx(share);
#endif
}

/* On the worker: 1 when the shared context is current there. */
static inline int btremu_gl_share_bind(struct BtrEmuGlShare *share) {
    if (share->kind == BTREMU_GL_SHARE_EGL) {
        ((unsigned int (*)(unsigned int))share->bindApi)(0x30A2 /* EGL_OPENGL_API */);
        return ((unsigned int (*)(void *, void *, void *, void *))share->bind)(share->display, (void *)0, (void *)0, share->context) != 0;
    }
    if (share->kind == BTREMU_GL_SHARE_GLX) return ((int (*)(void *, unsigned long, unsigned long, void *))share->bind)(share->display, 0ul, 0ul, share->context) != 0;
    if (share->kind == BTREMU_GL_SHARE_CGL) return ((int (*)(void *))share->bind)(share->context) == 0;
    return 0;
}

/* On the worker, after its work: nothing current there. */
static inline void btremu_gl_share_unbind(struct BtrEmuGlShare *share) {
    if (share->kind == BTREMU_GL_SHARE_EGL) ((unsigned int (*)(void *, void *, void *, void *))share->bind)(share->display, (void *)0, (void *)0, (void *)0);
    else if (share->kind == BTREMU_GL_SHARE_GLX) ((int (*)(void *, unsigned long, unsigned long, void *))share->bind)(share->display, 0ul, 0ul, (void *)0);
    else if (share->kind == BTREMU_GL_SHARE_CGL) ((int (*)(void *))share->bind)((void *)0);
}

/* On the render thread, once the worker holds it no longer. */
static inline void btremu_gl_share_destroy(struct BtrEmuGlShare *share) {
    if (share->kind == BTREMU_GL_SHARE_EGL) ((unsigned int (*)(void *, void *))share->destroy)(share->display, share->context);
    else if (share->kind == BTREMU_GL_SHARE_GLX) ((void (*)(void *, void *))share->destroy)(share->display, share->context);
    else if (share->kind == BTREMU_GL_SHARE_CGL) ((int (*)(void *))share->destroy)(share->context);
    memset(share, 0, sizeof(*share));
}

#endif
