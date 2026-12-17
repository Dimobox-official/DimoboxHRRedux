// PC: замена android_native_app_glue — окно Win32, очередь событий ввода и команд окна
#pragma once
#include <cstdint>
#include <cstddef>
#include <jni.h>
#include <android/asset_manager.h>
struct ANativeWindow;
struct ANativeActivity {
    JavaVM* vm = nullptr; jobject clazz = nullptr;
    const char* internalDataPath = nullptr; const char* externalDataPath = nullptr;
    AAssetManager* assetManager = nullptr;
};
struct AInputEvent {
    int32_t type = 0, source = 0, action = 0;
    int32_t keyCode = 0, repeat = 0;
    int32_t count = 0; int32_t id[4] = {0}; float x[4] = {0}, y[4] = {0};
};
struct android_app;
struct android_poll_source { int32_t id; android_app* app; void (*process)(android_app*, android_poll_source*); };
struct android_app {
    void* userData = nullptr;
    void (*onAppCmd)(android_app*, int32_t) = nullptr;
    int32_t (*onInputEvent)(android_app*, AInputEvent*) = nullptr;
    ANativeActivity* activity = nullptr;
    ANativeWindow* window = nullptr;
    int destroyRequested = 0;
};
enum { APP_CMD_INPUT_CHANGED, APP_CMD_INIT_WINDOW, APP_CMD_TERM_WINDOW, APP_CMD_WINDOW_RESIZED, APP_CMD_WINDOW_REDRAW_NEEDED,
       APP_CMD_CONTENT_RECT_CHANGED, APP_CMD_GAINED_FOCUS, APP_CMD_LOST_FOCUS, APP_CMD_CONFIG_CHANGED, APP_CMD_LOW_MEMORY,
       APP_CMD_START, APP_CMD_RESUME, APP_CMD_SAVE_STATE, APP_CMD_PAUSE, APP_CMD_STOP, APP_CMD_DESTROY };
int ALooper_pollOnce(int timeoutMillis, int* outFd, int* outEvents, void** outData);
void ANativeActivity_setWindowFlags(ANativeActivity*, uint32_t add, uint32_t remove);
void ANativeActivity_finish(ANativeActivity*);

enum { AINPUT_EVENT_TYPE_KEY = 1, AINPUT_EVENT_TYPE_MOTION = 2 };
enum { AINPUT_SOURCE_TOUCHSCREEN = 0x1002, AINPUT_SOURCE_MOUSE = 0x2002, AINPUT_SOURCE_KEYBOARD = 0x101 };
enum { AKEY_EVENT_ACTION_DOWN = 0, AKEY_EVENT_ACTION_UP = 1, AKEY_EVENT_ACTION_MULTIPLE = 2 };
enum { AMOTION_EVENT_ACTION_MASK = 0xff, AMOTION_EVENT_ACTION_POINTER_INDEX_MASK = 0xff00, AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT = 8,
       AMOTION_EVENT_ACTION_DOWN = 0, AMOTION_EVENT_ACTION_UP = 1, AMOTION_EVENT_ACTION_MOVE = 2, AMOTION_EVENT_ACTION_CANCEL = 3,
       AMOTION_EVENT_ACTION_POINTER_DOWN = 5, AMOTION_EVENT_ACTION_POINTER_UP = 6, AMOTION_EVENT_ACTION_HOVER_MOVE = 7,
       AMOTION_EVENT_ACTION_SCROLL = 8, AMOTION_EVENT_ACTION_HOVER_ENTER = 9, AMOTION_EVENT_ACTION_HOVER_EXIT = 10 };
enum { AKEYCODE_BACK = 4, AKEYCODE_0 = 7, AKEYCODE_1 = 8, AKEYCODE_2 = 9, AKEYCODE_3 = 10, AKEYCODE_4 = 11, AKEYCODE_5 = 12,
       AKEYCODE_DPAD_UP = 19, AKEYCODE_DPAD_DOWN = 20, AKEYCODE_DPAD_LEFT = 21, AKEYCODE_DPAD_RIGHT = 22,
       AKEYCODE_VOLUME_UP = 24, AKEYCODE_VOLUME_DOWN = 25, AKEYCODE_POWER = 26,
       AKEYCODE_A = 29, AKEYCODE_B, AKEYCODE_C, AKEYCODE_D, AKEYCODE_E, AKEYCODE_F, AKEYCODE_G, AKEYCODE_H, AKEYCODE_I, AKEYCODE_J,
       AKEYCODE_K, AKEYCODE_L, AKEYCODE_M, AKEYCODE_N, AKEYCODE_O, AKEYCODE_P, AKEYCODE_Q, AKEYCODE_R, AKEYCODE_S, AKEYCODE_T,
       AKEYCODE_U, AKEYCODE_V, AKEYCODE_W, AKEYCODE_X, AKEYCODE_Y, AKEYCODE_Z,
       AKEYCODE_ALT_LEFT = 57, AKEYCODE_ALT_RIGHT = 58, AKEYCODE_SHIFT_LEFT = 59, AKEYCODE_SHIFT_RIGHT = 60, AKEYCODE_TAB = 61,
       AKEYCODE_SPACE = 62, AKEYCODE_ENTER = 66, AKEYCODE_ESCAPE = 111, AKEYCODE_F9 = 139, AKEYCODE_CTRL_LEFT = 113, AKEYCODE_CTRL_RIGHT = 114,
       AKEYCODE_VOLUME_MUTE = 164 };
inline int32_t AInputEvent_getType(const AInputEvent* e) { return e->type; }
inline int32_t AInputEvent_getSource(const AInputEvent* e) { return e->source; }
inline int32_t AKeyEvent_getKeyCode(const AInputEvent* e) { return e->keyCode; }
inline int32_t AKeyEvent_getAction(const AInputEvent* e) { return e->action; }
inline int32_t AKeyEvent_getRepeatCount(const AInputEvent* e) { return e->repeat; }
inline int32_t AMotionEvent_getAction(const AInputEvent* e) { return e->action; }
inline size_t AMotionEvent_getPointerCount(const AInputEvent* e) { return (size_t)e->count; }
inline int32_t AMotionEvent_getPointerId(const AInputEvent* e, size_t i) { return e->id[i]; }
inline float AMotionEvent_getX(const AInputEvent* e, size_t i) { return e->x[i]; }
inline float AMotionEvent_getY(const AInputEvent* e, size_t i) { return e->y[i]; }
