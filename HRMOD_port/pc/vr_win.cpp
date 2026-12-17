// Dimobox HR Redux — VR на ПК: OpenXR (Quest Link / SteamVR / любой рантайм) и эмуляция шлема для автотестов.
// Автор: dimobox
#include <windows.h>
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_OPENGL
#include <GLES3/gl32.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <android/log.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>
#include "vr.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRVR", __VA_ARGS__)

HDC pcDC(); HGLRC pcRC(); void pcClientSize(int& w, int& h); void pcSwap(); void pcSetVsync(int on);

static int gMode = 0;        // 0 — нет, 1 — OpenXR, 2 — эмуляция
static bool gReady = false;  // сессия идёт (или эмуляция)

void vrConfigure(int mode) { gMode = mode; }

// ---------------- общие кадровые буферы глаз ----------------
struct EyeFb { GLuint fbo = 0, depth = 0, color = 0; };
static int gEyeW = 0, gEyeH = 0;
static GLuint makeDepth(int w, int h) {
    GLuint d; glGenRenderbuffers(1, &d); glBindRenderbuffer(GL_RENDERBUFFER, d);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h); return d;
}
static int gCurEye[2] = {0, 0};
static void mirror(GLuint fbo) {   // левый глаз — в окно (с сохранением пропорций)
    int W, H; pcClientSize(W, H);
    if (W <= 0 || H <= 0) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, W, H); glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    // квадратный глаз — по высоте окна; срезаем верх/низ, чтобы заполнить ширину
    float ew = (float)gEyeW, eh = (float)gEyeH, k = std::max(W / ew, H / eh);
    int sw = (int)(W / k), sh = (int)(H / k), sx = (gEyeW - sw) / 2, sy = (gEyeH - sh) / 2;
    glBlitFramebuffer(sx, sy, sx + sw, sy + sh, 0, 0, W, H, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// ---------------- эмуляция шлема ----------------
// голова и руки задаются командами автотеста (vr ...), по умолчанию — стоя, руки перед собой
struct Emu {
    float head[3] = {0, 1.70f, 0}, hy = 0, hp = 0;           // рыскание/тангаж головы, рад (yaw > 0 — влево)
    float hand[2][3] = {{-0.20f, 1.25f, -0.38f}, {0.20f, 1.25f, -0.38f}};
    float hyaw[2] = {0, 0}, hpit[2] = {0, 0}, hroll[2] = {0, 0};
    VrHand in[2];
    float prev[2][3] = {{0, 0, 0}, {0, 0, 0}};
    EyeFb eye[2];
} gEmu;
static void quatYPR(float yaw, float pitch, float roll, float* q) {   // OpenXR: yaw вокруг +Y, pitch вокруг +X, roll вокруг -Z
    float cy = cosf(yaw / 2), sy = sinf(yaw / 2), cp = cosf(pitch / 2), sp = sinf(pitch / 2), cr = cosf(roll / 2), sr = sinf(-roll / 2);
    // q = qy * qp * qr
    float qy[4] = {0, sy, 0, cy}, qp[4] = {sp, 0, 0, cp}, qr[4] = {0, 0, sr, cr};
    auto mul = [](const float* a, const float* b, float* o) {
        o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
        o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
        o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
        o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    };
    float t[4]; mul(qy, qp, t); mul(t, qr, q);
}
bool vrEmuCmd(const std::vector<std::string>& a) {   // vr head x y z yaw pitch | vr hand L|R x y z yaw pitch roll | vr in L|R поле значение
    auto f = [&](size_t i) { return i < a.size() ? (float)atof(a[i].c_str()) : 0.f; };
    const float D = 3.14159265f / 180.f;
    if (a.empty()) return false;
    if (a[0] == "head") { gEmu.head[0] = f(1); gEmu.head[1] = f(2); gEmu.head[2] = f(3); gEmu.hy = f(4) * D; gEmu.hp = f(5) * D; return true; }
    int h = a.size() > 1 && (a[1] == "L" || a[1] == "l") ? 0 : 1;
    if (a[0] == "hand") { for (int k = 0; k < 3; k++) gEmu.hand[h][k] = f(2 + k); gEmu.hyaw[h] = f(5) * D; gEmu.hpit[h] = f(6) * D; gEmu.hroll[h] = f(7) * D; return true; }
    if (a[0] == "in" && a.size() >= 4) {
        VrHand& v = gEmu.in[h]; const std::string& n = a[2]; float x = f(3);
        if (n == "trigger") v.trigger = x; else if (n == "squeeze") v.squeeze = x; else if (n == "sx") v.sx = x; else if (n == "sy") v.sy = x;
        else if (n == "click") v.click = x > 0.5f; else if (n == "b1") v.b1 = x > 0.5f; else if (n == "b2") v.b2 = x > 0.5f;
        else if (n == "menu") v.menu = x > 0.5f; else if (n == "thumb") v.thumbTouch = x > 0.5f; else if (n == "idx") v.idxTouch = x > 0.5f;
        return true;
    }
    return false;
}
static bool emuBegin(VrFrame& f) {
    if (!gEyeW) {
        gEyeW = gEyeH = 1200;
        for (auto& e : gEmu.eye) {
            glGenTextures(1, &e.color); glBindTexture(GL_TEXTURE_2D, e.color);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, gEyeW, gEyeH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            e.depth = makeDepth(gEyeW, gEyeH);
            glGenFramebuffers(1, &e.fbo); glBindFramebuffer(GL_FRAMEBUFFER, e.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, e.color, 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, e.depth);
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        LOGI("vr: эмуляция шлема %dx%d", gEyeW, gEyeH);
    }
    f.w = gEyeW; f.h = gEyeH; f.render = true;
    f.head.ok = true; memcpy(f.head.p, gEmu.head, 12); quatYPR(gEmu.hy, gEmu.hp, 0, f.head.q);
    for (int e = 0; e < 2; e++) {   // глаза: ±3.2 см по оси «вправо» головы
        f.eye[e] = f.head;
        float rx = cosf(gEmu.hy), rz = -sinf(gEmu.hy), o = e ? 0.032f : -0.032f;
        f.eye[e].p[0] += rx * o; f.eye[e].p[2] += rz * o;
        float t = tanf(50.f * 3.14159f / 180.f);
        f.fov[e][0] = -atanf(t); f.fov[e][1] = atanf(t); f.fov[e][2] = atanf(t); f.fov[e][3] = -atanf(t);
    }
    for (int h = 0; h < 2; h++) {
        VrHand& v = f.hand[h]; v = gEmu.in[h];
        v.grip.ok = v.aim.ok = true;
        memcpy(v.grip.p, gEmu.hand[h], 12);
        quatYPR(gEmu.hyaw[h], gEmu.hpit[h], gEmu.hroll[h], v.aim.q);
        // grip наклонён к aim примерно на 40° (как у Touch): рукоять смотрит вперёд-вниз
        quatYPR(gEmu.hyaw[h], gEmu.hpit[h] + 0.7f, gEmu.hroll[h], v.grip.q);
        memcpy(v.aim.p, v.grip.p, 12);
        for (int k = 0; k < 3; k++) { v.vel[k] = (gEmu.hand[h][k] - gEmu.prev[h][k]) * 72.f; gEmu.prev[h][k] = gEmu.hand[h][k]; }
    }
    gCurEye[0] = gEmu.eye[0].fbo; gCurEye[1] = gEmu.eye[1].fbo;
    return true;
}

// ---------------- OpenXR ----------------
static XrInstance gInst = XR_NULL_HANDLE;
static XrSystemId gSys = XR_NULL_SYSTEM_ID;
static XrSession gSess = XR_NULL_HANDLE;
static XrSpace gStage = XR_NULL_HANDLE, gViewSp = XR_NULL_HANDLE;
static XrSessionState gState = XR_SESSION_STATE_UNKNOWN;
static bool gRunning = false;
struct XrEye { XrSwapchain sc = XR_NULL_HANDLE; std::vector<XrSwapchainImageOpenGLKHR> img; std::vector<GLuint> fbo; GLuint depth = 0; uint32_t cur = 0; };
static XrEye gXe[2];
static XrView gViews[2] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
static XrFrameState gFs{XR_TYPE_FRAME_STATE};
static bool gFrameOpen = false;
static XrActionSet gSet = XR_NULL_HANDLE;
static XrAction aGrip, aAim, aTrig, aSqz, aStick, aClick, aB1, aB2, aMenu, aThumbT, aIdxT, aHap;
static XrPath gHandPath[2];
static XrSpace gGripSp[2], gAimSp[2];

static bool xok(XrResult r, const char* what) {
    if (XR_SUCCEEDED(r)) return true;
    char s[XR_MAX_RESULT_STRING_SIZE] = "?";
    if (gInst) xrResultToString(gInst, r, s);
    LOGI("vr: %s — %s (%d)", what, s, (int)r);
    return false;
}
static XrPath path(const char* s) { XrPath p = XR_NULL_PATH; xrStringToPath(gInst, s, &p); return p; }
static XrAction mkAction(const char* name, const char* loc, XrActionType t) {
    XrActionCreateInfo ci{XR_TYPE_ACTION_CREATE_INFO};
    strcpy(ci.actionName, name); strcpy(ci.localizedActionName, loc); ci.actionType = t;
    ci.countSubactionPaths = 2; ci.subactionPaths = gHandPath;
    XrAction a = XR_NULL_HANDLE; xok(xrCreateAction(gSet, &ci, &a), name); return a;
}
static void suggest(const char* profile, std::vector<std::pair<XrAction, std::string>> b) {
    std::vector<XrActionSuggestedBinding> v;
    for (auto& x : b) { XrPath p = path(x.second.c_str()); if (p != XR_NULL_PATH) v.push_back({x.first, p}); }
    XrInteractionProfileSuggestedBinding sb{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
    sb.interactionProfile = path(profile); sb.suggestedBindings = v.data(); sb.countSuggestedBindings = (uint32_t)v.size();
    xok(xrSuggestInteractionProfileBindings(gInst, &sb), profile);
}
static bool xrInitAll() {
    const char* ext[] = {XR_KHR_OPENGL_ENABLE_EXTENSION_NAME};
    XrInstanceCreateInfo ici{XR_TYPE_INSTANCE_CREATE_INFO};
    strcpy(ici.applicationInfo.applicationName, "Dimobox HR Redux");
    strcpy(ici.applicationInfo.engineName, "dimobox");
    ici.applicationInfo.apiVersion = XR_MAKE_VERSION(1, 0, 0);
    ici.enabledExtensionCount = 1; ici.enabledExtensionNames = ext;
    if (!xok(xrCreateInstance(&ici, &gInst), "xrCreateInstance")) return false;
    XrInstanceProperties ip{XR_TYPE_INSTANCE_PROPERTIES}; xrGetInstanceProperties(gInst, &ip);
    LOGI("vr: рантайм %s %u.%u.%u", ip.runtimeName, XR_VERSION_MAJOR(ip.runtimeVersion), XR_VERSION_MINOR(ip.runtimeVersion), XR_VERSION_PATCH(ip.runtimeVersion));
    XrSystemGetInfo sgi{XR_TYPE_SYSTEM_GET_INFO}; sgi.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    if (!xok(xrGetSystem(gInst, &sgi, &gSys), "xrGetSystem (шлем не подключён?)")) return false;
    PFN_xrGetOpenGLGraphicsRequirementsKHR req = nullptr;
    xrGetInstanceProcAddr(gInst, "xrGetOpenGLGraphicsRequirementsKHR", (PFN_xrVoidFunction*)&req);
    XrGraphicsRequirementsOpenGLKHR gr{XR_TYPE_GRAPHICS_REQUIREMENTS_OPENGL_KHR};
    if (req) req(gInst, gSys, &gr);
    XrGraphicsBindingOpenGLWin32KHR gb{XR_TYPE_GRAPHICS_BINDING_OPENGL_WIN32_KHR};
    gb.hDC = pcDC(); gb.hGLRC = pcRC();
    XrSessionCreateInfo sci{XR_TYPE_SESSION_CREATE_INFO}; sci.next = &gb; sci.systemId = gSys;
    if (!xok(xrCreateSession(gInst, &sci, &gSess), "xrCreateSession")) return false;
    XrReferenceSpaceCreateInfo rs{XR_TYPE_REFERENCE_SPACE_CREATE_INFO}; rs.poseInReferenceSpace.orientation.w = 1;
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
    if (!XR_SUCCEEDED(xrCreateReferenceSpace(gSess, &rs, &gStage))) {   // без границ комнаты — LOCAL, пол ниже на рост
        rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL_FLOOR_EXT;
        if (!XR_SUCCEEDED(xrCreateReferenceSpace(gSess, &rs, &gStage))) { rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL; rs.poseInReferenceSpace.position.y = -1.65f; xrCreateReferenceSpace(gSess, &rs, &gStage); }
    }
    rs.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW; rs.poseInReferenceSpace.position.y = 0; xrCreateReferenceSpace(gSess, &rs, &gViewSp);
    // изображения глаз
    uint32_t nv = 0; XrViewConfigurationView vcv[2] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
    xrEnumerateViewConfigurationViews(gInst, gSys, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, 2, &nv, vcv);
    gEyeW = (int)vcv[0].recommendedImageRectWidth; gEyeH = (int)vcv[0].recommendedImageRectHeight;
    uint32_t nf = 0; xrEnumerateSwapchainFormats(gSess, 0, &nf, nullptr);
    std::vector<int64_t> fm(nf); xrEnumerateSwapchainFormats(gSess, nf, &nf, fm.data());
    int64_t fmt = fm.empty() ? GL_RGBA8 : fm[0];
    for (int64_t x : fm) if (x == GL_SRGB8_ALPHA8) { fmt = x; break; }   // цвета игры уже в гамме: sRGB-буфер без преобразования
    for (int e = 0; e < 2; e++) {
        XrSwapchainCreateInfo sc{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        sc.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
        sc.format = fmt; sc.sampleCount = 1; sc.width = gEyeW; sc.height = gEyeH; sc.faceCount = 1; sc.arraySize = 1; sc.mipCount = 1;
        if (!xok(xrCreateSwapchain(gSess, &sc, &gXe[e].sc), "xrCreateSwapchain")) return false;
        uint32_t ni = 0; xrEnumerateSwapchainImages(gXe[e].sc, 0, &ni, nullptr);
        gXe[e].img.assign(ni, {XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_KHR});
        xrEnumerateSwapchainImages(gXe[e].sc, ni, &ni, (XrSwapchainImageBaseHeader*)gXe[e].img.data());
        gXe[e].depth = makeDepth(gEyeW, gEyeH);
        for (auto& im : gXe[e].img) {
            GLuint fb; glGenFramebuffers(1, &fb); glBindFramebuffer(GL_FRAMEBUFFER, fb);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, im.image, 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, gXe[e].depth);
            gXe[e].fbo.push_back(fb);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    LOGI("vr: глаз %dx%d, формат %lld", gEyeW, gEyeH, (long long)fmt);
    // действия: обе руки, профиль Touch (Quest 2) + Index/Vive/простой
    XrActionSetCreateInfo as{XR_TYPE_ACTION_SET_CREATE_INFO}; strcpy(as.actionSetName, "gameplay"); strcpy(as.localizedActionSetName, "Gameplay");
    xok(xrCreateActionSet(gInst, &as, &gSet), "xrCreateActionSet");
    gHandPath[0] = path("/user/hand/left"); gHandPath[1] = path("/user/hand/right");
    aGrip = mkAction("grip_pose", "Grip", XR_ACTION_TYPE_POSE_INPUT); aAim = mkAction("aim_pose", "Aim", XR_ACTION_TYPE_POSE_INPUT);
    aTrig = mkAction("trigger", "Trigger", XR_ACTION_TYPE_FLOAT_INPUT); aSqz = mkAction("squeeze", "Squeeze", XR_ACTION_TYPE_FLOAT_INPUT);
    aStick = mkAction("stick", "Stick", XR_ACTION_TYPE_VECTOR2F_INPUT); aClick = mkAction("stick_click", "Stick click", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aB1 = mkAction("button1", "A / X", XR_ACTION_TYPE_BOOLEAN_INPUT); aB2 = mkAction("button2", "B / Y", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aMenu = mkAction("menu", "Menu", XR_ACTION_TYPE_BOOLEAN_INPUT); aThumbT = mkAction("thumb_touch", "Thumb touch", XR_ACTION_TYPE_BOOLEAN_INPUT);
    aIdxT = mkAction("index_touch", "Index touch", XR_ACTION_TYPE_BOOLEAN_INPUT); aHap = mkAction("haptic", "Haptic", XR_ACTION_TYPE_VIBRATION_OUTPUT);
    const char* H[2] = {"/user/hand/left", "/user/hand/right"};
    std::vector<std::pair<XrAction, std::string>> touch, index, vive, simple;
    for (int h = 0; h < 2; h++) {
        std::string p = H[h];
        touch.push_back({aGrip, p + "/input/grip/pose"}); touch.push_back({aAim, p + "/input/aim/pose"});
        touch.push_back({aTrig, p + "/input/trigger/value"}); touch.push_back({aSqz, p + "/input/squeeze/value"});
        touch.push_back({aStick, p + "/input/thumbstick"}); touch.push_back({aClick, p + "/input/thumbstick/click"});
        touch.push_back({aB1, p + (h ? "/input/a/click" : "/input/x/click")}); touch.push_back({aB2, p + (h ? "/input/b/click" : "/input/y/click")});
        touch.push_back({aThumbT, p + "/input/thumbrest/touch"}); touch.push_back({aThumbT, p + "/input/thumbstick/touch"});
        touch.push_back({aThumbT, p + (h ? "/input/a/touch" : "/input/x/touch")}); touch.push_back({aThumbT, p + (h ? "/input/b/touch" : "/input/y/touch")});
        touch.push_back({aIdxT, p + "/input/trigger/touch"}); touch.push_back({aHap, p + "/output/haptic"});
        if (!h) touch.push_back({aMenu, p + "/input/menu/click"});
        index.push_back({aGrip, p + "/input/grip/pose"}); index.push_back({aAim, p + "/input/aim/pose"});
        index.push_back({aTrig, p + "/input/trigger/value"}); index.push_back({aSqz, p + "/input/squeeze/value"});
        index.push_back({aStick, p + "/input/thumbstick"}); index.push_back({aClick, p + "/input/thumbstick/click"});
        index.push_back({aB1, p + "/input/a/click"}); index.push_back({aB2, p + "/input/b/click"});
        index.push_back({aThumbT, p + "/input/thumbstick/touch"}); index.push_back({aIdxT, p + "/input/trigger/touch"});
        index.push_back({aHap, p + "/output/haptic"});
        vive.push_back({aGrip, p + "/input/grip/pose"}); vive.push_back({aAim, p + "/input/aim/pose"});
        vive.push_back({aTrig, p + "/input/trigger/value"}); vive.push_back({aSqz, p + "/input/squeeze/click"});
        vive.push_back({aStick, p + "/input/trackpad"}); vive.push_back({aClick, p + "/input/trackpad/click"});
        vive.push_back({aMenu, p + "/input/menu/click"}); vive.push_back({aHap, p + "/output/haptic"});
        simple.push_back({aGrip, p + "/input/grip/pose"}); simple.push_back({aAim, p + "/input/aim/pose"});
        simple.push_back({aTrig, p + "/input/select/click"}); simple.push_back({aMenu, p + "/input/menu/click"}); simple.push_back({aHap, p + "/output/haptic"});
    }
    suggest("/interaction_profiles/oculus/touch_controller", touch);
    suggest("/interaction_profiles/valve/index_controller", index);
    suggest("/interaction_profiles/htc/vive_controller", vive);
    suggest("/interaction_profiles/khr/simple_controller", simple);
    for (int h = 0; h < 2; h++) {
        XrActionSpaceCreateInfo sp{XR_TYPE_ACTION_SPACE_CREATE_INFO}; sp.subactionPath = gHandPath[h]; sp.poseInActionSpace.orientation.w = 1;
        sp.action = aGrip; xrCreateActionSpace(gSess, &sp, &gGripSp[h]);
        sp.action = aAim; xrCreateActionSpace(gSess, &sp, &gAimSp[h]);
    }
    XrSessionActionSetsAttachInfo at{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO}; at.countActionSets = 1; at.actionSets = &gSet;
    xok(xrAttachSessionActionSets(gSess, &at), "xrAttachSessionActionSets");
    return true;
}
static void pollEvents() {
    XrEventDataBuffer ev{XR_TYPE_EVENT_DATA_BUFFER};
    while (xrPollEvent(gInst, &ev) == XR_SUCCESS) {
        if (ev.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
            auto& e = *(XrEventDataSessionStateChanged*)&ev;
            gState = e.state;
            LOGI("vr: состояние сессии %d", (int)gState);
            if (gState == XR_SESSION_STATE_READY) {
                XrSessionBeginInfo bi{XR_TYPE_SESSION_BEGIN_INFO}; bi.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                gRunning = xok(xrBeginSession(gSess, &bi), "xrBeginSession");
            } else if (gState == XR_SESSION_STATE_STOPPING) { xrEndSession(gSess); gRunning = false; }
            else if (gState == XR_SESSION_STATE_EXITING || gState == XR_SESSION_STATE_LOSS_PENDING) { gRunning = false; gReady = false; }
        }
        ev = {XR_TYPE_EVENT_DATA_BUFFER};
    }
}
static void toPose(const XrPosef& p, VrPose& o) {
    o.p[0] = p.position.x; o.p[1] = p.position.y; o.p[2] = p.position.z;
    o.q[0] = p.orientation.x; o.q[1] = p.orientation.y; o.q[2] = p.orientation.z; o.q[3] = p.orientation.w; o.ok = true;
}
static bool xrBeginF(VrFrame& f) {
    pollEvents();
    if (!gRunning) { Sleep(10); return false; }
    XrFrameWaitInfo wi{XR_TYPE_FRAME_WAIT_INFO}; gFs = {XR_TYPE_FRAME_STATE};
    if (!xok(xrWaitFrame(gSess, &wi, &gFs), "xrWaitFrame")) return false;
    XrFrameBeginInfo bi{XR_TYPE_FRAME_BEGIN_INFO};
    if (!xok(xrBeginFrame(gSess, &bi), "xrBeginFrame")) return false;
    gFrameOpen = true;
    f.render = gFs.shouldRender; f.w = gEyeW; f.h = gEyeH;
    XrViewLocateInfo li{XR_TYPE_VIEW_LOCATE_INFO}; li.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
    li.displayTime = gFs.predictedDisplayTime; li.space = gStage;
    XrViewState vs{XR_TYPE_VIEW_STATE}; uint32_t nv = 0;
    xrLocateViews(gSess, &li, &vs, 2, &nv, gViews);
    for (int e = 0; e < 2; e++) {
        toPose(gViews[e].pose, f.eye[e]);
        f.fov[e][0] = gViews[e].fov.angleLeft; f.fov[e][1] = gViews[e].fov.angleRight; f.fov[e][2] = gViews[e].fov.angleUp; f.fov[e][3] = gViews[e].fov.angleDown;
    }
    XrSpaceLocation sl{XR_TYPE_SPACE_LOCATION};
    if (XR_SUCCEEDED(xrLocateSpace(gViewSp, gStage, gFs.predictedDisplayTime, &sl)) && (sl.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) toPose(sl.pose, f.head);
    XrActiveActionSet aas{gSet, XR_NULL_PATH};
    XrActionsSyncInfo si{XR_TYPE_ACTIONS_SYNC_INFO}; si.countActiveActionSets = 1; si.activeActionSets = &aas;
    xrSyncActions(gSess, &si);
    for (int h = 0; h < 2; h++) {
        VrHand& v = f.hand[h]; v = VrHand();
        XrSpaceVelocity vel{XR_TYPE_SPACE_VELOCITY};
        XrSpaceLocation g{XR_TYPE_SPACE_LOCATION}; g.next = &vel;
        if (XR_SUCCEEDED(xrLocateSpace(gGripSp[h], gStage, gFs.predictedDisplayTime, &g)) && (g.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) {
            toPose(g.pose, v.grip);
            if (vel.velocityFlags & XR_SPACE_VELOCITY_LINEAR_VALID_BIT) { v.vel[0] = vel.linearVelocity.x; v.vel[1] = vel.linearVelocity.y; v.vel[2] = vel.linearVelocity.z; }
        }
        XrSpaceLocation am{XR_TYPE_SPACE_LOCATION};
        if (XR_SUCCEEDED(xrLocateSpace(gAimSp[h], gStage, gFs.predictedDisplayTime, &am)) && (am.locationFlags & XR_SPACE_LOCATION_POSITION_VALID_BIT)) toPose(am.pose, v.aim);
        XrActionStateGetInfo gi{XR_TYPE_ACTION_STATE_GET_INFO}; gi.subactionPath = gHandPath[h];
        XrActionStateFloat fs{XR_TYPE_ACTION_STATE_FLOAT}; XrActionStateBoolean bs{XR_TYPE_ACTION_STATE_BOOLEAN}; XrActionStateVector2f v2{XR_TYPE_ACTION_STATE_VECTOR2F};
        gi.action = aTrig; if (XR_SUCCEEDED(xrGetActionStateFloat(gSess, &gi, &fs))) v.trigger = fs.currentState;
        gi.action = aSqz; if (XR_SUCCEEDED(xrGetActionStateFloat(gSess, &gi, &fs))) v.squeeze = fs.currentState;
        gi.action = aStick; if (XR_SUCCEEDED(xrGetActionStateVector2f(gSess, &gi, &v2))) { v.sx = v2.currentState.x; v.sy = v2.currentState.y; }
        auto B = [&](XrAction a) { gi.action = a; bs = {XR_TYPE_ACTION_STATE_BOOLEAN}; return XR_SUCCEEDED(xrGetActionStateBoolean(gSess, &gi, &bs)) && bs.currentState; };
        v.click = B(aClick); v.b1 = B(aB1); v.b2 = B(aB2); v.menu = B(aMenu); v.thumbTouch = B(aThumbT); v.idxTouch = B(aIdxT);
    }
    for (int e = 0; e < 2; e++) {
        XrSwapchainImageAcquireInfo ai{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        xrAcquireSwapchainImage(gXe[e].sc, &ai, &gXe[e].cur);
        XrSwapchainImageWaitInfo wi2{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO}; wi2.timeout = XR_INFINITE_DURATION;
        xrWaitSwapchainImage(gXe[e].sc, &wi2);
        gCurEye[e] = gXe[e].fbo[gXe[e].cur];
    }
    return true;
}
static void xrEndF() {
    if (!gFrameOpen) return;
    gFrameOpen = false;
    mirror(gCurEye[0]);
    for (int e = 0; e < 2; e++) { XrSwapchainImageReleaseInfo ri{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO}; xrReleaseSwapchainImage(gXe[e].sc, &ri); }
    XrCompositionLayerProjectionView pv[2];
    for (int e = 0; e < 2; e++) {
        pv[e] = {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW};
        pv[e].pose = gViews[e].pose; pv[e].fov = gViews[e].fov;
        pv[e].subImage.swapchain = gXe[e].sc; pv[e].subImage.imageRect = {{0, 0}, {gEyeW, gEyeH}};
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space = gStage; layer.viewCount = 2; layer.views = pv;
    const XrCompositionLayerBaseHeader* L[1] = {(XrCompositionLayerBaseHeader*)&layer};
    XrFrameEndInfo ei{XR_TYPE_FRAME_END_INFO}; ei.displayTime = gFs.predictedDisplayTime; ei.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
    ei.layerCount = gFs.shouldRender ? 1 : 0; ei.layers = L;
    xok(xrEndFrame(gSess, &ei), "xrEndFrame");
    pcSwap();
}

// ---------------- интерфейс vr.h ----------------
static bool gTried = false;
bool vrActive() {
    if (!gMode) return false;
    if (!gTried) {
        gTried = true;
        if (gMode == 1) {
            gReady = xrInitAll();
            if (!gReady) { LOGI("vr: OpenXR недоступен — обычный режим"); gMode = 0; return false; }
        } else gReady = true;
        pcSetVsync(0);   // темп задаёт шлем (xrWaitFrame), а не монитор
    }
    return gReady;
}
bool vrBegin(VrFrame& f) {
    if (!vrActive()) return false;
    return gMode == 2 ? emuBegin(f) : xrBeginF(f);
}
unsigned vrEyeFbo(int e) { return gCurEye[e & 1]; }
void vrEnd() {
    if (gMode == 2) { mirror(gCurEye[0]); pcSwap(); return; }
    xrEndF();
}
void vrHaptic(int hand, float amp, float sec) {
    if (gMode != 1 || !gRunning) return;
    XrHapticVibration v{XR_TYPE_HAPTIC_VIBRATION}; v.amplitude = std::max(0.f, std::min(1.f, amp));
    v.duration = (XrDuration)(sec * 1e9); v.frequency = XR_FREQUENCY_UNSPECIFIED;
    XrHapticActionInfo hi{XR_TYPE_HAPTIC_ACTION_INFO}; hi.action = aHap; hi.subactionPath = gHandPath[hand & 1];
    xrApplyHapticFeedback(gSess, &hi, (XrHapticBaseHeader*)&v);
}
void vrRecenter() {}   // поворот «вперёд» хранит vrplay (vrYaw)
