// Win32 desktop build. Keep the shared event loop and omit the OpenXR loader.
#include "vr.h"
#include "squirrel.h"
#include <android/log.h>
#include <string>
#include <vector>

static_assert(sizeof(void*) == 4 && sizeof(SQHash) == 4 && sizeof(SQIntPtr) == 4,
              "Build the x86 port without _SQ64");
void vrConfigure(int mode) {
    if (mode) __android_log_print(ANDROID_LOG_INFO, "HRPC", "OpenXR недоступен в сборке x86, запуск на мониторе.");
}
bool vrEmuCmd(const std::vector<std::string>&) { return false; }
bool vrActive() { return false; }
bool vrBegin(VrFrame&) { return false; }
unsigned vrEyeFbo(int) { return 0; }
void vrEnd() {}
void vrHaptic(int, float, float) {}
void vrRecenter() {}
