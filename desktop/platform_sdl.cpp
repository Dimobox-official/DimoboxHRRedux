#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <android_native_app_glue.h>
#include <android/log.h>
#include <sys/system_properties.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <ctime>
#include "video.h"
#include "vr.h"

namespace fs = std::filesystem;
static SDL_Window* window;
static SDL_GLContext context;
static android_app app;
static FILE* logFile;
static std::mutex logLock;
void android_main(android_app*);
GLuint compileProgram(const char*, const char*);
extern "C" void Java_com_dimobox_hrmobile_MainActivity_nativeMouse(JNIEnv*, jclass, jfloat, jfloat, jint, jfloat);

extern "C" int __android_log_print(int, const char* tag, const char* fmt, ...) {
    std::lock_guard<std::mutex> guard(logLock);
    int size = 0;
    for (FILE* f : {stderr, logFile}) if (f) {
        fprintf(f, "[%s] ", tag);
        va_list args;
        va_start(args, fmt);
        size = vfprintf(f, fmt, args);
        va_end(args);
        fputc('\n', f);
        fflush(f);
    }
    return size;
}
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "SDL", __VA_ARGS__)
int __system_property_get(const char* name, char* value) {
    std::string key(name);
    for (char& c : key) c = c == '.' ? '_' : (char)std::toupper((unsigned char)c);
    const char* v = getenv(key.c_str());
    snprintf(value, PROP_VALUE_MAX, "%s", v ? v : "");
    return (int)strlen(value);
}
struct AAssetManager { fs::path dir; };
struct AAsset { FILE* file; long length; };
AAsset* AAssetManager_open(AAssetManager* m, const char* name, int) {
    if (!m || !name) return nullptr;
    FILE* f = fopen((m->dir / name).c_str(), "rb");
    if (!f) return nullptr;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    rewind(f);
    return new AAsset{f, size};
}
int AAsset_read(AAsset* a, void* dst, size_t n) { return (int)fread(dst, 1, n, a->file); }
long AAsset_getLength(AAsset* a) { return a->length; }
void AAsset_close(AAsset* a) { fclose(a->file); delete a; }

// Use the same GLES function table and GLSL 330 translation as the PC renderer.
bool pcGLSL330() { return true; }
#define X(n, T) T pc_##n = nullptr;
#include "gl_funcs.inc"
#undef X
void pcLoadGL(void* (*get)(const char*)) {
#define X(n, T) pc_##n = (T)get(#n);
#include "gl_funcs.inc"
#undef X
}
static PFNGLGETSTRINGPROC driverString;
static std::string extensions;
static const GLubyte* GL_APIENTRY coreString(GLenum token) {
    if (token == GL_EXTENSIONS) return (const GLubyte*)extensions.c_str();
    return driverString(token);
}
static bool initDispatch() {
    pcLoadGL(SDL_GL_GetProcAddress);
#define NEED_GL(fn) if (!(fn)) { LOGI("Missing OpenGL function %s", #fn); return false; }
    NEED_GL(glActiveTexture) NEED_GL(glAttachShader) NEED_GL(glBindBuffer) NEED_GL(glBindBufferBase)
    NEED_GL(glBindFramebuffer) NEED_GL(glBindRenderbuffer) NEED_GL(glBindTexture) NEED_GL(glBindVertexArray)
    NEED_GL(glBlendEquationSeparate) NEED_GL(glBlendFunc) NEED_GL(glBlendFuncSeparate) NEED_GL(glBlitFramebuffer)
    NEED_GL(glBufferData) NEED_GL(glBufferSubData) NEED_GL(glCheckFramebufferStatus) NEED_GL(glClear)
    NEED_GL(glClearColor) NEED_GL(glClearStencil) NEED_GL(glColorMask) NEED_GL(glCompileShader)
    NEED_GL(glCreateProgram) NEED_GL(glCreateShader) NEED_GL(glDeleteBuffers) NEED_GL(glDeleteFramebuffers)
    NEED_GL(glDeleteProgram) NEED_GL(glDeleteRenderbuffers) NEED_GL(glDeleteTextures) NEED_GL(glDeleteVertexArrays)
    NEED_GL(glDepthFunc) NEED_GL(glDepthMask) NEED_GL(glDisable) NEED_GL(glDrawArrays)
    NEED_GL(glDrawBuffers) NEED_GL(glDrawElements) NEED_GL(glDrawElementsBaseVertex) NEED_GL(glEnable)
    NEED_GL(glEnableVertexAttribArray) NEED_GL(glFramebufferRenderbuffer) NEED_GL(glFramebufferTexture2D) NEED_GL(glGenBuffers)
    NEED_GL(glGenerateMipmap) NEED_GL(glGenFramebuffers) NEED_GL(glGenRenderbuffers) NEED_GL(glGenTextures)
    NEED_GL(glGenVertexArrays) NEED_GL(glGetError) NEED_GL(glGetIntegerv) NEED_GL(glGetProgramInfoLog)
    NEED_GL(glGetProgramiv) NEED_GL(glGetShaderInfoLog) NEED_GL(glGetShaderiv) NEED_GL(glGetString)
    NEED_GL(glGetUniformBlockIndex) NEED_GL(glGetUniformLocation) NEED_GL(glIsEnabled) NEED_GL(glLinkProgram)
    NEED_GL(glPixelStorei) NEED_GL(glPolygonOffset) NEED_GL(glReadBuffer) NEED_GL(glReadPixels)
    NEED_GL(glRenderbufferStorage) NEED_GL(glScissor) NEED_GL(glShaderSource) NEED_GL(glStencilFunc)
    NEED_GL(glStencilMask) NEED_GL(glStencilOp) NEED_GL(glTexImage2D) NEED_GL(glTexParameterf)
    NEED_GL(glTexParameteri) NEED_GL(glTexSubImage2D) NEED_GL(glUniform1f) NEED_GL(glUniform1i)
    NEED_GL(glUniform2f) NEED_GL(glUniform3f) NEED_GL(glUniform3fv) NEED_GL(glUniform4f)
    NEED_GL(glUniform4fv) NEED_GL(glUniformBlockBinding) NEED_GL(glUniformMatrix3fv) NEED_GL(glUniformMatrix4fv)
    NEED_GL(glUseProgram) NEED_GL(glVertexAttribIPointer) NEED_GL(glVertexAttribPointer) NEED_GL(glViewport)
    NEED_GL(glGetStringi) NEED_GL(glDeleteShader) NEED_GL(glGetFloatv)

#undef NEED_GL
    GLint major = 0, minor = 0, count = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
    LOGI("OpenGL %s / %s / GLSL %s", glGetString(GL_RENDERER), glGetString(GL_VERSION), glGetString(GL_SHADING_LANGUAGE_VERSION));
    if (major < 3 || (major == 3 && minor < 3)) return false;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        auto* name = glGetStringi(GL_EXTENSIONS, i);
        if (name) { extensions += (const char*)name; extensions += ' '; }
    }
    driverString = glGetString;
    glGetString = coreString;
    return true;
}
static bool checkGL() {
    GLuint p = compileProgram(
        "#version 300 es\nvoid main(){ vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2); gl_Position=vec4(p*2.-1.,0.,1.); }",
        "#version 300 es\nprecision mediump float;\nout vec4 col; void main(){ col=vec4(0.,1.,0.,1.); }");
    GLint linked = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &linked);
    if (!linked) return false;
    GLuint vao = 0;
    glGenVertexArrays(1, &vao);
    glBindVertexArray(vao);
    glUseProgram(p);
    glViewport(0, 0, 16, 16);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    GLubyte rgb[4]{};
    glReadPixels(8, 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgb);
    glDeleteVertexArrays(1, &vao);
    glDeleteProgram(p);
    auto error = glGetError();
    LOGI("GL check pixel %d,%d,%d error 0x%x", rgb[0], rgb[1], rgb[2], error);
    return !error && rgb[0] < 5 && rgb[1] > 250 && rgb[2] < 5;
}

// SDL owns the single window and context until the engine has torn down its resources.
EGLDisplay eglGetDisplay(void*) { return window; }
EGLDisplay eglGetCurrentDisplay() { return window; }
EGLBoolean eglInitialize(EGLDisplay, EGLint*, EGLint*) { return context != nullptr; }
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint*, EGLConfig* cfg, EGLint, EGLint* n) {
    *cfg = window; *n = 1; return EGL_TRUE;
}
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint*) { return window; }
EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint*) { return context; }
EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext c) {
    return SDL_GL_MakeCurrent(window, c) == 0;
}
EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint key, EGLint* out) {
    int w, h;
    SDL_GL_GetDrawableSize(window, &w, &h);
    *out = std::max(1, key == EGL_WIDTH ? w : h);
    return EGL_TRUE;
}
EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface) { SDL_GL_SwapWindow(window); return EGL_TRUE; }
EGLBoolean eglDestroyContext(EGLDisplay, EGLContext) { return EGL_TRUE; }
EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface) { return EGL_TRUE; }
EGLBoolean eglTerminate(EGLDisplay) { return EGL_TRUE; }
EGLint eglGetError() { return 0x3000; }
void pcSetVsync(int sync) { if (SDL_GL_SetSwapInterval(sync ? 1 : 0)) LOGI("VSync: %s", SDL_GetError()); }
void platformMessage(const char* title, const char* text) {
    LOGI("%s: %s", title, text);
    if (!getenv("HR_SMOKE")) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, title, text, window);
}


static bool capture = false, focus = true, minimized = false;
static int buttons = 0;
static void relativeMouse(float x = 0, float y = 0, float wheel = 0) {
    Java_com_dimobox_hrmobile_MainActivity_nativeMouse(nullptr, nullptr, x, y, buttons, wheel);
}
static void applyCapture() {
    buttons = 0;
    relativeMouse();
    if (SDL_SetRelativeMouseMode(focus && capture ? SDL_TRUE : SDL_FALSE))
        LOGI("Mouse capture: %s", SDL_GetError());
}
void pcCallActivity(const char* method, va_list args) {
    if (!strcmp(method, "setMouseCapture")) {
        capture = va_arg(args, int) != 0;
        applyCapture();
    } else if (!strcmp(method, "openUrl")) {
        auto url = static_cast<const char*>(va_arg(args, jstring));
        if (url && !strncmp(url, "https://", 8)) SDL_OpenURL(url);
    }
}
void ANativeActivity_setWindowFlags(ANativeActivity*, uint32_t, uint32_t) {}
void ANativeActivity_finish(ANativeActivity*) { app.destroyRequested = 1; }
static int keyCode(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return AKEYCODE_A + s - SDL_SCANCODE_A;
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return AKEYCODE_1 + s - SDL_SCANCODE_1;
    switch (s) {
    case SDL_SCANCODE_0: return AKEYCODE_0;
    case SDL_SCANCODE_LEFT: return AKEYCODE_DPAD_LEFT;
    case SDL_SCANCODE_RIGHT: return AKEYCODE_DPAD_RIGHT;
    case SDL_SCANCODE_UP: return AKEYCODE_DPAD_UP;
    case SDL_SCANCODE_DOWN: return AKEYCODE_DPAD_DOWN;
    case SDL_SCANCODE_LSHIFT: return AKEYCODE_SHIFT_LEFT;
    case SDL_SCANCODE_RSHIFT: return AKEYCODE_SHIFT_RIGHT;
    case SDL_SCANCODE_LCTRL: return AKEYCODE_CTRL_LEFT;
    case SDL_SCANCODE_RCTRL: return AKEYCODE_CTRL_RIGHT;
    case SDL_SCANCODE_LALT: return AKEYCODE_ALT_LEFT;
    case SDL_SCANCODE_RALT: return AKEYCODE_ALT_RIGHT;
    case SDL_SCANCODE_SPACE: return AKEYCODE_SPACE;
    case SDL_SCANCODE_TAB: return AKEYCODE_TAB;
    case SDL_SCANCODE_ESCAPE: return AKEYCODE_ESCAPE;
    case SDL_SCANCODE_BACKSPACE: return AKEYCODE_BACK;
    case SDL_SCANCODE_F9: return AKEYCODE_F9;
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_RETURN: return AKEYCODE_ENTER;
    default: return 0;
    }
}
static void input(const SDL_Event& ev) {
    AInputEvent e{};
    auto type = ev.type;
    if (type == SDL_QUIT) app.destroyRequested = 1;
    if (type == SDL_WINDOWEVENT) {
        switch (ev.window.event) {
        case SDL_WINDOWEVENT_CLOSE: app.destroyRequested = 1; break;
        case SDL_WINDOWEVENT_FOCUS_LOST:
        case SDL_WINDOWEVENT_FOCUS_GAINED:
            focus = ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED;
            applyCapture();
            break;
        case SDL_WINDOWEVENT_MINIMIZED:
            minimized = true;
            app.onAppCmd(&app, APP_CMD_PAUSE);
            break;
        case SDL_WINDOWEVENT_RESTORED:
            if (minimized && !getenv("HR_SMOKE")) app.onAppCmd(&app, APP_CMD_RESUME);
            minimized = false;
            break;
        }
    }
    if (type == SDL_KEYDOWN || type == SDL_KEYUP) {
        auto s = ev.key.keysym.scancode;
        if (s == SDL_SCANCODE_F11 || (s == SDL_SCANCODE_RETURN && (ev.key.keysym.mod & KMOD_ALT))) {
            if (type == SDL_KEYDOWN && !ev.key.repeat)
                SDL_SetWindowFullscreen(window, SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
            return;
        }
        e.keyCode = keyCode(s);
        if (!e.keyCode) return;
        e.type = AINPUT_EVENT_TYPE_KEY;
        e.source = AINPUT_SOURCE_KEYBOARD;
        e.action = type == SDL_KEYDOWN ? AKEY_EVENT_ACTION_DOWN : AKEY_EVENT_ACTION_UP;
        e.repeat = ev.key.repeat;
        app.onInputEvent(&app, &e);
    }
    if (!focus) return;
    bool move = type == SDL_MOUSEMOTION;
    bool down = type == SDL_MOUSEBUTTONDOWN;
    if (type == SDL_MOUSEWHEEL && capture)
        relativeMouse(0, 0, ev.wheel.y * (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1));
    if (!move && !down && type != SDL_MOUSEBUTTONUP) return;
    if (capture) {
        if (move) relativeMouse(ev.motion.xrel, ev.motion.yrel);
        else {
            auto b = ev.button.button;
            int bit = b == SDL_BUTTON_LEFT ? 1 : b == SDL_BUTTON_RIGHT ? 2 : b == SDL_BUTTON_MIDDLE ? 4 : 0;
            buttons = down ? buttons | bit : buttons & ~bit;
            relativeMouse();
        }
        return;
    }
    if (!move && ev.button.button != SDL_BUTTON_LEFT) return;
    int w, h, dw, dh;
    SDL_GetWindowSize(window, &w, &h);
    SDL_GL_GetDrawableSize(window, &dw, &dh);
    if (!w || !h) return;
    bool hover = move && !(ev.motion.state & SDL_BUTTON_LMASK);
    e.type = AINPUT_EVENT_TYPE_MOTION;
    e.source = hover ? AINPUT_SOURCE_MOUSE : AINPUT_SOURCE_TOUCHSCREEN;
    e.count = 1;
    e.x[0] = (move ? ev.motion.x : ev.button.x) * (float)dw / w;
    e.y[0] = (move ? ev.motion.y : ev.button.y) * (float)dh / h;
    e.action = hover ? AMOTION_EVENT_ACTION_HOVER_MOVE : move ? AMOTION_EVENT_ACTION_MOVE :
        down ? AMOTION_EVENT_ACTION_DOWN : AMOTION_EVENT_ACTION_UP;
    app.onInputEvent(&app, &e);
}
int ALooper_pollOnce(int timeout, int*, int*, void** out) {
    static bool first = true;
    static SDL_Event event;
    static android_poll_source source{1, &app, [](android_app* a, android_poll_source*) {
        if (first) { first = false; a->onAppCmd(a, APP_CMD_INIT_WINDOW); }
        else input(event);
    }};
    if (!first && !(minimized || timeout < 0 ? SDL_WaitEvent(&event) : SDL_PollEvent(&event))) return -1;
    *out = &source;
    return source.id;
}

// Loading screens still pump the level loader. Missing video is immediately finished.
bool VideoPlayer::open(const Archives&, const std::string&, bool) { close(); return false; }
void VideoPlayer::startClock() {}
double VideoPlayer::clock() const { return 0; }
bool VideoPlayer::update() { return false; }
void VideoPlayer::draw(int, int, float) {}
void VideoPlayer::close() { done = true; clockOn = false; }
void hrPadRumble(float, int) {}
bool vrActive() { return false; }
bool vrBegin(VrFrame&) { return false; }
unsigned vrEyeFbo(int) { return 0; }
void vrEnd() {}
void vrHaptic(int, float, float) {}
void vrRecenter() {}


static int run(int argc, char** argv) {
    fs::path data = fs::current_path(), save;
    bool check = false, windowed = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--check-gl") check = true;
        else if (arg == "-window") windowed = true;
        else if (arg == "-data" && i + 1 < argc) data = fs::absolute(argv[++i]);
        else if (arg == "-save" && i + 1 < argc) save = fs::absolute(argv[++i]);
        else if ((arg == "+map" || arg == "-map") && i + 1 < argc) setenv("HR_MAP", argv[++i], 1);
        else if (arg != "-novid") {
            fprintf(stderr, "Usage: %s --check-gl | -data DIR [-save DIR] [-window] [+map level2]\n", argv[0]);
            return arg == "-help" || arg == "--help" ? 0 : 2;
        }
    }
    if (!check && !fs::is_regular_file(data / "pc_arch_level2.bin")) {
        LOGI("Pass -data DIR containing pc_arch_level2.bin");
        return 2;
    }
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        LOGI("SDL: %s", SDL_GetError());
        return 3;
    }
    if (!check) {
        if (save.empty()) {
            char* pref = SDL_GetPrefPath("Dimobox", "HRRedux");
            if (!pref) { LOGI("SDL prefs: %s", SDL_GetError()); return 2; }
            save = pref;
            SDL_free(pref);
        }
        fs::create_directories(save);
        auto now = time(nullptr);
        char stamp[64]{};
        strftime(stamp, sizeof stamp, "run_%Y%m%d_%H%M%S_", localtime(&now));
        std::string runId = std::string(stamp) + std::to_string(getpid());
        logFile = fopen((save / (runId + ".log")).c_str(), "w");
        if (!logFile) { LOGI("Cannot write to %s", save.c_str()); return 2; }
        LOGI("Profile: %s", save.c_str());
        if (fs::is_regular_file(save / "gamedir.txt")) {
            std::ifstream input(save / "gamedir.txt");
            std::string oldPath;
            std::getline(input, oldPath);
            while (!oldPath.empty() && (unsigned char)oldPath.back() <= ' ') oldPath.pop_back();
            if (!oldPath.empty() && fs::weakly_canonical(oldPath) != fs::weakly_canonical(data)) {
                LOGI("Profile gamedir.txt overrides -data. Use -save with a different profile directory.");
                return 2;
            }
        }
        if (!getenv("HR_SMOKE") && fs::is_regular_file(save / "menu.cfg")) {
            fs::create_directories(save / "history");
            fs::copy_file(save / "menu.cfg", save / "history" / (runId + ".cfg"), fs::copy_options::skip_existing);
        }
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    bool hidden = check || getenv("HR_SMOKE");
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI | SDL_WINDOW_RESIZABLE;
    if (hidden) flags |= SDL_WINDOW_HIDDEN;
    else if (!windowed) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    window = SDL_CreateWindow("Dimobox HR Redux", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        check ? 64 : 1280, check ? 64 : 720, flags);
    if (!window || !(context = SDL_GL_CreateContext(window))) {
        LOGI("SDL OpenGL core context: %s", SDL_GetError());
        return 3;
    }
    if (!initDispatch()) return 3;
    if (check) return checkGL() ? 0 : 4;
    if (!hidden && SDL_InitSubSystem(SDL_INIT_AUDIO)) LOGI("Audio: %s", SDL_GetError());
    setenv("HR_NOVID", "1", 1);
    char* base = SDL_GetBasePath();
    AAssetManager assets{fs::path(base ? base : ".") / "assets"};
    SDL_free(base);
    JavaVM vm;
    ANativeActivity activity;
    activity.vm = &vm;
    activity.clazz = &activity;
    activity.assetManager = &assets;
    activity.internalDataPath = save.c_str();
    activity.externalDataPath = data.c_str();
    app.activity = &activity;
    app.window = reinterpret_cast<ANativeWindow*>(window);
    android_main(&app);
    return 0;
}
int main(int argc, char** argv) {
    SDL_SetMainReady();
    int result = 1;
    try { result = run(argc, argv); }
    catch (const std::exception& e) { LOGI("%s", e.what()); }
    if (context) SDL_GL_DeleteContext(context);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    if (logFile) fclose(logFile);
    return result;
}
