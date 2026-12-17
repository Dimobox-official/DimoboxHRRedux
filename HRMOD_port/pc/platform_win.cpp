// HR Redux — PC-порт: окно Win32, контекст WGL (OpenGL ES 3.2 / GL 4.3 / GL 3.3), звук WASAPI, ввод с клавиатуры и мыши,
// файлы и журнал. Движок тот же, что на Android: здесь — замена NDK (android_native_app_glue, EGL, AAudio, AAsset). Автор: dimobox
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <shellapi.h>
#include <timeapi.h>
#include <sys/resource.h>
#include <io.h>
#include <direct.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/asset_manager.h>
#include <sys/system_properties.h>
#include <aaudio/AAudio.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <unistd.h>
#include <dirent.h>
#include <zlib.h>
#include <jni.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#include "third_party/stb/stb_image.h"

#pragma comment(lib, "opengl32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ole32.lib")

// гибридная графика: просить дискретную видеокарту
extern "C" { __declspec(dllexport) DWORD NvOptimusEnablement = 1; __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1; }

void android_main(android_app* app);
void vrConfigure(int mode);
bool vrEmuCmd(const std::vector<std::string>& a);
extern "C" void Java_com_dimobox_hrmobile_MainActivity_nativeMouse(JNIEnv*, jclass, jfloat dx, jfloat dy, jint btn, jfloat wheel);

// ---------------- журнал ----------------
static std::mutex gLogMu;
static FILE* gLog = nullptr;
static FILE* runLog = nullptr;
static ULONGLONG runStart = 0;
extern "C" int __android_log_print(int, const char*, const char* fmt, ...) {
    char buf[4096];
    va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap);
    std::lock_guard<std::mutex> l(gLogMu);
    fputs(buf, stdout); fputc('\n', stdout); fflush(stdout);
    if (gLog) { fputs(buf, gLog); fputc('\n', gLog); fflush(gLog); }
    if (runLog) {
        fprintf(runLog,"[%9llu ms] %s\n",(unsigned long long)(GetTickCount64()-runStart),buf);
        fflush(runLog);
    }
    return 0;
}
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRPC", __VA_ARGS__)

// ---------------- POSIX ----------------
ssize_t pread64(int fd, void* buf, size_t n, off64_t off) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    OVERLAPPED ov{}; ov.Offset = (DWORD)(off & 0xFFFFFFFF); ov.OffsetHigh = (DWORD)(off >> 32);
    DWORD got = 0;
    DWORD want = (DWORD)std::min<size_t>(n, 1u << 30);
    if (!ReadFile(h, buf, want, &got, &ov)) return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
    return (ssize_t)got;
}
int usleep(unsigned us) { Sleep(std::max(1u, us / 1000)); return 0; }

struct DIR { HANDLE h; WIN32_FIND_DATAA fd; bool first; dirent e; };
DIR* opendir(const char* path) {
    DIR* d = new DIR();
    d->h = FindFirstFileA((std::string(path) + "\\*").c_str(), &d->fd);
    if (d->h == INVALID_HANDLE_VALUE) { delete d; return nullptr; }
    d->first = true;
    return d;
}
dirent* readdir(DIR* d) {
    if (!d->first && !FindNextFileA(d->h, &d->fd)) return nullptr;
    d->first = false;
    strncpy(d->e.d_name, d->fd.cFileName, sizeof d->e.d_name - 1);
    return &d->e;
}
int closedir(DIR* d) { if (d) { FindClose(d->h); delete d; } return 0; }

int inflate(z_stream* z, int) {
    int n = stbi_zlib_decode_buffer((char*)z->next_out, (int)z->avail_out, (const char*)z->next_in, (int)z->avail_in);
    if (n < 0) return Z_DATA_ERROR;
    z->next_out += n; z->avail_out -= (unsigned)n; z->total_out = (unsigned long)n;
    return Z_STREAM_END;
}

// debug.hr.rain -> переменная окружения DEBUG_HR_RAIN
int __system_property_get(const char* name, char* value) {
    std::string k = name;
    for (auto& c : k) c = c == '.' ? '_' : (char)toupper((unsigned char)c);
    const char* v = getenv(k.c_str());
    value[0] = 0;
    if (!v) return 0;
    strncpy(value, v, 91); value[91] = 0;
    return (int)strlen(value);
}

// ---------------- пути ----------------
static std::string gExeDir, gDataDir, gSaveDir, gAssetDir;
static bool fileExists(const std::string& p) { DWORD a = GetFileAttributesA(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static bool dirExists(const std::string& p) { DWORD a = GetFileAttributesA(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static std::string parentDir(const std::string& p) { size_t s = p.find_last_of("\\/"); return s == std::string::npos ? p : p.substr(0, s); }

// ---------------- assets ----------------
struct AAsset { std::vector<uint8_t> d; size_t pos = 0; };
AAsset* AAssetManager_open(AAssetManager*, const char* name, int) {
    FILE* f = fopen((gAssetDir + "/" + name).c_str(), "rb");
    if (!f) return nullptr;
    AAsset* a = new AAsset();
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    a->d.resize(n > 0 ? (size_t)n : 0);
    if (n > 0 && fread(a->d.data(), 1, (size_t)n, f) != (size_t)n) a->d.clear();
    fclose(f);
    return a;
}
int AAsset_read(AAsset* a, void* buf, size_t n) {
    n = std::min(n, a->d.size() - a->pos);
    memcpy(buf, a->d.data() + a->pos, n); a->pos += n;
    return (int)n;
}
long AAsset_getLength(AAsset* a) { return (long)a->d.size(); }
void AAsset_close(AAsset* a) { delete a; }

// ---------------- окно и очередь событий ----------------
static HWND gWnd = nullptr;
static HCURSOR gHrCursor = nullptr;   // курсор из оригинала (textures/system/cursor.dds)
static android_app gApp;
static ANativeActivity gAct;
static JavaVM gVm;
struct Ev { bool cmd; int32_t c; AInputEvent e; };
static std::deque<Ev> gQ;
static Ev gCur;
static android_poll_source gSrc;
static bool gWantCapture = false, gCaptured = false, gFocus = true, gFullscreen = true, gMinimized = false;
static WINDOWPLACEMENT gPrevPlace{sizeof(WINDOWPLACEMENT)};
static int gMouseButtons = 0;
static bool gTouchDown = false;
static size_t gScriptN = 0;
static std::string gShotName; static int gShotN = 0;

static void pushCmd(int32_t c) { Ev e{}; e.cmd = true; e.c = c; gQ.push_back(e); }
static void pushKey(int32_t code, bool down, int repeat) {
    Ev e{}; e.cmd = false; e.e.type = AINPUT_EVENT_TYPE_KEY; e.e.source = AINPUT_SOURCE_KEYBOARD;
    e.e.action = down ? AKEY_EVENT_ACTION_DOWN : AKEY_EVENT_ACTION_UP; e.e.keyCode = code; e.e.repeat = repeat;
    gQ.push_back(e);
}
static void pushTouch(int32_t action, float x, float y) {
    Ev e{}; e.cmd = false; e.e.type = AINPUT_EVENT_TYPE_MOTION; e.e.source = AINPUT_SOURCE_TOUCHSCREEN;
    e.e.action = action; e.e.count = 1; e.e.id[0] = 0; e.e.x[0] = x; e.e.y[0] = y;
    gQ.push_back(e);
}

// захваченный курсор держится в центре окна: зажим 2x2 пикселя, обновляется каждый кадр
// (Windows сбрасывает ClipCursor при смене фокуса, перемещении окна, уведомлениях и т.п.)
static void keepCursor() {
    if (!gCaptured) return;
    if (GetForegroundWindow() != gWnd) { gFocus = false; gCaptured = false; ClipCursor(nullptr); while (ShowCursor(TRUE) < 0) {} gMouseButtons = 0; return; }
    RECT r; GetClientRect(gWnd, &r);
    POINT c{(r.left + r.right) / 2, (r.top + r.bottom) / 2}; ClientToScreen(gWnd, &c);
    RECT z{c.x - 1, c.y - 1, c.x + 1, c.y + 1};
    RECT cur; GetClipCursor(&cur);
    if (cur.left != z.left || cur.top != z.top || cur.right != z.right || cur.bottom != z.bottom) ClipCursor(&z);
    POINT p; GetCursorPos(&p);
    if (p.x != c.x || p.y != c.y) SetCursorPos(c.x, c.y);
}

static void applyCapture() {
    bool on = gWantCapture && gFocus && !gMinimized && !getenv("HR_SMOKE");
    if (on == gCaptured) return;
    gCaptured = on;
    if (on) {
        while (ShowCursor(FALSE) >= 0) {}
        keepCursor();
        if (gTouchDown) { gTouchDown = false; pushTouch(AMOTION_EVENT_ACTION_CANCEL, 0, 0); }
    } else {
        ClipCursor(nullptr);
        while (ShowCursor(TRUE) < 0) {}
        gMouseButtons = 0;
        Java_com_dimobox_hrmobile_MainActivity_nativeMouse(nullptr, nullptr, 0, 0, 0, 0);
    }
}

// вызовы методов MainActivity из движка
void pcCallActivity(const char* m, va_list ap) {
    if (!strcmp(m, "setMouseCapture")) { gWantCapture = va_arg(ap, int) != 0; applyCapture(); }
    if (!strcmp(m, "openUrl")) {   // ссылка — в браузере по умолчанию; игра в полноэкранном режиме сворачивается
        const char* u = va_arg(ap, const char*);
        if (u && !strncmp(u, "https://", 8)) {
            if (gFullscreen) ShowWindow(gWnd, SW_MINIMIZE);
            ShellExecuteA(nullptr, "open", u, nullptr, nullptr, SW_SHOWNORMAL);
        }
    }
    // vibrate(ms, amp) — на PC нет
}


// ---------------- геймпад: XInput (Xbox и совместимые) + HID (DualShock 4 / DualSense) ----------------
#include <xinput.h>
#include "pad.h"
typedef DWORD (WINAPI* PFN_XGet)(DWORD, XINPUT_STATE*);
typedef DWORD (WINAPI* PFN_XSet)(DWORD, XINPUT_VIBRATION*);
static PFN_XGet pXGet; static PFN_XSet pXSet;
static bool gXConn[4]; static DWORD gXScan = 0; static int gXPad = -1;
static DWORD gRumbleUntil = 0; static bool gRumbleOn = false;
struct SonyDev { HANDLE h; bool sony, ds5, bt; std::wstring path; };
static std::vector<SonyDev> gSonyDevs;
static HrPad gSony; static DWORD gSonyT = 0; static int gSonyIdx = -1;
static HrPad gScriptPad; static bool gScriptPadOn = false; static uint32_t gScriptPadPress = 0, gPadLast = 0;   // автотест: pad <кнопки> lx ly rx ry lt rt

static void xinputLoad() {
    static bool tried = false; if (tried) return; tried = true;
    const char* n[] = {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"};
    for (auto s : n) if (HMODULE m = LoadLibraryA(s)) {
        pXGet = (PFN_XGet)GetProcAddress(m, "XInputGetState"); pXSet = (PFN_XSet)GetProcAddress(m, "XInputSetState");
        if (pXGet) { LOGI("pad: %s", s); return; }
    }
}
static SonyDev* sonyDev(HANDLE h) {
    for (auto& d : gSonyDevs) if (d.h == h) return d.sony ? &d : nullptr;
    RID_DEVICE_INFO di{sizeof di}; UINT sz = sizeof di;
    SonyDev d{h, true, false, false, L""};
    if (GetRawInputDeviceInfoW(h, RIDI_DEVICEINFO, &di, &sz) != (UINT)-1 && di.dwType == RIM_TYPEHID && di.hid.dwVendorId == 0x054C) {
        DWORD pid = di.hid.dwProductId;
        d.ds5 = pid == 0x0CE6 || pid == 0x0DF2;
        wchar_t nm[512]; UINT nl = 512;
        if (GetRawInputDeviceInfoW(h, RIDI_DEVICENAME, nm, &nl) != (UINT)-1) d.path = nm;
        LOGI("pad: Sony %s (pid %04lx)", d.ds5 ? "DualSense" : "DualShock 4", pid);
        gSonyDevs.push_back(d);
        return &gSonyDevs.back();
    }
    gSonyDevs.push_back(SonyDev{h, false, false, false, L""});   // не Sony — запомнить, чтобы не спрашивать снова
    return nullptr;
}
static float sAx(BYTE v) { return (v - 127.5f) / 127.5f; }
static void sonyReport(HANDLE dev, const BYTE* r, UINT n) {
    SonyDev* d = sonyDev(dev);
    if (!d || n < 10) return;
    // база и раскладка: DS4 USB/простой BT 0x01 — с 1, DS4 BT 0x11 — с 3; DualSense USB 0x01 (64 байта) — с 1, BT 0x31 — с 2
    bool ds5 = false; UINT o = 1;
    if (r[0] == 0x11 && n >= 13) { o = 3; d->bt = true; }
    else if (r[0] == 0x31 && n >= 13) { o = 2; ds5 = true; d->bt = true; }
    else if (r[0] == 0x01 && d->ds5 && n >= 12) ds5 = true;
    else if (r[0] != 0x01) return;
    HrPad p; p.active = true;
    p.lx = sAx(r[o]); p.ly = sAx(r[o + 1]); p.rx = sAx(r[o + 2]); p.ry = sAx(r[o + 3]);
    BYTE b0, b1, b2;
    if (ds5) { p.lt = r[o + 4] / 255.f; p.rt = r[o + 5] / 255.f; b0 = r[o + 7]; b1 = r[o + 8]; b2 = r[o + 9]; }
    else { b0 = r[o + 4]; b1 = r[o + 5]; b2 = r[o + 6]; p.lt = r[o + 7] / 255.f; p.rt = r[o + 8] / 255.f; }
    static const uint32_t HAT[8] = {PAD_UP, PAD_UP | PAD_RIGHT, PAD_RIGHT, PAD_DOWN | PAD_RIGHT, PAD_DOWN, PAD_DOWN | PAD_LEFT, PAD_LEFT, PAD_UP | PAD_LEFT};
    uint32_t m = (b0 & 15) < 8 ? HAT[b0 & 15] : 0;
    if (b0 & 0x10) m |= PAD_X; if (b0 & 0x20) m |= PAD_A; if (b0 & 0x40) m |= PAD_B; if (b0 & 0x80) m |= PAD_Y;
    if (b1 & 0x01) m |= PAD_LB; if (b1 & 0x02) m |= PAD_RB;
    if (b1 & 0x10) m |= PAD_BACK; if (b1 & 0x20) m |= PAD_START;
    if (b1 & 0x40) m |= PAD_LS; if (b1 & 0x80) m |= PAD_RS;
    if (b2 & 0x02) m |= PAD_BACK;   // тачпад — как Share/Create
    p.btn = m;
    gSony = p; gSonyT = GetTickCount(); gSonyIdx = (int)(d - gSonyDevs.data());
}
static void sonyRumble(float big, float lite) {   // только USB: отчёт 0x05 (DS4) / 0x02 (DualSense)
    if (gSonyIdx < 0 || gSonyIdx >= (int)gSonyDevs.size()) return;
    SonyDev& d = gSonyDevs[gSonyIdx];
    if (d.bt || d.path.empty()) return;
    HANDLE f = CreateFileW(d.path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    BYTE r[64] = {};
    DWORD len, wr;
    if (d.ds5) { r[0] = 0x02; r[1] = 0x03; r[3] = (BYTE)(lite * 255); r[4] = (BYTE)(big * 255); len = 48; }
    else { r[0] = 0x05; r[1] = 0x01; r[4] = (BYTE)(lite * 255); r[5] = (BYTE)(big * 255); len = 32; }
    WriteFile(f, r, len, &wr, nullptr);
    CloseHandle(f);
}
void hrPadRumble(float s, int ms) {
    s = std::max(0.f, std::min(1.f, s));
    if (gXPad >= 0 && pXSet) { XINPUT_VIBRATION v{(WORD)(s * 52000), (WORD)(s * 65535)}; pXSet(gXPad, &v); }
    else if (GetTickCount() - gSonyT < 2000) sonyRumble(s * 0.8f, s);
    else return;
    gRumbleUntil = GetTickCount() + std::max(40, ms); gRumbleOn = true;
}
static float xAx(SHORT v, bool inv) { float f = v / 32767.f; f = std::max(-1.f, std::min(1.f, f)); return inv ? -f : f; }
static void padUpdate() {
    xinputLoad();
    HrPad out;
    bool fg = gFocus && GetForegroundWindow() == gWnd;
    DWORD now = GetTickCount();
    if (pXGet) {
        bool scan = now - gXScan > 1500; if (scan) gXScan = now;
        gXPad = -1;
        for (DWORD i = 0; i < 4; i++) {
            if (!gXConn[i] && !scan) continue;
            XINPUT_STATE st{};
            bool was = gXConn[i];
            gXConn[i] = pXGet(i, &st) == ERROR_SUCCESS;
            if (gXConn[i] != was) LOGI("pad: XInput %lu %s", i, gXConn[i] ? "подключён" : "отключён");
            if (!gXConn[i]) continue;
            if (gXPad < 0) gXPad = (int)i;
            const XINPUT_GAMEPAD& g = st.Gamepad;
            out.active = true;
            auto mx = [](float a, float b) { return fabsf(a) > fabsf(b) ? a : b; };
            out.lx = mx(out.lx, xAx(g.sThumbLX, false)); out.ly = mx(out.ly, xAx(g.sThumbLY, true));
            out.rx = mx(out.rx, xAx(g.sThumbRX, false)); out.ry = mx(out.ry, xAx(g.sThumbRY, true));
            out.lt = std::max(out.lt, g.bLeftTrigger / 255.f); out.rt = std::max(out.rt, g.bRightTrigger / 255.f);
            WORD w = g.wButtons; uint32_t m = 0;
            if (w & XINPUT_GAMEPAD_A) m |= PAD_A; if (w & XINPUT_GAMEPAD_B) m |= PAD_B;
            if (w & XINPUT_GAMEPAD_X) m |= PAD_X; if (w & XINPUT_GAMEPAD_Y) m |= PAD_Y;
            if (w & XINPUT_GAMEPAD_LEFT_SHOULDER) m |= PAD_LB; if (w & XINPUT_GAMEPAD_RIGHT_SHOULDER) m |= PAD_RB;
            if (w & XINPUT_GAMEPAD_BACK) m |= PAD_BACK; if (w & XINPUT_GAMEPAD_START) m |= PAD_START;
            if (w & XINPUT_GAMEPAD_LEFT_THUMB) m |= PAD_LS; if (w & XINPUT_GAMEPAD_RIGHT_THUMB) m |= PAD_RS;
            if (w & XINPUT_GAMEPAD_DPAD_UP) m |= PAD_UP; if (w & XINPUT_GAMEPAD_DPAD_DOWN) m |= PAD_DOWN;
            if (w & XINPUT_GAMEPAD_DPAD_LEFT) m |= PAD_LEFT; if (w & XINPUT_GAMEPAD_DPAD_RIGHT) m |= PAD_RIGHT;
            out.btn |= m;
        }
    }
    if (now - gSonyT < 2000 && gSony.active) {
        auto mx = [](float a, float b) { return fabsf(a) > fabsf(b) ? a : b; };
        out.active = true; out.btn |= gSony.btn;
        out.lx = mx(out.lx, gSony.lx); out.ly = mx(out.ly, gSony.ly); out.rx = mx(out.rx, gSony.rx); out.ry = mx(out.ry, gSony.ry);
        out.lt = std::max(out.lt, gSony.lt); out.rt = std::max(out.rt, gSony.rt);
    }
    if (gRumbleOn && (int)(now - gRumbleUntil) >= 0) {
        gRumbleOn = false;
        if (gXPad >= 0 && pXSet) { XINPUT_VIBRATION v{0, 0}; pXSet(gXPad, &v); }
        else sonyRumble(0, 0);
    }
    if (gScriptPadOn) out = gScriptPad;
    else if (!fg) { out.btn = 0; out.lx = out.ly = out.rx = out.ry = out.lt = out.rt = 0; }   // окно не в фокусе — геймпад молчит
    out.pressed = hrPad().pressed | (out.btn & ~gPadLast) | gScriptPadPress;
    gPadLast = out.btn; gScriptPadPress = 0;
    hrPad() = out;
}

static void setFullscreen(bool fs) {
    gFullscreen = fs;
    DWORD style = GetWindowLong(gWnd, GWL_STYLE);
    if (fs) {
        GetWindowPlacement(gWnd, &gPrevPlace);
        MONITORINFO mi{sizeof mi};
        GetMonitorInfo(MonitorFromWindow(gWnd, MONITOR_DEFAULTTOPRIMARY), &mi);
        SetWindowLong(gWnd, GWL_STYLE, (style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(gWnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                     mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLong(gWnd, GWL_STYLE, (style & ~WS_POPUP) | WS_OVERLAPPEDWINDOW);
        if (gPrevPlace.rcNormalPosition.right > gPrevPlace.rcNormalPosition.left) SetWindowPlacement(gWnd, &gPrevPlace);
        SetWindowPos(gWnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    if (gCaptured) { gCaptured = false; applyCapture(); }
}

static int32_t mapKey(WPARAM vk, LPARAM lp) {
    if (vk >= 'A' && vk <= 'Z') return AKEYCODE_A + (int32_t)(vk - 'A');
    if (vk >= '0' && vk <= '9') return AKEYCODE_0 + (int32_t)(vk - '0');
    switch (vk) {
    case VK_UP: return AKEYCODE_DPAD_UP; case VK_DOWN: return AKEYCODE_DPAD_DOWN;
    case VK_LEFT: return AKEYCODE_DPAD_LEFT; case VK_RIGHT: return AKEYCODE_DPAD_RIGHT;
    case VK_SHIFT: return (MapVirtualKey((UINT)((lp >> 16) & 0xFF), MAPVK_VSC_TO_VK_EX) == VK_RSHIFT) ? AKEYCODE_SHIFT_RIGHT : AKEYCODE_SHIFT_LEFT;
    case VK_CONTROL: return (lp & (1 << 24)) ? AKEYCODE_CTRL_RIGHT : AKEYCODE_CTRL_LEFT;
    case VK_MENU: return (lp & (1 << 24)) ? AKEYCODE_ALT_RIGHT : AKEYCODE_ALT_LEFT;
    case VK_TAB: return AKEYCODE_TAB; case VK_SPACE: return AKEYCODE_SPACE; case VK_RETURN: return AKEYCODE_ENTER;
    case VK_ESCAPE: return AKEYCODE_ESCAPE; case VK_BACK: return AKEYCODE_BACK; case VK_F9: return AKEYCODE_F9;
    }
    return 0;
}

static LRESULT CALLBACK wndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CLOSE: gApp.destroyRequested = 1; return 0;
    case WM_DESTROY: return 0;
    case WM_ACTIVATE:
        gFocus = LOWORD(w) != WA_INACTIVE;   // без фокуса мышь отпускается, с фокусом — захватывается снова
        if (!gFocus) pushCmd(APP_CMD_LOST_FOCUS);
        applyCapture();
        return 0;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) { if (!gMinimized) { gMinimized = true; pushCmd(APP_CMD_PAUSE); } }
        else if (gMinimized) { gMinimized = false; pushCmd(APP_CMD_RESUME); }
        if (gCaptured) { gCaptured = false; applyCapture(); }
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT) { SetCursor(gCaptured ? nullptr : gHrCursor); return TRUE; }
        break;
    case WM_SYSKEYDOWN: case WM_KEYDOWN: {
        if (w == VK_RETURN && (l & (1 << 29))) { setFullscreen(!gFullscreen); return 0; }   // Alt+Enter
        if (w == VK_F12) { if (!(l & (1 << 30))) gShotName = "shot" + std::to_string(gShotN++); return 0; }
        if (w == VK_F11) { if (!(l & (1 << 30))) setFullscreen(!gFullscreen); return 0; }
        if (w == VK_F4 && (l & (1 << 29))) { gApp.destroyRequested = 1; return 0; }
        int32_t k = mapKey(w, l);
        if (k) pushKey(k, true, (l & (1 << 30)) ? 1 : 0);
        return 0;
    }
    case WM_SYSKEYUP: case WM_KEYUP: { int32_t k = mapKey(w, l); if (k) pushKey(k, false, 0); return 0; }
    case WM_SYSCHAR: case WM_CHAR: return 0;
    case WM_SYSCOMMAND: if ((w & 0xFFF0) == SC_KEYMENU) return 0; break;   // Alt не открывает меню окна
    case WM_LBUTTONDOWN:
        if (gWantCapture && !gCaptured) { gFocus = true; applyCapture(); return 0; }
        if (!gCaptured) { SetCapture(h); gTouchDown = true; pushTouch(AMOTION_EVENT_ACTION_DOWN, (float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l)); }
        return 0;
    case WM_MOUSEMOVE:
        if (!gCaptured && gTouchDown) pushTouch(AMOTION_EVENT_ACTION_MOVE, (float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l));
        else if (!gCaptured && gScriptN == 0) {   // наведение — подсветка пунктов меню (в автотесте мышь не мешает)
            Ev e{}; e.cmd = false; e.e.type = AINPUT_EVENT_TYPE_MOTION; e.e.source = AINPUT_SOURCE_MOUSE;
            e.e.action = AMOTION_EVENT_ACTION_HOVER_MOVE; e.e.count = 1; e.e.x[0] = (float)GET_X_LPARAM(l); e.e.y[0] = (float)GET_Y_LPARAM(l);
            if (!gQ.empty() && !gQ.back().cmd && gQ.back().e.action == AMOTION_EVENT_ACTION_HOVER_MOVE) gQ.back() = e; else gQ.push_back(e);
        }
        return 0;
    case WM_LBUTTONUP:
        if (gTouchDown) { gTouchDown = false; ReleaseCapture(); pushTouch(AMOTION_EVENT_ACTION_UP, (float)GET_X_LPARAM(l), (float)GET_Y_LPARAM(l)); }
        return 0;
    case WM_INPUT: {
        static std::vector<BYTE> rb;
        UINT sz = 0;
        GetRawInputData((HRAWINPUT)l, RID_INPUT, nullptr, &sz, sizeof(RAWINPUTHEADER));
        if (!sz) break;
        if (rb.size() < sz) rb.resize(sz);
        if (GetRawInputData((HRAWINPUT)l, RID_INPUT, rb.data(), &sz, sizeof(RAWINPUTHEADER)) == (UINT)-1) break;
        const RAWINPUT& ri = *(const RAWINPUT*)rb.data();
        if (ri.header.dwType == RIM_TYPEHID) {   // DualShock 4 / DualSense
            const RAWHID& hd = ri.data.hid;
            for (DWORD k = 0; k < hd.dwCount; k++) sonyReport(ri.header.hDevice, hd.bRawData + k * hd.dwSizeHid, hd.dwSizeHid);
            break;
        }
        if (!gCaptured || ri.header.dwType != RIM_TYPEMOUSE) break;
        const RAWMOUSE& rm = ri.data.mouse;
        USHORT f = rm.usButtonFlags;
        if (f & RI_MOUSE_LEFT_BUTTON_DOWN) gMouseButtons |= 1;   if (f & RI_MOUSE_LEFT_BUTTON_UP) gMouseButtons &= ~1;
        if (f & RI_MOUSE_RIGHT_BUTTON_DOWN) gMouseButtons |= 2;  if (f & RI_MOUSE_RIGHT_BUTTON_UP) gMouseButtons &= ~2;
        if (f & RI_MOUSE_MIDDLE_BUTTON_DOWN) gMouseButtons |= 4; if (f & RI_MOUSE_MIDDLE_BUTTON_UP) gMouseButtons &= ~4;
        float wheel = (f & RI_MOUSE_WHEEL) ? (float)(SHORT)rm.usButtonData / WHEEL_DELTA : 0.f;
        float dx = 0, dy = 0;
        if (!(rm.usFlags & MOUSE_MOVE_ABSOLUTE)) { dx = (float)rm.lLastX; dy = (float)rm.lLastY; }
        Java_com_dimobox_hrmobile_MainActivity_nativeMouse(nullptr, nullptr, dx, dy, gMouseButtons, wheel);
        break;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------- автотест: HR_SCRIPT=файл, строки "<сек> <команда>" ----------------
// key <код|W|SPACE|...> down|up, tap <x> <y>, mouse <dx> <dy>, btn <маска>, wheel <n>, shot <имя>, quit
struct ScriptCmd { double t; std::string op; std::vector<std::string> a; };
static std::vector<ScriptCmd> gScript; static size_t gScriptI = 0;
static LARGE_INTEGER gT0, gFreq;
static int keyByName(const std::string& n) {
    if (n.size() == 1 && n[0] >= 'A' && n[0] <= 'Z') return AKEYCODE_A + (n[0] - 'A');
    if (n.size() == 1 && n[0] >= '0' && n[0] <= '9') return AKEYCODE_0 + (n[0] - '0');
    static const std::pair<const char*, int> K[] = {{"SPACE", AKEYCODE_SPACE}, {"SHIFT", AKEYCODE_SHIFT_LEFT}, {"CTRL", AKEYCODE_CTRL_LEFT},
        {"ESC", AKEYCODE_ESCAPE}, {"ENTER", AKEYCODE_ENTER}, {"TAB", AKEYCODE_TAB}, {"UP", AKEYCODE_DPAD_UP}, {"DOWN", AKEYCODE_DPAD_DOWN},
        {"LEFT", AKEYCODE_DPAD_LEFT}, {"RIGHT", AKEYCODE_DPAD_RIGHT}, {"ALT", AKEYCODE_ALT_LEFT}, {"F9", AKEYCODE_F9}};
    for (auto& k : K) if (n == k.first) return k.second;
    return atoi(n.c_str());
}
static void loadScript() {
    const char* f = getenv("HR_SCRIPT");
    if (!f) return;
    FILE* fp = fopen(f, "r");
    if (!fp) return;
    char line[512];
    while (fgets(line, sizeof line, fp)) {
        ScriptCmd c; char op[64] = {0}; double t;
        if (sscanf(line, "%lf %63s", &t, op) < 2) continue;
        c.t = t; c.op = op;
        const char* p = line; int sp = 0;
        while (*p && sp < 2) { if (*p == ' ' || *p == '	') { sp++; while (*p == ' ' || *p == '	') p++; } else p++; }
        char tok[256]; int n;
        while (sscanf(p, "%255s%n", tok, &n) == 1) { c.a.push_back(tok); p += n; }
        gScript.push_back(c);
    }
    fclose(fp);
    gScriptN = gScript.size();
    LOGI("автотест: %zu команд", gScript.size());
}
static void runScript() {
    if (gScriptI >= gScript.size()) return;
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    double t = (double)(now.QuadPart - gT0.QuadPart) / gFreq.QuadPart;
    while (gScriptI < gScript.size() && gScript[gScriptI].t <= t) {
        const ScriptCmd& c = gScript[gScriptI++];
        auto A = [&](size_t i) { return i < c.a.size() ? c.a[i] : std::string(); };
        if (c.op == "key") pushKey(keyByName(A(0)), A(1) != "up", 0);
        else if (c.op == "tap") { float x = (float)atof(A(0).c_str()), y = (float)atof(A(1).c_str()); pushTouch(AMOTION_EVENT_ACTION_DOWN, x, y); pushTouch(AMOTION_EVENT_ACTION_UP, x, y); }
        else if (c.op == "mouse") Java_com_dimobox_hrmobile_MainActivity_nativeMouse(nullptr, nullptr, (float)atof(A(0).c_str()), (float)atof(A(1).c_str()), gMouseButtons, 0);
        else if (c.op == "pad") {   // pad <маска> [lx ly rx ry lt rt]; pad off — вернуть настоящий геймпад
            if (A(0) == "off") gScriptPadOn = false;
            else { gScriptPadOn = true; gScriptPad = HrPad(); gScriptPad.active = true; gScriptPad.btn = (uint32_t)strtoul(A(0).c_str(), nullptr, 0); gScriptPadPress |= gScriptPad.btn;
                   float* f[6] = {&gScriptPad.lx, &gScriptPad.ly, &gScriptPad.rx, &gScriptPad.ry, &gScriptPad.lt, &gScriptPad.rt};
                   for (int k = 0; k < 6; k++) if (c.a.size() > (size_t)k + 1) *f[k] = (float)atof(c.a[k + 1].c_str()); }
        }
        else if (c.op == "btn") { gMouseButtons = atoi(A(0).c_str()); Java_com_dimobox_hrmobile_MainActivity_nativeMouse(nullptr, nullptr, 0, 0, gMouseButtons, 0); }
        else if (c.op == "wheel") Java_com_dimobox_hrmobile_MainActivity_nativeMouse(nullptr, nullptr, 0, 0, gMouseButtons, (float)atof(A(0).c_str()));
        else if (c.op == "shot") gShotName = A(0).empty() ? "shot" + std::to_string(gShotN++) : A(0);
        else if (c.op == "quit") gApp.destroyRequested = 1;
        else if (c.op == "vr") vrEmuCmd(c.a);
        LOGI("автотест %.1f: %s", t, c.op.c_str());
    }
}
// снимок кадра (F12 или shot в сценарии): BMP в папку shots
static void saveShot(const std::string& name) {
    RECT r; GetClientRect(gWnd, &r);
    int w = r.right, h = r.bottom;
    std::vector<uint8_t> px((size_t)w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    std::string dir = gExeDir + "/shots"; _mkdir(dir.c_str());
    FILE* f = fopen((dir + "/" + name + ".bmp").c_str(), "wb");
    if (!f) return;
    uint32_t rowB = (uint32_t)w * 3, pad = (4 - rowB % 4) % 4, img = (rowB + pad) * h;
    uint8_t hd[54] = {'B', 'M'}; uint32_t v;
    v = 54 + img; memcpy(hd + 2, &v, 4); v = 54; memcpy(hd + 10, &v, 4); v = 40; memcpy(hd + 14, &v, 4);
    memcpy(hd + 18, &w, 4); memcpy(hd + 22, &h, 4); hd[26] = 1; hd[28] = 24; memcpy(hd + 34, &img, 4);
    fwrite(hd, 1, 54, f);
    std::vector<uint8_t> row(rowB + pad, 0);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) { const uint8_t* q = &px[((size_t)y * w + x) * 4]; row[x * 3] = q[2]; row[x * 3 + 1] = q[1]; row[x * 3 + 2] = q[0]; }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
    LOGI("снимок: %s.bmp", name.c_str());
}

void pcTestShot(const char* label) { if (getenv("HR_SMOKE")) saveShot(label); }

static void dispatch(android_app* app, android_poll_source*) {
    if (gCur.cmd) { if (app->onAppCmd) app->onAppCmd(app, gCur.c); }
    else if (app->onInputEvent) app->onInputEvent(app, &gCur.e);
}

int ALooper_pollOnce(int timeout, int*, int*, void** data) {
    for (;;) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessage(&msg); }
        if (gApp.destroyRequested) return -1;
        keepCursor();
        padUpdate();
        if (!gCaptured && gWantCapture && gFocus && GetForegroundWindow() == gWnd) applyCapture();
        runScript();
        if (!gQ.empty()) {
            gCur = gQ.front(); gQ.pop_front();
            gSrc.process = dispatch; gSrc.app = &gApp;
            if (data) *data = &gSrc;
            return 1;
        }
        if (gMinimized && timeout == 0) { Sleep(30); return -3; }   // свёрнуто — не рисовать впустую
        if (timeout == 0) return -3;
        WaitMessage();
    }
}
void ANativeActivity_setWindowFlags(ANativeActivity*, uint32_t, uint32_t) {}
void ANativeActivity_finish(ANativeActivity*) { gApp.destroyRequested = 1; }

// ---------------- EGL поверх WGL ----------------
typedef HGLRC (WINAPI* PFNWGLCREATECONTEXTATTRIBSARBPROC)(HDC, HGLRC, const int*);
typedef BOOL (WINAPI* PFNWGLSWAPINTERVALEXTPROC)(int);
static HDC gDC = nullptr;
static HGLRC gRC = nullptr;
static bool gGLSL330 = false;
bool pcGLSL330() { return gGLSL330; }
static HMODULE gGL32 = nullptr;
static void* glGet(const char* n) {
    void* p = (void*)wglGetProcAddress(n);
    if (p == nullptr || p == (void*)1 || p == (void*)2 || p == (void*)3 || p == (void*)-1) p = (void*)GetProcAddress(gGL32, n);
    return p;
}
EGLDisplay eglGetDisplay(void*) { return (EGLDisplay)1; }
EGLBoolean eglInitialize(EGLDisplay, EGLint* a, EGLint* b) { if (a) *a = 1; if (b) *b = 5; return EGL_TRUE; }
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint*, EGLConfig* c, EGLint, EGLint* n) { *c = (EGLConfig)1; *n = 1; return EGL_TRUE; }
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, EGLNativeWindowType w, const EGLint*) {
    HWND hw = (HWND)w;
    gDC = GetDC(hw);
    PIXELFORMATDESCRIPTOR pfd{sizeof pfd, 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    pfd.cDepthBits = 24; pfd.cStencilBits = 8; pfd.cAlphaBits = 8; pfd.iLayerType = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(gDC, &pfd);
    static bool set = false;
    if (!set) { if (!SetPixelFormat(gDC, pf, &pfd)) { LOGI("SetPixelFormat: ошибка %lu", GetLastError()); return EGL_NO_SURFACE; } set = true; }
    return (EGLSurface)gDC;
}
void platformMessage(const char*, const char*);
static void failGL(const char* detail) {
    LOGI("OpenGL: %s", detail);
    if (!getenv("HR_SMOKE")) platformMessage("Dimobox · OpenGL", detail);
    gApp.destroyRequested = 1;   // initGL возвращает false, цикл не должен рисовать без контекста
}

// В core glGetString(GL_EXTENSIONS) запрещён. Старый код материалов и моделей
// ждёт строку расширений. Собираем её один раз на контекст из glGetStringi.
static PFNGLGETSTRINGPROC driverString = nullptr;
static std::string extensions;
static const GLubyte* GL_APIENTRY coreString(GLenum token) {
    if (token == GL_EXTENSIONS) return (const GLubyte*)extensions.c_str();
    return driverString(token);
}
static bool initDispatch(bool desktop) {
    pcLoadGL(glGet);
    // Проверяем только вызовы движка. В сгенерированной таблице есть также
    // функции новых версий ES, для которых в GL 3.3 нет эквивалента.
#define NEED_GL(fn) if (!(fn)) { LOGI("OpenGL: отсутствует %s", #fn); return false; }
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
    NEED_GL(glGetStringi)
#undef NEED_GL
    GLint major = 0, minor = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major); glGetIntegerv(GL_MINOR_VERSION, &minor);
    LOGI("OpenGL: %s / %s / GLSL %s", glGetString(GL_RENDERER), glGetString(GL_VERSION), glGetString(GL_SHADING_LANGUAGE_VERSION));
    if (major < 3 || (major == 3 && minor < (desktop ? 3 : 2))) return false;
    if (desktop) {
        extensions.clear();
        GLint n = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        for (GLint i = 0; i < n; ++i) {
            const GLubyte* name = glGetStringi(GL_EXTENSIONS, (GLuint)i);
            if (name) { extensions += (const char*)name; extensions += ' '; }
        }
        driverString = glGetString;
        glGetString = coreString;
    }
    return true;
}

EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint*) {
    if (!gGL32) gGL32 = LoadLibraryA("opengl32.dll");
    HGLRC tmp = gDC ? wglCreateContext(gDC) : nullptr;
    if (!tmp || !wglMakeCurrent(gDC, tmp)) {
        LOGI("wglCreateContext: ошибка %lu", GetLastError());
        if (tmp) wglDeleteContext(tmp);
        failGL("Не удалось запустить OpenGL. Проверьте драйвер видеокарты и журнал hrpc.log.");
        return EGL_NO_CONTEXT;
    }
    auto create = (PFNWGLCREATECONTEXTATTRIBSARBPROC)glGet("wglCreateContextAttribsARB");
    auto version = (PFNGLGETSTRINGPROC)glGet("glGetString");
    if (version) LOGI("WGL: %s / %s", version(GL_RENDERER), version(GL_VERSION));
    const char* force = getenv("HR_GL33");
    bool only33 = force && !strcmp(force, "1");
    struct Profile { int major, minor, mask; const char* name; };
    const Profile options[] = {{3,2,4,"ES 3.2"}, {4,3,1,"GL 4.3 core"}, {3,3,1,"GL 3.3 core"}};
    // Код использует glDrawElementsBaseVertex. В ES 3.0 эта функция не входит.
    if (create) for (const auto& opt : options) {
        bool gl33 = opt.major == 3 && opt.minor == 3;
        if (only33 && !gl33) continue;
        const int attrs[] = {0x2091,opt.major,0x2092,opt.minor,0x9126,opt.mask,0};
        HGLRC rc = create(gDC, nullptr, attrs);
        if (!rc) { LOGI("WGL: %s недоступен (%lu)", opt.name, GetLastError()); continue; }
        if (wglMakeCurrent(gDC, rc) && initDispatch(opt.mask == 1)) {
            gRC = rc;
            gGLSL330 = gl33;
            LOGI("контекст: %s, шейдеры %s%s", opt.name, gl33 ? "GLSL 330 core" : "GLSL 300 es", only33 ? " (HR_GL33)" : "");
            break;
        }
        LOGI("WGL: %s не прошёл проверку", opt.name);
        wglMakeCurrent(gDC, tmp);
        wglDeleteContext(rc);
    }
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(tmp);
    if (!gRC) failGL("Нужна поддержка OpenGL 3.3 Core или OpenGL ES 3.2. Установите драйвер производителя видеокарты. Подробности в hrpc.log.");
    return (EGLContext)gRC;
}
EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface s, EGLSurface, EGLContext c) {
    if (!c) { wglMakeCurrent(nullptr, nullptr); return EGL_TRUE; }
    if (!wglMakeCurrent((HDC)s, (HGLRC)c)) {
        failGL("Не удалось активировать контекст OpenGL. Проверьте драйвер видеокарты.");
        return EGL_FALSE;
    }
    auto si = (PFNWGLSWAPINTERVALEXTPROC)glGet("wglSwapIntervalEXT");
    if (si) si(getenv("HR_NOVSYNC") ? 0 : 1);
    return EGL_TRUE;
}
EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint what, EGLint* v) {
    RECT r; GetClientRect(gWnd, &r);
    *v = what == EGL_WIDTH ? std::max<LONG>(1, r.right - r.left) : std::max<LONG>(1, r.bottom - r.top);
    return EGL_TRUE;
}
HDC pcDC() { return gDC; }
HGLRC pcRC() { return gRC; }
void pcClientSize(int& w, int& h) { RECT r; GetClientRect(gWnd, &r); w = r.right - r.left; h = r.bottom - r.top; }
void pcSwap() { if (!gShotName.empty()) { saveShot(gShotName); gShotName.clear(); } SwapBuffers(gDC); }
void pcSetVsync(int on) {
    typedef BOOL (WINAPI* SI)(int); auto si = (SI)glGet("wglSwapIntervalEXT");
    LOGI("VSync: requested=%d applied=%s",on,si && si(on) ? "yes" : "no");
}
EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface s) {
    if (getenv("HR_SMOKE") && gApp.destroyRequested) gShotName = "smoke";
    if (!gShotName.empty()) { saveShot(gShotName); gShotName.clear(); }
    SwapBuffers((HDC)s);
    return EGL_TRUE;
}
EGLBoolean eglDestroyContext(EGLDisplay, EGLContext c) { wglDeleteContext((HGLRC)c); gRC = nullptr; return EGL_TRUE; }
EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface s) { ReleaseDC(gWnd, (HDC)s); gDC = nullptr; return EGL_TRUE; }
EGLBoolean eglTerminate(EGLDisplay) { return EGL_TRUE; }
EGLDisplay eglGetCurrentDisplay() { return (EGLDisplay)1; }
EGLint eglGetError() { return 0x3000; }

#define X(n, T) T pc_##n = nullptr;
#include "gl_funcs.inc"
#undef X
void pcLoadGL(void* (*get)(const char*)) {
#define X(n, T) pc_##n = (T)get(#n);
#include "gl_funcs.inc"
#undef X
}

// ---------------- AAudio поверх WASAPI ----------------
struct AAudioStreamBuilder { AAudioStream_dataCallback cb = nullptr; AAudioStream_errorCallback ecb = nullptr; void* user = nullptr; void* euser = nullptr; };
struct AAudioStream {
    AAudioStream_dataCallback cb; AAudioStream_errorCallback ecb; void* user; void* euser;
    IAudioClient* client = nullptr; IAudioRenderClient* render = nullptr; HANDLE ev = nullptr;
    UINT32 frames = 0; int rate = 48000, ch = 2;
    std::thread th; std::atomic<bool> quit{false}, running{false};
};
aaudio_result_t AAudio_createStreamBuilder(AAudioStreamBuilder** b) { *b = new AAudioStreamBuilder(); return AAUDIO_OK; }
void AAudioStreamBuilder_setFormat(AAudioStreamBuilder*, aaudio_format_t) {}
void AAudioStreamBuilder_setChannelCount(AAudioStreamBuilder*, int32_t) {}
void AAudioStreamBuilder_setPerformanceMode(AAudioStreamBuilder*, int32_t) {}
void AAudioStreamBuilder_setSharingMode(AAudioStreamBuilder*, int32_t) {}
void AAudioStreamBuilder_setDataCallback(AAudioStreamBuilder* b, AAudioStream_dataCallback cb, void* u) { b->cb = cb; b->user = u; }
void AAudioStreamBuilder_setErrorCallback(AAudioStreamBuilder* b, AAudioStream_errorCallback cb, void* u) { b->ecb = cb; b->euser = u; }
aaudio_result_t AAudioStreamBuilder_delete(AAudioStreamBuilder* b) { delete b; return AAUDIO_OK; }

static const CLSID kMMDeviceEnumerator = __uuidof(MMDeviceEnumerator);
aaudio_result_t AAudioStreamBuilder_openStream(AAudioStreamBuilder* b, AAudioStream** out) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IMMDeviceEnumerator* en = nullptr; IMMDevice* dev = nullptr; IAudioClient* cl = nullptr;
    if (FAILED(CoCreateInstance(kMMDeviceEnumerator, nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&en))) return -1;
    HRESULT hr = en->GetDefaultAudioEndpoint(eRender, eConsole, &dev);
    en->Release();
    if (FAILED(hr)) { LOGI("audio: нет устройства вывода"); return -1; }
    hr = dev->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void**)&cl);
    dev->Release();
    if (FAILED(hr)) return -1;
    WAVEFORMATEX* mix = nullptr; cl->GetMixFormat(&mix);
    int rate = mix ? (int)mix->nSamplesPerSec : 48000;
    if (mix) CoTaskMemFree(mix);
    WAVEFORMATEXTENSIBLE f{};
    f.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE; f.Format.nChannels = 2; f.Format.nSamplesPerSec = rate;
    f.Format.wBitsPerSample = 32; f.Format.nBlockAlign = 8; f.Format.nAvgBytesPerSec = rate * 8; f.Format.cbSize = 22;
    f.Samples.wValidBitsPerSample = 32; f.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
    f.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
    hr = cl->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
                        300000, 0, (WAVEFORMATEX*)&f, nullptr);   // 30 мс
    if (FAILED(hr)) { LOGI("audio: Initialize %08lx", (unsigned long)hr); cl->Release(); return -1; }
    AAudioStream* s = new AAudioStream();
    s->cb = b->cb; s->ecb = b->ecb; s->user = b->user; s->euser = b->euser; s->client = cl; s->rate = rate;
    s->ev = CreateEvent(nullptr, FALSE, FALSE, nullptr);
    cl->SetEventHandle(s->ev);
    cl->GetBufferSize(&s->frames);
    cl->GetService(__uuidof(IAudioRenderClient), (void**)&s->render);
    // поток вывода: по событию WASAPI добирает буфер колбэком микшера
    s->th = std::thread([s] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        DWORD task = 0; HANDLE avrt = nullptr;
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
        while (!s->quit) {
            WaitForSingleObject(s->ev, 100);
            if (!s->running || s->quit) continue;
            UINT32 pad = 0;
            HRESULT hr = s->client->GetCurrentPadding(&pad);
            if (FAILED(hr)) { if (s->ecb) s->ecb(s, s->euser, AAUDIO_ERROR_DISCONNECTED); s->running = false; continue; }
            UINT32 n = s->frames - pad;
            if (!n) continue;
            BYTE* d = nullptr;
            if (FAILED(s->render->GetBuffer(n, &d))) continue;
            if (s->cb) s->cb(s, s->user, d, (int32_t)n); else memset(d, 0, n * 8);
            s->render->ReleaseBuffer(n, 0);
        }
        (void)task; (void)avrt;
    });
    *out = s;
    return AAUDIO_OK;
}
int32_t AAudioStream_getSampleRate(AAudioStream* s) { return s->rate; }
int32_t AAudioStream_getBufferSizeInFrames(AAudioStream* s) { return (int32_t)s->frames; }
aaudio_result_t AAudioStream_requestStart(AAudioStream* s) { s->running = true; s->client->Start(); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestPause(AAudioStream* s) { s->running = false; s->client->Stop(); return AAUDIO_OK; }
aaudio_result_t AAudioStream_requestStop(AAudioStream* s) { s->running = false; s->client->Stop(); return AAUDIO_OK; }
aaudio_result_t AAudioStream_close(AAudioStream* s) {
    s->quit = true; SetEvent(s->ev);
    if (s->th.joinable()) s->th.join();
    if (s->render) s->render->Release();
    if (s->client) s->client->Release();
    CloseHandle(s->ev);
    delete s;
    return AAUDIO_OK;
}

// ---------------- запуск ----------------
static std::string findUp(const std::string& from, const char* rel, bool dir) {
    std::string d = from;
    for (int i = 0; i < 6; i++) {
        std::string p = d + "\\" + rel;
        if (dir ? dirExists(p) : fileExists(p)) return d;
        std::string up = parentDir(d);
        if (up == d) break;
        d = up;
    }
    return "";
}

void platformMessage(const char* title, const char* text) {   // окно сообщения (UTF-8)
    auto w = [](const char* u) { int n = MultiByteToWideChar(CP_UTF8, 0, u, -1, nullptr, 0); std::wstring r(n, 0); MultiByteToWideChar(CP_UTF8, 0, u, -1, &r[0], n); return r; };
    MessageBoxW(nullptr, w(text).c_str(), w(title).c_str(), MB_OK | MB_ICONINFORMATION);
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE, LPSTR, int) {
    SetProcessDPIAware();
    timeBeginPeriod(1);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, MAX_PATH);
    gExeDir = parentDir(exe);
    bool windowed = false;
    int argc = 0; LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; i++) {
        char a[1024]; WideCharToMultiByte(CP_UTF8, 0, argv[i], -1, a, sizeof a, nullptr, nullptr);
        if (!strcmp(a, "-window") || !strcmp(a, "--window")) windowed = true;
        else if (!strcmp(a, "-vr") || !strcmp(a, "--vr")) vrConfigure(1);
        else if (!strcmp(a, "-vremu")) vrConfigure(2);
        else if ((!strcmp(a, "-data") || !strcmp(a, "--data")) && i + 1 < argc) { WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, a, sizeof a, nullptr, nullptr); gDataDir = a; }
        else if (!strcmp(a, "-console")) { AllocConsole(); freopen("CONOUT$", "w", stdout); }
        // параметры для разработки (-help): -novid, +map <папка уровня>, -god, -noclip, -pos x,y,z,yaw
        else if (!strcmp(a, "-novid")) _putenv_s("HR_NOVID", "1");
        else if (!strcmp(a, "-help") || !strcmp(a, "--help") || !strcmp(a, "-?") || !strcmp(a, "/?")) _putenv_s("HR_HELP", "1");
        else if (!strcmp(a, "-god")) _putenv_s("HR_GOD", "1");
        else if (!strcmp(a, "-noclip")) _putenv_s("HR_FLY", "0");
        else if ((!strcmp(a, "+map") || !strcmp(a, "-map")) && i + 1 < argc) { WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, a, sizeof a, nullptr, nullptr); _putenv_s("HR_MAP", a); _putenv_s("HR_NOVID", "1"); }
        else if (!strcmp(a, "-pos") && i + 1 < argc) { WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, a, sizeof a, nullptr, nullptr); _putenv_s("HR_TPPOS", a); }
    }
    // данные игры: папка с pc_arch_*.bin (рядом с exe или выше — HRMOD_port лежит в папке Hard Reset Redux)
    if (gDataDir.empty()) gDataDir = findUp(gExeDir, "pc_arch_level2.bin", false);
    gAssetDir = gExeDir + "\\assets";
    if (!dirExists(gAssetDir)) { std::string p = findUp(gExeDir, "app\\src\\main\\assets", true); if (!p.empty()) gAssetDir = p + "\\app\\src\\main\\assets"; }
    gSaveDir = gExeDir + "\\save";
    _mkdir(gSaveDir.c_str());
    gLog = fopen((gExeDir + "\\hrpc.log").c_str(), "w");
    SYSTEMTIME now{}; GetLocalTime(&now);
    char logName[112];
    snprintf(logName,sizeof logName,"\\run_%04d%02d%02d_%02d%02d%02d_%lu.log",
        now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,GetCurrentProcessId());
    runStart = GetTickCount64();
    runLog = fopen((gSaveDir + logName).c_str(),"wb");
    LOGI("HR Redux PC: данные %s, assets %s", gDataDir.c_str(), gAssetDir.c_str());
    if (gDataDir.empty()) {
        MessageBoxW(nullptr, L"Не найдены файлы игры (pc_arch_*.bin).\nПоложите папку с DimoboxHRRedux.exe внутрь папки Hard Reset Redux или запустите с ключом -data <папка игры>.",
                    L"Dimobox HR Redux", MB_ICONERROR);
        return 1;
    }

    WNDCLASSEXW wc{sizeof wc};
    wc.style = CS_OWNDC; wc.lpfnWndProc = wndProc; wc.hInstance = inst;
    gHrCursor = LoadCursorW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(2)); LOGI("cursor: HR %s", gHrCursor ? "ok" : "нет"); if (!gHrCursor) gHrCursor = LoadCursor(nullptr, IDC_ARROW); wc.hCursor = gHrCursor; wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(1)); wc.lpszClassName = L"HRReduxPC";
    RegisterClassExW(&wc);
    RECT r{0, 0, 1600, 900};
    if (getenv("HR_SMOKE") && getenv("HR_TEST_SIZE")) {
        int width=0,height=0;
        if (sscanf(getenv("HR_TEST_SIZE"),"%dx%d",&width,&height)==2 && width>=480 && width<=4096 && height>=320 && height<=2400) {
            r.right=width; r.bottom=height;
        }
    }
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    gWnd = CreateWindowExW(0, wc.lpszClassName, L"Dimobox HR Redux", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);
    gFullscreen = false;
    if (!windowed && !getenv("HR_SMOKE")) setFullscreen(true);
    if (!getenv("HR_SMOKE")) ShowWindow(gWnd, SW_SHOW);
    UpdateWindow(gWnd);
    RAWINPUTDEVICE rid[3] = {{0x01, 0x02, 0, gWnd},    // мышь: сырые смещения для обзора
                             {0x01, 0x05, 0, gWnd},    // геймпады HID (DualShock 4 / DualSense)
                             {0x01, 0x04, 0, gWnd}};   // джойстики
    RegisterRawInputDevices(rid, 3, sizeof rid[0]);

    static std::string sData = gDataDir, sSave = gSaveDir;
    gAct.vm = &gVm; gAct.clazz = (jobject)1;
    gAct.externalDataPath = sData.c_str(); gAct.internalDataPath = sSave.c_str();
    gAct.assetManager = (AAssetManager*)1;
    gApp.activity = &gAct; gApp.window = (ANativeWindow*)gWnd;
    QueryPerformanceFrequency(&gFreq); QueryPerformanceCounter(&gT0);
    loadScript();
    pushCmd(APP_CMD_START); pushCmd(APP_CMD_RESUME); pushCmd(APP_CMD_INIT_WINDOW);
    android_main(&gApp);
    ClipCursor(nullptr);
    DestroyWindow(gWnd);
    if (runLog) fclose(runLog);
    if (gLog) fclose(gLog);
    timeEndPeriod(1);
    return 0;
}

int gettid() { return (int)GetCurrentThreadId(); }
int setpriority(int, int, int prio) { SetThreadPriority(GetCurrentThread(), prio > 0 ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_NORMAL); return 0; }
