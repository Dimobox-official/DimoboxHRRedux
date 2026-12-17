#include <sys/system_properties.h>
// Dimobox HR Redux. Android reads the selected folder through read-only file descriptors.
#include <new>
#include <android_native_app_glue.h>
#include <android/log.h>
#include <android/window.h>
#include <EGL/egl.h>
#include <GLES3/gl32.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <deque>
#include <sstream>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "archive.h"
#include "level.h"
#include "collision.h"
#include "script.h"
#include "game.h"
#include "view_motion.h"
#include <cstdlib>
static float frandM() { return (float)std::rand() / (float)RAND_MAX; } // VR effects
#include "hud.h"
#include "audio.h"
#include "menu.h"
#include "loading.h"
#include "world.h"
#include "screens.h"
#include <set>
#include <cstdio>
#include <map>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

// ---------------- математика (матрицы по столбцам, как в GL) ----------------
static void mul(const float* a, const float* b, float* r) {
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + rr] * b[c * 4 + k];
            r[c * 4 + rr] = s;
        }
}
static void perspective(float fovy, float asp, float n, float f, float* m) {
    float t = 1.f / tanf(fovy / 2);
    memset(m, 0, 64);
    m[0] = t / asp; m[5] = t; m[10] = (f + n) / (n - f); m[11] = -1; m[14] = 2 * f * n / (n - f);
}
// мышь в захвате (MainActivity.nativeMouse, поток интерфейса Android): смещения копятся до кадра
#include <atomic>
#include <thread>
#ifndef HR_PC
#include <android/sensor.h>
#endif
// гироскоп для Cardboard: накопленные повороты (рад) с прошлого кадра; знак ориентации — по акселерометру
static float gGyroYaw = 0, gGyroPitch = 0, gAccX = 9.8f;
#include <jni.h>
#include "pad.h"
static HrPad gPad;
HrPad& hrPad() { return gPad; }
#ifndef HR_PC
void hrPadRumble(float, int) {}   // Android: вибрирует телефон (vibrate)
#endif
static std::atomic<float> gMouseDx{0}, gMouseDy{0}, gMouseWheel{0};
static std::atomic<int> gMouseBtn{0};
static std::atomic<bool> gMouseSeen{false};
// плотность экрана (MainActivity.nativeDpi): точек на дюйм; 0 — неизвестна
static std::atomic<float> gDpi{0};
extern "C" JNIEXPORT void JNICALL Java_com_dimobox_hrmobile_MainActivity_nativeDpi(JNIEnv*, jclass, jfloat xd, jfloat yd, jfloat dd) {
    float d = (xd + yd) * 0.5f;
    if (!(d > 100.f && d < 1000.f) || fabsf(xd - yd) > 0.25f * d) d = dd;   // у некоторых телефонов xdpi/ydpi неверные
    gDpi = d > 100.f && d < 1000.f ? d : 0.f;
}
extern "C" JNIEXPORT void JNICALL Java_com_dimobox_hrmobile_MainActivity_nativeMouse(JNIEnv*, jclass, jfloat dx, jfloat dy, jint btn, jfloat wheel) {
    float v = gMouseDx.load(); while (!gMouseDx.compare_exchange_weak(v, v + dx)) {}
    v = gMouseDy.load(); while (!gMouseDy.compare_exchange_weak(v, v + dy)) {}
    v = gMouseWheel.load(); while (!gMouseWheel.compare_exchange_weak(v, v + wheel)) {}
    gMouseBtn = btn; gMouseSeen = true;
}
// захват мыши: MainActivity.setMouseCapture(on) — в игре курсор скрыт и двигает обзор
static void setMouseCapture(android_app* app, bool on) {
    if (!app || !app->activity) return;
    JavaVM* vm = app->activity->vm; JNIEnv* env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return;
    jclass cls = env->GetObjectClass(app->activity->clazz);
    jmethodID mid = cls ? env->GetMethodID(cls, "setMouseCapture", "(Z)V") : nullptr;
    if (mid) env->CallVoidMethod(app->activity->clazz, mid, (jboolean)on);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (cls) env->DeleteLocalRef(cls);
    vm->DetachCurrentThread();
}
// ссылка в браузере: MainActivity.openUrl(url)
static void openUrl(android_app* app, const char* url) {
    if (!app || !app->activity) return;
    JavaVM* vm = app->activity->vm; JNIEnv* env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return;
    jclass cls = env->GetObjectClass(app->activity->clazz);
    jmethodID mid = cls ? env->GetMethodID(cls, "openUrl", "(Ljava/lang/String;)V") : nullptr;
    jstring s = env->NewStringUTF(url);
    if (mid && s) env->CallVoidMethod(app->activity->clazz, mid, s);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (s) env->DeleteLocalRef(s);
    if (cls) env->DeleteLocalRef(cls);
    vm->DetachCurrentThread();
}
// вибрация: MainActivity.vibrate(ms, amp)
static void vibrate(android_app* app, int ms, int amp) {
    if (!app || !app->activity) return;
    JavaVM* vm = app->activity->vm; JNIEnv* env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK || !env) return;
    jclass cls = env->GetObjectClass(app->activity->clazz);
    jmethodID mid = cls ? env->GetMethodID(cls, "vibrate", "(II)V") : nullptr;
    if (mid) env->CallVoidMethod(app->activity->clazz, mid, (jint)ms, (jint)amp);
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (cls) env->DeleteLocalRef(cls);
    vm->DetachCurrentThread();
}
static void lookDir(const float* eye, const float* fwd, float* m) {   // ось Z — вверх
    float up[3] = {0, 0, 1};
    float s[3] = {fwd[1] * up[2] - fwd[2] * up[1], fwd[2] * up[0] - fwd[0] * up[2], fwd[0] * up[1] - fwd[1] * up[0]};
    float sl = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]); for (auto& v : s) v /= sl;
    float u[3] = {s[1] * fwd[2] - s[2] * fwd[1], s[2] * fwd[0] - s[0] * fwd[2], s[0] * fwd[1] - s[1] * fwd[0]};
    float r[16] = {s[0], u[0], -fwd[0], 0, s[1], u[1], -fwd[1], 0, s[2], u[2], -fwd[2], 0, 0, 0, 0, 1};
    r[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
    r[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    r[14] = (fwd[0] * eye[0] + fwd[1] * eye[1] + fwd[2] * eye[2]);
    memcpy(m, r, 64);
}
static void frustum(const float* m, float pl[6][4]) {
    for (int i = 0; i < 3; i++)
        for (int sgn = 0; sgn < 2; sgn++) {
            float* p = pl[i * 2 + sgn];
            for (int k = 0; k < 4; k++) p[k] = m[k * 4 + 3] + (sgn ? -1.f : 1.f) * m[k * 4 + i];
            float l = sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
            for (int k = 0; k < 4; k++) p[k] /= l;
        }
}

// ---------------- экранный интерфейс (кружки и кнопки) ----------------
static const char* UI_VS = R"(#version 300 es
layout(location=0) in vec2 aPos;
uniform vec4 uRect; uniform vec2 uScreen;
out vec2 vL;
void main(){ vL = aPos*2.0-1.0; vec2 p = uRect.xy + aPos*uRect.zw; gl_Position = vec4(p/uScreen*2.0-1.0, 0.0, 1.0); gl_Position.y = -gl_Position.y; })";
static const char* UI_FS = R"(#version 300 es
precision mediump float;
in vec2 vL; uniform vec4 uColor; uniform float uShape; out vec4 o;
void main(){
  float a = uColor.a;
  if (uShape > 0.5) { float r = length(vL); if (r > 1.0) discard; a *= smoothstep(1.0,0.92,r); if (uShape > 1.5 && r < 0.86) a *= 0.25; }
  o = vec4(uColor.rgb, a);
})";

struct Touch { int id = -1; float x0 = 0, y0 = 0, x = 0, y = 0; };

#include "terminal_surface.h"
#include "survival.inc"
#include "sandbox.h"
#include "death_art.inc"
struct App {
    DeathArt deathArt;
    struct Defeat {
        bool on=false, saved=false;
        int focus=1, picked=-1;
        float age=0;
        void move(int d) {
            do { focus=(focus+d+4)%4; } while(!saved&&focus==0);
        }
        void select(int i) { if(age>.38f && i>=0 && i<4 && (i||saved))picked=i; }
    } defeat;
    Sandbox sb;
    bool resumeCheckpoint=false, hdrBuffer=false;
    int checkpointPending=-1;
    float checkpointNotice=0;
    Survival survival;
    android_app* app = nullptr;
    EGLDisplay dpy = EGL_NO_DISPLAY; EGLSurface surf = EGL_NO_SURFACE; EGLContext ctx = EGL_NO_CONTEXT;
    int W = 0, H = 0;
    Archives A; bool archivesOk = false;
    Scripts S; bool scriptsOk = false;
    Game game; bool gameOk = false;
    float rainExposure = 0.f;
    bool rainSampled = false;
    Hud hud; float time = 0;
    Mixer mixer; bool mixerOk = false;
    Menu menu;
    // экран загрузки: интро уровня + полоса; loadPending — уровень начнёт грузиться, когда появится первый кадр ролика
    LoadScreen load; bool loadPending = false; int loadStage = 0, loadSub = 0;   // loadStage — этап startLevelStep (по кадру на этап, ролик не стоит)
    int introIdx = -1;   // интро при запуске (data/cs/intro.lst), -1 — нет
#ifndef HR_PC
    int startupError=1;
    bool firstFrame=true, resumed=false;
#endif
    Screens screens;                    // экраны кнопок и мониторов дверей (animatix)
    World world;                        // объекты уровня с именами и событиями (кнопки, ворота, триггеры, точки появления)
    int useEnt = -1;                    // кнопка рядом — значок «использовать»
    bool upgradeOpen = false;
    TerminalSurface terminal;
    int upgradeSel = 0;
    std::string upgradeNotice;
    float upgradeNoticeUntil = 0;
    struct StoryLine { std::string text, title, description, speaker, voice; int source = -1, subtitleEnt = -1; bool hint = false; };
    std::deque<StoryLine> storyQueue;
    StoryLine story;
    struct Objective { std::string title; Ent::ObjectiveStatus status = Ent::None; int source = -1; };
    std::map<std::string, Objective> objectives;
    Objective objective;
    float objectiveRemaining = 0;
    float storyAge = 0.f, storyRemaining = 0.f;
    int storyVoiceId = 0;
    bool storyVoiceHeld = false;
    float checkedLookVoice = -1.f;
    float renderScale = 0.7f;            // доля разрешения для 3D (Настройка -> Графика)
    bool fboFail = false;
    GLuint depthProg[2]={}, depthVao=0, depthTex=0, depthOut=0, depthFbo=0;
    bool depthFxReady=false, depthFxBlocked=false;
    void releaseDepthTargets() {
        if (depthFbo) glDeleteFramebuffers(1,&depthFbo);
        if (depthTex) glDeleteTextures(1,&depthTex);
        if (depthOut) glDeleteTextures(1,&depthOut);
        depthFbo=depthTex=depthOut=0; depthFxReady=false;
    }
    int cbShift = 0;          // Cardboard: сдвиг картинок глаз к носу (точки), из postEnd — для касаний в меню
    bool cardboard = false;   // Cardboard: картинка на две половины экрана (глаза раздвинуты), голова — гироскоп; L3+R3 вкл/выкл
    float vibCd = 0;
    // свечение ярких мест (bloom, как HDR оригинала): сцена в текстуру, яркое — в 1/4, размытие, сложение
    GLuint fbTex = 0, blFbo[2] = {0, 0}, blTex[2] = {0, 0}, blProg[3] = {0, 0, 0}, blVao = 0; int blW = 0, blH = 0;
    GLint balanceLoc=-1, toneLoc=-1, opticsLoc=-1, edgeLoc=-1;
    GLuint fbo = 0, fbRb[2] = {0, 0}; int fbW = 0, fbH = 0; bool menuOk = false, inMenu = true;   // главное меню при запуске
    std::vector<SpawnInfo> spawns;
    std::vector<PickupInfo> pickups, drops;
    std::vector<PhysInfo> physObjs;
    std::vector<SkinPropInfo> skinProps;
    std::vector<std::string> combatMusic; std::string ambientMusic; float combatAfter = 8;
    int fireId = -1;
    std::unique_ptr<Level> level;
    std::vector<std::string> levels; int levelIdx = 0;
    hr::ProgressStore saves;
    bool campaignPlaying=false;
    float saveTime=0;
    GLuint uiProg = 0, uiVao = 0, uiVbo = 0; GLint uRect, uScreen, uColor, uShape;
    float cam[3] = {0, 0, 0}, yaw = 0, pitch = 0;
    bool fast = false, fly = false, jumpReq = false;
    // ощущение движения: покачивание, приземление, рывок, крен при стрейфе, тряска
    ViewMotion motion;
    float dashT = 0, dashCd = 0, dashDir[2] = {0, 0}, fovKick = 0;
    bool dashReq = false;
    // бег (player.nut: SprintSpeed 1.25, Stamina 3 с, StaminaRegenPerSec 0.5, StaminaRegenCooldown 0.2): стик вперёд за кольцо
    bool sprint = false; float stamina = 3.f, staminaCd = 0;
    Player player;
    Touch stick, look;
    int btnHeld = 0;   // 1 — прыжок (в полёте — вверх)
    // клавиатура: WASD/стрелки — ход, Shift — бег, Пробел — прыжок, Ctrl/Alt — рывок, E/F — использовать,
    // 1/2 или Q — CLN/NRG, колесо/Z/X — режим, Esc — меню; мышь: ЛКМ — огонь, ПКМ — рывок
    bool kF = false, kB = false, kL = false, kR = false, kSprint = false, kJump = false, kFire = false;
    int mBtnPrev = 0; float wheelAcc = 0; int captureSent = -1;
    // геймпад: левый стик — ход, правый — обзор, RT — огонь, LT/B — рывок, A — прыжок, X — использовать,
    // Y — CLN/NRG, LB/RB и крестовина влево/вправо — режим, L3 — бег, Start/Back — меню
    uint32_t padPrev = 0; bool padRT = false, padLT = false, padFire = false, padSprint = false;
    float padSx = 0, padSy = 0, padRep = 0; int padDir = 0;
    std::chrono::steady_clock::time_point last;
    float fpsT = 0; int fpsN = 0;
    float scaleClock = 0, scaleLimit = 0; int scaleFrames = 0, scaleTarget = 0;
};

// script_objective_add/change: при Briefing=true обновление следует за окончанием реплики.
static void commitObjective(App& a, int source) {
    const Ent& e = a.world.ents[source];
    if (e.objectiveId.empty() || e.objectiveStatus == Ent::None) return;
    auto& task = a.objectives[e.objectiveId];
    if (task.source != source) return; // более новая стадия уже запущена для этого же ID
    task.status = e.objectiveStatus;
    if (!Hud::storyText(a.menu,e.storyTitle).empty()) task.title = e.storyTitle;
    else if (e.storyKind == 3) task.title.clear();
    LOGI("objective: id=%s status=%d title=%s source=#%d time=%.2f", e.objectiveId.c_str(), (int)task.status,
         task.title.empty() ? "(missing)" : task.title.c_str(), source, a.world.time);
    if (task.title.empty()) return;
    a.objective = task;
    a.objectiveRemaining = 5.f;
}

static void finishStory(App& a) {
    const int source = a.story.source;
    if (source < 0 || source >= (int)a.world.ents.size()) return;
    const Ent& e = a.world.ents[source];
    if (a.story.subtitleEnt >= 0) a.world.fire(source,"OnSubtitleEnd");
    else if (e.storyKind == 2) a.world.fire(source,"OnBriefingEnd");
    else if (e.storyKind >= 3) commitObjective(a,source);
}

static void saveCampaign(App& a) {
    if(!a.gameOk || !a.campaignPlaying || a.saves.base.empty()) return;
    auto& p=a.menu.campaign;
    p.xp=int(a.game.xp);
    for(int i=0;i<3;i++) p.tier[i]=a.game.upgradeLevel[i];
    if(!a.saves.save(p)) LOGI("campaign: save failed");
    a.saveTime=a.time;
}

#include "checkpoints.inc"
#ifdef HR_PC
#include "campaign_audit.inc"
#include "path_test.inc"
#endif
static void openCampaign(App& a) {
    a.campaignPlaying=false;
    a.saves={};
    const char* directory=a.app->activity->internalDataPath;
    if(getenv("HR_SMOKE") || !directory || !a.saves.open(directory)) return;
    const auto& p=a.saves.last;
    for(int i=0;i<3;i++) for(int n=0;n<p.tier[i];n++) {
        a.game.xp=float(a.game.upgradeCost(i));
        if(!a.game.purchaseUpgrade(i)) break;
    }
    a.game.xp=float(p.xp); a.game.armor=0;
    a.menu.campaign=p;
    LOGI("campaign: restored generation=%u chapter=%d xp=%d tiers=%d/%d/%d",a.saves.generation,p.chapter,p.xp,p.tier[0],p.tier[1],p.tier[2]);
}

static float btnSize(App& a) { return a.H * 0.13f; }
static bool upgradeMachine(const App& a, int ent) {
    if (ent < 0 || ent >= (int)a.world.ents.size()) return false;
    const Ent& e = a.world.ents[ent];
    std::string s = e.name + " " + e.chain + " " + e.ext;
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s.find("upgrade_machine") != std::string::npos;
}
static void releaseControls(App& a) {
    a.kF = a.kB = a.kL = a.kR = a.kSprint = a.kJump = a.kFire = false;
    a.jumpReq = a.dashReq = a.padSprint = false;
    a.wheelAcc = 0.f;
    a.stick.id = a.look.id = a.fireId = -1;
    a.btnHeld = 0;
}
#include "sandbox_world.inc"
#include "sandbox_render.inc"
#ifdef HR_PC
#include "sandbox_drive_test.inc"
#endif
static void openTerminal(App& a) {
    if (!a.gameOk || !a.menuOk || !a.menu.uiFont().ok()) return;
    releaseControls(a);
    a.upgradeOpen = true; a.upgradeSel = 0; a.upgradeNoticeUntil = 0;
    a.game.terminalEnt=upgradeMachine(a,a.useEnt)?a.useEnt:-1;
    a.terminal.openedAt=a.time;
    a.terminal.mapped=false; a.terminal.lastSelection=0; a.terminal.selectionAt=a.time;
    a.game.terminalAction=0;
    a.game.prepareTerminalAudio(a.menu.flags.lang);
    if (a.storyVoiceId) a.mixer.holdVoice(a.storyVoiceId,true);
    a.storyVoiceHeld = true;
    a.game.terminalCue(Game::TerminalCue::Enter);
    LOGI("terminal: open, xp=%.0f tiers=%d/%d/%d",a.game.xp,a.game.upgradeLevel[0],a.game.upgradeLevel[1],a.game.upgradeLevel[2]);
}
static void useInteract(App& a) {
    if (a.useEnt < 0) return;
    if (a.gameOk && upgradeMachine(a, a.useEnt)) { openTerminal(a); return; }
    a.world.use(a.useEnt);
}
static void buyUpgrade(App& a, int index) {
    if (index < 0 || index >= 3) return;
    const bool en = a.menu.flags.lang == 1;
    const bool first = !a.game.slotThreeAvailable();
    a.terminal.clickedAt=a.time; a.game.terminalAction=1;
    if (a.terminal.lastSelection!=index) {
        a.terminal.lastSelection=index;
        a.terminal.selectionAt=a.time;
    }
    if (a.game.purchaseUpgrade(index)) {
        saveCampaign(a);
        a.game.terminalAction=4;
        if (first) a.upgradeNotice = en ? "Upgrade installed. Slot 3 unlocked" : "Улучшение установлено. Слот 3 открыт";
        else a.upgradeNotice = en ? "Upgrade installed" : "Улучшение установлено";
    } else if (a.game.upgradeLevel[index] >= Game::upgradeMax)
        a.upgradeNotice = en ? "Maximum tier reached" : "Достигнут максимальный уровень";
    else a.upgradeNotice = std::string(en ? "Need another " : "Не хватает ") +
        std::to_string((int)ceilf(a.game.upgradeCost(index) - a.game.xp)) + " XP";
    if (a.game.terminalAction!=4) a.game.terminalAction=2;
    a.game.terminalCue(a.game.terminalAction==4 ? Game::TerminalCue::Accepted : Game::TerminalCue::Denied);
    a.upgradeNoticeUntil = a.time + 2.2f;
}
// кнопки: 0 — следующий уровень (слева вверху), 1 — прыжок, 2 — ходьба/полёт, 3 — бег (справа)
static void btnRect(App& a, int i, float* r) {
    float s = btnSize(a), m = s * 0.35f;
    if (i == 0) { r[0] = m; r[1] = m; }
    else if (i == 1) { r[0] = a.W - s - m; r[1] = a.H * 0.42f - s; }
    else if (i == 2) { r[0] = a.W - s - m; r[1] = a.H * 0.42f + m * 0.5f; }
    else if (i == 3) { r[0] = a.W - s - m; r[1] = m; }
    else if (i == 8) { r[0] = m + s * 1.15f; r[1] = m; }
    else if (i == 7) { r[0] = a.W * 0.6f; r[1] = a.H * 0.36f; }   // использовать (кнопка, монитор двери)
    else if (i == 4) { float b = s * 1.45f; r[0] = a.W - s - m * 2 - b; r[1] = a.H * 0.6f; r[2] = r[3] = b; return; }   // огонь
    else {   // 5 — CLN/NRG (левее огня), 6 — следующий режим (над огнём)
        float b = s * 1.45f, fx = a.W - s - m * 2 - b, fy = a.H * 0.6f, k = s * 0.85f;
        if (i == 5) { r[0] = fx - k - m * 0.6f; r[1] = fy + (b - k) * 0.5f; }
        else { r[0] = fx + (b - k) * 0.5f; r[1] = fy - k - m * 0.6f; }
        r[2] = r[3] = k; return;
    }
    r[2] = r[3] = s;
}
static int hitBtn(App& a, float x, float y) {
    for (int i = 0; i < 9; i++) {
        if (i >= 5 && i <= 6 && (a.fly || !a.gameOk)) continue;
        if (i == 7 && (a.useEnt < 0 || !a.gameOk)) continue;
        if (i == 8 && (!a.gameOk || a.fly)) continue;
        float r[4]; btnRect(a, i, r);
        if (x >= r[0] && x <= r[0] + r[2] && y >= r[1] && y <= r[1] + r[3]) return i;
    }
    return -1;
}

// точка старта: зона DefaultAreaModifier из data/scripts/gameplay/levels/<уровень>/level.nut
static bool levelStart(App& a, const std::string& rhm, float* pos, float& yaw) {
    size_t e = rhm.find_last_of('/'), b = rhm.find_last_of('/', e - 1);
    std::string dir = rhm.substr(b + 1, e - b - 1);
    std::vector<uint8_t> d;
    std::string base = "data/scripts/gameplay/levels/" + dir + "/";
    if (!a.A.read(base + "level.nut", d)) return false;
    std::string s(d.begin(), d.end());
    {   // как в area.nut оригинала: игрок появляется у точки с тегом "start" — объект Extend = "StartingPoint"
        std::vector<std::string> files = {base + "level.nut"};
        for (auto& f : a.A.list(base.c_str(), ".layer")) if (std::count(f.begin(), f.end(), '/') == std::count(base.begin(), base.end(), '/')) files.push_back(f);
        for (auto& f : files) {
            std::vector<uint8_t> fd;
            if (!a.A.read(f, fd)) continue;
            std::string t(fd.begin(), fd.end()), tl = lower(t);
            size_t k = tl.find("extend = @\"startingpoint\"");
            if (k == std::string::npos) continue;
            size_t from = t.rfind('{', k), to = t.find('}', k);
            if (from == std::string::npos || to == std::string::npos) continue;
            std::string blk = t.substr(from, to - from);
            float w = 1, x = 0, y = 0, z = 0;
            size_t p = blk.find("Position = ::Vector(");
            if (p == std::string::npos || sscanf(blk.c_str() + p + 20, "%f , %f , %f", &pos[0], &pos[1], &pos[2]) != 3) continue;
            size_t q = blk.find("Orientation = ::Quaternion(");
            if (q != std::string::npos) sscanf(blk.c_str() + q + 27, "%f , %f , %f , %f", &w, &x, &y, &z);
            yaw = 2.f * atan2f(z, w);
            // Campaign markers use +Y as heading zero, clockwise. The camera
            // measures counterclockwise from +X. Arena starts select a clear
            // direction separately, using the unconverted marker rotation.
            if (dir.find("_surv") == std::string::npos)
                yaw = 1.570796327f - yaw;
            LOGI("start point (%s): %.2f %.2f %.2f yaw %.1f", f.c_str(), pos[0], pos[1], pos[2], yaw * 57.3f);
            return true;
        }
    }
    size_t k = s.find("DefaultAreaModifier = @\"");
    if (k == std::string::npos) return false;
    k += 24;
    std::string area = s.substr(k, s.find('"', k) - k);
    size_t o = s.find("ObjectName = @\"" + area + "\"");
    if (o == std::string::npos) return false;
    // ищем Position и Orientation в той же таблице (до закрывающей скобки уровня записи)
    size_t from = s.rfind("\n\t\t\t{", o), to = s.find("\n\t\t\t}", o);
    if (from == std::string::npos) from = o > 4000 ? o - 4000 : 0;
    if (to == std::string::npos) to = s.size();
    std::string t = s.substr(from, to - from);
    size_t p = t.find("Position = ::Vector(");
    if (p == std::string::npos) return false;
    if (sscanf(t.c_str() + p + 20, "%f , %f , %f", &pos[0], &pos[1], &pos[2]) != 3) return false;
    size_t q = t.find("Orientation = ::Quaternion(");
    float w = 1, x = 0, y = 0, z = 0;
    if (q != std::string::npos) sscanf(t.c_str() + q + 27, "%f , %f , %f , %f", &w, &x, &y, &z);
    yaw = 2.f * atan2f(z, w);
    LOGI("start '%s': %.2f %.2f %.2f yaw %.1f", area.c_str(), pos[0], pos[1], pos[2], yaw * 57.3f);
    return true;
}

// ---------- расстановка объектов из слоёв уровня (data/scripts/gameplay/levels/<уровень>/*.layer) ----------
// матрица по столбцам из позиции, кватерниона (w,x,y,z) и масштаба
static void trs(const float* p, const float* q, const float* s, float* m) {
    float w = q[0], x = q[1], y = q[2], z = q[3];
    float n = sqrtf(w * w + x * x + y * y + z * z); if (n > 0) { w /= n; x /= n; y /= n; z /= n; }
    m[0] = (1 - 2 * (y * y + z * z)) * s[0]; m[1] = 2 * (x * y + w * z) * s[0];     m[2] = 2 * (x * z - w * y) * s[0];     m[3] = 0;
    m[4] = 2 * (x * y - w * z) * s[1];     m[5] = (1 - 2 * (x * x + z * z)) * s[1]; m[6] = 2 * (y * z + w * x) * s[1];     m[7] = 0;
    m[8] = 2 * (x * z + w * y) * s[2];     m[9] = 2 * (y * z - w * x) * s[2];     m[10] = (1 - 2 * (x * x + y * y)) * s[2]; m[11] = 0;
    m[12] = p[0]; m[13] = p[1]; m[14] = p[2]; m[15] = 1;
}
static void mul4(const float* a, const float* b, float* r) {
    for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++)
        r[c * 4 + i] = a[i] * b[c * 4] + a[4 + i] * b[c * 4 + 1] + a[8 + i] * b[c * 4 + 2] + a[12 + i] * b[c * 4 + 3];
}

struct PropLoader {
    App& a;
    std::string levelRhm, startArea;
    std::map<std::string, std::string> paths;   // имя шаблона -> файл
    // pickable — шаблон наследует Pickable; hp/ep1/ep2/xp — AddStats (у XP: XPOrig = (0.5*AutoXPType+1)*50*AutoXPWeight)
    struct Tpl { std::string mesh, chain, sound; SqVal objs; float hp = -1, ep1 = -1, ep2 = -1, xpw = -1; bool pickable = false, isXp = false;
                 // свет (base_templates/light): тип и значения по умолчанию по цепочке Extend
                 std::string lightType; float lcol[3] = {-1, 0, 0}, inten = -1, mult = -1, attS = -1, attE = -1, fall = -1, hot = -1, tube = -1;
                 // физика: Physic (путь к .hkx), MeshPhysic = false — без физики; MassMult, DamageRatioToCountdown, DamageCountdown
                 std::string physic; int meshPhysic = -1; float mass = -1, cdRatio = -1, cd = -1;
                 std::string flTex; float flSize = -1, flCol[3] = {-1, 0, 0}, flInt = -1;
                 SqVal root; std::string base; };   // таблица шаблона и имя родительского шаблона
    std::map<std::string, Tpl> cache;
    int placed = 0, failed = 0, entities = 0;
    std::vector<SpawnInfo> spawns;
    std::vector<PickupInfo> pickups;
    std::vector<PhysInfo> physObjs;
    std::vector<SkinPropInfo> skinProps;
    std::map<std::string, int> editorMeshes;   // пропущенные заглушки редактора
    std::vector<std::string> combatMusic; std::string ambientMusic; float combatAfter = 8;
    int flaresN = 0, flaresSkipped = 0;
    // имена, на которые ссылаются события (Object = ...) и пути (ControlledObjects): такие объекты — отдельные экземпляры
    std::set<std::string> refNames, ctrlNames;
    void scanRefs(const std::string& t) {
        for (size_t p = t.find("Object = @\""); p != std::string::npos; p = t.find("Object = @\"", p + 1)) {
            size_t a = p + 11, b = t.find('"', a);
            if (b == std::string::npos) break;
            std::string n = lower(t.substr(a, b - a));
            size_t st = 0;
            while (st <= n.size()) { size_t d = n.find('.', st); std::string seg = n.substr(st, d == std::string::npos ? std::string::npos : d - st); if (!seg.empty()) refNames.insert(seg); if (d == std::string::npos) break; st = d + 1; }
        }
        for (size_t p = t.find("ControlledObjects"); p != std::string::npos; p = t.find("ControlledObjects", p + 1)) {
            size_t e = t.find(']', p);
            for (size_t q = t.find('"', p); q != std::string::npos && q < e; ) {
                size_t q2 = t.find('"', q + 1); if (q2 == std::string::npos || q2 > e) break;
                std::string n = lower(t.substr(q + 1, q2 - q - 1));
                if (!n.empty() && n != "..") { size_t d = n.rfind('.'); std::string seg = d == std::string::npos ? n : n.substr(d + 1); refNames.insert(seg); ctrlNames.insert(seg); }
                q = t.find('"', q2 + 1);
            }
        }
    }
    // поле объекта, иначе — первого шаблона по цепочке Extend, где оно задано
    SqVal F(const SqVal& e, const std::string& ext, const char* key) {
        SqVal v = e.get(key);
        if (v.valid()) return v;
        std::string k = ext;
        for (int d = 0; d < 12 && !k.empty(); d++) {
            const Tpl& t = tpl(k, 0);
            SqVal tv = t.root.get(key);
            if (tv.valid()) return tv;
            k = t.base;
        }
        return SqVal();
    }
    // объект ObjectName == n среди Objects экземпляра и шаблонов цепочки: его Extend
    std::string objExt(const SqVal& e, const std::string& ext, const std::string& n) {
        auto scan = [&](const SqVal& os) -> std::string {
            for (int i = 0, c = os.isArray() ? os.size() : 0; i < c; i++) { SqVal o = os.at(i); if (lower(o.get("ObjectName").str()) == n) return o.get("Extend").str(); }
            return "";
        };
        std::string r = scan(e.get("Objects"));
        std::string k = ext;
        for (int d = 0; d < 12 && r.empty() && !k.empty(); d++) { const Tpl& t = tpl(k, 0); r = scan(t.objs); k = t.base; }
        return r;
    }
    // ScriptActivate script_object: текст из файлов шаблонов цепочки ext (функция function(){...} или строка @"...")
    std::map<std::string, std::string> rawCache;
    const std::string& rawTpl(const std::string& name) {
        auto it = rawCache.find(name);
        if (it != rawCache.end()) return it->second;
        std::string& r = rawCache[name];
        auto p = paths.find(name); std::vector<uint8_t> d;
        if (p != paths.end() && a.A.read(p->second, d)) { r.assign(d.begin(), d.end()); for (char& c : r) if (c == '\r') c = ' '; }
        return r;
    }
    std::string scriptText(const std::string& ext, const std::string& objName) {
        std::string k = lower(ext), want = lower(objName);
        for (int dpt = 0; dpt < 12 && !k.empty() && !want.empty(); dpt++) {
            const std::string& s = rawTpl(k);
            std::string ls = lower(s);
            for (size_t p = ls.find("objectname"); p != std::string::npos; p = ls.find("objectname", p + 10)) {
                size_t q1 = ls.find('"', p), q2 = q1 == std::string::npos ? q1 : ls.find('"', q1 + 1);
                if (q2 == std::string::npos || q1 - p > 20) continue;
                if (q2 - q1 - 1 != want.size() || ls.compare(q1 + 1, want.size(), want) != 0) continue;
                size_t sa = ls.find("scriptactivate", q2), nx = ls.find("objectname", q2);
                if (sa == std::string::npos || (nx != std::string::npos && nx < sa)) continue;
                size_t i = s.find('=', sa); if (i == std::string::npos) continue;
                i++; while (i < s.size() && isspace((unsigned char)s[i])) i++;
                std::string body;
                if (ls.compare(i, 8, "function") == 0) {
                    size_t b = s.find('{', i); if (b == std::string::npos) continue;
                    int dep = 0; size_t j = b;
                    for (; j < s.size(); j++) { if (s[j] == '{') dep++; else if (s[j] == '}' && --dep == 0) break; }
                    body = s.substr(b + 1, j - b - 1);
                } else if (s[i] == '@' && i + 1 < s.size() && s[i + 1] == '"') {   // @"..." — "" внутри это кавычка
                    for (size_t j = i + 2; j < s.size(); j++) {
                        if (s[j] == '"') { if (j + 1 < s.size() && s[j + 1] == '"') { body += '"'; j++; continue; } break; }
                        body += s[j];
                    }
                } else if (s[i] == '"') {
                    for (size_t j = i + 1; j < s.size() && s[j] != '"'; j++) { if (s[j] == '\\' && j + 1 < s.size()) j++; body += s[j]; }
                }
                return body;
            }
            k = lower(tpl(k, 0).base);
        }
        return "";
    }
    // разбор ScriptActivate: GetObjectByName("x").F(), local o = GetObjectByName("x") ... o.F(), Get/SetPrivateVal
    static void parseScript(const std::string& body, Ent& E) {
        std::map<std::string, std::string> var;
        auto quoted = [](const std::string& st, size_t from, std::string& out) -> size_t {
            size_t a1 = st.find('"', from); if (a1 == std::string::npos) return a1;
            size_t b1 = st.find('"', a1 + 1); if (b1 == std::string::npos) return b1;
            out = st.substr(a1 + 1, b1 - a1 - 1); return b1 + 1;
        };
        auto trim = [](std::string x) { while (!x.empty() && isspace((unsigned char)x.back())) x.pop_back(); size_t b = 0; while (b < x.size() && isspace((unsigned char)x[b])) b++; return x.substr(b); };
        std::vector<std::string> sts; std::string cur;
        for (char c : body) { if (c == ';' || c == '\n' || c == '{' || c == '}') { sts.push_back(cur); cur.clear(); } else cur += c; }
        sts.push_back(cur);
        for (auto& st : sts) {
            std::string k;
            for (size_t x = st.find("GetPrivateVal"); x != std::string::npos; x = st.find("GetPrivateVal", x + 13))
                if (quoted(st, x, k) != std::string::npos) { k = lower(k); if (std::find(E.sguard.begin(), E.sguard.end(), k) == E.sguard.end()) E.sguard.push_back(k); }
            size_t p = st.find("SetPrivateVal");
            if (p != std::string::npos) { if (quoted(st, p, k) != std::string::npos) E.sset.push_back(lower(k)); continue; }
            if ((p = st.find("GetObjectByName")) != std::string::npos) {
                std::string n; size_t e2 = quoted(st, p, n); if (e2 == std::string::npos) continue;
                size_t cp = st.find(')', e2); if (cp == std::string::npos) continue;
                size_t r = cp + 1; while (r < st.size() && isspace((unsigned char)st[r])) r++;
                if (r < st.size() && st[r] == '.') E.sacts.push_back({lower(n), trim(st.substr(r + 1)), -1});
                else {
                    size_t eq = st.rfind('=', p);
                    if (eq != std::string::npos) { std::string v = trim(st.substr(0, eq)); size_t sp = v.find_last_of(" \t"); if (sp != std::string::npos) v = v.substr(sp + 1); var[v] = lower(n); }
                }
                continue;
            }
            for (auto& kv : var) {
                size_t x = st.find(kv.first + ".");
                if (x != std::string::npos && (x == 0 || !(isalnum((unsigned char)st[x - 1]) || st[x - 1] == '_'))) { E.sacts.push_back({kv.second, trim(st.substr(x + kv.first.size() + 1)), -1}); break; }
            }
        }
        E.script = !E.sacts.empty();
        // только простые вызовы; машины состояний (IsPlaying, GetId, SetVolume...) — не трогаем
        static const char* OK[] = {"Activate(", "Deactivate(", "DestroySelf(", "SetVisible(", "ApplyDamage(", "AddObjectEvent("};
        for (auto& a2 : E.sacts) { bool ok = false; for (const char* w : OK) if (a2.func.rfind(w, 0) == 0) ok = true; if (!ok) E.script = false; }
#ifdef HR_PC
        if (getenv("HR_SCRIPTLOG")) { std::string s; for (auto& a2 : E.sacts) s += " " + a2.obj + "." + a2.func; std::string g; for (auto& x : E.sguard) g += " " + x; LOGI("script %s: guard%s; acts%s", E.name.c_str(), g.c_str(), s.c_str()); }
#endif
    }
    bool chainHas(const std::string& name, const char* base) {
        std::string k = lower(name);
        for (int d = 0; d < 12 && !k.empty(); d++) { if (k == base) return true; k = lower(tpl(k, 0).base); }
        return false;
    }
    // Force (force_beczka, force_generator...): корень и дети "f"; AcceptByTag/IgnoreByTag делят урон на игрока и врагов
    void forceParams(const std::string& fe, PhysInfo& pi) {
        auto one = [&](const SqVal& o, const std::string& oext) {
            float dmg = F(o, oext, "Damage").num(0), R = F(o, oext, "Range").num(0), fo = F(o, oext, "Force").num(0);
            std::string acc = lower(o.valid() ? o.get("AcceptByTag").str() : F(o, oext, "AcceptByTag").str());
            std::string ign = lower(o.valid() ? o.get("IgnoreByTag").str() : F(o, oext, "IgnoreByTag").str());
            bool pl = acc.empty() ? ign != "player" : acc == "player";
            bool en = acc.empty() ? ign != "enemy" : acc == "enemy";
            if (pl && dmg > pi.bP) { pi.bP = dmg; pi.bRP = R; }
            if (en && dmg > pi.bE) { pi.bE = dmg; pi.bRE = R; }
            if (en && dmg <= 0) pi.bRE = std::max(pi.bRE, R);
            pi.bF = std::max(pi.bF, fo);
        };
        one(SqVal(), fe);
        SqVal ch = F(SqVal(), fe, "Objects");
        for (int i = 0, c = ch.isArray() ? ch.size() : 0; i < c; i++) { SqVal o = ch.at(i); one(o, o.get("Extend").str()); }
    }
    void blastInfo(const SqVal& e, const std::string& ext, PhysInfo& pi) {
        bool found = false;
        SqVal oe = F(e, ext, "OnExplode");
        for (int i = 0, c = oe.isArray() ? oe.size() : 0; i < c; i++) {
            std::string on = lower(oe.at(i).get("Object").str());
            if (on.empty() || on[0] == '#') continue;
            std::string x = objExt(e, ext, on);
            if (x.empty()) x = on;   // Object = "Force_beczka" — прямо имя шаблона
            if (!x.empty() && chainHas(x, "force")) { forceParams(x, pi); found = true; }
        }
        if (!found) {   // OnExplode -> script_object "explode", который запускает "force" (электрощиты, вентиляторы)
            std::string x = objExt(e, ext, "force");
            if (!x.empty() && lower(x) != "force" && chainHas(x, "force")) forceParams(x, pi);
        }
        // электричество: OnDamage -> electricity.Activate() или объект electricity_*
        bool el = false;
        SqVal od = F(e, ext, "OnDamage");
        for (int i = 0, c = od.isArray() ? od.size() : 0; i < c; i++) if (lower(od.at(i).get("Object").str()) == "electricity") el = true;
        if (!el && od.isArray()) {   // OnDamage -> script_object (explodeStart банкомата) -> electricity.Activate(); через Delay — ApplyDamage(9999)
            std::string x = objExt(e, ext, "electricity");
            bool kill = false;
            for (int i = 0, c = od.size(); i < c; i++) if (od.at(i).get("Func").str().find("9999") != std::string::npos) kill = true;
            if (kill && !x.empty() && chainHas(x, "electricity")) el = true;
        }
        if (el) {
            pi.elec = true;
            std::string x = objExt(e, ext, "electricity"); if (x.empty()) x = "electricity";
            pi.elecR = F(SqVal(), x, "RangeMax").num(15);
            pi.elecDps = F(SqVal(), x, "RayDmgPerSec").num(6);
            pi.elecRays = std::max(1, std::min(8, (int)F(SqVal(), x, "Rays").num(5)));
            pi.elecDelay = 5;
            for (int i = 0, c = od.isArray() ? od.size() : 0; i < c; i++) {
                std::string fn = od.at(i).get("Func").str();
                if (fn.find("9999") != std::string::npos && od.at(i).get("Delay").num(-1) > 0) pi.elecDelay = od.at(i).get("Delay").num(5);
            }
        }
        std::string se = lower(F(e, ext, "SoundExplode").str() + " " + F(e, ext, "SoundBreak").str());
        pi.snd = se.find("electric") != std::string::npos ? 2 : se.find("fan") != std::string::npos ? 3 : se.find("debris") != std::string::npos ? 1
               : se.find("glass") != std::string::npos || se.find("plastic") != std::string::npos ? 5 : se.find("metal") != std::string::npos ? 4 : 0;
        if (pi.snd == 0 && pi.bE <= 0 && pi.bP <= 0) pi.snd = lower(F(e, ext, "HitMaterial").str()) == "concrete" ? 1 : 4;
    }
    void events(const SqVal& e, const std::string& ext, Ent& E) {
        static const char* EV[] = {"OnPostSave", "OnUse", "OnBreak", "OnExplode", "OnDamage", "OnActivate", "OnDeactivate", "OnEnter", "OnLeave",
                                   "OnPathCompleted", "OnPathStarted", "OnDestroy", "OnCounterHit", "OnRatioKilled", "OnChildrenDeath",
                                   "OnAllKilled", "OnBossKilled",
                                   "OnChildrenSpawn", "OnPickup", "OnCollect", "OnLevelStarted", "OnFirstContact", "OnAppear", "OnNKilled",
                                   "OnStartBurning", "OnButtonDisable", "OnButtonEnable", "OnMessageShown", "OnSubtitleEnd", "OnOpen", "OnClose",
                                   "OnBriefingEnd", "OnDissappear", "OnDetonation",
                                   "OnWaveCompleted",
                                   "OnLiftStage0", "OnLiftStage1", "OnLiftArrive0", "OnLiftArrive1", "ForceGoDown", "ForceGoUp"};
        for (const char* k : EV) {
            SqVal arr = F(e, ext, k);
            if (!arr.isArray()) continue;
            std::vector<EntAct> v;
            for (int i = 0, n = arr.size(); i < n; i++) {
                SqVal it = arr.at(i);
                if (!it.isTable()) continue;
                SqVal fn = it.get("Func");
                if (fn.valid() && fn.str("\x01") == "\x01") continue;   // функция Squirrel, не строка
                EntAct a; a.obj = lower(it.get("Object").str()); a.func = fn.str(); a.delay = it.get("Delay").num(-1);
                v.push_back(a);
            }
            if (!v.empty()) E.ev[k] = v;
        }
    }
    bool fogFound = false; float fogColor[3] = {0, 0, 0}, fogDensity = 0, fogMax = 0.4f;
    bool areaFound = false; AreaLight area;
    int lightsN[4] = {0, 0, 0, 0}, spotDown = 0;
    // источник света: поля сущности, иначе из шаблона
    // ближайший предок с моделью: -2 — модели должно быть, но её нет (не загрузилась) — ореол/свет не ставим;
    // иначе — его экземпляр (или -1), чтобы ореол пропадал вместе с лампой
    int lampOwner(int pent) const {
        for (int p = pent, k = 0; p >= 0 && k < 4; p = a.world.ents[p].parent, k++) {
            const Ent& P = a.world.ents[p];
            if (!P.wantMesh) continue;
            if (!P.mesh && P.inst < 0 && P.phys < 0) return -2;
            return P.inst;
        }
        return -1;
    }
    void light(const SqVal& e, const Tpl* t, const std::string& type, const float* world, int owner = -1) {
        LevelLight L; L.inst = owner;
        std::string lt = lower(type);
        L.type = lt == "spot" ? 1 : lt == "tube" ? 2 : lt == "angletube" ? 3 : 0;
        auto F = [&](const char* k, float tv, float def) { SqVal v = e.get(k); if (v.valid()) return v.num(def); return tv >= 0 ? tv : def; };
        float c[3] = {1, 1, 1};
        if (!e.get("Color").vec3(c) && t && t->lcol[0] >= 0) memcpy(c, t->lcol, sizeof c);
        float in = F("Intensity", t ? t->inten : -1, 1) * F("IntensityMult", t ? t->mult : -1, 1);
        if (in <= 0) return;
        for (int k = 0; k < 3; k++) { L.col[k] = c[k] * in; L.pos[k] = world[12 + k]; }
        L.attS = F("AttenuationStart", t ? t->attS : -1, 2); L.attE = F("AttenuationEnd", t ? t->attE : -1, 6);
        if (L.attE <= L.attS) L.attE = L.attS + 0.5f;
        float sx = sqrtf(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]), sz = sqrtf(world[8] * world[8] + world[9] * world[9] + world[10] * world[10]);
        for (int k = 0; k < 3; k++) { L.dir[k] = -world[8 + k] / (sz > 0 ? sz : 1); L.axis[k] = world[k] / (sx > 0 ? sx : 1); }
        if (L.type == 1 || L.type == 3) {
            float fo = F("FallofAngle", t ? t->fall : -1, 45), ho = F("HotSpotAngle", t ? t->hot : -1, 30);
            L.cosO = cosf(fo * 0.5f * 3.14159f / 180); L.cosI = cosf(std::min(ho, fo * 0.95f) * 0.5f * 3.14159f / 180);
            if (L.dir[2] < 0) spotDown++;
        }
        if (L.type >= 2) L.tube = F("TubeLen", t ? t->tube : -1, 5) * 0.5f;
        lightsN[L.type]++;
        a.level->addLight(L);
    }

    std::string lvlName;
    PropLoader(App& app, const std::string& lvlDir, const std::string& rhm) : a(app), levelRhm(rhm), lvlName(lower(lvlDir)) {
        std::string lp = "data/scripts/gameplay/levels/" + lvlDir + "/";
        for (int pass = 0; pass < 2; pass++)   // шаблоны уровня перекрывают общие
            for (auto& f : a.A.list(pass == 0 ? "data/scripts/gameplay/" : lp.c_str(), ".nut")) {
                size_t s = f.find_last_of('/') + 1;
                paths[lower(f.substr(s, f.size() - s - 4))] = f;
            }
#ifdef HR_PC
        if (const char* fs = getenv("HR_FINDFILE"))   // отладка: файлы архивов с подстрокой
            for (auto& f : a.A.list("", "")) if (f.find(fs) != std::string::npos) {
                LOGI("findfile %s", f.c_str());
                if (getenv("HR_FINDDUMP")) { std::vector<uint8_t> d; if (a.A.read(f, d)) { std::string n = f.substr(f.find_last_of('/') + 1); FILE* fo = fopen(("ff_" + n).c_str(), "wb"); if (fo) { fwrite(d.data(), 1, d.size(), fo); fclose(fo); } } }
            }
        if (const char* ft = getenv("HR_FINDTEXT"))   // отладка: файлы архивов, в тексте которых есть подстрока
            for (auto& f : a.A.list("", "")) {
                std::vector<uint8_t> d; if (!a.A.read(f, d) || d.size() > 8000000) continue;
                size_t fl = strlen(ft);
                if (std::search(d.begin(), d.end(), ft, ft + fl) != d.end()) LOGI("findtext %s (%zu)", f.c_str(), d.size());
            }
        if (const char* dn = getenv("HR_DUMPTPL")) {   // отладка: текст шаблонов в tpl_<имя>.txt
            std::string L = dn; size_t b = 0;
            while (b <= L.size()) {
                size_t c = L.find(',', b); if (c == std::string::npos) c = L.size();
                std::string n = lower(L.substr(b, c - b)); b = c + 1;
                auto p = paths.find(n); std::vector<uint8_t> d;
                if (p != paths.end() && a.A.read(p->second, d)) { FILE* fo = fopen(("tpl_" + n + ".txt").c_str(), "wb"); if (fo) { fwrite(d.data(), 1, d.size(), fo); fclose(fo); } }
            }
        }
#endif
    }
    std::map<std::string, std::string> aiPaths; std::map<std::string, int> aiPri; bool aiListed = false;
    std::map<std::string, std::shared_ptr<std::vector<std::string>>> aiCache;
    // байткод Squirrel .ai: строковые литералы лежат как [длина u32][4 нуля][символы] — по порядку первого появления
    std::shared_ptr<std::vector<std::string>> aiPlan(const std::string& g) {
        auto c = aiCache.find(g);
        if (c != aiCache.end()) return c->second;
        auto& r = aiCache[g];
        if (!aiListed) {
            aiListed = true;
            for (auto& f : a.A.list("", ".ai")) {
                size_t s = f.find_last_of('/') + 1;
                std::string k = lower(f.substr(s, f.size() - s - 3));
                bool mine = f.find("/levels/" + lvlName + "/") != std::string::npos;
                int pri = (mine ? 2 : f.find("/levels/") == std::string::npos ? 1 : 0) * 2 + (f.rfind("data/scripts/", 0) == 0);   // свой уровень > общие > чужой; исходник лучше байткода
                auto it = aiPri.find(k); if (it == aiPri.end() || pri > it->second) { aiPri[k] = pri; aiPaths[k] = f; }
            }
        }
        auto p = aiPaths.find(g);
        std::vector<uint8_t> d;
        if (p == aiPaths.end() || !a.A.read(p->second, d)) return r;
        r = std::make_shared<std::vector<std::string>>();
        // исходник .ai: пары Ключ = "строка" | ["строка"] | ::Имя | слово — по порядку («Class=NamedTarget», «ObjectName=patrolpoint_028»...)
        std::string t(d.begin(), d.end());
        auto idc = [](char c) { return isalnum((unsigned char)c) || c == '_'; };
        for (size_t i = 0; i < t.size(); i++) {
            if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '/') { while (i < t.size() && t[i] != '\n') i++; continue; }
            if (t[i] == '"') { size_t q = t.find('"', i + 1); if (q == std::string::npos) break; i = q; continue; }
            if (t[i] != '=' || (i + 1 < t.size() && t[i + 1] == '=') || (i && strchr("=!<>", t[i - 1]))) continue;
            size_t k = i; while (k > 0 && isspace((unsigned char)t[k - 1])) k--;
            size_t k0 = k; while (k0 > 0 && idc(t[k0 - 1])) k0--;
            if (k0 == k) continue;
            std::string key = t.substr(k0, k - k0);
            size_t v = i + 1; while (v < t.size() && (isspace((unsigned char)t[v]) || t[v] == '[')) v++;
            std::string val;
            if (v < t.size() && t[v] == '"') { size_t q = t.find('"', v + 1); if (q == std::string::npos) break; val = t.substr(v + 1, q - v - 1); i = q; }
            else {
                if (t.compare(v, 2, "::") == 0) v += 2;
                size_t w = v; while (w < t.size() && (idc(t[w]) || t[w] == '.')) w++;
                val = t.substr(v, w - v);
            }
            r->push_back(key + "=" + val);
        }
        std::string all; for (auto& t : *r) all += t + " ";
        LOGI("aigoal %s (%s, %zu b): %s", g.c_str(), p->second.c_str(), d.size(), all.c_str());
        return r;
    }
    // У составных объектов (tk_big_gate_01) Mesh = "" отключает модель
    // родителя. Отсутствие поля, напротив, означает наследование.
    static SqVal meshField(const SqVal& source) {
        const SqVal value = source.get("Mesh");
        return value.isTable() ? value.get("Mesh") : value;
    }
    static bool editorMesh(const std::string& path) {
        return lower(path).rfind("data/items/editor/", 0) == 0;
    }
    const Tpl& tpl(const std::string& name, int depth) {
        std::string k = lower(name);
        auto it = cache.find(k);
        if (it != cache.end()) return it->second;
        Tpl& t = cache[k];
        auto p = paths.find(k);
        std::vector<uint8_t> d;
        if (depth > 8 || p == paths.end() || !a.A.read(p->second, d)) return t;
        std::string text(d.begin(), d.end());
        scanRefs(text);
        SqVal r = a.S.runData(text, p->second);
        t.root = r;
        const SqVal declaredMesh = meshField(r);
        t.mesh = declaredMesh.str();
        t.objs = r.get("Objects");
        t.chain = k;
        SqVal st = r.get("AddStats");
        if (st.isTable()) {
            if (st.get("HP").valid()) t.hp = st.get("HP").num();
            if (st.get("EP1").valid()) t.ep1 = st.get("EP1").num();
            if (st.get("EP2").valid()) t.ep2 = st.get("EP2").num();
        }
        if (r.get("AutoXPWeight").valid()) t.xpw = r.get("AutoXPWeight").num(1);
        t.sound = r.get("SoundPickup").str();
        t.lightType = r.get("LightType").str();
        t.physic = r.get("Physic").str();
        t.flTex = r.get("Texture").str();
        { SqVal v = r.get("Size"); float sz[3]; if (v.vec3(sz)) t.flSize = sz[0]; }
        { SqVal v = r.get("Color"); if (!v.vec3(t.flCol)) t.flCol[0] = -1; }
        { SqVal v = r.get("ColorIntensity"); if (v.valid()) t.flInt = v.num(1); }
        if (r.get("MeshPhysic").valid()) t.meshPhysic = r.get("MeshPhysic").boolean(true) ? 1 : 0;
        if (r.get("OverwritePhysProperties").isTable()) { SqVal mm = r.get("OverwritePhysProperties").get("MassMult"); if (mm.valid()) t.mass = mm.num(1); }
        { SqVal v = r.get("DamageRatioToCountdown"); if (v.valid()) t.cdRatio = v.num(50); }
        { SqVal v = r.get("DamageCountdown"); if (v.valid()) t.cd = v.num(0.5f); }
        if (!r.get("Color").vec3(t.lcol)) t.lcol[0] = -1;
        auto NUM = [&](const char* k) { SqVal v = r.get(k); return v.valid() ? v.num(-1) : -1.f; };
        t.inten = NUM("Intensity"); t.mult = NUM("IntensityMult"); t.attS = NUM("AttenuationStart"); t.attE = NUM("AttenuationEnd");
        t.fall = NUM("FallofAngle"); t.hot = NUM("HotSpotAngle"); t.tube = NUM("TubeLen");
        t.pickable = k == "pickable";
        t.isXp = k == "xp";
        std::string ext = r.get("Extend").str();
        if (!ext.empty() && lower(ext) != k) t.base = lower(ext);
        if (!ext.empty() && lower(ext) != k) {
            const Tpl& base = tpl(ext, depth + 1);
            Tpl& me = cache[k];
            if (!declaredMesh.valid()) me.mesh = base.mesh;
            me.chain = k + "|" + base.chain;
            if (me.hp < 0) me.hp = base.hp;
            if (me.ep1 < 0) me.ep1 = base.ep1;
            if (me.ep2 < 0) me.ep2 = base.ep2;
            if (me.xpw < 0) me.xpw = base.xpw;
            if (me.sound.empty()) me.sound = base.sound;
            me.pickable = me.pickable || base.pickable;
            if (me.lightType.empty()) me.lightType = base.lightType;
            if (me.physic.empty()) me.physic = base.physic;
            if (me.flTex.empty()) me.flTex = base.flTex;
            if (me.flSize < 0) me.flSize = base.flSize;
            if (me.flCol[0] < 0) memcpy(me.flCol, base.flCol, 12);
            if (me.flInt < 0) me.flInt = base.flInt;
            if (me.meshPhysic < 0) me.meshPhysic = base.meshPhysic;
            if (me.mass < 0) me.mass = base.mass;
            if (me.cdRatio < 0) me.cdRatio = base.cdRatio;
            if (me.cd < 0) me.cd = base.cd;
            if (me.lcol[0] < 0) memcpy(me.lcol, base.lcol, sizeof me.lcol);
            for (auto pr : {std::make_pair(&me.inten, base.inten), std::make_pair(&me.mult, base.mult), std::make_pair(&me.attS, base.attS),
                            std::make_pair(&me.attE, base.attE), std::make_pair(&me.fall, base.fall), std::make_pair(&me.hot, base.hot),
                            std::make_pair(&me.tube, base.tube)})
                if (*pr.first < 0) *pr.first = pr.second;
            me.isXp = me.isXp || base.isXp;
        }
        return cache[k];
    }
    // предмет из шаблона: экземпляр в уровне (без столкновений) + параметры подбора
    bool pickup(const std::string& name, const float* world, bool hidden, PickupInfo& out) {
        const Tpl& t = tpl(name, 0);
        if (!t.pickable || t.mesh.empty()) return false;
        out.name = lower(name);
        memcpy(out.m, world, 64);
        out.hp = std::max(0.f, t.hp); out.ep1 = std::max(0.f, t.ep1); out.ep2 = std::max(0.f, t.ep2);
        out.xp = t.isXp ? 50.f * (t.xpw > 0 ? t.xpw : 1.f) : 0.f;
        size_t sl = t.sound.find_last_of('/');
        out.sound = sl == std::string::npos ? t.sound : t.sound.substr(sl + 1);
        out.inst = a.level->addPropInstance(a.A, t.mesh, world, false, hidden);
        return out.inst >= 0;
    }
    int overridden = 0;
    void children(const SqVal& objs, const float* world, int depth, int parent) {
        if (!objs.isArray()) return;
        for (int i = 0; i < objs.size(); ++i) entity(objs.at(i), world, depth + 1, parent);
    }

    void instanceChildren(const SqVal& object, const std::string& ext, const float* world, int depth, int parent) {
        std::vector<SqVal> layers;
        std::string name = lower(ext);
        std::set<std::string> seen;
        while (!name.empty() && seen.size() < 12 && seen.insert(name).second) {
            const Tpl& t = tpl(name, 0);
            if (t.objs.isArray()) layers.push_back(t.objs);
            name = t.base;
        }
        std::reverse(layers.begin(), layers.end());
        layers.push_back(object.get("Objects"));
        std::vector<SqVal> merged;
        std::map<std::string, size_t> byName;
        for (const SqVal& layer : layers) {
            if (!layer.isArray()) continue;
            for (int i = 0; i < layer.size(); ++i) {
                SqVal child = layer.at(i);
                if (!child.isTable()) continue;
                const std::string childName = lower(child.get("ObjectName").str());
                auto found = childName.empty() ? byName.end() : byName.find(childName);
                if (found != byName.end()) {
                    merged[found->second] = merged[found->second].withOverrides(child);
                    ++overridden;
                } else {
                    if (!childName.empty()) byName.emplace(childName, merged.size());
                    merged.push_back(child);
                }
            }
        }
        for (const SqVal& child : merged) entity(child, world, depth + 1, parent);
    }
    bool decorSubstitute(const std::string& requested, const float* world) {
        // Только предметы обстановки. Замена не должна закрывать проход или влиять на события.
        if (requested.rfind("data/environment/", 0) != 0 && requested.rfind("data/dlc1_environment/", 0) != 0) return false;
        const std::string base = requested.substr(requested.find_last_of('/') + 1);
        static const std::pair<const char*, const char*> alternatives[] = {
            {"chair", "office_chair_01/office_chair_01_a"},
            {"bench", "bench_01/bench_01_a"},
            {"table", "fastfood_table_01/fastfood_table_01_a"},
            {"locker", "office_locker_01/office_locker_01_a"},
            {"cabinet", "tools_cabinet_01/tools_cabinet_01_a"},
            {"crate", "crates/metal_crate_01_a"}
        };
        for (const auto& entry : alternatives) {
            if (base.rfind(entry.first, 0) != 0) continue;
            const std::string fallback = std::string("data/environment/") + entry.second;
            if (!a.level->addProp(a.A, fallback, world, false)) return false;
            LOGI("decor substitute: %s -> %s", requested.c_str(), fallback.c_str());
            return true;
        }
        return false;
    }

    void entity(const SqVal& e, const float* parent, int depth, int pent) {
        if (!e.isTable() || depth > 12) return;
        entities++;
        float p[3] = {0, 0, 0}, q[4] = {1, 0, 0, 0}, s[3] = {1, 1, 1};
        e.get("Position").vec3(p);
        e.get("Orientation").quat(q);
        SqVal sc = e.get("Scale");
        if (!sc.vec3(s) && sc.valid()) s[0] = s[1] = s[2] = sc.num(1);
        std::string ext0 = lower(e.get("Extend").str());
        // У этих корневых объектов Orientation задаёт обратный поворот
        // относительно осей RHM. Направление сверено с рамами, стойками
        // и нормалями фасадов. У составных объектов сохраняем локальные оси.
        const bool pane = pent < 0 && (ext0 == "tk_glass_univ_des_01_b" ||
            ext0 == "hospital_doors_glass_des_01_a" || ext0 == "ms_factory_window_02");
        const bool fence = pent < 0 && ext0 == "fence_net_01_a" && !e.get("Objects").isArray() &&
                     !ctrlNames.count(lower(e.get("ObjectName").str()));
        const bool wallSign = pent < 0 && (ext0.rfind("sign_05_a_", 0) == 0 ||
            ext0.rfind("sign_04_a_", 0) == 0 || ext0.rfind("sign_04_b_", 0) == 0 ||
            ext0 == "sign_01_a" || ext0 == "sign_01_b");
        if (pane || fence || wallSign || (pent < 0 && ext0 == "bench_01_a")) {
            q[1] = -q[1]; q[2] = -q[2]; q[3] = -q[3];
        }
        float local[16], world[16];
        trs(p, q, s, local); mul4(parent, local, world);
        World& W = a.world;
        const Tpl* tp0 = ext0.empty() ? nullptr : &tpl(ext0, 0);
        std::string chain0 = tp0 ? tp0->chain : "";
        auto has = [&](const char* k) { return chain0.find(k) != std::string::npos; };
        Ent E; E.name = lower(e.get("ObjectName").str()); E.ext = ext0; E.chain = chain0; E.parent = pent;
        // QCable.SpawnAgent: the editor marker is not a second transform for
        // meshes baked in level coordinates. Only movable feeds opt in.
        if (E.isCable() && !F(e, ext0, "UseMeshPosition").boolean(false)) {
            memset(world, 0, sizeof world);
            world[0] = world[5] = world[10] = world[15] = 1.f;
        }
        memcpy(E.m0, world, 64); memcpy(E.m, world, 64);
        { SqVal aa = F(e, ext0, "AutoActivate"); E.active = aa.valid() ? aa.boolean(false) : false; }
        // Story objects from original level scripts: localization keys are resolved by Menu per level.
        if (has("hintcheckpoint")) E.hintId = (int)F(e, ext0, "HintId").num(-1);
        if (has("script_player_message") || has("script_briefing") || has("script_objective_add") || has("script_objective_change") || has("script_lookat_message") || has("script_subtitle") || has("script_short_message")) {
            E.story = true;
            E.storyLook = has("script_lookat_message");
            E.storyKind = has("script_objective_add") ? 3 : has("script_objective_change") ? 4 : has("script_briefing") ? 2 : 1;
            E.storyHint = E.storyLook ? F(e, ext0, "MessageType").str() == "hint" :
                          E.storyKind == 2 ? F(e, ext0, "Hint").boolean(false) :
                          has("script_player_message") && F(e, ext0, "IsHint").boolean(true);
            E.storyText = F(e, ext0, "Text").str();
            E.storyTitle = F(e, ext0, "ObjectiveTitle").str();
            E.storyDesc = F(e, ext0, "ObjectiveDescription").str();
            E.storyPortrait = F(e, ext0, "InfoPortrait").str();
            if (E.storyPortrait.empty()) E.storyPortrait = F(e, ext0, "Portrait").str();
            if (E.storyPortrait.empty()) E.storyPortrait = F(e, ext0, "BriefingPortrait").str();
            if (E.storyLook || E.storyKind == 2) {
                if (E.storyHint && E.storyPortrait != "prof") E.storyPortrait = "mech";
                else if (E.storyPortrait.empty()) E.storyPortrait = "cln";
            }
            if (E.storyKind >= 3) {
                E.objectiveId = F(e, ext0, "ObjectiveID").str();
                E.storyBriefing = F(e, ext0, "Briefing").boolean(E.storyKind == 3);
                const auto status = lower(F(e, ext0, "ObjectiveStatus").str(E.storyKind == 3 ? "Available" : "Completed"));
                E.objectiveStatus = status == "available" ? Ent::Available : status == "completed" ? Ent::Completed :
                                    status == "failed" ? Ent::Failed : Ent::None;
                if (!E.storyBriefing) E.storyPortrait.clear();
            }
            E.storyVoice = F(e, ext0, "VoiceOver").str();
            E.storyOnce = F(e, ext0, "MessageOnce").boolean(F(e, ext0, "ActivateOnlyOnce").boolean(true));
        }
        if (has("animpath")) {
            E.kind = Ent::Animpath;
            E.startEvents = F(e, ext0, "EnablePathStartEvents").boolean(false);
            float dur = F(e, ext0, "Duration").num(1);
            bool useT = F(e, ext0, "UseVertsT").boolean(false);
            E.usePos = F(e, ext0, "UseAnimpathPosition").boolean(true);
            E.loop = F(e, ext0, "Loop").boolean(false);
            SqVal vs = F(e, ext0, "Verts");
            int n = vs.isArray() ? vs.size() : 0;
            // Лифты hospital: UseVertsT включён, но T=-1 у всех ключей.
            // В этом случае работает Duration. У tower встречаются валидные T > 1.
            float previousT = 0.f;
            for (int i = 0; useT && i < n; ++i) {
                float t = vs.at(i).get("T").num(-1);
                if (!std::isfinite(t) || t < previousT || (i == n - 1 && t <= 0)) useT = false;
                previousT = t;
            }
            for (int i = 0; i < n; i++) {
                SqVal v = vs.at(i);
                float pp[3] = {0, 0, 0}, qq[4] = {1, 0, 0, 0};
                v.get("Position").vec3(pp); v.get("Orientation").quat(qq);
                float tt = useT ? v.get("T").num(0) : (n > 1 ? (float)i / (n - 1) : 0.f);
                E.T.push_back(tt * dur); E.P.insert(E.P.end(), pp, pp + 3); E.Q.insert(E.Q.end(), qq, qq + 4);
            }
            SqVal co = F(e, ext0, "ControlledObjects");
            for (int i = 0, n2 = co.isArray() ? co.size() : 0; i < n2; i++) E.ctrl.push_back(lower(co.at(i).str()));
        } else if (has("lightning") && !has("lightning_gun")) {   // молнии и лучевые перегородки (beam barrier)
            SqVal vs = F(e, ext0, "Verts");
            for (int i = 0, n = vs.isArray() ? vs.size() : 0; i < n; i++) {
                float pp[3] = {0, 0, 0};
                SqVal v = vs.at(i);
                if (!v.get("Position").vec3(pp)) v.vec3(pp);
                E.bpts.insert(E.bpts.end(), pp, pp + 3);
            }
            if (E.bpts.size() < 6) E.bpts.clear();
            E.btex = F(e, ext0, "texture").str("Beam");
            E.bw = std::max(F(e, ext0, "segmentWidth").num(0.1f), F(e, ext0, "movingTexWidth").num(0.f));
            E.bjit = F(e, ext0, "segmentMaxMoveDist").num(0.4f);
            E.bn = std::max(1, std::min(4, (int)F(e, ext0, "lightningsNumber").num(1)));
            E.bfx = !F(e, ext0, "startFx").str().empty() || !F(e, ext0, "endFx").str().empty();
            { SqVal aa = F(e, ext0, "AutoActivate"); E.active = aa.valid() ? aa.boolean(true) : true; }
        } else if (("|" + chain0 + "|").find("|blocker|") != std::string::npos) {   // точно звено: blocker_01_a — барьер с моделью
            E.kind = Ent::Blocker;
            float sz[3] = {2, 2, 0.1f}; F(e, ext0, "Size").vec3(sz);
            for (int k = 0; k < 3; k++) { E.tmin[k] = -sz[k] * 0.5f; E.tmax[k] = sz[k] * 0.5f; }
            E.blockType = (int)F(e, ext0, "BlockType").num(0);   // 0 игрок и монстры, 1 игрок, 2 только монстры, 3 только трассы
        } else if (has("trigger") && !has("trigger_kill")) {
            E.kind = Ent::Trigger;
            if (E.fieldTrigger()) E.fieldChildren = F(e,ext0,"ActivateChildrenDependent").boolean(false);
            SqVal vs = F(e, ext0, "Verts");
            float rr = 0;
            for (int i = 0, n = vs.isArray() ? vs.size() : 0; i < n; i++) {
                float v3[3] = {0, 0, 0}; vs.at(i).vec3(v3);
                E.poly.push_back(v3[0]); E.poly.push_back(v3[1]);
                rr = std::max(rr, sqrtf(v3[0] * v3[0] + v3[1] * v3[1]));
            }
            float sx = sqrtf(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]);
            E.tmax[0] = E.tmax[1] = rr * std::max(1.f, sx);
            E.height = F(e, ext0, "Height").num(3);
            E.once = F(e, ext0, "OneShot").boolean(false);
            if (has("trigger_lift_dirty_hack")) {
                E.liftFrom=lower(F(e,ext0,"LiftFrom").str());
                E.liftTo=lower(F(e,ext0,"LiftTo").str());
            }
            if (!e.get("AutoActivate").valid() && !(tp0 && tp0->root.get("AutoActivate").valid())) E.active = true;
        } else if (has("spawnpoint")) {
            E.kind = Ent::Spawn;
            E.spawnCount = (int)F(e, ext0, "SpawnCount").num(1);
            E.lifetime = (int)F(e, ext0, "SpawnLifetime").num(1);
            E.ratio = F(e, ext0, "DeathRatioPercentageToActivate").num(100);
            E.actor = e.get("Actor").boolean(false);
#ifdef HR_PC
            if (getenv("HR_SPAWNREFS") && e.get("AIGoal").isTable()) {
                std::string s;
                std::function<void(const SqVal&, int)> dumpT = [&](const SqVal& t, int d) {
                    t.forEachKey([&](const std::string& k, const SqVal& v) {
                        s += std::string(d * 2, ' ') + k + "=";
                        if (v.isTable() && d < 4) { s += "{\n"; dumpT(v, d + 1); s += std::string(d * 2, ' ') + "}\n"; }
                        else { float vv[3]; if (v.vec3(vv)) s += std::to_string(vv[0]) + "," + std::to_string(vv[1]) + "," + std::to_string(vv[2]); else s += v.str("?"); s += "\n"; }
                    });
                };
                dumpT(e.get("AIGoal"), 1);
                LOGI("spawngoal %s:\n%s", E.name.c_str(), s.c_str());
            }
#endif
        } else if (has("camera_shake")) {
            E.shaker = true;
            E.csA = F(e, ext0, "AttackTime").num(0.4f); E.csH = F(e, ext0, "HoldTime").num(0.2f); E.csR = F(e, ext0, "ReleaseTime").num(1.f);
            E.csDist = F(e, ext0, "ShakeDistance").num(8); E.csAmt = std::min(1.f, F(e, ext0, "ShakeAmount").num(1)); E.csOne = F(e, ext0, "OneShot").boolean(true);
            if (!F(e, ext0, "AutoActivate").boolean(false)) E.active = false;
        } else if (has("script_count_activates")) {
            E.kind = Ent::Counter;
            E.need = (int)F(e, ext0, "ActivationsCount").num(2);
            E.resetOnEnd = F(e, ext0, "ResetOnEnd").boolean(false);
        } else if (has("script_level_completed") || has("script_end_game")) {   // конец уровня: NextLevel
            E.extra = "level_completed";
            E.next = has("script_end_game") ? "_quit" : F(e, ext0, "NextLevel").str();
            E.outro = lower(F(e, ext0, "OutroObject").str());
            E.active = false;
            LOGI("level end: %s -> '%s'", E.name.c_str(), E.next.c_str());
        } else if (("|" + chain0 + "|").find("|lift|") != std::string::npos) {   // лифт: логика lift.nut — в World (liftCmd)
            E.kind = Ent::Lift;
            E.liftPath = lower(F(e, ext0, "LiftPathName").str("lift_path"));
            for (int i = 0; i < 8; i++) {
                std::string k = std::to_string(i + 1);
                E.liftDoor[i] = lower(F(e, ext0, ("Door" + k + "Path").c_str()).str());
                for (int s = 0; s < 2; s++) E.liftClose[s][i] = F(e, ext0, ("CloseDoor" + k + "OnStage" + std::to_string(s)).c_str()).boolean(false);
            }
            LOGI("lift: %s (%s) путь '%s', дверь1 '%s'", E.name.c_str(), ext0.c_str(), E.liftPath.c_str(), E.liftDoor[0].c_str());
        } else if (("|" + chain0 + "|").find("|button_panel|") != std::string::npos ||
                   has("button_01_useable") || has("button_02_useable") || has("button_03_useable")) {   // точно звено (не button_panel_02_b — лампы пульта)
            E.kind = Ent::Button;
            E.extra = F(e, ext0, "ExtraType").str();
            E.ignoreUnsafe = F(e, ext0, "IgnoreUnsafeArea").boolean(false);
        } else if (has("barrier") && !has("flare_barrier") && !has("barrier_trigger")) {
            E.kind = Ent::Barrier;
            SqVal aa = F(e, ext0, "AutoActivate");
            if (!aa.valid()) E.active = true;
        }
        if (("|" + chain0 + "|").find("|animatix_holo|") != std::string::npos) {   // реклама: animatix_holo_* / animatix_reklama_*
            std::string g = lower(F(e, ext0, "GeometryName").str());
            size_t sl = g.find_last_of("/\\"); if (sl != std::string::npos) g = g.substr(sl + 1);
            float gw = 0, gh = 0;
            if (sscanf(g.c_str(), "%fx%f", &gw, &gh) == 2 && gw >= 1 && gh >= 1 && gw<=32 && gh<=32) {
                E.aix = F(e, ext0, "Name").str();
                E.aixW = gw;
                E.aixH = gh;
                E.aixAlpha = std::max(0.f, std::min(1.f, F(e, ext0, "Alpha").num(1.f)));
                E.aixBack=std::clamp(F(e,ext0,"AlphaNotFaced").num(1.f),0.f,1.f);
                E.aixCull=F(e,ext0,"CullTest").boolean(false);
                E.visible = F(e, ext0, "Visible").boolean(true);
                SqVal powered = e.get("AutoActivate");
                std::string activateTpl = ext0;
                for (int i = 0; i < 12 && !powered.valid() && !activateTpl.empty() && activateTpl != "animatix_holo"; ++i) {
                    const Tpl& layer = tpl(activateTpl, 0);
                    powered = layer.root.get("AutoActivate");
                    if (layer.base == activateTpl) break;
                    activateTpl = layer.base;
                }
                // Idle damage overlays have no AutoActivate field in the source.
                const bool noise=E.name.find("noise")!=std::string::npos || lower(E.aix).find("noise")!=std::string::npos;
                E.active = powered.boolean(!noise);
                E.adFallback = has("raklam") || has("reklam") || has("_adv") || has("banner");
            }
        }
        if (has("script_object") && pent >= 0) {   // ScriptActivate (лавки с рекламой, банкоматы, электрощиты...)
            std::string body = F(e, ext0, "ScriptActivate").str();
            if (body.empty()) body = scriptText(W.ents[pent].ext, e.get("ObjectName").str());
            if (!body.empty()) parseScript(body, E);
        }
        if (has("fx_explodable_lightning")) {   // искры разбитой вывески: включает скрипт (Damage), TimeToLive -1 — пока не уничтожат
            E.fx = 1; E.active = false;
            float t0 = F(e, ext0, "TimeToLive").num(10), t1 = F(e, ext0, "TimeToLive_max").num(t0);
            E.fxTtl = t0 <= 0 ? -1.f : t0 + (std::max(t0, t1) - t0) * (float)(rand() % 1000) / 1000.f;
        }
        if (has("soundemitter")) {
            std::string sn = lower(F(e, ext0, "SoundEventName").str());
            if (sn.find("electric") != std::string::npos || sn.find("zap") != std::string::npos ||
                sn.find("/screen_touch") != std::string::npos || sn.find("/elevator_button") != std::string::npos ||
                sn.find("/generic-use") != std::string::npos) E.snd = sn;
        }
        if (depth < 0 && pent < 0 && e.get("Name").str() == "level") E.name = "level";
        events(e, ext0, E);
        int self = W.add(E);
        if (ext0.rfind("survival_",0)==0 || ext0=="script_survival_controller") a.survival.record(self,ext0,e);
        if (ext0=="survival_item_hp" || ext0=="survival_item_energy") {
            const bool energy=ext0=="survival_item_energy";
            const auto item=F(e,ext0,"ItemTemplate").str(energy ? "energy_large" : "hp_large");
            PickupInfo pi{};
            if (pickup(item,world,false,pi)) {
                pi.ent=self;
                pi.name="survival/"+pi.name; // Game::drop не должен переносить точку арены в пул трофеев
                a.survival.items.push_back({int(pickups.size()),energy});
                pickups.push_back(pi); ++placed;
            } else ++failed;
            return;
        }
        if (E.storyLook) {
            W.lookHints.push_back({self,
                F(e, ext0, "MinDistance").num(1.5f), F(e, ext0, "MaxDistance").num(10.f),
                cosf(F(e, ext0, "Angle").num(35.f) * .01745329252f), F(e, ext0, "Radius").num(.5f),
                F(e, ext0, "UseHorizontalAngleOnly").boolean(false), F(e, ext0, "UsePhysicsTrace").boolean(true),
                F(e, ext0, "PositionFromParent").boolean(false), F(e, ext0, "IgnoreMaxDistanceWhenActive").boolean(false)});
        }

        if (!startArea.empty() && e.get("ObjectName").str() == startArea && e.get("FogDensity").valid()) {
            areaFound = true;
            auto V = [&](const char* k, float* o) { e.get(k).vec3(o); };
            V("AmbientColor", area.ambient); V("SunColor", area.sun); V("SunColor2", area.sun2);
            float si = e.get("SunIntensity").num(1);
            for (int k = 0; k < 3; k++) { area.sun[k] *= si; area.sun2[k] *= si; }
            // SunPitch 90 — солнце в зените; SunYaw — поворот вокруг вертикали
            float pitch = e.get("SunPitch").num(90) * 3.14159f / 180, yaw = e.get("SunYaw").num(0) * 3.14159f / 180;
            area.sunDir[0] = cosf(pitch) * cosf(yaw); area.sunDir[1] = cosf(pitch) * sinf(yaw); area.sunDir[2] = sinf(pitch);
            area.contrast = e.get("ImgContrast").num(1); area.gamma = e.get("ImgGamma").num(1); area.saturation = e.get("ImgSaturation").num(1);
            if (e.get("ImgSaturationColor").valid()) V("ImgSaturationColor", area.satColor);
            if (e.get("GlowTint").valid()) V("GlowTint", area.glowTint);
            area.glowThr = e.get("GlowSourceThreshold").num(1); area.glowStr = e.get("GlowGaussStrength").num(1); area.glowSharp = e.get("GlowGaussBlurSharpness").num(3);
            area.vignette = e.get("VignetteEnabled").boolean(false); area.vigStart = e.get("VignetteStart").num(0.6f); area.vigEnd = e.get("VignetteEnd").num(0.2f);
            area.noise = e.get("NoiseEnabled").boolean(false); area.noiseStr = e.get("NoiseStrength").num(0.05f); area.noiseLum = e.get("NoiseLuminanceScale").num(1);
            fogFound = true;
            e.get("FogColor").vec3(fogColor);
            fogDensity = e.get("FogDensity").num();
            fogMax = e.get("FogMaxVal").num(0.4f);
        }
        std::string spawnT = e.get("SpawnTemplate").str();
        // Actor = true — актёры сценок (солдаты l2trooper в конце level2): в Redux не появляются
        bool actor = e.get("Actor").boolean(false);
        if (!spawnT.empty() && actor) LOGI("spawn disabled: %s (actor)", spawnT.c_str());
        else if (!spawnT.empty()) {
            SpawnInfo si; si.pos[0] = world[12]; si.pos[1] = world[13]; si.pos[2] = world[14];
            si.ent = self; si.count = std::max(1, W.ents[self].spawnCount);
            si.yaw = atan2f(world[1], world[0]);
            si.chain = tpl(spawnT, 0).chain;
            if (si.chain.empty()) si.chain = lower(spawnT);
            const SqVal tags = tpl(spawnT, 0).root.get("Tags");
            if (tags.isArray()) for (int k = 0; k < tags.size(); ++k)
                if (tags.at(k).str() == "winda") W.ents[self].liftAgent = true;
            {   // AIGoal.Template (уровень или шаблон точки) -> строки скомпилированного templates/ai/<имя>.ai
                std::string g = lower(e.get("AIGoal").get("Template").str());
                if (g.empty() && tp0) g = lower(tp0->root.get("AIGoal").get("Template").str());
                if (lower(spawnT) == "low3b_profesor") {
                    // Bound function arguments are absent from the literals in the .ai bytecode.
                    const SqVal goal = e.get("AIGoal");
                    si.escape = SpawnInfo::Disabled;
                    if (W.ents[self].spawnCount > 0) {
                        if (g == "profesor_new") {
                            si.escape = SpawnInfo::Run;
                            si.escapePath = lower(goal.get("APath").str());
                        } else if (g == "profesor_anim" && lower(goal.get("AnimationName").str()) == "low3b_scene1")
                            si.escape = SpawnInfo::Scene;
                    }
                } else if (!g.empty()) si.plan = aiPlan(g);
            }
            spawns.push_back(si);
        }
        const std::string ext = ext0;
        const SqVal localMesh = meshField(e);
        std::string mesh = lower(localMesh.str());
        if (!ext.empty() && !localMesh.valid() && tpl(ext, 0).pickable) {
            PickupInfo pi;
            pi.ent = self;
            if (pickup(ext, world, false, pi)) { pickups.push_back(pi); placed++; } else failed++;
            return;
        }
        {
            std::string lt = e.get("LightType").str();
            const Tpl* tp = ext.empty() ? nullptr : &tpl(ext, 0);
            if (lt.empty() && tp) lt = tp->lightType;
            if (!lt.empty() && lampOwner(pent) != -2) light(e, tp, lt, world, lampOwner(pent));
        }
        if (!ext.empty()) {   // ореол лампы: шаблон Flare (Lamp_Flare, Lamp_Flare_Mult, low_lolo_flare...)
            const Tpl& t = tpl(ext, 0);
            std::string lc = lower(ext);
            bool isFlare = t.chain.find("flare") != std::string::npos && t.chain.find("flare_barrier") == std::string::npos && lc.find("barrier") == std::string::npos;
            int owner = isFlare ? lampOwner(pent) : -1;
            if (isFlare && owner < 0) { flaresSkipped++; isFlare = false; }
            if (isFlare) {
                std::string tex = e.get("Texture").str(); if (tex.empty()) tex = t.flTex;
                float sz[3] = {-1, 0, 0}; if (!e.get("Size").vec3(sz)) sz[0] = t.flSize;
                float col[3] = {1, 1, 1}; if (!e.get("Color").vec3(col) && t.flCol[0] >= 0) memcpy(col, t.flCol, 12);
                float in = e.get("ColorIntensity").valid() ? e.get("ColorIntensity").num(1) : (t.flInt >= 0 ? t.flInt : 1.f);
                if (t.chain.find("lamp_flare") != std::string::npos) in *= 0.4f;   // ControlCurves: ColorIntensity Scale 0.4
                float sx = sqrtf(world[0] * world[0] + world[1] * world[1] + world[2] * world[2]);
                for (float& c : col) c *= in;
                // параметр ореола: сущность -> цепочка шаблонов (Extend) -> значение base/flare.nut
                auto fnum = [&](const char* k, float def) { SqVal v = F(e, ext, k); return v.valid() ? v.num(def) : def; };
                int fi = a.level->addFlare(a.A, tex, &world[12], (sz[0] > 0 ? sz[0] : 1.f) * sx, col, fnum("MinDistanceBegin", 1), fnum("MaxDistanceEnd", 200), owner);
                if (fi >= 0) {
                    Level::Flare& FL = a.level->flareAt(fi);
                    float sz2 = sqrtf(world[8] * world[8] + world[9] * world[9] + world[10] * world[10]);
                    for (int k = 0; k < 3; k++) FL.dir[k] = world[8 + k] / (sz2 > 0 ? sz2 : 1);   // ось Z ореола — куда он «смотрит»
                    FL.sizeY = (sz[1] > 0 ? sz[1] : (sz[0] > 0 ? sz[0] : 1.f)) * sx;
                    FL.minE = fnum("MinDistanceEnd", 3);
                    FL.maxB = fnum("MaxDistanceBegin", 150);
                    FL.angB = fnum("MaxAngleBegin", 90); FL.angE = fnum("MaxAngleEnd", 90);
                    FL.scrB = fnum("MaxScreenCenterOffBegin", 2); FL.scrE = fnum("MaxScreenCenterOffEnd", 2);
                    FL.camOff = 0.f;
                    FL.rot = fnum("Angle", 0) * 0.0174533f;
                    FL.occl = (int)fnum("OcclusionSizeInPixels", 0);
                    FL.occSpeed = fnum("OcclusionFadeSpeed", 0.2f);
                    { SqVal v = F(e, ext, "AdditiveBlending"); FL.add = v.valid() ? v.boolean(true) : true; }
                    static int dbg = getenv("HR_FLAREDBG") ? 1 : 0;
                    if (dbg) LOGI("flare %s tex %s size %.2fx%.2f col %.2f %.2f %.2f ang %.0f-%.0f dist %.1f-%.1f..%.0f-%.0f scr %.2f-%.2f occl %d/%.2f camoff %.2f add %d dirZ %.2f %.2f %.2f",
                                  ext.c_str(), tex.c_str(), FL.size, FL.sizeY, col[0], col[1], col[2], FL.angB, FL.angE, FL.minD, FL.minE, FL.maxB, FL.maxD,
                                  FL.scrB, FL.scrE, FL.occl, FL.occSpeed, FL.camOff, (int)FL.add, FL.dir[0], FL.dir[1], FL.dir[2]);
                }
                flaresN++;
            }
        }
        if (!ext.empty() && !localMesh.valid()) {   // физический предмет: бочки, ящики, баллоны
            const Tpl& t = tpl(ext, 0);
            // Match the Junk base class, never the map prefix in junkyard_wagon,
            // junkyard_crane_02 etc. The crane and its load are scripted machinery.
            bool junk = t.chain.rfind("junk|",0)==0 || t.chain.find("|junk|")!=std::string::npos;
            bool expl = t.chain.find("explodable") != std::string::npos;
            if ((junk || expl) && !t.physic.empty() && t.meshPhysic != 0 && !t.mesh.empty() && !editorMesh(t.mesh)) {
                PhysInfo pi; memcpy(pi.m, world, 64);
                pi.inst = a.level->addPropInstance(a.A, t.mesh, world, false);
                // закреплён: ховеры, ворота, всё прикреплённое к другому объекту (мотор ворот, камеры, лампы на стенах)
                bool attached = pent >= 0 && (W.ents[pent].mesh || W.ents[pent].inst >= 0 || W.ents[pent].phys >= 0);
                pi.pinned = F(e, ext, "Pin").boolean(false) || t.chain.find("hovers") != std::string::npos || t.chain.find("gate") != std::string::npos || attached
                            || F(e, ext, "Immortal").boolean(false);
                pi.immortal = F(e, ext, "Immortal").boolean(false);
                pi.vehicle = t.chain.find("hovers") != std::string::npos;
                pi.alarm = F(e, ext, "AlarmTurnOnChance").num(0);
                blastInfo(e, ext, pi);
                if (t.chain.find("generator_01_a") != std::string::npos ||
                    t.chain.find("generator_02_a") != std::string::npos) {
                    // Delay the break itself. Delays on its outgoing actions begin afterwards.
                    const float lo = F(e,ext,"OnBreakDelay").num(.05f);
                    const float hi = F(e,ext,"OnBreakDelay_max").num(lo);
                    pi.circuitBreak = lo + std::max(0.f,hi-lo) * (rand()%1001) / 1000.f;
                }
                if (t.chain.find("emp_barrel") != std::string::npos) {
                    pi.emp = true;
                    pi.empRadius = F(e, ext, "ExplosionRangeHorizontal").num(30.f);
                    pi.empHeight = F(e, ext, "ExplosionRangeVertical").num(10.f);
                    pi.empSpeed = F(e, ext, "WaveSpeed").num(50.f);
                    pi.freezeMin = F(e, ext, "FreezeTimeMin").num(5.f);
                    pi.freezeMax = F(e, ext, "FreezeTimeMax").num(6.5f);
                    pi.killLevi = F(e, ext, "KillLevi").boolean(false);
                }
                if (!pi.pinned) a.level->setMergeable(pi.inst);
                if (pi.inst >= 0) {
                    pi.explosive = expl;
                    pi.hp = t.chain.find("canister") != std::string::npos ? 5.f : t.chain.find("pressurebarrel") != std::string::npos ? 30.f : 50.f;
                    { SqVal st = F(e, ext, "Stats"); if (st.isTable()) { float h = st.get("HP").num(-1); if (h <= 0) h = st.get("HP_max").num(-1); if (h > 0) pi.hp = h; } }
                    pi.mass = t.mass > 0 ? t.mass : 1.f;
                    pi.cdRatio = t.cdRatio > 0 ? t.cdRatio : 50.f; pi.cd = t.cd >= 0 ? t.cd : 0.5f;
                    pi.ent = self;
                    W.ents[self].kind = Ent::Phys; W.ents[self].phys = (int)physObjs.size(); W.ents[self].inst = pi.inst; W.ents[self].wantMesh = true;
                    physObjs.push_back(pi); placed++;
                    instanceChildren(e, ext, world, depth, self);
                    return;
                }
            }
        }
        if (!ext.empty() && !localMesh.valid()) mesh = tpl(ext, 0).mesh;
        // заглушки редактора (Placeable по умолчанию — data/items/editor/empty_mesh, Model — editor_def_flag, сферы ламп
        // editor/light/omni|spot): в игре оригинала не видны и не сталкиваются, у нас были белыми объектами и невидимыми стенами
        if (!mesh.empty() && editorMesh(mesh)) {
            // Служебный маркер Placeable не требует игровой модели. Сохраняем
            // отдельный след для аудита, не подменяем его коллайдером.
            editorMeshes[lower(mesh)]++;
#ifdef HR_PC
            if (getenv("HR_AUDIT")) LOGI("audit: editor marker #%d %s (%s) %s", self,
                W.ents[self].name.c_str(), ext.c_str(), mesh.c_str());
#endif
            mesh.clear();
        }
        // Keep the terminal RHM for collision and as fallback if the animated skin fails.
        if (mesh.find("upgrade_machine") != std::string::npos) {
            std::string base = lower(mesh);
            if (base == "data/environment/upgrade_machine_01/upgrade_machine_01_a")
                base = "data/items/upgrade_machine/upgrade_machine";
            if (base == "data/environment/upgrade_machine_01/upgrade_machine_02")
                base = "data/dlc1_items/upgrade_machine_02/upgrade_machine_02";
            if ((base == "data/items/upgrade_machine/upgrade_machine" ||
                 base == "data/dlc1_items/upgrade_machine_02/upgrade_machine_02") &&
                a.A.has(base + ".rhs") && a.A.has(base + ".rhsm")) {
                SkinPropInfo si;
                si.terminal = true; si.base = base; si.ent = self; memcpy(si.m,world,64);
                bool visible = F(e,ext,"Visible").boolean(true);
                if (!a.A.resolveMesh(mesh).empty())
                    si.staticInstance = a.level->addPropInstance(a.A,mesh,world,true,!visible);
                skinProps.push_back(si);
                W.ents[self].visible = visible;
                W.ents[self].wantMesh = W.ents[self].mesh = true;
                ++placed; mesh.clear();
            }
        }
        if (!mesh.empty() && a.A.resolveMesh(mesh).empty()) {   // скинированная модель без статической: рендер персонажей
            SqVal mt = ext.empty() ? e.get("Mesh") : F(e, ext, "Mesh");
            if (mt.isTable() && !mt.get("Skeleton").str().empty()) {
                SkinPropInfo si; si.base = mesh; memcpy(si.m, world, 64); si.ent = self;
                SqVal bt = mt.get("BlendTreeDefinition");
                if (bt.isTable()) {
                    std::string st = bt.get("DefaultState").str();
                    SqVal an = bt.get("Animations");
                    if (!st.empty() && an.isTable()) si.anim = an.get(st.c_str()).get("Animation").str();
                }
                skinProps.push_back(si);
                W.ents[self].wantMesh = W.ents[self].mesh = true; placed++;
                mesh.clear();
            }
        }
        if (!mesh.empty() && a.A.resolveMesh(mesh) != lower(levelRhm)) {
            W.ents[self].wantMesh = true;
            Ent& me = W.ents[self];
            bool ctrl = !me.name.empty() && ctrlNames.count(me.name);
            // часть движущегося объекта (створки, рамы ворот, моторы внутри шаблона двери): едет вместе с родителем —
            // иначе остаётся на месте, и после открытия там невидимая стена
            for (int pp = me.parent, k = 0; !ctrl && pp >= 0 && k < 8; pp = W.ents[pp].parent, k++)
                if (!W.ents[pp].name.empty() && ctrlNames.count(W.ents[pp].name) && W.ents[pp].kind != Ent::Lift) ctrl = true;
            bool ref = !me.name.empty() && refNames.count(me.name);
            bool vis = F(e, ext, "Visible").boolean(true);
            // mid3/oio: соседние записи стекла b_001 и b_002 различаются
            // на 0.7 мм. Сохраняем обе записи для поиска по имени, но не
            // накладываем второй слой полупрозрачности и коллизию.
            if (pane && !localMesh.valid() && me.kind == Ent::Barrier && !ref && !ctrl &&
                vis && me.active && me.ev.empty() && !me.script) {
                for (int i = self - 1; i >= 0; --i) {
                    const Ent& other = W.ents[i];
                    if (other.ext != ext || other.parent >= 0 || other.inst < 0 || other.kind != Ent::Barrier ||
                        !other.visible || !other.active || !other.ev.empty() || other.script ||
                        ctrlNames.count(other.name) || refNames.count(other.name)) continue;
                    float d2 = 0.f;
                    for (int j = 12; j <= 14; ++j) { float d = world[j] - other.m0[j]; d2 += d*d; }
                    if (d2 >= 1e-6f || memcmp(world, other.m0, 12 * sizeof(float)) != 0 ||
                        a.A.resolveMesh(mesh) != a.level->instPath(other.inst)) continue;
                    me.inst = other.inst;
                    me.mesh = true;
                    LOGI("world: shared pane %s / %s, instance %d", other.name.c_str(), me.name.c_str(), me.inst);
                    break;
                }
            }
            if (pane && me.mesh && me.inst >= 0) {
                placed++;
            } else if (me.ext=="junkyard_wagon") {
                me.inst = a.level->addPropInstance(a.A,mesh,world,false,!vis);
                if (me.inst >= 0) {
                    me.mesh=true; me.visible=vis; ++placed;
                    a.level->bindWagon(a.A,me.inst,mesh);
                } else ++failed;
            } else if (ctrl || ref || me.kind == Ent::Barrier || me.kind == Ent::Button || me.isCable() || !vis) {
                // отдельный экземпляр: может пропасть или двигаться; движущиеся и силовые поля сталкиваются коробкой
                const bool cable = me.isCable();
                // A cable belongs to the non-blocking collision group, including moving feeds.
                int id = a.level->addPropInstance(a.A, mesh, world, !ctrl && !cable, !vis);
                if (id >= 0) {
                    me.inst = id; me.visible = vis; me.mesh = true; placed++;
                    if (cable) {
                        CableSurface surface;
                        auto scroll = [&](const char* name, float* uv) {
                            SqVal v = F(e, ext, name);
                            if (!v.isArray() || v.size() != 4) return;
                            for (int j=0; j<4; ++j) uv[j] = v.at(j).num(uv[j]);
                        };
                        scroll("UVScrollOn",surface.on);
                        scroll("UVScrollOff",surface.off);
                        surface.glow = F(e,ext,"EmissiveWhenOn").num(surface.glow);
                        surface.idle = F(e,ext,"EmissiveWhenOff").num(surface.idle);
                        a.level->setCable(id,surface);
                        a.level->setPowered(id,me.active);
                        LOGI("cable: #%d %s inst=%d powered=%d scroll=%.2f %.2f %.2f %.2f",self,me.name.c_str(),id,
                             int(me.active),surface.on[0],surface.on[1],surface.on[2],surface.on[3]);
                    } else if (ctrl) me.box = -2;
                } else failed++;
            } else if (a.level->addProp(a.A, mesh, world, true) ||
                       (me.kind == Ent::Generic && !has("explodable") && me.ev.empty() && decorSubstitute(mesh, world))) {
                placed++;
                W.ents[self].mesh = true;
            } else {
                LOGI("prop missing: %s (%s)", mesh.c_str(), a.level->error.c_str());
                failed++;
            }
        }
        instanceChildren(e, ext, world, depth, self);
        if (chain0.find("|door|") != std::string::npos) {
            World::Door d;
            d.owner = self;
            d.controller = W.find(self, ".controller");
            d.area = W.find(self, ".door_trigger");
            d.duration = F(e, ext, "OperateDuration").num(1.5f);
            auto linked = [&](const std::string& field) {
                std::string path = lower(F(e, ext, field.c_str()).str());
                return path.empty() ? -1 : W.find(self, "." + path);
            };
            d.occluder = linked("Occluder");
            for (int k = 0; k < 2; ++k) {
                auto slot = std::to_string(k+1);
                d.openPath[k] = linked("AnimpathOpen"+slot);
                d.closePath[k] = linked("AnimpathClose"+slot);
                d.button[k] = linked("Button"+slot);
            }
            if (d.controller >= 0 && d.openPath[0] >= 0 && d.closePath[0] >= 0) W.doors.push_back(d);
        }
    }
    SqVal pendingLayer;
    int layerCursor=0, layerRoot=-1;
    bool layerStep(const std::string& path) {
        if(!pendingLayer.isArray()) {
            layerCursor=0; layerRoot=-1;
            file(path,true);
        }
        if(!pendingLayer.isArray()) return true;
        const float identity[16]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        const auto limit=std::chrono::steady_clock::now()+std::chrono::milliseconds(14);
        const int n=pendingLayer.size();
        while(layerCursor<n) {
            entity(pendingLayer.at(layerCursor++),identity,0,layerRoot);
            if(layerCursor<n && std::chrono::steady_clock::now()>=limit) return false;
        }
        pendingLayer=SqVal();
        return true;
    }
    void file(const std::string& path,bool defer=false) {
        std::vector<uint8_t> d;
        if (!a.A.read(path, d)) return;
        SqVal r = a.S.runData(std::string(d.begin(), d.end()), path);
        float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        if (r.isArray()) {
            if(defer) pendingLayer=r;
            else children(r, I, -1, -1);
        }
        else if (r.isTable()) {
            if (startArea.empty()) startArea = r.get("DefaultAreaModifier").str();
            {   // MusicData.combat[].name — боевые треки уровня
                const SqVal music = r.get("MusicData");
                if (music.get("ambient_cnt").num() > 0) ambientMusic = music.get("name").str();
                SqVal cm = music.get("combat");
                for (int i = 0, c = cm.isArray() ? cm.size() : 0; i < c; i++) combatMusic.push_back(cm.at(i).get("name").str());
                SqVal c0 = cm.isArray() && cm.size() ? cm.at(0).get("pre_combat_time_after_combat") : SqVal();
                if (c0.valid()) combatAfter = c0.num(8);
            }
            int root = -1;
            // DLC area roots omit Name, but still declare the initial event chain.
            if (r.get("Name").str() == "level" || (!defer && r.get("OnLevelStarted").isArray())) {
                Ent E; E.name = "level"; float I2[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                memcpy(E.m0, I2, 64); memcpy(E.m, I2, 64); E.active = true;
                events(r, "", E);
                root = a.world.add(E);
            }
            if(defer) { pendingLayer=r.get("Objects"); layerRoot=root; }
            else children(r.get("Objects"), I, -1, root);
        }
    }
};

// расстановка объектов по шагам (sub): 0 — шаблоны, 1 — ссылки и level.nut, дальше по слою за шаг, в конце — итоги.
// true — готово. Между шагами main.cpp рисует кадр ролика загрузки
static std::unique_ptr<PropLoader> pendingProps;
static bool placePropsStep(App& a, const std::string& rhm, int& sub) {
    auto& LP=pendingProps;
    static std::vector<std::string> layers;
    static std::string dir, lp;
    static std::chrono::steady_clock::time_point t0;
    if (!a.scriptsOk) return true;
    if (sub == 0) {
        size_t e = rhm.find_last_of('/'), b = rhm.find_last_of('/', e - 1);
        dir = rhm.substr(b + 1, e - b - 1);
        t0 = std::chrono::steady_clock::now();
        LP.reset(new PropLoader(a, dir, rhm));
        lp = "data/scripts/gameplay/levels/" + dir + "/";
        layers = a.A.list(lp.c_str(), ".layer");
        a.world.clear();
        a.survival = {};
        sub = 1; return false;
    }
    PropLoader& L = *LP;
    if (sub == 1) {   // ссылки между объектами всех слоёв — до расстановки
        std::vector<uint8_t> d;
        if (a.A.read(lp + "level.nut", d)) L.scanRefs(std::string(d.begin(), d.end()));
        for (auto& f : layers) if (a.A.read(f, d)) L.scanRefs(std::string(d.begin(), d.end()));
        LOGI("world: ссылок %zu, путей %zu", L.refNames.size(), L.ctrlNames.size());
        L.file(lp + "level.nut");
        sub = 2; return false;
    }
    if (sub - 2 < (int)layers.size()) { if(L.layerStep(layers[sub - 2])) ++sub; return false; }
    if (L.fogFound) a.level->setFog(L.fogColor, L.fogDensity, std::min(L.fogMax, 0.9f));
    if (L.areaFound) {
        if (dir.find("_surv")!=std::string::npos) {
            // A small diffuse fill in the halls keeps silhouettes readable between local lights.
            const float floor=dir=="dlc0_hall_surv"?.145f:dir=="dlc1_factory_inside_surv"?.125f:.105f;
            auto& light=L.area;
            const float gain=std::max(0.f,floor-(light.ambient[0]+light.ambient[1]+light.ambient[2])/3.f);
            for(int k=0;k<3;k++) {
                light.ambient[k]+=gain;
                light.sun[k]*=dir=="dlc1_factory_inside_surv"?.65f:.86f;
            }
            light.gamma=std::min(1.02f,light.gamma);
            light.glowStr=std::min(1.25f,light.glowStr);
        }
        a.level->setArea(L.area);
    }
    {   // дождь: RainEnabled в зонах уровня (low3, low3b, low4, level11...), высота RainBoxMaxZ, fx_rain_cylinder_light — реже
        bool on = false; float top = 1e9f, k = 1;
        std::vector<uint8_t> rd;
        if (a.A.read(lp + "level.nut", rd)) {
            std::string s(rd.begin(), rd.end());
            on = s.find("RainEnabled = true") != std::string::npos;
            size_t p = s.find("RainBoxMaxZ = ");
            if (p != std::string::npos) top = (float)atof(s.c_str() + p + 14);
            if (s.find("fx_rain_cylinder_light") != std::string::npos) k = 0.35f;
        }
        {   char pv[8] = {0}; if (__system_property_get("debug.hr.rain", pv) > 0 && pv[0] == '1') on = true; }   // отладка: дождь на любом уровне
        if (top > 1e8f) top = 60.f;
        a.game.setRain(on, top, k);
        a.rainExposure=0; a.rainSampled=false;
        LOGI("rain: %s, верх %.1f, плотность %.2f", on ? "да" : "нет", top, k);
    }
    LOGI("lights %s: точечных %d, прожекторов %d (вниз %d), трубок %d, трубок-прожекторов %d; зона %s, фон %.2f %.2f %.2f, солнце %.2f %.2f %.2f",
         dir.c_str(), L.lightsN[0], L.lightsN[1], L.spotDown, L.lightsN[2], L.lightsN[3], L.areaFound ? "да" : "нет",
         L.area.ambient[0], L.area.ambient[1], L.area.ambient[2], L.area.sun[0], L.area.sun[1], L.area.sun[2]);
    a.spawns = L.spawns;
    a.pickups = L.pickups;
    a.physObjs = L.physObjs;
    a.skinProps = L.skinProps;
    a.combatMusic = L.combatMusic; a.ambientMusic = L.ambientMusic; a.combatAfter = L.combatAfter;
    LOGI("flares: %d (без лампы пропущено %d)", L.flaresN, L.flaresSkipped);
    for (auto& em : L.editorMeshes) LOGI("заглушка редактора пропущена: %s x%d", em.first.c_str(), em.second);
    // запас скрытых предметов для выпадения из врагов (Treasure: drop_hp_small, drop_energy_large...)
    a.drops.clear();
    float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -10000, 1};
    for (const char* n : {"hp_small", "hp_large", "energy_large", "energy_1_small", "energy_2_small"})
        for (int k = 0; k < 6; k++) { PickupInfo pi; if (L.pickup(n, I, true, pi)) a.drops.push_back(pi); }
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    LOGI("props %s: %d entities (%d переопределено), %d placed, %d missing, %zu templates, fog %s %.3f, %lld ms",
         dir.c_str(), L.entities, L.overridden, L.placed, L.failed, L.cache.size(), L.fogFound ? "yes" : "no", L.fogDensity, (long long)ms);
    LP.reset();
    return true;
}

static std::thread gLoadTh; static std::atomic<bool> gLoadDone{false};
static void loadJoin() { if (gLoadTh.joinable()) gLoadTh.join(); }
// загрузка уровня по этапам (по одному за кадр): между ними кадр ролика интро обновляется — картинка не замирает под звуком
// 0 — геометрия, 1 — объекты из шаблонов, 2 — сборка уровня и мира, 3 — игра (враги, физика, музыка), старт героя
#ifdef HR_PC
#include "scene_audit.inc"
#endif
static bool startLevelStep(App& a, int& stage, int& sub) {
    if (stage == 0) {
        stage = 1; sub = 0;
        loadJoin();
        if (a.level) a.level->destroy();
        a.level.reset(new Level());
        a.level->texUpscale = a.menu.flags.texUpscale;
        a.level->aniso = a.menu.flags.aniso;
        if (a.levels.empty()) return true;
        const std::string& p = a.levels[a.levelIdx % a.levels.size()];
        size_t lb = p.find("data/levels/");
        size_t ls = lb == std::string::npos ? std::string::npos : lb + 12;
        size_t le = ls == std::string::npos ? std::string::npos : p.find('/', ls);
        if (a.menuOk && ls != std::string::npos && le != std::string::npos) a.menu.loadLevelText(p.substr(ls, le - ls));
        if (a.hud.ok() && a.menuOk) a.hud.loadXray(a.A, a.menu.flags.lang);
        if (!a.level->begin(a.A, p)) {
            LOGI("level failed: %s", a.level->error.c_str());
            a.level->destroy(); a.level.reset();
            return true;
        }
        return false;
    }
    if (a.levels.empty()) return true;
    const std::string& p = a.levels[a.levelIdx % a.levels.size()];
    if (stage == 1) { if (sub == 0) a.spawns.clear(); if (placePropsStep(a, p, sub)) stage = 2; return false; }
    if (stage == 2) {   // склейка пакетов и сетка столкновений — в фоне (без GL), ролик идёт
        Level* L = a.level.get();
        gLoadDone = false;
        gLoadTh = std::thread([L]() { L->finishBatches(); L->finishCollision(); gLoadDone = true; });
        stage = 3; return false;
    }
    if (stage == 3) {
        if (!gLoadDone) return false;
        gLoadTh.join();
        a.level->uploadBatches();
        stage = 4; return false;
    }
    if (stage == 4) { a.world.build(*a.level); stage = 5; return false; }
    if (a.gameOk) {
#ifdef HR_DEBUG_ENEMY   // проверка: враги прямо перед стартом
        float sp0[3], sy0 = 0;
        if (levelStart(a, p, sp0, sy0)) {
            const char* ch[3] = {"bird_saw", "gorilla", "bird_bomb"};
            for (int k = 0; k < 3; k++) {
                SpawnInfo si; si.pos[0] = sp0[0] + cosf(sy0 + 3.14159f + 0.5f * (k - 1)) * (9 + 3 * k); si.pos[1] = sp0[1] + sinf(sy0 + 3.14159f + 0.5f * (k - 1)) * (9 + 3 * k); si.pos[2] = sp0[2] + 1;
                si.yaw = sy0; si.chain = ch[k]; a.spawns.insert(a.spawns.begin(), si);
            }
        }
#endif
        if (a.menu.flags.noEnemies) a.spawns.clear();
        a.game.god = a.menu.flags.god; a.game.infAmmo = a.menu.flags.infAmmo;
        a.game.setUnlockAll(a.menu.flags.unlockAll);
        a.upgradeOpen = false;
        a.game.loadWaypoints(a.A, p);
        a.game.startLevel(a.spawns, a.pickups, a.drops);
        a.game.startMusic(a.A, a.combatMusic, a.ambientMusic, a.combatAfter);
        a.game.setPhysics(a.physObjs, *a.level);
        a.game.setSkinProps(a.A, a.skinProps, *a.level);
        a.game.prepareTerminalAudio(a.menu.flags.lang);
        a.game.initProjMeshes(a.A, *a.level);
        a.game.attachWorld(&a.world, a.level.get());
        Checkpoint::watch(a);
        a.world.start();
        if (a.scriptsOk) a.survival.begin(a.A,a.S,hr::chapterId(p),a.menu.flags.noEnemies);
        int chapter=hr::chapterIndex(hr::chapterId(p));
        a.campaignPlaying=chapter<hr::chapterCount;
        if(a.campaignPlaying) { a.menu.campaign.chapter=chapter; saveCampaign(a); }
    }
#ifdef HR_PC
    if (!getenv("HR_NO_SCENE_LOG")) exportSceneAudit(a, p);
#endif
    if (getenv("HR_AUDIT")) {   // аудит: кнопки «в воздухе» (рядом нет геометрии) и объекты без модели
        Collision& C = a.level->col;
        int nb = 0, nf = 0, nm = 0;
        for (size_t i = 0; i < a.world.ents.size(); i++) {
            const Ent& E = a.world.ents[i];
            if (E.wantMesh && !E.mesh && E.kind != Ent::Phys && E.inst < 0) { nm++; LOGI("audit: нет модели %s (%s) у %.1f %.1f %.1f", E.name.c_str(), E.ext.c_str(), E.m[12], E.m[13], E.m[14]); }
            if (E.kind != Ent::Button) continue;
            nb++;
            const bool wasEnabled = C.auditGroupOn(E.inst);
            if (E.inst >= 0) C.setGroupOn(E.inst, false);
            float o[3] = {E.m[12], E.m[13], E.m[14]}, best = 1e9f;
            float dirs[12][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
            for (int k = 0; k < 3; k++) {   // и локальные оси объекта
                float l = sqrtf(E.m[k*4]*E.m[k*4] + E.m[k*4+1]*E.m[k*4+1] + E.m[k*4+2]*E.m[k*4+2]); if (l < 1e-4f) l = 1;
                for (int j = 0; j < 3; j++) { dirs[6 + k*2][j] = E.m[k*4+j] / l; dirs[7 + k*2][j] = -E.m[k*4+j] / l; }
            }
            for (auto& d : dirs) { float t; if (C.raycast(o, d, 3.f, t)) best = std::min(best, t); }
            float ground=0, normal=0;
            if (best>.8f && C.groundBelow(o[0],o[1],o[2]+.05f,o[2]-.05f,ground,normal))
                best = fabsf(ground-o[2]);
            if (E.inst >= 0) C.setGroupOn(E.inst, wasEnabled);
            const Ent* P = E.parent >= 0 ? &a.world.ents[E.parent] : nullptr;
            bool floating = best > 0.8f;
            if (floating) nf++;
            LOGI("audit: кнопка %s %s (%s) у %.2f %.2f %.2f, геометрия %.2f м, модель %d inst %d; родитель %s (%s) модель %d/%d",
                 floating ? "В ВОЗДУХЕ" : "ок", E.name.c_str(), E.ext.c_str(), o[0], o[1], o[2], best > 1e8f ? -1.f : best, (int)E.mesh, E.inst,
                 P ? P->name.c_str() : "-", P ? P->ext.c_str() : "-", P ? (int)P->wantMesh : 0, P ? (int)P->mesh : 0);
        }
        LOGI("audit: кнопок %d, в воздухе %d, объектов без модели %d", nb, nf, nm);
        // стены на путях ИИ: по рёбрам waypoints в оригинале ходят враги — препятствие на высоте груди подозрительно
        std::vector<float> seg; a.game.navSegments(seg);
        std::map<std::string, int> causes; int nblk = 0;
        for (size_t i = 0; i + 5 < seg.size(); i += 6) {
            for (float hz : {1.0f, 1.6f}) {
                float o[3] = {seg[i], seg[i + 1], seg[i + 2] + hz}, d[3] = {seg[i + 3] - seg[i], seg[i + 4] - seg[i + 1], seg[i + 5] - seg[i + 2]};
                float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                if (len < 0.8f) break;
                for (float& v : d) v /= len;
                float t;
                if (!C.raycast(o, d, len, t) || t < 0.25f || t > len - 0.25f) continue;
                std::string what;
                if (C.lastBox >= 0) {
                    what = C.boxShaped(C.lastBox) ? "коробка-форма" : "коробка-ГАБАРИТ";
                    int pe = a.game.physEntByBox(C.lastBox);
                    if (pe != -2) what += " физ. предмет " + (pe >= 0 && pe < (int)a.world.ents.size() ? a.world.ents[pe].ext : std::string("?"));
                    else for (const Ent& E : a.world.ents) if (E.box == C.lastBox) { what += " " + E.name + " (" + E.ext + ") kind " + std::to_string(E.kind) + (E.active ? " вкл" : " выкл") + (E.visible ? "" : " невидим"); break; }
                } else what = a.level->hitInfo(C.lastOwner, C.lastTag);
                float h[3] = {o[0] + d[0] * t, o[1] + d[1] * t, o[2] + d[2] * t};
                LOGI("audit: стена на пути ИИ у %.1f %.1f %.1f (h %.1f): %s", h[0], h[1], h[2], hz, what.c_str());
                causes[what]++; nblk++;
                break;
            }
        }
        LOGI("audit: рёбер путей %zu, перекрыто %d", seg.size() / 6, nblk);
        for (auto& c : causes) LOGI("audit: причина x%d: %s", c.second, c.first.c_str());
    }
    memcpy(a.cam, a.level->spawn, 12);
    a.yaw = 0; a.pitch = 0;
    float sp[3]{}, sy = 0;
    if (levelStart(a, p, sp, sy)) {
        memcpy(a.player.pos, sp, 12); a.yaw = sy;
        // опускаем на пол под точкой старта
        float gz, gn;
        if (a.level->col.groundBelow(sp[0], sp[1], sp[2] + 0.5f, sp[2] - 30.f, gz, gn)) a.player.pos[2] = gz;   // как в оригинале: от точки чуть выше
    } else {
        memcpy(a.player.pos, a.level->spawn, 12);
        a.player.pos[2] -= 2.f;
        memcpy(sp,a.player.pos,sizeof sp);
    }
    if(p.find("_surv/")!=std::string::npos) {
        // Check a level footprint and headroom. The factory marker is over a break in the floor.
        auto& c=a.level->col;
        auto clear=[&](float x,float y,float& z){
            float up;
            if(!c.groundBelow(x,y,sp[2]+.8f,sp[2]-1.7f,z,up) || up<.7f) return false;
            for(int j=0;j<4;j++) {
                float height,nz;
                if(!c.groundBelow(x+.42f*cosf(1.5707963f*j),y+.42f*sinf(1.5707963f*j),
                        z+.2f,z-.2f,height,nz) || nz<.68f) return false;
            }
            for(float h:{.4f,.94f,1.53f}) {
                float v[]={x,y,z+h},n[3];
                if(c.pushSphere(v,.365f,n)) return false;
            }
            return true;
        };
        bool placed=false;
        for(int ring=0;!placed && ring<=24;ring++) for(int j=0;j<(ring?24:1);j++){
            float a0=sy+j*.2617994f;
            float x=sp[0]+ring*.5f*cosf(a0),y=sp[1]+ring*.5f*sinf(a0),z;
            if(!clear(x,y,z)) continue;
            a.player.pos[0]=x; a.player.pos[1]=y; a.player.pos[2]=z+.02f;
            placed=true; break;
        }
        float eye[]={a.player.pos[0],a.player.pos[1],a.player.pos[2]+Player::eye};
        auto view=[&](float angle){
            float dir[]={cosf(angle),sinf(angle),0}, t=18.f;
            return c.raycast(eye,dir,18.f,t)?t:18.f;
        };
        if(view(sy)<5.f || p.find("factory_inside_surv/")!=std::string::npos){
            float best=-1;
            for(int j=0;j<24;j++) {
                float angle=-sy+j*.2617994f;
                float score=view(angle)+.35f*(view(angle-.42f)+view(angle+.42f))+.2f*cosf(angle+sy);
                if(score>best) { best=score; a.yaw=angle; }
            }
        }
        LOGI("survival: floor=%d spawn=%.2f %.2f %.2f heading=%.1f",int(placed),
             a.player.pos[0],a.player.pos[1],a.player.pos[2],a.yaw*57.29578f);
    }
    a.player.vel[0] = a.player.vel[1] = a.player.vel[2] = 0;
    a.player.onGround=false;
    a.fly = false;
#ifdef HR_PC
    if (const char* sp = getenv("HR_SPAWNREFS")) {   // отладка: точки появления врага (подстрока шаблона) и кто их включает
        for (auto& s : a.spawns) {
            if (s.chain.find(sp) == std::string::npos || s.ent < 0) continue;
            const Ent& E = a.world.ents[s.ent];
            std::string par = E.parent >= 0 ? a.world.ents[E.parent].name : "-";
            LOGI("spawnref %s (par %s) act %d at %.1f %.1f %.1f [%s]", E.name.c_str(), par.c_str(), E.active, s.pos[0], s.pos[1], s.pos[2], s.chain.c_str());
            for (auto& S2 : a.world.ents) for (auto& kv : S2.ev) for (auto& ac : kv.second)
                if (ac.obj == E.name || (ac.obj.size() > E.name.size() && ac.obj.compare(ac.obj.size() - E.name.size(), E.name.size(), E.name) == 0) || (!par.empty() && ac.obj.find(par) != std::string::npos && par != "-"))
                    LOGI("   <- %s.%s %s('%s')", S2.name.c_str(), kv.first.c_str(), ac.func.c_str(), ac.obj.c_str());
        }
    }
    if (const char* ls = getenv("HR_TPLIST")) {   // отладка: какие шаблоны с подстрокой есть на уровне
        std::map<std::string, int> cnt;
        for (auto& E : a.world.ents) if (E.chain.find(ls) != std::string::npos) cnt[E.chain.substr(0, E.chain.find('|'))]++;
        for (auto& kv : cnt) LOGI("tplist %s x%d", kv.first.c_str(), kv.second);
    }
    if (const char* nr = getenv("HR_NEAR")) {   // отладка: объекты у точки "x,y,z,r"
        float x = 0, y = 0, z = 0, r = 5;
        sscanf(nr, "%f,%f,%f,%f", &x, &y, &z, &r);
        for (auto& E : a.world.ents) {
            float dx = E.m[12] - x, dy = E.m[13] - y, dz = E.m[14] - z;
            if (dx * dx + dy * dy + dz * dz < r * r) LOGI("near %s [%s] %.1f %.1f %.1f inst %d box %d act %d vis %d destr %d", E.name.c_str(), E.chain.c_str(), E.m[12], E.m[13], E.m[14], E.inst, E.box, E.active, E.visible, E.destroyed);
        }
        float o[3] = {x, y, z}, t;
        for (int k = 0; k < 8; k++) { float d[3] = {cosf(k * 0.785f), sinf(k * 0.785f), 0}; bool h = a.level->col.raycast(o, d, 40, t); LOGI("near ray %d: %d %.1f", k, (int)h, h ? t : -1.f); }
        { float d[3] = {0, 0, -1}; bool h = a.level->col.raycast(o, d, 60, t); LOGI("near ray down: %d %.1f", (int)h, h ? t : -1.f); }
        { float d[3] = {0, 0, 1}; bool h = a.level->col.raycast(o, d, 60, t); LOGI("near ray up: %d %.1f", (int)h, h ? t : -1.f); }
    }
    if (const char* tq = getenv("HR_TPPOS")) {   // отладка: встать в точку "x,y,z,yaw°"
        float x = 0, y = 0, z = 0, yw = 0;
        if (sscanf(tq, "%f,%f,%f,%f", &x, &y, &z, &yw) >= 3) { a.player.pos[0] = x; a.player.pos[1] = y; a.player.pos[2] = z; a.yaw = yw * 3.14159f / 180; a.pitch = 0; }
        if (getenv("HR_FLY")) { a.fly = true; a.cam[0] = x; a.cam[1] = y; a.cam[2] = z + 1.6f; a.pitch = (float)atof(getenv("HR_FLY")) * 3.14159f / 180; }
    }
    if (const char* tp = getenv("HR_TPENT")) {   // отладка: встать перед объектом (имя или звено шаблона), HR_TPIDX — какой по счёту
        int want = getenv("HR_TPIDX") ? atoi(getenv("HR_TPIDX")) : 0, n = 0;
        float dist = getenv("HR_TPDIST") ? (float)atof(getenv("HR_TPDIST")) : 2.5f, side = getenv("HR_TPBACK") ? -1.f : 1.f;
        for (auto& E : a.world.ents) {
            if (E.name.find(tp) == std::string::npos && E.chain.find(tp) == std::string::npos) continue;
            if (n++ < want) continue;
            bool useX = getenv("HR_TPX") != nullptr;
            float ax = useX ? E.m[0] : E.m[4], ay = useX ? E.m[1] : E.m[5], l = sqrtf(ax * ax + ay * ay);
            if (l < 1e-3f) { ax = E.m[0]; ay = E.m[1]; l = sqrtf(ax * ax + ay * ay) + 1e-6f; }
            ax /= l; ay /= l; ax *= side; ay *= side;
            if (getenv("HR_TPFREE")) {   // первое свободное направление (без стены между объектом и точкой)
                for (int k = 0; k < 16; k++) {
                    float an = atan2f(ay, ax) + k * 0.3927f, dx = cosf(an), dy = sinf(an), t;
                    float o[3] = {E.m[12], E.m[13], E.m[14] + 1.2f}, d[3] = {dx, dy, 0};
                    if (!a.level->col.rayStatic(o, d, dist + 0.6f, t)) { ax = dx; ay = dy; break; }
                }
            }
            float x = E.m[12] + ax * dist, y = E.m[13] + ay * dist, gz, gn;
            a.player.pos[0] = x; a.player.pos[1] = y; a.player.pos[2] = E.m[14];
            if (a.level->col.groundBelow(x, y, E.m[14] + 1.5f, E.m[14] - 6.f, gz, gn)) a.player.pos[2] = gz;
            a.yaw = atan2f(E.m[13] - y, E.m[12] - x);
            float dz = E.m[14] - (a.player.pos[2] + Player::eye);
            a.pitch = atan2f(dz, dist);
            if (getenv("HR_FLY") && !getenv("HR_TPPOS")) { a.fly = true; a.cam[0] = x; a.cam[1] = y; a.cam[2] = E.m[14]; a.pitch = 0; }
            LOGI("debug tp: %s [%s] у %.1f %.1f %.1f, игрок %.1f %.1f %.1f", E.name.c_str(), E.chain.c_str(), E.m[12], E.m[13], E.m[14], a.player.pos[0], a.player.pos[1], a.player.pos[2]);
            break;
        }
    }
#endif
#ifdef HR_DEBUG_PICKUP   // проверка: встаём в 2.5 м от ближайшей аптечки/энергии, лицом к ней
    {
        const PickupInfo* best = nullptr; float bd = 1e9f;
        for (auto& p : a.pickups) {
            if (p.name.find("xp") != std::string::npos) continue;
            float dx = p.m[12] - a.player.pos[0], dy = p.m[13] - a.player.pos[1], d = dx * dx + dy * dy;
            if (d < bd) { bd = d; best = &p; }
        }
        if (best) {
            float gz, gn, x = best->m[12], y = best->m[13];
            a.player.pos[0] = x - 2.5f; a.player.pos[1] = y; a.player.pos[2] = best->m[14] + 0.2f;
            if (a.level->col.groundBelow(a.player.pos[0], a.player.pos[1], best->m[14] + 1.5f, best->m[14] - 3.f, gz, gn)) a.player.pos[2] = gz;
            a.yaw = 0; a.pitch = -0.35f;
            a.game.health = 40; a.game.ep1 = 60;
            LOGI("debug: next to %s at %.1f %.1f %.1f", best->name.c_str(), x, y, best->m[14]);
        }
    }
#endif
    Checkpoint::restore(a);
    if(Sandbox::isMap(hr::chapterId(p))) { a.sb.quality=a.menu.flags; a.sb.init(a); }
    return true;
}

#include "device_profile.inc"
static std::string levelDirName(const std::string& p);
static void beginLoad(App& a, bool intro);
#ifdef HR_PC
void platformMessage(const char* title, const char* text);   // platform_win.cpp, UTF-8
#endif
static void resetStory(App& a) {
    if (a.storyVoiceId) a.mixer.stopVoice(a.storyVoiceId,0.f);
    a.storyVoiceId = 0;
    a.storyVoiceHeld = false;
    a.checkedLookVoice = -1.f;
    a.story = {};
    a.storyQueue.clear();
    a.storyRemaining = 0.f;
    a.objectives.clear();
    a.objective = {};
    a.objectiveRemaining = 0;
}
static void startLevel(App& a) { resetStory(a); int s = 0, sub = 0; while (!startLevelStep(a, s, sub)) {} }

#ifndef HR_PC
// The provider can return content:// URIs that have no usable file-system path.
// Android's picker supplies seekable descriptors for the native catalogue and video readers.
static int selectedArchives(App& a) {
    ANativeActivity* activity=a.app->activity;
    JavaVM* vm=activity->vm;
    JNIEnv* env=nullptr;
    if (vm->AttachCurrentThread(&env,nullptr)!=JNI_OK) return 0;
    jclass cls=env->GetObjectClass(activity->clazz);
    auto videos=env->GetMethodID(cls,"showMovies","()Z");
    if (videos && !env->CallBooleanMethod(activity->clazz,videos)) a.introIdx=-2;
    if (env->ExceptionCheck()) env->ExceptionClear();
    auto open=env->GetMethodID(cls,"takeArchives","()[I");
    auto array=open ? (jintArray)env->CallObjectMethod(activity->clazz,open) : nullptr;
    if (env->ExceptionCheck()) { env->ExceptionClear(); array=nullptr; }
    std::vector<int> descriptors;
    if (array) {
        descriptors.resize(env->GetArrayLength(array));
        if (!descriptors.empty()) env->GetIntArrayRegion(array,0,(jsize)descriptors.size(),descriptors.data());
        env->DeleteLocalRef(array);
    }
    env->DeleteLocalRef(cls);
    vm->DetachCurrentThread();
    return a.A.openFds(std::move(descriptors));
}

static void reportStartup(App& a,int result) {
    LOGI("android startup: result=%d archives=%d levels=%zu menu=%d",result,(int)a.archivesOk,a.levels.size(),(int)a.menuOk);
    ANativeActivity* activity=a.app->activity;
    JNIEnv* env=nullptr;
    if (activity->vm->AttachCurrentThread(&env,nullptr)!=JNI_OK) { ANativeActivity_finish(activity); return; }
    jclass cls=env->GetObjectClass(activity->clazz);
    auto method=env->GetMethodID(cls,"startupResult","(I)V");
    if (method) env->CallVoidMethod(activity->clazz,method,(jint)result);
    if (env->ExceptionCheck()) { env->ExceptionClear(); ANativeActivity_finish(activity); }
    env->DeleteLocalRef(cls);
    activity->vm->DetachCurrentThread();
}
#endif

static bool initGL(App& a) {
#ifndef HR_PC
    a.startupError=1;
#endif
    a.dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(a.dpy, nullptr, nullptr);
    const EGLint attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                           EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8, EGL_NONE};
    EGLConfig cfg; EGLint n;
    if (!eglChooseConfig(a.dpy, attr, &cfg, 1, &n) || n < 1) return false;
    a.surf = eglCreateWindowSurface(a.dpy, cfg, a.app->window, nullptr);
    const EGLint ca[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE};
    a.ctx = eglCreateContext(a.dpy, cfg, EGL_NO_CONTEXT, ca);
    if (a.surf == EGL_NO_SURFACE || a.ctx == EGL_NO_CONTEXT || !eglMakeCurrent(a.dpy, a.surf, a.surf, a.ctx)) return false;
    eglQuerySurface(a.dpy, a.surf, EGL_WIDTH, &a.W); eglQuerySurface(a.dpy, a.surf, EGL_HEIGHT, &a.H);
    LOGI("GL: %s / %s, %dx%d", glGetString(GL_RENDERER), glGetString(GL_VERSION), a.W, a.H);

    a.uiProg = compileProgram(UI_VS, UI_FS);
    a.uRect = glGetUniformLocation(a.uiProg, "uRect"); a.uScreen = glGetUniformLocation(a.uiProg, "uScreen");
    a.uColor = glGetUniformLocation(a.uiProg, "uColor"); a.uShape = glGetUniformLocation(a.uiProg, "uShape");
    float q[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glGenVertexArrays(1, &a.uiVao); glBindVertexArray(a.uiVao);
    glGenBuffers(1, &a.uiVbo); glBindBuffer(GL_ARRAY_BUFFER, a.uiVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(q), q, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glBindVertexArray(0);

    if (!a.archivesOk) {
#ifdef HR_PC
        std::string dir = a.app->activity->externalDataPath ? a.app->activity->externalDataPath : "";
        // Desktop wrappers can supply a data folder in the local config directory.
        if (a.app->activity->internalDataPath) {
            if (FILE* f = fopen((std::string(a.app->activity->internalDataPath) + "/gamedir.txt").c_str(), "rb")) {
                char buf[1024]; size_t n = fread(buf, 1, sizeof buf - 1, f); fclose(f);
                while (n && (unsigned char)buf[n - 1] <= ' ') n--;
                if (n) dir.assign(buf, n);
            }
        }
        int n2 = a.A.open(dir);
#else
        const char* dirLabel="selected folder";
        const int n2=selectedArchives(a);
        const std::string dir=dirLabel;
        if (n2<=0 || !a.A.count()) { a.startupError=2; return false; }
#endif
        a.archivesOk = n2 > 0;
        Sandbox::mount(a);
        LOGI("data dir %s: %d archives, %zu files", dir.c_str(), n2, a.A.count());
        for (auto& p : a.A.list("data/levels/", ".rhm")) {
            // только основная геометрия: data/levels/<уровень>/<файл>.rhm
            if (std::count(p.begin(), p.end(), '/') == 3 && a.A.has(p.substr(0, p.size() - 4) + ".metabin")) a.levels.push_back(p);
        }
        std::stable_sort(a.levels.begin(),a.levels.end(),[](const std::string& l,const std::string& r){
            return hr::chapterIndex(hr::chapterId(l))<hr::chapterIndex(hr::chapterId(r));
        });
        for (auto& l : a.levels) LOGI("level: %s", l.c_str());
#ifndef HR_PC
        if (a.levels.empty()) { a.startupError=3; return false; }
#endif
    }
    if (!a.scriptsOk) a.scriptsOk = a.S.init();
    if (!a.mixerOk && !getenv("HR_SMOKE")) a.mixerOk = a.mixer.start();
    if (a.archivesOk && !a.gameOk) {
        a.gameOk = a.game.init(a.A, a.mixerOk ? &a.mixer : nullptr, a.scriptsOk ? &a.S : nullptr);
        if(a.gameOk) openCampaign(a);
    }
    if (a.archivesOk && !a.hud.ok()) a.hud.init(a.A);
    if (a.archivesOk && a.hud.ok()) a.hud.loadXray(a.A, a.menu.flags.lang);
    if (a.archivesOk && !a.screens.ok()) a.screens.init(a.A, a.menu.flags.lang);
    if (a.archivesOk && !a.menuOk) {
        a.menu.assets = a.app->activity->assetManager;
        if (a.app->activity->internalDataPath) a.menu.cfgPath = std::string(a.app->activity->internalDataPath) + "/menu.cfg";
    }
    if (a.archivesOk && !a.menuOk) a.menuOk = a.menu.init(a.A, a.mixerOk ? &a.mixer : nullptr, &a.hud, a.levels);
#ifndef HR_PC
    if (!a.menuOk || !a.gameOk) { a.startupError=4; return false; }
#endif
    detectDeviceProfile(a);
    if (a.menuOk && !a.world.storyCall) a.world.storyCall = [&a](const Ent& E) {
        const int source = int(&E - a.world.ents.data());
        if (E.storyKind >= 3) {
            if (E.objectiveId.empty()) return;
            a.objectives[E.objectiveId].source = source;
            if (!E.storyBriefing || (E.storyDesc.empty() && E.storyVoice.empty())) {
                commitObjective(a,source);
                return;
            }
        }
        App::StoryLine line{E.storyText, E.storyTitle, E.storyDesc, E.storyPortrait, E.storyVoice};
        line.source = source;
        line.hint = E.storyHint;
        if (E.chain.find("script_subtitle") != std::string::npos) line.subtitleEnt = source;
        if (a.storyQueue.size() < 32 || E.storyKind >= 2 || line.subtitleEnt >= 0 || E.ev.count("OnMessageShown"))
            a.storyQueue.push_back(std::move(line));
    };
#ifdef HR_PC
    if (getenv("HR_HELP")) {   // -help: все параметры запуска и список уровней
        std::string t = "Dimobox HR Redux — параметры запуска (dimobox)\n\n"
            "-window            в окне\n"
            "-novid             без ролика разработчиков при запуске\n"
            "+map <уровень>     сразу загрузить уровень (без меню, с экраном загрузки)\n"
            "-god               бессмертие\n"
            "-noclip            полёт сквозь стены (в игре — клавиша V)\n"
            "-pos x,y,z,yaw     встать в точку уровня\n"
            "-vr / -vremu       VR (OpenXR) / эмулятор VR\n"
            "-data <папка>      папка с данными игры\n"
            "-console           окно консоли с логом\n"
            "-help              это окно\n\n"
            "Пример: DimoboxHRRedux.exe -window +map dlc1_factory_inside -god\n\nУровни:\n";
        for (auto& l : a.levels) t += "  " + levelDirName(l) + "\n";
        platformMessage("Dimobox HR Redux — help", t.c_str());
        exit(0);
    }
    if (getenv("HR_GOD") && a.menuOk) a.menu.flags.god = true;
    if (const char* mp = getenv("HR_MAP")) {   // +map <папка>: сразу в уровень, без меню
        bool found = false;
        for (size_t i = 0; i < a.levels.size(); i++) if (levelDirName(a.levels[i]) == mp) { a.levelIdx = (int)i; found = true; }
        if (found && a.menuOk) { a.inMenu = false; beginLoad(a, true); a.last = std::chrono::steady_clock::now(); return true; }   // через обычный экран загрузки
        if (!found) LOGI("+map %s: нет такого уровня", mp);
    }
#endif
    if (!a.inMenu || !a.menuOk) { a.inMenu = false; beginLoad(a,false); }
    else if (a.introIdx == -1 && !getenv("HR_NOVID") && a.A.has("data/cs/intro_fwh.avi")) {   // интро: intro_fwh, gambitious_logo_hr, intro_hr
        a.introIdx = 0;
        a.load.beginMovie(a.A, a.mixerOk ? &a.mixer : nullptr, "data/cs/intro_fwh.avi", "intro_fwh");
    }
    a.last = std::chrono::steady_clock::now();
    return true;
}

static std::string levelDirName(const std::string& p) {   // data/levels/level2/level2.rhm -> level2
    size_t e = p.rfind('/'); if (e == std::string::npos || e == 0) return "";
    size_t b = p.rfind('/', e - 1);
    return p.substr(b == std::string::npos ? 0 : b + 1, e - (b == std::string::npos ? 0 : b + 1));
}
// загрузка уровня с экраном загрузки: intro — ролик before_<уровень> (из меню), иначе loading_N (после смерти)
static void releaseLevel(App& a) {
    a.defeat={};a.checkpointNotice=0;
    a.world.checkpointCall={};
    a.sb.close(a);
    // No collision worker, callback or renderer may outlive its Level.
    loadJoin();
    pendingProps.reset();
    a.game.attachWorld(nullptr,nullptr);
    a.game.setLightLevel(nullptr);
    a.world.clear();
    a.survival = {};
    a.world.lvl=nullptr;
    a.world.physCall={}; a.world.spawnCall={}; a.world.wakeCall={};
    a.world.shakeCall={}; a.world.sound={};
    a.spawns.clear(); a.pickups.clear(); a.physObjs.clear(); a.skinProps.clear();
    a.useEnt=-1; a.upgradeOpen=false;
    if(a.level) { a.level->destroy(); a.level.reset(); }
}

static void beginLoad(App& a, bool intro) {
    saveCampaign(a); a.campaignPlaying=false;
    a.motion = ViewMotion{};
    a.dashT = a.dashCd = a.fovKick = 0;
    if (a.gameOk) { a.game.stopSounds(); a.game.stopMusic(); }
    resetStory(a);
    releaseLevel(a);
    std::string lvl = a.levels.empty() ? "" : levelDirName(a.levels[a.levelIdx % a.levels.size()]);
    a.load.begin(a.A, a.mixerOk ? &a.mixer : nullptr, lvl, a.menu.flags.lang, intro);
    a.loadPending = true; a.loadStage = 0; a.loadSub = 0;
    a.fireId = -1; a.stick.id = -1; a.look.id = -1; a.btnHeld = 0;
    LOGI("loading: %s (%s)", lvl.c_str(), intro ? "интро" : "loading");
}

static void vrSandboxDestroy();
static void termGL(App& a) {
    vrSandboxDestroy();
    a.deathArt.destroy();
    loadJoin();
    saveCampaign(a); a.campaignPlaying=false;
    if(a.introIdx>=0) a.introIdx=-2;
    releaseLevel(a);
    a.load.destroy(); a.loadPending = false;
    a.mixer.stopAll();
    if (a.menuOk) { a.menu.destroy(); a.menu.~Menu(); new (&a.menu) Menu(); a.menuOk = false; }
    if (a.fbo) { glDeleteFramebuffers(1, &a.fbo); glDeleteRenderbuffers(2, a.fbRb); a.fbo = 0; a.fbW = a.fbH = 0; }
    a.terminal.release();
    a.releaseDepthTargets();
    for (GLuint& p:a.depthProg) { if (p) glDeleteProgram(p); p=0; }
    if (a.depthVao) glDeleteVertexArrays(1,&a.depthVao);
    a.depthVao=0; a.depthFxBlocked=false; a.fboFail=false;
    if (a.fbTex) glDeleteTextures(1, &a.fbTex);
    for (int i = 0; i < 2; i++) { if (a.blTex[i]) glDeleteTextures(1, &a.blTex[i]); if (a.blFbo[i]) glDeleteFramebuffers(1, &a.blFbo[i]); a.blTex[i] = a.blFbo[i] = 0; }
    for (GLuint& p : a.blProg) { if (p) glDeleteProgram(p); p = 0; }
    if (a.blVao) glDeleteVertexArrays(1, &a.blVao);
    a.fbTex = a.blVao = 0;
    if (a.gameOk) { a.game.destroy(); a.game.~Game(); new (&a.game) Game(); a.gameOk = false; }
    a.hud.destroy();
    a.screens.destroy();
    if (a.dpy != EGL_NO_DISPLAY) {
        eglMakeCurrent(a.dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (a.ctx != EGL_NO_CONTEXT) eglDestroyContext(a.dpy, a.ctx);
        if (a.surf != EGL_NO_SURFACE) eglDestroySurface(a.dpy, a.surf);
        eglTerminate(a.dpy);
    }
    a.dpy = EGL_NO_DISPLAY; a.ctx = EGL_NO_CONTEXT; a.surf = EGL_NO_SURFACE;
}

static void uiRect(App& a, float x, float y, float w, float h, float r, float g, float b, float al, float shape) {
    glUniform4f(a.uRect, x, y, w, h); glUniform4f(a.uColor, r, g, b, al); glUniform1f(a.uShape, shape);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// Coordinates are in panel heights, shared by drawing, hover and touch.
#include "sandbox_menu.inc"
#include "defeat.inc"
struct TerminalLayout {
    float x, y, s;
    TerminalLayout(float width, float height, bool surface=false) {
        s = surface ? height : std::min(height * .84f, width / 1.60f);
        x = (width - 1.48f * s) * .5f;
        y = (height - s) * .5f;
    }
    static float row(int i) { return .208f + i * .17f; }
    int hit(float px, float py) const {
        if (s <= 0) return -1;
        px = (px - x) / s; py = (py - y) / s;
        if (px < .04f || px > 1.44f) return -1;
        for (int i = 0; i < 3; ++i) if (py >= row(i) && py <= row(i) + .153f) return i;
        return py >= .85f && py <= .97f && px >= 1.03f ? 3 : -1;
    }
};

static int terminalHit(App& a,float x,float y) {
    const float w=a.cardboard && !a.fboFail ? a.W*.5f : (float)a.W;
    if (!a.terminal.mapped) return TerminalLayout(w,a.H).hit(x,y);
    float u=0,v=0;
    if (!a.terminal.pick(x*2/w-1,1-y*2/a.H,u,v)) return -1;
    int item=TerminalLayout(1.5f,1.f,true).hit(u*1.5f,v);
    if (item>=0 && item<3 && a.time-a.terminal.openedAt<.6f+item*.2f) return -1;
    return item;
}

static void paintTerminal(App& a,bool surface) {
    TerminalLayout panel(a.W, a.H,surface);
    Game& g = a.game;
    bool en = a.menu.flags.lang == 1;
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(a.uiProg); glBindVertexArray(a.uiVao);
    glUniform2f(a.uScreen, (float)a.W, (float)a.H);
    auto rect = [&](float x, float y, float w, float h, float r, float green, float b) {
        uiRect(a,panel.x+x*panel.s,panel.y+y*panel.s,w*panel.s,h*panel.s,r,green,b,.96f,0);
    };
    if (!surface) uiRect(a,0,0,(float)a.W,(float)a.H,.01f,.025f,.045f,.54f,0);
    rect(0,0,1.48f,1,.009f,.034f,.046f);
    const int choice=a.upgradeSel;
    const bool full=g.upgradeLevel[choice]>=Game::upgradeMax;
    const float age=std::max(0.f,a.time-a.terminal.selectionAt);
    const float pulse=.91f+.08f*sinf(a.time*4.8f);
    rect(.069f,.178f,1.35f,.002f,.09f,.48f,.49f);
    rect(.069f,.823f,1.35f,.002f,.09f,.48f,.49f);
    rect(1.034f,.857f,.39f,.104f,.038f,.157f,.18f);
    for(int i=0;i<3;i++) {
        const float y=panel.row(i);
        const bool active=i==choice;
        if(active) {
            rect(.126f,y+.014f,1.275f,.133f,.022f,.133f,.157f);
            rect(.133f,y+.144f,1.248f*std::min(1.f,.08f+age*5.f),.003f,.025f,.79f,.76f);
        }
        for(int j=0;j<Game::upgradeMax;j++){
            const bool bought=j<g.upgradeLevel[i];
            rect(.805f+j*.059f,y+.093f,.051f,.012f,bought?.98f:.1f,bought?.63f:.28f,bought?.15f:.31f);
        }
    }
    Font& font=a.menu.uiFont();
    const float matrix[16]={2.f/a.W,0,0,0,0,2.f/a.H,0,0,0,0,-1,0,-1,-1,0,1};
    auto sprite=[&](const std::string& id,float x,float y,float h,float opacity,float w=0.f){
        const bool text=id.find("name_")!=std::string::npos || id.find("digit_")!=std::string::npos;
        a.hud.panelSprite(matrix,id.c_str(),panel.x+x*panel.s,a.H-panel.y-y*panel.s,h*panel.s,
                          text?1.f:.416f,1.f,.992f,opacity,w*panel.s);
    };
    auto label=[&](const std::string& str,float x,float y,float width,float h,float r,float green,float b,int align=0) {
        float px=h*panel.s;
        px*=std::min(1.f,width*panel.s/std::max(1.f,font.width(str,px)));
        font.draw(matrix,str,panel.x+x*panel.s,a.H-panel.y-y*panel.s,px,r,green,b,1,align);
    };
    // Same localized atlas as upgrade_main and upgrade_menu. Render against the curved glass UVs.
    sprite("upg_menu_frame_h",.36f,.134f,.091f,.95f,.6f);
    sprite("upg_menu_frame_v",.078f,.46f,.556f,.93f,.106f);
    for(int i=0;i<3;i++) {
        const bool sel=i==choice;
        const float cy=panel.row(i)+.077f;
        const std::string suffix=std::to_string(i);
        const float bright=sel?1.f:.74f;
        sprite("upg_menu_ext_"+suffix+"a",.196f,cy,.144f,bright);
        sprite("upg_menu_icon_"+suffix,.184f,cy,sel?.129f:.108f,sel?pulse:bright);
        sprite("upg_menu_"+suffix,.452f,cy,.14f,bright,.368f);
        sprite("upg_menu_ext_"+suffix,.716f,cy,.14f,bright,.16f);
        if(a.hud.has(("upg_menu_name_"+suffix).c_str()))
            sprite("upg_menu_name_"+suffix,.451f,cy,.082f,1.f);
        else label(i==0?"CLN":i==1?"NRG":en?"Armor":"Броня",.45f,cy-.029f,.33f,.068f,1.f,.95f,.8f,1);
        sprite("upg_digit_"+std::to_string(g.upgradeLevel[i]),.714f,cy,.087f,1);
        if(sel) sprite("upg_menu_arrow",1.366f+.01f*sinf(6*a.time),cy,.061f,pulse);
    }
    label(en?"UPGRADES":"УЛУЧШЕНИЯ",.085f,.029f,.56f,.079f,.53f,.98f,.95f);
    label(std::to_string((int)g.xp)+" XP",1.39f,.033f,.39f,.084f,1,.68f,.24f,2);
    label(std::string(en?"Installed   ":"Установлено   ")+std::to_string(g.totalUpgrades())+" / 12",
          1.39f,.116f,.64f,.047f,.49f,.78f,.8f,2);
    for(int i=0;i<3;i++) {
        float y=panel.row(i);
        bool maxed=g.upgradeLevel[i]>=Game::upgradeMax;
        bool afford=maxed || g.xp>=g.upgradeCost(i);
        label(i==2?(en?"Armor":"Броня"):i?"NRG":"CLN",.808f,y+.026f,.222f,.05f,.64f,.92f,.91f);
        label(maxed?(en?"MAX":"МАКС."):std::to_string(g.upgradeCost(i))+" XP",1.314f,y+.044f,.257f,.064f,
              afford?.44f:1,afford?.96f:.65f,afford?.82f:.24f,2);
    }
    std::string hint;
    if(a.time<a.upgradeNoticeUntil) hint=a.upgradeNotice;
    else if(full) hint=en?"Maximum tier reached":"Достигнут максимальный уровень";
    else if(choice==2) hint=(en?"Armor capacity   ":"Запас брони   ")+std::to_string((int)g.maxArmor())+"   +15";
    else hint=(en?"Modes   ":"Режимы   ")+std::to_string(g.availableModes(choice))+" / 5"+
        (a.menu.flags.unlockAll ? (en?"     All modes open":"     Открыты все режимы"):(en?"     +1 mode":"     +1 режим"));
    label(hint,.118f,.747f,1.24f,.053f,.93f,.79f,.52f);
#ifdef HR_PC
    label(en?"Enter   Buy     1–3   Quick buy":"Enter   Купить     1–3   Быстрая покупка",.079f,.883f,.91f,.048f,.7f,.89f,.9f);
    label(en?"Esc   Exit":"Esc   Выход",1.23f,.88f,.34f,.05f,.86f,1,1,1);
#else
    label(en?"Tap a category to buy":"Коснитесь категории для покупки",.079f,.883f,.91f,.048f,.7f,.89f,.9f);
    label(en?"Exit":"Выход",1.23f,.88f,.34f,.05f,.86f,1,1,1);
#endif
}

// eye: Cardboard — рисуем в кадр одного глаза (FBO fbW x fbH) только панели на оружии и экранный HUD, без кнопок/крови
static void drawTerminal(App& a) {
    auto& screen=a.terminal;
    if (a.upgradeSel!=screen.lastSelection) {
        screen.lastSelection=a.upgradeSel; screen.selectionAt=a.time;
        if (!a.game.terminalAction) {
            a.game.terminalAction=3;
            a.game.terminalCue(Game::TerminalCue::Hover);
        }
    }
    if (a.cardboard || !screen.prepare(a.A,a.renderScale<.7f || sizeof(void*)==4)) {
        screen.mapped=false; paintTerminal(a,false); return;
    }
    GLint prior,viewport[4];
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&prior); glGetIntegerv(GL_VIEWPORT,viewport);
    glBindFramebuffer(GL_FRAMEBUFFER,screen.fbo);
    glViewport(0,0,screen.width,screen.height);
    glClearColor(.01f,.04f,.06f,1); glClear(GL_COLOR_BUFFER_BIT);
    const int w=a.W,h=a.H;
    a.W=screen.width; a.H=screen.height;
    paintTerminal(a,true);
    a.W=w;a.H=h;
    glBindFramebuffer(GL_FRAMEBUFFER,prior); glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    screen.draw(a.time);
}

static void drawStoryHud(App& a, int width, int height) {
    if (!a.inMenu && !a.loadPending && !a.upgradeOpen && a.menuOk) {
        a.survival.draw(width,height,a.menu);
        if (a.storyRemaining > 0.f)
            a.hud.drawStory(width,height, a.menu, a.story.title, a.story.description.empty() ? a.story.text : a.story.description,
                            a.story.speaker, a.storyAge, a.storyRemaining, a.story.subtitleEnt >= 0, a.story.hint);
        if (a.objectiveRemaining > 0.f) {
            const char* status = a.objective.status == Ent::Available ? "UI_message_objective_added" :
                                 a.objective.status == Ent::Completed ? "UI_message_objective_completed" : "UI_message_objective_failed";
            a.hud.drawStory(width,height,a.menu,status,a.objective.title,"",5.f-a.objectiveRemaining,a.objectiveRemaining,false,false,true);
        }
        if (a.world.currentLook >= 0 && (a.storyRemaining <= 0.f || a.objectiveRemaining <= 0.f)) {
            const Ent& e = a.world.ents[a.world.currentLook];
            const float age = a.world.time - a.world.lookSince;
            a.hud.drawStory(width,height,a.menu,"",e.storyText,e.storyPortrait,age,1.f,false,e.storyHint,a.storyRemaining > 0.f);
        }
    }
}

static void drawUI(App& a, float progress, bool eye = false) {
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(a.uiProg); glBindVertexArray(a.uiVao);
    glUniform2f(a.uScreen, (float)a.W, (float)a.H);
    if (progress < 1.f && !eye) {   // полоса загрузки
        float w = a.W * 0.5f, x = a.W * 0.25f, y = a.H * 0.5f;
        uiRect(a, x, y, w, a.H * 0.02f, 0.2f, 0.2f, 0.22f, 1, 0);
        uiRect(a, x, y, w * progress, a.H * 0.02f, 1.0f, 0.48f, 0.1f, 1, 0);
    }
    bool hud = a.gameOk && !a.fly && a.level && a.level->ready() && !a.upgradeOpen;
    if (hud) {
        Game& g = a.game;
        if (!eye) g.drawBlood(a.W, a.H, a.yaw);   // кровь на экране, как hud/blood_big + damage_indicator
        glUseProgram(a.uiProg); glBindVertexArray(a.uiVao); glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
        if (g.hurt > 0 && !eye) uiRect(a, 0, 0, (float)a.W, (float)a.H, 0.8f, 0.05f, 0.02f, g.hurt * 0.12f, 0);   // лёгкая красная вспышка
        HudState hs;
        hs.health = g.health; hs.healthMax = g.maxHealth(); hs.shield = g.armor; hs.shieldMax = g.maxArmor();
        hs.ammo = g.ammo(); hs.hitMark = g.hitMark; hs.hurt = g.hurt;
        hs.energy = g.ammoFrac();
        hs.energyWeapon = g.weapon() == 1; hs.weaponIcon = g.modeIndex(); hs.modeShow = g.modeShowT; hs.reload = g.reloadFrac(); hs.katana = g.katanaOn();
        hs.sprint = std::max(0.f, std::min(1.f, a.stamina / 3.f));
        hs.scan = g.scan.on; hs.scanT = g.scan.t; hs.scanType = g.scan.type;
        hs.scanHp = g.scan.hp; hs.scanShield = g.scan.shield; hs.scanDist = g.scan.dist; hs.scanDanger = g.scan.danger;
        hs.xp = std::min(1.f, g.xp / (float)std::min(g.upgradeCost(0), g.upgradeCost(2)));
        if (g.panelsOk) a.hud.drawPanels(g.panelBars, g.panelStats, hs, a.time);
        if (g.panelsOk && a.menuOk && a.menu.uiFont().ok()) {   // hud_bars.aix info_name: название режима по краю кольца (redux.uni weapon_name_*)
            static std::string cache[2][5]; static bool got = false;
            if (!got) {
                static const char* D[2][5] = {{"Rifle", "Shotgun", "Grenade", "RPG", "Mines"}, {"Plasma", "Blaster", "Mortar", "Railgun", "Smartgun"}};
                for (int w = 0; w < 2; w++) for (int k = 0; k < 5; k++)
                    cache[w][k] = a.menu.text(std::string(w ? "weapon_name_el_" : "weapon_name_kin_") + std::to_string(k), D[w][k]);
                got = true;
            }
            static std::string kname = a.menu.text("weapon_name_katana", "Katana");
            const std::string& nm = hs.katana ? kname : cache[hs.energyWeapon ? 1 : 0][std::max(0, std::min(4, hs.weaponIcon))];
            Font& F = a.menu.uiFont();
            // вкатывается поворотом за 0.5 с после смены режима (rotation 0.77 -> 1.02), дальше стоит
            float st = std::max(0.f, std::min(1.f, (2.f - hs.modeShow) / 0.5f)), e = 1 - (1 - st) * (1 - st);
            float ang = (0.91f + 0.25f * e) * 6.2831853f - 6.2831853f;   // доли оборота -> радианы (итог ~0.12 оборота: вдоль левого верха кольца)
            float h = 0.13f, wdt = F.width(nm, h);
            if (wdt > 0.5f) { h *= 0.5f / wdt; wdt = 0.5f; }
            float c = cosf(ang), s = sinf(ang);
            float L[16] = {c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0.1f, 0.68f, 0, 1}, M[16];
            for (int col = 0; col < 4; col++) for (int r = 0; r < 4; r++) {
                float v = 0; for (int i = 0; i < 4; i++) v += g.panelBars[i * 4 + r] * L[col * 4 + i];
                M[col * 4 + r] = v;
            }
            float al = e;
            float cr = hs.katana ? 0.85f : hs.energyWeapon ? 0.f : 1.f, cg = hs.katana ? 0.85f : hs.energyWeapon ? 1.f : 0.15f, cb = hs.katana ? 0.9f : hs.energyWeapon ? 1.f : 0.1f;
            glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            F.draw(M, nm, 0, h * 0.5f, h * 1.15f, cr * 0.6f, cg * 0.6f, cb * 0.6f, al * 0.35f, 1);   // мягкое свечение (intensity_power 3)
            F.draw(M, nm, 0, h * 0.5f, h, cr * 1.4f, cg * 1.4f, cb * 1.4f, al, 1);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        }
        if (eye) {
            a.hud.drawScreen(a.fbW / 2, a.fbH, hs, a.time);
            drawStoryHud(a,a.fbW/2,a.fbH); // одна раскладка на оба глаза Cardboard
            return;
        }
        a.hud.drawScreen(a.W, a.H, hs, a.time);
        glUseProgram(a.uiProg); glBindVertexArray(a.uiVao); glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
#ifndef HR_PC   // экранные кнопки — только для сенсорного экрана
        float r[4]; btnRect(a, 4, r);
        uiRect(a, r[0], r[1], r[2], r[3], 1.0f, 0.3f, 0.15f, a.fireId >= 0 ? 0.7f : 0.35f, 2);
        uiRect(a, r[0] + r[2] * 0.3f, r[1] + r[3] * 0.3f, r[2] * 0.4f, r[3] * 0.4f, 1.0f, 0.45f, 0.2f, 0.85f, 1);
        // смена оружия: оранжевый — CLN, голубой — NRG; режим — точки по номеру
        bool nrg = g.weapon() == 1;
        btnRect(a, 5, r);
        uiRect(a, r[0], r[1], r[2], r[3], nrg ? 0.3f : 1.0f, nrg ? 0.9f : 0.45f, nrg ? 1.0f : 0.15f, 0.4f, 2);
        uiRect(a, r[0] + r[2] * 0.25f, r[1] + r[3] * 0.25f, r[2] * 0.5f, r[3] * 0.5f, nrg ? 1.0f : 0.3f, nrg ? 0.45f : 0.9f, nrg ? 0.15f : 1.0f, 0.75f, 1);
        btnRect(a, 6, r);
        uiRect(a, r[0], r[1], r[2], r[3], 1, 1, 1, 0.3f, 2);
        for (int k = 0; k < 5; k++) {
            float d = r[2] * 0.12f, x = r[0] + r[2] * 0.5f + (k - 2) * d * 1.4f - d * 0.5f, y = r[1] + r[3] * 0.5f - d * 0.5f;
            bool on = k == g.modeIndex();
            uiRect(a, x, y, d, d, on ? (nrg ? 0.3f : 1.f) : 1, on ? (nrg ? 0.9f : 0.45f) : 1, on ? (nrg ? 1.f : 0.15f) : 1, on ? 0.95f : 0.35f, 1);
        }
#endif
    }
    if (a.gameOk && a.useEnt >= 0 && !a.upgradeOpen && !eye) {
        float r[4]; btnRect(a, 7, r);
        if (a.menuOk && a.menu.uiFont().ok()) {
#ifdef HR_PC
            a.hud.drawUse(a.W, a.H, a.menu, a.W * .5f, a.H * .60f, a.time);
#else
            a.hud.drawUse(a.W, a.H, a.menu, r[0] + r[2] * .5f, r[1] + r[3] * .5f, a.time);
#endif
            glUseProgram(a.uiProg); glBindVertexArray(a.uiVao);
        } else {
        float pulse = 0.45f + 0.25f * sinf(a.time * 6.f);
        uiRect(a, r[0], r[1], r[2], r[3], 0.3f, 0.85f, 1.0f, pulse, 2);
        uiRect(a, r[0] + r[2] * 0.3f, r[1] + r[3] * 0.3f, r[2] * 0.4f, r[3] * 0.4f, 0.6f, 0.95f, 1.0f, 0.85f, 1);
        }
    }
#ifndef HR_PC
    if (a.gameOk && !a.fly) {
        float r[4]; btnRect(a, 8, r);
        uiRect(a, r[0], r[1], r[2], r[3], 0.65f, 0.82f, 1.f, a.game.flashlightOn ? 0.82f : 0.28f, 2);
        uiRect(a, r[0] + r[2] * 0.39f, r[1] + r[3] * 0.27f, r[2] * 0.22f, r[3] * 0.46f, 0.85f, 0.95f, 1.f, 0.9f, 1);
    }
    float R = a.H * 0.16f;
    if (a.stick.id >= 0) {
        uiRect(a, a.stick.x0 - R, a.stick.y0 - R, 2 * R, 2 * R, 1, 1, 1, 0.35f, 2);
        float dx = a.stick.x - a.stick.x0, dy = a.stick.y - a.stick.y0, l = sqrtf(dx * dx + dy * dy);
        if (l > R * 1.35f) { dx *= R * 1.35f / l; dy *= R * 1.35f / l; }
        if (a.sprint) uiRect(a, a.stick.x0 - R * 1.35f, a.stick.y0 - R * 1.35f, 2.7f * R, 2.7f * R, 0.4f, 0.85f, 1.f, 0.45f, 2);   // бег
        float sa = a.stamina / 3.f;
        uiRect(a, a.stick.x0 + dx - R * 0.4f, a.stick.y0 + dy - R * 0.4f, R * 0.8f, R * 0.8f, a.sprint ? 0.4f : 1.0f, a.sprint ? 0.85f : 0.48f, a.sprint ? 1.f : 0.1f, 0.45f + 0.3f * sa, 1);
    } else {
        uiRect(a, a.W * 0.14f - R, a.H * 0.72f - R, 2 * R, 2 * R, 1, 1, 1, 0.15f, 2);
    }
    const float col[4][3] = {{0.2f, 0.75f, 1.0f}, {1, 1, 1}, {1, 1, 1}, {1.0f, 0.48f, 0.1f}};
    for (int i = 0; i < 4; i++) {
        float r[4]; btnRect(a, i, r);
        float al = (i == 3 && a.fast) || (i == 2 && a.fly) || (i == a.btnHeld && i) ? 0.75f : 0.3f;
        uiRect(a, r[0], r[1], r[2], r[3], col[i][0], col[i][1], col[i][2], al, 2);
        // значки: стрелка вверх/вниз — маленький кружок со смещением
        if (i == 1) uiRect(a, r[0] + r[2] * 0.35f, r[1] + r[3] * 0.2f, r[2] * 0.3f, r[3] * 0.3f, 1, 1, 1, 0.8f, 1);
        if (i == 2) uiRect(a, r[0] + r[2] * 0.25f, r[1] + r[3] * 0.4f, r[2] * 0.5f, r[3] * 0.2f, 1, 1, 1, 0.8f, 0);
        if (i == 0) uiRect(a, r[0] + r[2] * 0.3f, r[1] + r[3] * 0.3f, r[2] * 0.4f, r[3] * 0.4f, 0.2f, 0.75f, 1.0f, 0.8f, 0);
    }
#endif
    if (a.upgradeOpen && a.menuOk && a.menu.uiFont().ok()) drawTerminal(a);
#ifdef HR_PC
    if (a.hud.storyPreview && a.menuOk && a.menu.uiFont().ok()) {
        a.hud.drawStory(a.W,a.H,a.menu,"level2_m1","level2_o1_d1","cln2",1.15f,6.f,false,false);
        a.hud.drawStory(a.W,a.H,a.menu,"","level2_h14","mech",1.15f,4.f,false,true,true);
        a.hud.drawUse(a.W,a.H,a.menu,a.W*.5f,a.H*.6f,a.time);
    } else
#endif
    drawStoryHud(a,a.W,a.H);
    if(a.checkpointNotice>a.time&&!a.inMenu) a.deathArt.save(a.A,a.W,a.H,2.5f-(a.checkpointNotice-a.time));
    if(a.sb.active&&a.level&&a.level->ready())a.sb.drawMenu(a,a.W,a.H);
    glBindVertexArray(0); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
}

static void pauseToMenu(App& a);
// меню в Cardboard: x касания (весь экран) -> x раскладки меню (полширины): своя половина минус сдвиг к носу
static float cbMenuX(const App& a, float x) {
    if (!a.menu.flags.cardboard || a.fboFail) return x;
    float hw = a.W * 0.5f;
    return x < hw ? x - a.cbShift : x - hw + a.cbShift;
}
static void toggleNoclip(App& a);
static void padPoll(App& a, float dt) {
    HrPad& p = gPad;
    uint32_t b = p.active ? p.btn : 0, pr = (b & ~a.padPrev) | (p.active ? p.pressed : 0);   // pr — нажаты в этом кадре
    a.padPrev = b; p.pressed = 0;
    bool tr = p.active && p.rt > 0.5f, tl = p.active && p.lt > 0.5f;
    bool rtPress = tr && !a.padRT, ltPress = tl && !a.padLT;
    a.padRT = tr; a.padLT = tl;
    a.padSx = a.padSy = 0; a.padFire = false;
    if (!p.active) { a.padDir = 0; return; }
    if (a.introIdx >= 0 || a.load.active()) { if (pr || rtPress) a.load.tap(); return; }
    if(a.defeat.on&&!a.inMenu){
        if(pr&PAD_UP)a.defeat.move(-1);
        if(pr&PAD_DOWN)a.defeat.move(1);
        if(pr&PAD_A)a.defeat.select(a.defeat.focus);
        return;
    }
    if(a.sb.active&&!a.inMenu) {
        if(pr&PAD_BACK){a.sb.toggle(a);return;}
        if(a.sb.open){
            for(auto k:{std::pair<uint32_t,int>{PAD_A,AKEYCODE_ENTER},{PAD_B,AKEYCODE_ESCAPE},{PAD_UP,AKEYCODE_DPAD_UP},
                {PAD_DOWN,AKEYCODE_DPAD_DOWN},{PAD_LEFT,AKEYCODE_DPAD_LEFT},{PAD_RIGHT,AKEYCODE_DPAD_RIGHT},
                {PAD_LB,AKEYCODE_Q},{PAD_RB,AKEYCODE_E}})if(pr&k.first){a.sb.key(a,k.second);break;}
            return;
        }
        if(pr&PAD_X)a.sb.interact(a);
    }
    if (a.inMenu && a.menuOk) {   // меню: крестовина/стик — выбор (с автоповтором), A — выбрать, B — назад, Start — продолжить
        int dir = ((b & PAD_UP) || p.ly < -0.6f) ? 1 : ((b & PAD_DOWN) || p.ly > 0.6f) ? 2 : ((b & PAD_LEFT) || p.lx < -0.6f) ? 5 : ((b & PAD_RIGHT) || p.lx > 0.6f) ? 6 : 0;
        if (dir && (dir != a.padDir || (a.padRep -= dt) <= 0)) { a.menu.key(dir); a.padRep = dir != a.padDir ? 0.4f : 0.12f; }
        a.padDir = dir;
        if (pr & PAD_A) a.menu.key(3);
        if (pr & (PAD_B | PAD_START)) a.menu.key(4);
        if ((pr & (PAD_LS | PAD_RS)) && (gPad.btn & (PAD_LS | PAD_RS)) == (PAD_LS | PAD_RS)) {   // оба стика — Cardboard и в меню
            a.menu.flags.cardboard = !a.menu.flags.cardboard; a.menu.store(); a.menu.refresh(); a.menu.headYaw = a.menu.headPitch = 0;
            LOGI("cardboard %s (меню)", a.menu.flags.cardboard ? "вкл" : "выкл");
        }
        return;
    }
    if (a.upgradeOpen) {
        int dir = ((b & PAD_UP) || p.ly < -0.6f) ? -1 : ((b & PAD_DOWN) || p.ly > 0.6f) ? 1 : 0;
        if (dir && (dir != a.padDir || (a.padRep -= dt) <= 0)) { a.upgradeSel = (a.upgradeSel + dir + 3) % 3; a.padRep = dir != a.padDir ? 0.35f : 0.12f; }
        a.padDir = dir;
        if (pr & PAD_X) buyUpgrade(a, a.upgradeSel);
        if (pr & (PAD_B | PAD_START)) a.upgradeOpen = false;
        return;
    }
    a.padDir = 0;
    const float DZ = std::min(.45f,a.menu.controls.deadZone + .05f);
    float l = sqrtf(p.lx * p.lx + p.ly * p.ly);
    if (l > DZ) { float k = std::min(1.f, (l - DZ) / (1 - DZ)) / l; a.padSx = p.lx * k; a.padSy = p.ly * k; }
    if (a.menu.controls.sprint == 2) a.padSprint = true;
    else if (a.menu.controls.sprint == 1) {
        if (pr & PAD_LS) a.padSprint = !a.padSprint;
    } else {
        if (pr & PAD_LS) a.padSprint = true;
        if (l < .3f) a.padSprint = false;
    }
    if (pr & PAD_DOWN) toggleNoclip(a);   // крестовина вниз — ноклип (в полёте A — вверх, B — вниз)
    float r = sqrtf(p.rx * p.rx + p.ry * p.ry);
    const float lookDZ = a.menu.controls.deadZone;
    if (r > lookDZ) {
        float m = std::min(1.f, (r - lookDZ) / (1.f - lookDZ)), k = m * m / r * a.menu.flags.sens * dt;
        a.yaw -= p.rx * k * 3.2f; a.pitch -= p.ry * k * 2.2f * a.menu.controls.yFactor();
        a.pitch = std::max(-1.5f, std::min(1.5f, a.pitch));
    }
    a.padFire = tr;
    if (pr & PAD_A) a.jumpReq = true;
    if ((pr & PAD_B) || ltPress) a.dashReq = true;
    if ((pr & PAD_X) && a.useEnt >= 0) useInteract(a);
    if ((pr & PAD_Y) && a.gameOk) a.game.cycleWeapon();
    if ((pr & (PAD_RB | PAD_RIGHT)) && a.gameOk) a.game.nextMode(1);
    if ((pr & (PAD_LB | PAD_LEFT)) && a.gameOk) a.game.nextMode(-1);
    if ((pr & (PAD_START | PAD_BACK)) && a.menuOk) pauseToMenu(a);
    if ((pr & (PAD_LS | PAD_RS)) && (gPad.btn & (PAD_LS | PAD_RS)) == (PAD_LS | PAD_RS)) {   // оба стика нажаты — Cardboard
        a.menu.flags.cardboard = !a.menu.flags.cardboard; gGyroYaw = gGyroPitch = 0; a.padSprint = false; a.menu.store(); a.menu.refresh();
        LOGI("cardboard %s", a.menu.flags.cardboard ? "вкл" : "выкл");
    }
}

// «самописец» невидимых стен: что впереди мешает игроку — в stuck.log рядом с menu.cfg (пользователь пришлёт файл).
// Пишем при включении ноклипа (его включают, когда застряли) и когда игрок давит вперёд, а стоит на месте
static void stuckLog(App& a, const float* dir, const char* why) {
    if (!a.level || !a.gameOk) return;
    Collision& C = a.level->col;
    float best = 9, bd[3] = {0, 0, 0}; std::string what; float bh = 0;
    auto probe = [&](const float* d2) {
        float l = sqrtf(d2[0] * d2[0] + d2[1] * d2[1]); if (l < 1e-3f) return;
        float d[3] = {d2[0] / l, d2[1] / l, 0};
        for (float hz : {0.5f, 1.0f, 1.5f}) {
            float o[3] = {a.player.pos[0], a.player.pos[1], a.player.pos[2] + hz}, t;
            if (!C.raycast(o, d, 1.2f, t) || t >= best) continue;
            best = t; memcpy(bd, d, 12); bh = hz;
            if (C.lastBox >= 0) {
                what = C.boxShaped(C.lastBox) ? "коробка-форма" : "коробка-ГАБАРИТ";
                int pe = a.game.physEntByBox(C.lastBox);
                if (pe != -2) what += " физ. предмет " + (pe >= 0 && pe < (int)a.world.ents.size() ? a.world.ents[pe].name + " (" + a.world.ents[pe].ext + ")" : std::string("?"));
                else for (const Ent& E : a.world.ents) if (E.box == C.lastBox) { what += " " + E.name + " (" + E.ext + ") kind " + std::to_string(E.kind) + " bt " + std::to_string(E.blockType) + (E.visible ? "" : " невидим"); break; }
            } else what = a.level->hitInfo(C.lastOwner, C.lastTag);
        }
    };
    if (dir) probe(dir);
    else for (int k = 0; k < 8; k++) { float d[2] = {cosf(k * 0.785f), sinf(k * 0.785f)}; probe(d); }
    std::string lvl = a.levels.empty() ? "" : levelDirName(a.levels[a.levelIdx % a.levels.size()]);
    char line[1024];
    if (best < 9) snprintf(line, sizeof line, "%s | %s | игрок %.2f %.2f %.2f | препятствие %.2f м (dir %.2f %.2f, h %.1f): %s",
                           why, lvl.c_str(), a.player.pos[0], a.player.pos[1], a.player.pos[2], best, bd[0], bd[1], bh, what.c_str());
    else snprintf(line, sizeof line, "%s | %s | игрок %.2f %.2f %.2f | рядом препятствий нет (застрял в полу/потолке?)", why, lvl.c_str(), a.player.pos[0], a.player.pos[1], a.player.pos[2]);
    LOGI("stuck: %s", line);
    std::string path = a.menu.cfgPath; size_t sl = path.find_last_of("/\\");
    path = (sl == std::string::npos ? std::string(".") : path.substr(0, sl)) + "/stuck.log";
    if (FILE* f = fopen(path.c_str(), "ab")) { fprintf(f, "%s\n", line); fclose(f); }
}
// давит вперёд, а скорость почти ноль 0.7 с подряд — запись (не чаще раза в 5 с)
static void stuckWatch(App& a, const float* wish, float dt) {
    static float t = 0, cool = 0;
    cool -= dt;
    float wl = sqrtf(wish[0] * wish[0] + wish[1] * wish[1]);
    float hs = sqrtf(a.player.vel[0] * a.player.vel[0] + a.player.vel[1] * a.player.vel[1]);
    if (wl > 0.6f && hs < 0.4f && a.player.onGround) t += dt; else t = 0;
    if (t > 0.7f && cool <= 0) { stuckLog(a, wish, "упёрся"); t = 0; cool = 5.f; }
}

static void collectHolograms(App& a, const float* cam, std::vector<Screens::Holo>& result) {
    result.clear();
    for (size_t i = 0; i < a.world.ents.size(); ++i) {
        const Ent& screen = a.world.ents[i];
        if (screen.aixW <= 0.f || !screen.active || !screen.visible || screen.destroyed || screen.aixAlpha <= 0.f ||
            a.level->instHidden(screen.inst)) continue;
        const float dx = screen.m[12] - cam[0], dy = screen.m[13] - cam[1], dz = screen.m[14] - cam[2];
        const float distance = sqrtf(dx * dx + dy * dy + dz * dz);
        // A 16-metre aerial billboard is legible much further away than a kiosk screen.
        auto scale=[&](int k){return hypotf(hypotf(screen.m[k],screen.m[k+1]),screen.m[k+2]);};
        const float span=std::max(scale(0)*screen.aixW,scale(8)*screen.aixH);
        const float limit=std::clamp(34.f*span,90.f,540.f);
        if (distance >= limit) continue;
        bool present = true;
        for (int p = screen.parent; p >= 0; p = a.world.ents[p].parent) {
            const Ent& owner = a.world.ents[p];
            if (owner.destroyed || !owner.visible || a.level->instHidden(owner.inst)) {
                present = false;
                break;
            }
        }
        if (!present) continue;
        Screens::Holo item{};
        memcpy(item.m, screen.m, sizeof item.m);
        item.w = screen.aixW;
        item.h = screen.aixH;
        item.cull=screen.aixCull;item.alphaBack=screen.aixBack;
        if (screen.parent>=0) for(int id:a.world.ents[screen.parent].kids) {
            const auto& other=a.world.ents[id];
            if(id==(int)i || other.aix!=screen.aix || other.aixW!=item.w || other.aixH!=item.h || !other.active ||
               !other.visible || other.destroyed || other.aixAlpha<=0.f) continue;
            float dist2=0, facing=0, l1=0, l2=0;
            for(int k=0;k<3;k++){
                const float d=other.m[k+12]-screen.m[k+12];
                const float v=other.m[k+4], u=screen.m[k+4];
                dist2+=d*d; facing+=v*u; l1+=v*v; l2+=u*u;
            }
            if(dist2<.01f && facing<0 && facing*facing>.995f*l1*l2) { item.paired=true; break; }
        }
        item.alpha = screen.aixAlpha * std::min(1.f, (limit-distance)/(.20f*limit));
        item.scene = a.screens.holoScene(screen.aix);
        item.seed = (uint32_t)i * 2654435761u;
        if (item.scene >= 0 || screen.adFallback) result.push_back(item);
    }
}

#include "vrplay.inc"

// ноклип: полёт сквозь стены (V / крестовина вниз на геймпаде); в VR — как L3
static void toggleNoclip(App& a) {
    if (!a.level || !a.gameOk) return;
    if(a.sb.active&&a.sb.ride>=0){
        a.sb.interact(a);
        if(a.sb.ride>=0)return;
        memcpy(a.cam,a.player.pos,12);a.cam[2]+=Player::eye;
    }
    if (vrActive()) { gVr.noclip = !gVr.noclip; if (gVr.noclip) stuckLog(a, nullptr, "ноклип VR"); a.player.vel[0] = a.player.vel[1] = a.player.vel[2] = 0; LOGI("ноклип VR %d", (int)gVr.noclip); return; }
    a.fly = !a.fly;
    if(a.sb.active){
        a.sb.orbit=false;
        if(a.sb.held>=0)a.sb.grab(a,false);
        a.sb.beam=false;
        a.sb.lockFire=true;
        if(a.fly&&a.sb.third)a.sb.message(a,"Обзор персонажа  /  Вращайте камеру");
    }
    if (a.fly) stuckLog(a, nullptr, "ноклип");
    if (!a.fly) { a.player.pos[0] = a.cam[0]; a.player.pos[1] = a.cam[1]; a.player.pos[2] = a.cam[2] - Player::eye; a.player.vel[2] = 0; }
    LOGI("ноклип %d", (int)a.fly);
}

#include "sandbox_weather_test.inc"
// буфер кадра 3D-сцены (масштаб разрешения, свечение, цветокоррекция зоны); false — не вышло
static DebugFlags frameSettings(const App& a) {
    if(!a.sb.active||a.inMenu)return a.menu.flags;
    auto f=a.sb.quality;
    f.reflection=a.sb.reflect;
    if(!a.sb.reflect){ f.ssr=0;f.reflectGain=0; }
    if(a.sb.rain){
        f.wetness=std::max(f.wetness,.72f);
        f.drops=std::max(f.drops,.62f);
    }
    if(f.vignetteAmount>.01f)f.look.enabled=true;
    if(f.bloom)f.glow=std::max(.55f,f.glow);
    if(!a.sb.post){
        f.bloom=f.fxaa=f.grain=f.vignette=f.look.enabled=false;
        f.sharpness=f.drops=f.vignetteAmount=f.ao=f.ssr=0;
        f.contrast=f.exposure=f.saturation=1;
    }
    return f;
}
#include "depth_fx.inc"
static bool postBegin(App& a, float scale) {
        int fw = std::max(16, (int)(a.W * scale)), fh = std::max(16, (int)(a.H * scale));
        const bool depthFx=wantDepthFx(a);
        const bool hdr=a.sb.active&&!a.inMenu&&a.sb.post&&a.sb.hdr;
        if (!a.fbo || fw != a.fbW || fh != a.fbH || depthFx!=a.depthFxReady || hdr!=a.hdrBuffer) {
            if (a.fbo) { glDeleteFramebuffers(1, &a.fbo); glDeleteRenderbuffers(2, a.fbRb); }
            a.releaseDepthTargets();
            glGenFramebuffers(1, &a.fbo); glGenRenderbuffers(2, a.fbRb);
            if (a.fbTex) glDeleteTextures(1, &a.fbTex);
            glGenTextures(1, &a.fbTex); glBindTexture(GL_TEXTURE_2D, a.fbTex);
            glTexImage2D(GL_TEXTURE_2D, 0, hdr?GL_RGBA16F:GL_RGBA8, fw, fh, 0, GL_RGBA, hdr?GL_HALF_FLOAT:GL_UNSIGNED_BYTE, nullptr);
            a.hdrBuffer=hdr;
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            a.blW = std::max(8, fw / 4); a.blH = std::max(8, fh / 4);
            for (int i = 0; i < 2; i++) {
                if (a.blTex[i]) glDeleteTextures(1, &a.blTex[i]);
                if (a.blFbo[i]) glDeleteFramebuffers(1, &a.blFbo[i]);
                glGenTextures(1, &a.blTex[i]); glBindTexture(GL_TEXTURE_2D, a.blTex[i]);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, a.blW, a.blH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glGenFramebuffers(1, &a.blFbo[i]); glBindFramebuffer(GL_FRAMEBUFFER, a.blFbo[i]);
                glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a.blTex[i], 0);
            }
            glBindRenderbuffer(GL_RENDERBUFFER, a.fbRb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
            glBindFramebuffer(GL_FRAMEBUFFER, a.fbo);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a.fbTex, 0);
            if (depthFx) {
                a.depthFxReady=initDepthFx(a,fw,fh);
                if (!a.depthFxReady) { a.releaseDepthTargets(); a.depthFxBlocked=true; }
                LOGI("depth fx: %s, ao %.2f ssr %.2f",a.depthFxReady?"half resolution":"disabled",a.menu.flags.ao,a.menu.flags.ssr);
            }
            if (!a.depthFxReady) {
                glBindRenderbuffer(GL_RENDERBUFFER, a.fbRb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, fw, fh);
                glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, a.fbRb[1]);
            }
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                if(hdr){
                    a.sb.hdr=false;LOGI("sandbox: RGBA16F unavailable, using RGBA8");
                    return postBegin(a,scale);
                }
                LOGI("fbo incomplete, drawing to display"); a.renderScale = 1.f; a.fboFail = true;
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glViewport(0,0,a.W,a.H);
            }
            a.fbW = fw; a.fbH = fh;
            LOGI("render target %dx%d (%.2f)", fw, fh, a.renderScale);
        }
        if (!a.fboFail) {
            glBindFramebuffer(GL_FRAMEBUFFER, a.fbo);
            glViewport(0, 0, fw, fh);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            return true;
        }
    return false;
}

// The same controls drive the level and the 3D background behind the settings panel.
static void setSceneLook(Level& scene, const LookSettings& k) {
    scene.ambientGain=k.ambientGain; scene.sunGain=k.sunGain; scene.lightGain=k.lightGain;
    scene.emissiveGain=k.emissiveGain; scene.specularGain=k.specularGain; scene.fogGain=k.fogGain;
}

static bool areaEffects(const Level* scene,const DebugFlags& fx) {
    if (!scene || !scene->hasArea()) return false;
    const AreaLight& z=scene->areaParams();
    return fx.bloom || (fx.vignette && z.vignette) || (fx.grain && z.noise && z.noiseStr>0);
}

static bool gradeEnabled(const LookSettings& k) {
    return k.temperature!=0 || k.tint!=0 || k.gamma!=1 || k.vibrance!=0 || k.shadows!=0 || k.highlights!=0;
}

static bool needsFinish(const DebugFlags& fx) {
    const auto& k=fx.look;
    return fx.fxaa || fx.contrast!=1 || fx.sharpness>0 || fx.drops>0 || fx.exposure!=1 || fx.saturation!=1 ||
        (k.enabled && (gradeEnabled(k) || fx.vignetteAmount>0 || k.aberration>0 || k.distortion>0 || k.softGlow>0 || k.grainAmount>0));
}

static void uploadLook(const App& a,const LookSettings& k) {
    // Keep neutral greys at a stable luminance when the white balance changes.
    const float r=1+.22f*k.temperature+.08f*k.tint, g=1-.12f*k.tint, b=1-.22f*k.temperature+.08f*k.tint;
    const float norm=1/(.2126f*r+.7152f*g+.0722f*b);
    glUniform4f(a.balanceLoc,r*norm,g*norm,b*norm,1/k.gamma);
    glUniform4f(a.toneLoc,k.vibrance,k.shadows,k.highlights,gradeEnabled(k)?1.f:0.f);
    glUniform4f(a.opticsLoc,k.aberration,k.distortion,k.softGlow,k.grainAmount);
    const float inner=.22f*k.vignetteRadius*k.vignetteRadius;
    glUniform2f(a.edgeLoc,inner,inner+.025f+.92f*k.vignetteSoftness);
}

// свечение (ppglowsource/ppblur) + pptonemapping зоны на экран; zone == nullptr — без цветокоррекции
static void postEnd(App& a, const AreaLight* zone, bool stereo) {
        if (!a.blProg[0]) {
            const char* VS = "#version 300 es\nout vec2 vUV; void main(){ vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); vUV = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }";
            // яркая часть: порог и мягкое колено
            const char* FB = "#version 300 es\nprecision mediump float; in vec2 vUV; uniform sampler2D uT; uniform vec2 uPx; uniform float uThr; out vec4 o;"
                "void main(){ vec3 c = texture(uT, vUV + uPx * vec2(-1.0,-1.0)).rgb + texture(uT, vUV + uPx * vec2(1.0,-1.0)).rgb"
                " + texture(uT, vUV + uPx * vec2(-1.0,1.0)).rgb + texture(uT, vUV + uPx * vec2(1.0,1.0)).rgb; c *= 0.25;"
                " o = vec4(max(c - uThr, 0.0), 1.0); }";   // ppglowsource: 4 выборки, минус GlowSourceThreshold
            const char* FL = "#version 300 es\nprecision mediump float; in vec2 vUV; uniform sampler2D uT; uniform vec2 uPx; out vec4 o;"
                "void main(){ vec3 c = texture(uT, vUV).rgb * 0.227; c += (texture(uT, vUV + uPx * 1.38).rgb + texture(uT, vUV - uPx * 1.38).rgb) * 0.316;"
                " c += (texture(uT, vUV + uPx * 3.23).rgb + texture(uT, vUV - uPx * 3.23).rgb) * 0.070; o = vec4(c, 1.0); }";
            // pptonemapping: свечение экраном (max(scene, 1-(1-scene)(1-glow))), контраст pow(2c, k)*0.5^gamma,
            // виньетка, шум, насыщенность к ImgSaturationColor
            const char* FC = "#version 300 es\nprecision highp float; in vec2 vUV; uniform sampler2D uT; uniform sampler2D uB; uniform float uK;"
                " uniform vec3 uTint; uniform vec4 uImg; uniform vec3 uSatC; uniform vec4 uVig; uniform float uTime; uniform vec4 uLens; out vec4 o;"
                R"(
                uniform vec4 uStyle; // sharpen, exposure, saturation, lens drops
                uniform float uFloatTarget;
                uniform vec3 uFinish; // FXAA, contrast delta, additional vignette
                uniform vec4 uBalance; // RGB gains and inverse gamma
                uniform vec4 uTone;    // vibrance, shadows, highlights, grade enabled
                uniform vec4 uOptics;  // chromatic aberration, lens distortion, diffusion, grain
                uniform vec2 uEdge;    // inner and outer vignette radii squared
                vec3 applyGrade(vec3 c) {
                    c=max(c*uBalance.rgb,vec3(0));
                    float y=clamp(dot(c,vec3(.2126,.7152,.0722)),0.0,1.0);
                    // Adjust dark and light midtones independently. Keep the end points fixed.
                    float weight=mix(uTone.y,uTone.z,smoothstep(.22,.78,y));
                    c*=1.0+.88*weight*(1.0-y);
                    float l=dot(c,vec3(.2126,.7152,.0722));
                    float peak=max(max(c.r,c.g),c.b);
                    float chroma=(peak-min(min(c.r,c.g),c.b))/max(peak,.10);
                    c+=uTone.x*(1.0-.85*chroma)*(c-vec3(l));
                    c=max(c,vec3(0));
                    if (uBalance.w!=1.0) c=pow(c,vec3(uBalance.w));
                    return c;
                }
                float lumaFx(vec3 c) { return dot(c,vec3(.299,.587,.114)); }
                vec3 fxaaEdge(vec2 uv,vec2 px,vec3 center,inout float sharp) {
                    // Gradient from the diagonal taps. Skip flat areas before the longer search.
                    vec2 diag=vec2(px.x,-px.y);
                    float nw=lumaFx(textureLod(uT,uv-diag,0.0).rgb);
                    float ne=lumaFx(textureLod(uT,uv+px,0.0).rgb);
                    float sw=lumaFx(textureLod(uT,uv-px,0.0).rgb);
                    float se=lumaFx(textureLod(uT,uv+diag,0.0).rgb);
                    float y=lumaFx(center);
                    float lo=min(y,min(min(nw,ne),min(sw,se)));
                    float hi=max(y,max(max(nw,ne),max(sw,se)));
                    float threshold=max(.03125,hi*.125);
                    if (hi-lo<=threshold) return center;
                    vec2 tangent=vec2(sw+se-nw-ne,ne+se-nw-sw);
                    float bias=max((nw+ne+sw+se)*.03125,.0078125);
                    vec2 span=clamp(tangent/(min(abs(tangent.x),abs(tangent.y))+bias),-6.0,6.0)*px;
                    vec3 inner=.5*(textureLod(uT,uv-span/6.0,0.0).rgb+textureLod(uT,uv+span/6.0,0.0).rgb);
                    vec3 wide=.5*inner+.25*(textureLod(uT,uv-span*.5,0.0).rgb+textureLod(uT,uv+span*.5,0.0).rgb);
                    float yw=lumaFx(wide);
                    vec3 resolved=(yw<lo || yw>hi) ? inner : wide;
                    float blend=.88*smoothstep(threshold,2.0*threshold,hi-lo);
                    sharp*=1.0-.65*blend;
                    return mix(center,resolved,blend);
                }
                vec3 bead(vec2 pos, float rate, float seed) {
                    vec2 cell = floor(pos);
                    float h = fract(sin(dot(cell, vec2(23.7,87.3))+seed)*2398.41);
                    float t = fract(uTime * rate + h*17.0);
                    vec2 q = fract(pos)-vec2(.26+.48*h,.74-.45*t*t*t);
                    q.y *= .85-.28*t;
                    float r = .065+.08*fract(h*37.0);
                    float k = 1.0-smoothstep(r*.68,r,length(q));
                    k *= smoothstep(.0,.13,t)*(1.0-smoothstep(.72,1.0,t))*step(h,uStyle.w);
                    return vec3(q*k, k*smoothstep(.56,.91,dot(q/r,vec2(-.65,.76))));
                }
                )"
                // uLens (Cardboard): k1, k2, ширина/высота глаза, 1 — вкл. Бочка навстречу подушке линзы: край по вертикали остаётся краем
                "void main(){ vec2 uv = vUV;"
                " if (uLens.w > 0.5) { vec2 q = (vUV - 0.5) * 2.0; q.x *= uLens.z; float r2 = dot(q, q);"
                "  q *= (1.0 + uLens.x * r2 + uLens.y * r2 * r2) / (1.0 + uLens.x + uLens.y); q.x /= uLens.z; uv = q * 0.5 + 0.5;"
                "  if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) { o = vec4(0.0, 0.0, 0.0, 1.0); return; } }"
                R"(
                vec2 px = 1.0 / vec2(textureSize(uT,0));
                vec2 radial=vUV-.5;
                float radius2=dot(radial,radial);
                if (uOptics.y>0.0) uv-=radial*(.32*uOptics.y*radius2);
                vec3 rain = vec3(0);
                if (uStyle.w>0.0) {
                    vec2 p = uv * vec2(px.y/px.x, 1.0);
                    rain = bead(p*10.0, .20, 1.0) + .45*bead(p*22.0,.13,7.0);
                    uv -= rain.xy * vec2(px.x/px.y,1.0) * .072;
                }
                vec3 c = max(texture(uT, uv).rgb, 0.0);
                float sharp=uStyle.x;
                if (uFinish.x>.5) c=fxaaEdge(uv,px,c,sharp);
                if (sharp>0.0) {
                    vec3 blur = (texture(uT,uv+vec2(px.x,0)).rgb + texture(uT,uv-vec2(px.x,0)).rgb
                        + texture(uT,uv+vec2(0,px.y)).rgb + texture(uT,uv-vec2(0,px.y)).rgb)*.25;
                    c = max(c+clamp(c-blur,-.085,.085)*sharp,0.0);
                }
                if (uOptics.x>0.0) {
                    vec2 fringe=radial*radius2*.016*uOptics.x;
                    vec3 base=texture(uT,uv).rgb;
                    c.r+=texture(uT,uv+fringe).r-base.r;
                    c.b+=texture(uT,uv-fringe).b-base.b;
                    c=max(c,vec3(0));
                }
                if (uOptics.z>0.0) {
                    // Four bilinear taps in the existing pass, no extra render target.
                    vec2 s=vec2(px.x/px.y,1.0)*(.001+.004*uOptics.z);
                    vec2 a=s*vec2(.897,.442), b=s*vec2(-.442,.897);
                    vec3 mist=.25*(texture(uT,uv+a).rgb+texture(uT,uv-a).rgb+
                                   texture(uT,uv+b).rgb+texture(uT,uv-b).rgb);
                    c+=mist*(1.0-clamp(c,0.,1.))*(.48*uOptics.z*smoothstep(.06,.68,lumaFx(mist)));
                }
                vec3 g = uK > 0.0 ? texture(uB, uv).rgb * uTint * uK : vec3(0.0);
                )"
                " c = max(c, 1.0 - (1.0 - c) * (1.0 - g));"
                " if(uFloatTarget>0.5){float v=max(c.r,max(c.g,c.b));if(v>.74)c*=(.74+.26*(1.-exp(-3.846*(v-.74))))/v;}"
                " if (uImg.w > 0.5) { c = clamp(pow(c * 2.0, vec3(uImg.x)) * pow(0.5, uImg.y), 0.0, 1.0);"
                "  if (uVig.x != 0.0) { vec2 d = vUV - 0.5; float v = clamp(dot(d, d) * uVig.x + uVig.y, 0.0, 1.0); c *= v * v; }"
                "  if (uVig.z > 0.0) { float n = fract(sin(dot(vUV, vec2(12.9898, 78.233)) * 7.0 + fract(uTime * 3.7) * 6.2832) * 43758.5453) - 0.5;"
                "   c = max(c + n * uVig.z * (1.0 - dot(c, vec3(0.299, 0.587, 0.114)) * uVig.w), 0.0); }"
                "  c = mix(uSatC * dot(c, vec3(0.299, 0.587, 0.114)), c, uImg.z); }"
                " c = mix(vec3(dot(c,vec3(.2126,.7152,.0722))),c,uStyle.z)*uStyle.y + rain.z*.18;"
                R"(
                if (uFinish.y!=0.0) {
                    // S-curve around 50% luminance, with unit slope at black and white.
                    float y=clamp(dot(c,vec3(.2126,.7152,.0722)),0.0,1.0);
                    float h=1.0-y;
                    c*=1.0+uFinish.y*16.0*(y-.5)*y*h*h;
                }
                if (uTone.w>0.0) c=applyGrade(c);
                if (uFinish.z>0.0) c*=1.0-uFinish.z*smoothstep(uEdge.x,uEdge.y,radius2);
                if (uOptics.w>0.0) {
                    float seed=dot(gl_FragCoord.xy,vec2(.06711056,.00583715))+fract(floor(uTime*24.)*.618034);
                    float noise=fract(52.982*fract(seed))-.5;
                    float y=clamp(lumaFx(c),0.,1.);
                    c+=noise*uOptics.w*(.018+.32*y*(1.-y));
                }
                )"
                " o = vec4(c, 1.0); }";
            a.blProg[0] = compileProgram(VS, FB); a.blProg[1] = compileProgram(VS, FL); a.blProg[2] = compileProgram(VS, FC);
            for (GLuint p:a.blProg) {
                GLint ok=0;
                if (p) glGetProgramiv(p,GL_LINK_STATUS,&ok);
                if (!ok) {
                    LOGI("post: shader unavailable, restoring direct rendering");
                    a.fboFail=true; a.renderScale=1.f;
                    glBindFramebuffer(GL_FRAMEBUFFER,0); glViewport(0,0,a.W,a.H);
                    return;
                }
            }
            a.balanceLoc=glGetUniformLocation(a.blProg[2],"uBalance");
            a.toneLoc=glGetUniformLocation(a.blProg[2],"uTone");
            a.opticsLoc=glGetUniformLocation(a.blProg[2],"uOptics");
            a.edgeLoc=glGetUniformLocation(a.blProg[2],"uEdge");
            glGenVertexArrays(1, &a.blVao);
        }
        glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
        glBindVertexArray(a.blVao);
        glActiveTexture(GL_TEXTURE0);
        const auto fx=frameSettings(a);
        bool bloom = fx.bloom && fx.glow > 0;
        // 1) яркое в 1/4
        if (bloom) {
        glBindFramebuffer(GL_FRAMEBUFFER, a.blFbo[0]); glViewport(0, 0, a.blW, a.blH);
        glUseProgram(a.blProg[0]); glUniform1i(glGetUniformLocation(a.blProg[0], "uT"), 0);
        glUniform1f(glGetUniformLocation(a.blProg[0], "uThr"), zone ? zone->glowThr : 0.6f);
        glUniform2f(glGetUniformLocation(a.blProg[0], "uPx"), 1.f / a.fbW, 1.f / a.fbH);
        glBindTexture(GL_TEXTURE_2D, a.fbTex); glDrawArrays(GL_TRIANGLES, 0, 3);
        // 2) размытие по горизонтали и вертикали
        glUseProgram(a.blProg[1]); glUniform1i(glGetUniformLocation(a.blProg[1], "uT"), 0);
        GLint px = glGetUniformLocation(a.blProg[1], "uPx");
        glBindFramebuffer(GL_FRAMEBUFFER, a.blFbo[1]); glUniform2f(px, 1.f / a.blW, 0); glBindTexture(GL_TEXTURE_2D, a.blTex[0]); glDrawArrays(GL_TRIANGLES, 0, 3);
        glBindFramebuffer(GL_FRAMEBUFFER, a.blFbo[0]); glUniform2f(px, 0, 1.f / a.blH); glBindTexture(GL_TEXTURE_2D, a.blTex[1]); glDrawArrays(GL_TRIANGLES, 0, 3);
        }
        // 3) сцена + свечение на экран
        glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, a.W, a.H);
        glUseProgram(a.blProg[2]);
        glUniform1i(glGetUniformLocation(a.blProg[2], "uT"), 0); glUniform1i(glGetUniformLocation(a.blProg[2], "uB"), 1);
        {
            bool ar = zone != nullptr;
            AreaLight dflt; const AreaLight& Z = ar ? *zone : dflt;
            glUniform1f(glGetUniformLocation(a.blProg[2], "uK"), bloom ? Z.glowStr * 1.6f * fx.glow : 0.f);
            glUniform1f(glGetUniformLocation(a.blProg[2],"uFloatTarget"),float(a.hdrBuffer));
            glUniform4f(glGetUniformLocation(a.blProg[2],"uStyle"),fx.sharpness,fx.exposure,fx.saturation,(stereo || a.inMenu) ? 0.f : fx.drops*a.rainExposure);
            const bool finish=!stereo && (!a.inMenu || a.menu.previewLook());
            const bool custom=finish && fx.look.enabled;
            uploadLook(a,custom ? fx.look : LookSettings{});
            const GLint finishLoc=glGetUniformLocation(a.blProg[2],"uFinish");
            glUniform3f(finishLoc,finish && fx.fxaa ? 1.f:0.f,finish ? fx.contrast-1.f:0.f,custom ? fx.vignetteAmount:0.f);
            glUniform3fv(glGetUniformLocation(a.blProg[2], "uTint"), 1, Z.glowTint);
            glUniform4f(glGetUniformLocation(a.blProg[2], "uImg"), Z.contrast, Z.gamma, Z.saturation, ar ? 1.f : 0.f);
            glUniform3fv(glGetUniformLocation(a.blProg[2], "uSatC"), 1, Z.satColor);
            // Both orders occur in area data. Centre stays clear, falloff is towards the corners.
            float vs = std::max(Z.vigStart,Z.vigEnd), ve = std::min(Z.vigStart,Z.vigEnd);
            float vk = vs-ve>1e-3f ? 1.f/(ve-vs) : 0.f;
            glUniform4f(glGetUniformLocation(a.blProg[2], "uVig"), Z.vignette && fx.vignette ? vk * 2.f : 0.f, Z.vignette ? -vs * vk : 0.f, Z.noise && fx.grain ? Z.noiseStr : 0.f, Z.noiseLum);
            glUniform1f(glGetUniformLocation(a.blProg[2], "uTime"), fmodf(a.time, 100.f));
#ifdef HR_PC
            if (const char* pp = getenv("HR_PP")) {   // отладка постобработки: 1 — без цветокоррекции, 2 — без виньетки/шума, 3 — без свечения
                int m = atoi(pp);
                if (m == 1) glUniform4f(glGetUniformLocation(a.blProg[2], "uImg"), 1, 1, 1, 0);
                if (m == 2) {
                    glUniform4f(glGetUniformLocation(a.blProg[2], "uVig"), 0, 0, 0, 0);
                    glUniform3f(finishLoc,finish && fx.fxaa ? 1.f:0.f,finish ? fx.contrast-1.f:0.f,0.f);
                }
                if (m == 3) glUniform1f(glGetUniformLocation(a.blProg[2], "uK"), 0.f);
                static int once = 0; if (!once++) LOGI("pp: area %d thr %.2f str %.2f tint %.2f %.2f %.2f img %.2f %.2f %.2f vig %d %.2f %.2f", ar, Z.glowThr, Z.glowStr, Z.glowTint[0], Z.glowTint[1], Z.glowTint[2], Z.contrast, Z.gamma, Z.saturation, Z.vignette, Z.vigStart, Z.vigEnd);
            }
#endif
        }
        glBindTexture(GL_TEXTURE_2D, a.fbTex);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, a.blTex[0]); glActiveTexture(GL_TEXTURE0);
        if (stereo) {   // два глаза: каждая половина экрана, центр картинки — под центром линзы (по миллиметрам экрана)
            glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
            int hw = a.W / 2;
            // центры половин экрана разнесены на hw точек, линзы — на cbIpd мм: каждую картинку двигаем к носу на половину разницы.
            // Плотность неизвестна (ПК) — ширина экрана как у телефона, 150 мм
            float dpi = gDpi.load(), ppmm = dpi > 0 ? dpi / 25.4f : a.W / 150.f;
            int sh = (int)std::max(-hw * 0.3f, std::min(hw * 0.3f, (hw - a.menu.flags.cbIpd * ppmm) * 0.5f));
            {   float L = a.menu.flags.cbLens;   // мягкая бочка: при 100% край по вертикали тянется на 35% (центр увеличен в 1.35 раза)
                glUniform4f(glGetUniformLocation(a.blProg[2], "uLens"), 0.25f * L, 0.10f * L, (float)hw / std::max(1, a.H), L > 0.01f ? 1.f : 0.f); }
            a.cbShift = sh;
            static int logged = -9999; if (logged != sh) { logged = sh; LOGI("cardboard: dpi %.0f, экран %.0f мм, линзы %.0f мм, сдвиг %d точек", dpi, a.W / ppmm, a.menu.flags.cbIpd, sh); }
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, 0, hw, a.H); glViewport(sh, 0, hw, a.H); glDrawArrays(GL_TRIANGLES, 0, 3);
            glScissor(hw, 0, hw, a.H); glViewport(hw - sh, 0, hw, a.H); glDrawArrays(GL_TRIANGLES, 0, 3);
            glDisable(GL_SCISSOR_TEST); glViewport(0, 0, a.W, a.H);
            glUniform4f(glGetUniformLocation(a.blProg[2], "uLens"), 0, 0, 1, 0);
        } else { glUniform4f(glGetUniformLocation(a.blProg[2], "uLens"), 0, 0, 1, 0); glDrawArrays(GL_TRIANGLES, 0, 3); }
        glBindVertexArray(0);
}

static void frame(App& a) {
#ifdef HR_PC
    // Let OpenXR handle its own frame pacing. Apply menu changes once per transition.
    static int lastSync = -1;
    static EGLContext lastContext = EGL_NO_CONTEXT;
    if (!vrActive()) {
        int sync = a.menu.flags.vsync && !getenv("HR_NOVSYNC");
        if (sync != lastSync || lastContext != a.ctx) {
            extern void pcSetVsync(int);
            pcSetVsync(sync); lastSync = sync; lastContext = a.ctx;
        }
    } else lastSync = -1;
    eglQuerySurface(a.dpy, a.surf, EGL_WIDTH, &a.W); eglQuerySurface(a.dpy, a.surf, EGL_HEIGHT, &a.H);   // окно меняет размер
#endif
    int limit = vrActive() ? 0 : a.menu.flags.fpsLimit;
    static int lastLimit = -1;
    if (limit != lastLimit) { LOGI("fps limit: %d",limit); lastLimit = limit; }
    if (limit > 0 && !a.loadPending)
        std::this_thread::sleep_until(a.last + std::chrono::microseconds(1000000 / limit));
    auto now = std::chrono::steady_clock::now();
    float rawDt = std::chrono::duration<float>(now - a.last).count();

    float dt = std::min(0.1f, rawDt);
#ifdef HR_PC
    const bool testPower = getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"power");
    const bool testTerminal = getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"terminal");
    const bool testObjectives = getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"objectives");
    const bool testSurvival = getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"survival");
    if (testObjectives || testSurvival) dt = .1f;
    const bool testGorilla=getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"gorilla");
    const bool testEmp=getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"emp");
    const bool testSandbox=getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"sandbox");
    const bool testInventory=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"inventory");
    const bool testRide=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"drive");
    const bool testWeather=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"weather");
    const bool testNovak=getenv("HR_SMOKE") && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"novak");
    if (testNovak) dt = .1f;
    if (testPower || testTerminal || testGorilla || testEmp || testSandbox) dt = 1.f/30.f;
#endif
    a.last = now;
    a.time += dt;
    if(a.campaignPlaying && a.time-a.saveTime>2.f && !a.saves.base.empty()) saveCampaign(a);
    if (!a.upgradeOpen) a.game.terminalEnt=-1;
    // У меню общая holdAll, у терминала останавливаем только голос с таймером брифинга.
    if (!a.inMenu && a.storyVoiceHeld != a.upgradeOpen) {
        if (!a.upgradeOpen)
            a.game.terminalCue(Game::TerminalCue::Leave, !a.storyVoiceId && a.storyQueue.empty());
        a.storyVoiceHeld = a.upgradeOpen;
        a.mixer.holdVoice(a.storyVoiceId,a.storyVoiceHeld);
    }
    if (!a.inMenu && !a.loadPending && !a.upgradeOpen && a.level && a.menuOk) {
        a.objectiveRemaining = std::max(0.f,a.objectiveRemaining-dt);
        if (a.storyRemaining > 0.f) {
            a.storyAge += dt;
            const float before = a.storyRemaining;
            a.storyRemaining = std::max(0.f, before - dt);
            if (before > 0.28f && a.storyRemaining <= 0.28f) a.menu.storyCue(false);
            if (a.storyRemaining == 0.f) finishStory(a);
        } else if (!a.storyQueue.empty()) {
            a.story = std::move(a.storyQueue.front());
            a.storyQueue.pop_front();
            a.storyAge = 0.f;
            const std::string& key = a.story.description.empty() ? a.story.text : a.story.description;
            const std::string body = Hud::storyText(a.menu,key);
            const auto chars = std::count_if(body.begin(),body.end(),[](unsigned char c){ return (c & 0xC0) != 0x80; });
            a.storyRemaining = body.empty() ? 0.f : std::max(4.f,std::min(18.f,2.f + chars * .055f));
            const Pcm* clip = a.menu.storyVoice(a.story.voice.empty() ? key : a.story.voice);
            if (!clip && !a.story.voice.empty() && a.story.voice != key) clip = a.menu.storyVoice(key);
            if (!clip && !a.story.title.empty() && a.story.title != key) clip = a.menu.storyVoice(a.story.title);
            a.storyVoiceId = 0;
            if (clip && clip->rate > 0) {
                a.game.stopTerminalSpeech();
                a.storyVoiceId = a.mixer.playNarration(clip, 1.f);
                a.storyRemaining = std::max(a.storyRemaining, (float)clip->frames() / clip->rate + 0.45f);
            }
            if (a.storyRemaining > 0.f) a.menu.storyCue(true);
            if (a.world.ents[a.story.source].storyKind == 1) a.world.fire(a.story.source,"OnMessageShown");
            if (a.storyRemaining == 0.f) finishStory(a); // пропуск отсутствующего текста не блокирует сценарий
            LOGI("comms: %s (%s, voice %s) text=%zu queue=%zu", key.c_str(), a.menu.flags.lang ? "en" : "ru",
                 a.storyVoiceId ? "playing" : clip ? "loaded" : "none", (size_t)chars, a.storyQueue.size());
        } else if (a.world.currentLook >= 0 && a.checkedLookVoice != a.world.lookSince) {
            // Например, l3_o1 имеет оригинальную запись, хотя поступает только при взгляде.
            a.checkedLookVoice = a.world.lookSince;
            const auto& look = a.world.ents[a.world.currentLook];
            if (const Pcm* clip = a.menu.storyVoice(look.storyText)) {
                a.game.stopTerminalSpeech();
                a.storyVoiceId = a.mixer.playNarration(clip,1.f);
            }
        }
    }
    padPoll(a, dt);
    // VR: кадр шлема (позы и темп — от рантайма); false — шлема нет, обычный экран
    const bool vrOn = vrBegin(gVr.f);
    if (vrOn) vrProgInit(); else a.game.vr = false;

    if (a.introIdx >= 0) {
        if (vrOn) { vrReadHands(dt); if (vrAnyPress()) a.load.tap(); }   // интро до главного меню; касание — пропустить целиком
        static const char* IV[3][2] = {{"data/cs/intro_fwh.avi", "intro_fwh"}, {"data/cs/gambitious_logo_hr.avi", "GambitiousLogoHR"}, {"data/cs/intro_hr.avi", "intro_hr"}};
        bool done = a.load.update(dt, true) || a.load.time() > 60.f;
        if (done) {
            bool skip = a.load.wasTapped();
            a.load.end();
            a.introIdx = skip ? 3 : a.introIdx + 1;
            while (a.introIdx < 3 && !a.A.has(IV[a.introIdx][0])) a.introIdx++;
            if (a.introIdx < 3) a.load.beginMovie(a.A, a.mixerOk ? &a.mixer : nullptr, IV[a.introIdx][0], IV[a.introIdx][1]);
            else { a.introIdx = -2; LOGI("intro: %s", skip ? "пропущено" : "конец"); }
        }
        if (a.introIdx >= 0) {
            if (vrOn) { vrScreenTarget(); a.load.draw(gVr.scrW, gVr.scrH, 0, true, nullptr, 1.f, ""); vrScreenPresent(a); return; }
            a.load.draw(a.W, a.H, 0, true, nullptr, 1.f, ""); eglSwapBuffers(a.dpy, a.surf); return;
        }
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT);
    }
    if (a.inMenu && a.menuOk) {
#ifdef HR_PC
        bool testMenu=getenv("HR_SMOKE")&&getenv("HR_MENUPAGE");
        if(testMenu)dt=.085f;
#endif
        MenuAction act = a.menu.update(dt);
        if (a.menu.urlReq) { LOGI("menu: ссылка %s", a.menu.urlReq); openUrl(a.app, a.menu.urlReq); a.menu.urlReq = nullptr; }
        if (vrOn) { gVr.scrSet = false; vrMenuFrame(a); }
        else {
            Level* mb = a.menu.bgLevel();
            if (mb) setSceneLook(*mb,a.menu.previewLook() && a.menu.flags.look.enabled ? a.menu.flags.look : LookSettings{});
            a.menu.head = a.menu.flags.cardboard && !a.fboFail;
            if (a.menu.head) {   // поворот головы: гироскоп копится с прошлого кадра
                a.menu.headYaw += gGyroYaw; a.menu.headPitch = std::max(-1.2f, std::min(1.2f, a.menu.headPitch + gGyroPitch));
                a.menu.headFov = a.menu.flags.cbFov;
#ifdef HR_PC
                if (const char* hv = getenv("HR_MENUHEAD")) sscanf(hv, "%f,%f", &a.menu.headYaw, &a.menu.headPitch);   // автотест: поворот головы без гироскопа
#endif
            } else a.menu.headYaw = a.menu.headPitch = 0;
            gGyroYaw = gGyroPitch = 0;   // иначе за время в меню набегает и в игре взгляд прыгает
            if (a.menu.flags.cardboard && !a.fboFail && postBegin(a, 1.f)) {
                // Cardboard: меню целиком (сцена + окно) — в кадр глаза с раскладкой на полширины, затем в обе половины под линзы
                bool grade = mb && mb->hasArea() && a.menu.flags.bloom;
                if (mb) mb->postGrade = grade;
                a.menu.afterScene = nullptr; a.menu.vpW = a.fbW;
                a.menu.draw(a.W / 2, a.H);
                a.menu.vpW = 0;
                postEnd(a, grade ? &mb->areaParams() : nullptr, true);
                eglSwapBuffers(a.dpy, a.surf);
            } else {
                const bool area=areaEffects(mb,a.menu.flags);
                bool post = mb && (area || (a.menu.previewLook() && needsFinish(a.menu.flags))) && !a.fboFail && postBegin(a,1.f);
                if (mb) mb->postGrade = post && area;
                if (post) a.menu.afterScene = [&a, mb, area]() { postEnd(a, area ? &mb->areaParams() : nullptr, false); };
                else a.menu.afterScene = nullptr;
                a.menu.draw(a.W, a.H);
#ifdef HR_PC
                if(testMenu){
                    static int menuFrames=0,steady=0;
                    if(a.menu.testShown())++steady;
                    if(++menuFrames>230||steady>=6){
                        LOGI("test menu: shown=%d plate=%d GL=%x",a.menu.testShown(),a.menu.testPlate(),glGetError());
                        ANativeActivity_finish(a.app->activity);
                    }
                }
#endif
                eglSwapBuffers(a.dpy, a.surf);
            }
        }
        if (act.type == MenuAction::Exit) { LOGI("menu: exit"); ANativeActivity_finish(a.app->activity); }
        else if (act.type == MenuAction::Resume && a.level) {
            if (a.gameOk&&!a.sb.active) {
                a.game.god = a.menu.flags.god; a.game.infAmmo = a.menu.flags.infAmmo;
                a.game.setUnlockAll(a.menu.flags.unlockAll);
            }
            a.inMenu = false; a.last = std::chrono::steady_clock::now();
            a.mixer.holdAll(false);
            LOGI("menu: продолжить игру");
        }
        else if (act.type == MenuAction::StartLevel) {
            a.inMenu = false; a.levelIdx = act.level;
            a.resumeCheckpoint=act.fromCheckpoint;
            if(!act.fromCheckpoint && act.level>=0 && act.level<int(a.levels.size()) &&
                hr::chapterIndex(hr::chapterId(a.levels[act.level]))<hr::chapterCount) Checkpoint::discard(a);
#ifdef HR_PC
            if (const char* lv = getenv("HR_LEVEL"))   // отладка: сразу нужный уровень (имя папки)
                for (size_t i = 0; i < a.levels.size(); i++) if (levelDirName(a.levels[i]) == lv) a.levelIdx = (int)i;
#endif
            a.mixer.dropHeld();
            LOGI("menu: start level %d (god %d, ammo %d, no enemies %d)", act.level, a.menu.flags.god, a.menu.flags.infAmmo, a.menu.flags.noEnemies);
            beginLoad(a, !act.fromCheckpoint);
            a.last = std::chrono::steady_clock::now();
        }
        return;
    }
    if (a.load.active()) {   // экран загрузки: ролик, полоса; игра стоит
        float progress = 0.f;
        bool loaded = false;
        if (a.loadPending) {
            // Сначала показываем заголовок или первый кадр циклической заставки.
            if (a.load.preparingIntro() ? a.load.time() > 0.f : a.load.hasFrame() || a.load.time() > 1.5f) {
                auto t0 = std::chrono::steady_clock::now();
                int st = a.loadStage, sb = a.loadSub;
                bool done = startLevelStep(a, a.loadStage, a.loadSub);
                long long ms = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                if (ms > 30 || st != 3) LOGI("loading: этап %d.%d — %lld мс", st, sb, ms);
                if (a.load.preparingIntro()) progress = .06f*std::min(6,a.loadStage);
                if (done) {
                    a.loadPending = false; a.loadStage = 0; a.loadSub = 0;
                    if(!a.level) {
                        a.load.end();
                        if(a.menuOk) { a.inMenu=true; a.menu.enter(false); }
                        else ANativeActivity_finish(a.app->activity);
                        return;
                    }
                    a.load.startIntro(a.A);
                }
                a.last = std::chrono::steady_clock::now();
            }
        } else if (a.level && !a.level->ready()) {
            const bool intro = a.load.levelIntro();
            const int budget = intro && !getenv("HR_SMOKE") ? 8 : 40;
            const float textures = a.level->loadStep(a.A,budget);
            progress = intro ? .36f + .64f*textures : textures;
        }
        else { progress = 1.f; loaded = true; }
        if (!a.loadPending && !a.level) { progress = 1.f; loaded = true; }
        if (vrOn) { vrReadHands(dt); if (vrAnyPress()) a.load.tap(); }
        if (loaded && getenv("HR_SMOKE")) a.load.tap();
        bool go = a.load.update(dt, loaded);
        if (vrOn) vrScreenTarget();
        if (a.menuOk) a.load.disc = a.menu.flags.lang ? "Unofficial fan project, not affiliated with Flying Wild Hog. Requires a purchased copy of Hard Reset Redux" : ("Неофициальный фан-проект, не связан с Flying Wild Hog. Нужна купленная копия Hard Reset Redux");
        a.load.draw(vrOn ? gVr.scrW : a.W, vrOn ? gVr.scrH : a.H, progress, loaded, a.menuOk ? &a.menu.uiFont() : nullptr, a.menuOk ? a.menu.uiFontK() : 1.f,
                    a.menuOk ? a.menu.text("UI_message_any_key_to_continue", a.menu.flags.lang ? "Press any key to continue" : "Нажмите любую клавишу, чтобы продолжить") : "");
        if (vrOn) vrScreenPresent(a); else eglSwapBuffers(a.dpy, a.surf);
        if (go) { a.load.end(); a.last = std::chrono::steady_clock::now(); LOGI("loading: игра"); }
        return;
    }
    if(a.defeat.on){
        auto& d=a.defeat;d.age+=dt;
        if(vrOn){
            vrReadHands(dt);
            if(gVr.h[0].b1P)d.move(-1);
            if(gVr.h[1].b1P)d.move(1);
            if(gVr.h[1].trigP)d.select(d.focus);
            vrScreenTarget();
        }
#ifdef HR_PC
        bool testDeath=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"death");
        bool testResume=getenv("HR_SMOKE")&&getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"resume");
        if(testDeath||testResume)d.age=1.5f;
        if(testResume){
            defeatTap(a,a.W*.5f,a.H*.46f,a.W,a.H);
            LOGI("resume menu: saved=%d picked=%d",d.saved,d.picked);
            if(d.picked<0)d.picked=1;
        }
#endif
        drawDefeat(a,vrOn?gVr.scrW:a.W,vrOn?gVr.scrH:a.H);
#if defined(HR_PC) && defined(_WIN32)
        if(testDeath||testResume){extern void pcTestShot(const char*);pcTestShot("death");}
#endif
        if(vrOn)vrScreenPresent(a);else eglSwapBuffers(a.dpy,a.surf);
#ifdef HR_PC
        if(testDeath){
            defeatTap(a,a.W*.5f,a.H*.57f,a.W,a.H);
            LOGI("death test: restart=%d GL=%x",d.picked==1,glGetError());
            d={};return;
        }
#endif
        int pick=d.picked;d.picked=-1;
        if(pick==0||pick==1){
            if(pick==1&&a.campaignPlaying)Checkpoint::discard(a);
            a.resumeCheckpoint=pick==0;
            a.mixer.dropHeld();beginLoad(a,false);gVr.gameInit=false;
        }else if(pick==2){
            pauseToMenu(a);a.menu.openSettings();
        }else if(pick==3){
            saveCampaign(a);a.campaignPlaying=false;
            a.game.stopSounds();a.game.stopMusic();a.mixer.dropHeld();resetStory(a);
            releaseLevel(a);a.inMenu=true;gVr.gameInit=false;a.menu.enter(false);
        }
        return;
    }
    float progress = 1.f;
    if (a.level && !a.level->ready()) progress = a.level->loadStep(a.A, 30);
    // Unknown transitions must not send players to an unrelated survival map.
    if (a.world.levelDone && a.level && !a.inMenu && !a.defeat.on) {
        static float endT = 0; endT += dt;
        if (endT > 2.f) {
            endT = 0;
            std::string nx = a.world.levelNext;
            a.world.levelDone = false;
            const int current=hr::chapterIndex(hr::chapterId(a.levels[a.levelIdx]));
            if(current<hr::chapterCount){
                Checkpoint::discard(a);
                a.menu.campaign.completed|=1u<<current;
                saveCampaign(a);
                if(nx.empty() && current+1<hr::chapterCount) nx=hr::chapterIds[current+1];
            }
            int idx = -1;
            for (size_t i = 0; i < a.levels.size(); i++) if (levelDirName(a.levels[i]) == nx) idx = (int)i;
            if (idx<0) {
                LOGI("level end: return to menu, next='%s'",nx.c_str());
                if(!a.menuOk) return;
                a.campaignPlaying=false;
                a.game.stopSounds(); a.game.stopMusic(); resetStory(a); releaseLevel(a);
                a.inMenu = true; a.menu.enter(false);
                if (vrOn) { vrScreenTarget(); vrScreenPresent(a); } else eglSwapBuffers(a.dpy, a.surf);
                return;
            }
            LOGI("level end: %s -> %s", levelDirName(a.levels[a.levelIdx % a.levels.size()]).c_str(), levelDirName(a.levels[idx]).c_str());
            a.levelIdx = idx;
            beginLoad(a, true);
            gVr.gameInit = false;
            if (vrOn) { vrScreenTarget(); vrScreenPresent(a); } else eglSwapBuffers(a.dpy, a.surf);
            return;
        }
    }
    if (vrOn) {   // VR-игра: свой ход, руки и стерео; без уровня — тёмный экран
        gVr.scrSet = false;
        if(a.sb.active && vrSandboxMenu(a,dt))return;
        a.sb.advanceWeather(a,dt);
        if (a.level && a.level->ready() && a.gameOk && !a.fly && vrGameUpdate(a, dt)) { vrGameRender(a, dt); return; }
        gVr.scrSet = true; vrScreenTarget(); vrScreenPresent(a);
        return;
    }

    {   // мышь: захват в игре, обзор, кнопки, колесо
        int want = (!a.inMenu && !a.upgradeOpen && !a.sb.open && !a.load.active() && a.introIdx < 0) ? 1 : 0;
        if (want != a.captureSent) { a.captureSent = want; setMouseCapture(a.app, want != 0); }
        float mdx = gMouseDx.exchange(0.f), mdy = gMouseDy.exchange(0.f), mw = gMouseWheel.exchange(0.f);
        int mb = gMouseBtn.load();
        if (want) {
            float k = 0.0022f * a.menu.flags.sens;
            a.yaw -= mdx * k; a.pitch -= mdy * k * a.menu.controls.yFactor();
            a.pitch = std::max(-1.5f, std::min(1.5f, a.pitch));
            if ((mb & 2) && !(a.mBtnPrev & 2)) {
                if(a.sb.held>=0)a.sb.grab(a,true);
                else if(a.sb.ride<0)a.dashReq=true;
            }
            if(a.sb.held>=0){a.sb.distance=std::clamp(a.sb.distance+mw,2.4f,24.f);mw=0;}
            if ((mb & 4) && !(a.mBtnPrev & 4) && a.gameOk) a.game.cycleWeapon();   // колёсико-кнопка — CLN/NRG/катана
            a.wheelAcc += mw;
            while (a.wheelAcc >= 1.f) { a.wheelAcc -= 1.f; if (a.gameOk) a.game.nextMode(-1); }
            while (a.wheelAcc <= -1.f) { a.wheelAcc += 1.f; if (a.gameOk) a.game.nextMode(1); }
        }
        a.mBtnPrev = mb;
    }
    // движение
    if(a.sb.open)dt=0.f;
#ifdef HR_PC
    if((testInventory||testRide||testWeather)&&a.sb.active&&!a.sb.open)dt=1.f/30.f;
#endif
    a.sb.advanceWeather(a,dt);
    float fwd[3] = {cosf(a.pitch) * cosf(a.yaw), cosf(a.pitch) * sinf(a.yaw), sinf(a.pitch)};
    float right[3] = {sinf(a.yaw), -cosf(a.yaw), 0};
    float speed = (a.fast ? 30.f : 7.f) * dt;
    float sx = 0, sy = 0;
    bool wantSprint = false;
    if (a.stick.id >= 0) {
        float R = a.H * 0.16f;
        float ddx = a.stick.x - a.stick.x0, ddy = a.stick.y - a.stick.y0;
        wantSprint = ddy < -R * 1.15f && fabsf(ddx) < -ddy * 0.8f;   // вперёд за кольцо
        sx = std::max(-1.f, std::min(1.f, (a.stick.x - a.stick.x0) / R));
        sy = std::max(-1.f, std::min(1.f, (a.stick.y - a.stick.y0) / R));
    }
    if (a.kF || a.kB || a.kL || a.kR) {
        sx = (a.kR ? 1.f : 0.f) - (a.kL ? 1.f : 0.f); sy = (a.kB ? 1.f : 0.f) - (a.kF ? 1.f : 0.f);
        wantSprint = (a.menu.controls.sprint == 2 || a.kSprint) && a.kF;
    } else if (a.stick.id < 0 && (a.padSx != 0 || a.padSy != 0)) {
        sx = a.padSx; sy = a.padSy;
        wantSprint = a.padSprint && sy < -0.5f;
    }
    if (a.menu.controls.sprint == 2 && sy < -.5f) wantSprint = true;
    if (a.upgradeOpen) { sx = sy = 0; wantSprint = false; a.dashReq = false; }
    if (a.fly) {
        for (int k = 0; k < 3; k++) a.cam[k] += (fwd[k] * -sy + right[k] * sx) * speed;
        if (a.btnHeld == 1 || a.kJump || (gPad.btn & PAD_A)) a.cam[2] += speed;
        if (gPad.btn & PAD_B) a.cam[2] -= speed;
        if(a.sb.active&&a.gameOk)a.sb.flyAvatar(a,dt);
    } else if (a.level && a.level->ready()) {
        float wish[2] = {cosf(a.yaw) * -sy + right[0] * sx, sinf(a.yaw) * -sy + right[1] * sx};
        float wl = sqrtf(wish[0] * wish[0] + wish[1] * wish[1]);
        if (wl > 1) { wish[0] /= wl; wish[1] /= wl; }
        // рывок (Redux: sm_dash_*): короткий бросок по направлению движения, затем пауза
        a.dashCd = std::max(0.f, a.dashCd - dt);
        if (a.sb.ride<0 && a.dashReq && a.dashCd <= 0 && a.player.onGround) {
            float dl = sqrtf(wish[0] * wish[0] + wish[1] * wish[1]);
            if (dl > 0.2f) { a.dashDir[0] = wish[0] / dl; a.dashDir[1] = wish[1] / dl; }
            else { a.dashDir[0] = cosf(a.yaw); a.dashDir[1] = sinf(a.yaw); }
            a.dashT = 0.2f; a.dashCd = 0.75f;
            if (a.gameOk) a.game.playDash();
        }
        a.dashReq = false;
        if (a.dashT > 0) {
            a.dashT -= dt;
            a.player.vel[0] = a.dashDir[0] * 19.f; a.player.vel[1] = a.dashDir[1] * 19.f;
            wish[0] = a.dashDir[0]; wish[1] = a.dashDir[1];
            a.fovKick += (1 - a.fovKick) * std::min(1.f, dt * 20);
        } else a.fovKick += (0 - a.fovKick) * std::min(1.f, dt * 6);
        // бег: расходует выносливость, восстанавливается после паузы
        // огонь на бегу: бег прерывается, выстрел идёт сразу (оружие в боевом положении)
        bool firingNow = a.fireId >= 0 || a.kFire || a.padFire || (gMouseBtn.load() & 1);
        if (firingNow||a.sb.ride>=0) wantSprint = false;
        a.sprint = wantSprint && a.stamina > 0.05f && (a.sprint || a.stamina > 0.6f) && a.dashT <= 0;
        if (a.sprint) { a.stamina = std::max(0.f, a.stamina - dt); a.staminaCd = 0.2f; }
        else if ((a.staminaCd -= dt) <= 0) a.stamina = std::min(3.f, a.stamina + 0.5f * dt);
        a.player.speedMul = a.sprint ? 1.25f : 1.f;
        if (a.sprint && a.dashT <= 0) a.fovKick += (0.45f - a.fovKick) * std::min(1.f, dt * 5);   // SprintFovMultiplier
        bool wasAir = !a.player.onGround; float vz0 = a.player.vel[2];
        const float ox=a.player.pos[0], oy=a.player.pos[1], oz=a.player.pos[2];
        if(a.sb.ride>=0){
            a.sb.drive(a,wish,sx,sy,dt);
            right[0]=sinf(a.yaw);right[1]=-cosf(a.yaw);
            fwd[0]=-right[1]*cosf(a.pitch);fwd[1]=right[0]*cosf(a.pitch);
        }
        if(!a.sb.open)a.player.update(a.level->col, dt, wish, true, a.jumpReq);
        stuckWatch(a, wish, dt);
        // приземление: Fall_SoftLanding 5 м/с, Fall_HardLanding 15 м/с — камера проседает и пружинит
        if (wasAir && a.player.onGround && vz0 < -5.f) {
            float k = std::min(1.f, (-vz0 - 5.f) / 10.f);
            // Fall_HardLanding: герой приседает и упирается рукой в землю (full_jump_landing_hard1)
            bool hard = vz0 <= -15.f && a.gameOk && a.game.startHardLanding();
            a.motion.land(k, hard);
            if (a.gameOk) a.game.playLand(k);
        }
        const float dx=a.player.pos[0]-ox, dy=a.player.pos[1]-oy;
        float side = a.player.vel[0] * right[0] + a.player.vel[1] * right[1];
        auto& m = a.motion;
        const bool step = m.advance(dt,sqrtf(dx*dx+dy*dy),a.player.pos[2]-oz,side,
                                    a.player.onGround,wasAir,a.dashT>0);
        if (step && a.gameOk && a.sb.ride<0) a.game.playStep();
        if (a.player.pos[2] < a.level->bmin[2] - 50.f) { beginLoad(a, false); return; }   // упал за карту
        a.cam[0] = a.player.pos[0]; a.cam[1] = a.player.pos[1]; a.cam[2] = a.player.pos[2] + Player::eye;
        {
            const float strength = (a.cardboard||a.sb.ride>=0) ? 0.f : a.menu.flags.cameraBob;
            const float bx = m.side * strength;
            a.cam[0] += right[0] * bx; a.cam[1] += right[1] * bx;
            a.cam[2] += m.height * strength;
            if (a.gameOk) {
                const float swing = sinf(m.phase - .42f);
                a.game.bob[0] = swing * 0.022f * m.amp;
                a.game.gaitYaw = swing * 0.028f * m.amp + m.roll * 0.45f;
                a.game.gaitRoll = -swing * 0.034f * m.amp + m.roll * 0.65f;
                // оружие не прижимается к игроку: назад уходит только на рывке, на бегу — чуть вперёд и вниз
                a.game.bob[1] = (a.dashT > 0 ? -0.012f : 0.f) + (a.sprint ? 0.012f : 0.f);
                a.game.bob[2] = (1.f - swing * swing) * 0.013f * m.amp + m.drop * 0.25f - (a.sprint ? 0.004f : 0.f);
            }
        }
        a.mixer.listener(a.cam, fwd);
        a.vibCd = std::max(0.f, a.vibCd - dt);
        if (a.gameOk && a.game.vibMs > 0) {
            if (a.menu.flags.vibro && a.vibCd <= 0) { vibrate(a.app, a.game.vibMs, a.game.vibAmp); hrPadRumble(std::min(1.f, a.game.vibAmp / 255.f), a.game.vibMs); a.vibCd = 0.12f; }
            a.game.vibMs = a.game.vibAmp = 0;
        }
        const bool fire=a.fireId>=0||a.kFire||a.padFire||(gMouseBtn.load()&1);
        if(a.sb.active)a.sb.tick(a,a.cam,fwd,fire,dt);
        const bool canShoot=!a.upgradeOpen&&!a.sb.open&&!a.sb.lockFire&&a.sb.ride<0&&a.sb.item!=Sandbox::Phys&&a.sb.item!=Sandbox::Tool;
        const float seatDir[]={cosf(a.sb.rideYaw),sinf(a.sb.rideYaw),0};
        if (a.gameOk && !a.sb.open && a.game.update(a.A,*a.level,a.player,a.cam,a.sb.ride>=0?seatDir:fwd,canShoot&&fire,a.upgradeOpen?0.f:dt)) {
            showDefeat(a);
            return;
        }
        if (a.gameOk) {
            float previous[3]; memcpy(previous, a.player.pos, sizeof previous);
            float oldYaw = a.yaw;
            a.world.update(dt, a.player.pos, a.cam, fwd, &a.yaw);
            Checkpoint::tick(a);
            if (!a.upgradeOpen) a.survival.update(a.game,a.world,a.player.pos,dt);
            for (int k = 0; k < 3; ++k) a.cam[k] += a.player.pos[k] - previous[k];
            if (a.yaw != oldYaw) {
                right[0] = sinf(a.yaw); right[1] = -cosf(a.yaw);
                fwd[0] = -cosf(a.pitch) * right[1]; fwd[1] = cosf(a.pitch) * right[0];
            }
            for (auto& E : a.world.ents) if (E.fx == 1 && E.active && !E.destroyed) a.game.sparkFx(&E.m[12], dt);
            a.game.lockButtons(a.world);
            a.useEnt = a.world.usable(a.cam, fwd);
        }
    }
    a.jumpReq = false;

    a.cardboard = a.menu.flags.cardboard && !a.inMenu;
    if (a.cardboard) {   // поворот головы
        a.yaw += gGyroYaw; a.pitch = std::max(-1.5f, std::min(1.5f, a.pitch + gGyroPitch));
        float fw2[3] = {cosf(a.pitch) * cosf(a.yaw), cosf(a.pitch) * sinf(a.yaw), sinf(a.pitch)}; memcpy(fwd, fw2, 12);
    }
    gGyroYaw = gGyroPitch = 0;
    glViewport(0, 0, a.W, a.H);
    if (a.level) glClearColor(a.level->fogColor[0], a.level->fogColor[1], a.level->fogColor[2], 1); else glClearColor(0.10f, 0.12f, 0.15f, 1);
    if (!a.archivesOk) glClearColor(0.45f, 0.05f, 0.05f, 1);   // нет файлов игры
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // 3D-сцена рисуется в буфер пониже разрешения (свет считается на каждый пиксель), затем растягивается на экран;
    // кнопки и надписи — в полном разрешении
    bool scaled = false;
    const auto quality=frameSettings(a);
    const bool wetCamera = a.gameOk && a.level && (quality.wetness>0 || quality.drops>0) &&
        a.game.rainExposed(*a.level,a.cam);
    const float targetExposure=wetCamera?1.f:0.f;
    if(!a.rainSampled || !a.game.rainEnabled()) a.rainExposure=targetExposure;
    else a.rainExposure+=std::clamp(targetExposure-a.rainExposure,-dt*2.f,dt*2.f);
    if(!a.rainSampled && a.level && a.level->ready()){
        LOGI("weather: rain=%d exposed=%d puddles=%.2f drops=%.2f",int(a.game.rainEnabled()),int(wetCamera),
            quality.wetness*a.rainExposure,quality.drops*a.rainExposure);
        a.rainSampled=true;
    }
    if (a.fboFail || !quality.targetFps || a.cardboard || a.scaleLimit != quality.rscale || a.scaleTarget != quality.targetFps) {
        a.renderScale = a.fboFail ? 1.f : quality.rscale;
        a.scaleLimit = quality.rscale; a.scaleTarget = quality.targetFps;
        a.scaleFrames = 0; a.scaleClock = 0;
    } else if (rawDt > 0 && rawDt < .35f && a.gameOk) {
        a.scaleClock += rawDt; a.scaleFrames++;
        if (a.scaleClock >= 1.5f) {
            int aim = quality.targetFps;
            if (quality.fpsLimit>0) aim=std::min(aim,quality.fpsLimit);
            float ratio = a.scaleFrames / (a.scaleClock * aim);
            if (ratio < .89f) a.renderScale = std::max(.45f,a.renderScale-.10f);
            if (ratio > .98f) a.renderScale = std::min(quality.rscale,a.renderScale+.05f);
            a.scaleClock = 0; a.scaleFrames = 0;
        }
    }
    const bool areaFx=(!a.sb.active||a.sb.post)&&areaEffects(a.level.get(),quality);
    bool wantFbo = !a.fboFail && (a.renderScale < 0.99f || quality.bloom || areaFx || a.cardboard || wantDepthFx(a) || needsFinish(quality) ||
        (a.sb.active&&a.sb.post&&a.sb.hdr));
    if (a.level && a.level->vertCount && wantFbo) scaled = postBegin(a, a.renderScale);
    if (a.level) {
        a.level->postGrade = scaled && areaFx;
        setSceneLook(*a.level,quality.look.enabled ? quality.look : LookSettings{});
    }
    float camBase[3]; memcpy(camBase, a.cam, 12);
    a.sb.camera(a,fwd);
    float viewF[3] = {fwd[0], fwd[1], fwd[2]};
    float lOff[3] = {0, 0, 0}, lYaw = 0, lPitch = 0, lRoll = 0;
    bool landView = a.gameOk && !a.fly && a.game.landingView(lOff, lYaw, lPitch, lRoll);
    if (landView) for (int k = 0; k < 3; k++) a.cam[k] += lOff[k];
    if (a.level && a.level->vertCount) {
        float P[16], V[16], VP[16], pl[6][4];
        // The distant skyline spans 2.4 km. A 1500 m far plane cuts a disk out of the sky sphere.
        perspective((a.cardboard ? a.menu.flags.cbFov : a.menu.flags.fov + a.fovKick * 7.f * quality.cameraSpeedFov) * 3.14159f / 180.f, a.cardboard ? a.W * 0.5f / a.H : (float)a.W / a.H, 0.1f, 4096.f, P);
        {
            float sh = a.gameOk && !a.fly ? a.game.shake * quality.cameraShake : 0.f;
            float rk = a.gameOk && !a.fly ? a.game.recoil * a.game.recoil * 0.02f : 0.f;   // отдача подбрасывает взгляд
            float kY = a.gameOk && !a.fly ? a.game.kickY : 0.f, kP = a.gameOk && !a.fly ? a.game.kickP : 0.f;
            const float t = a.motion.clock;
            const float pitchMotion = a.fly || a.cardboard || a.sb.ride>=0 ? 0.f : a.motion.pitch * quality.cameraBob;
            if (a.cardboard) sh = 0;
            const float sy = a.yaw + lYaw + kY + sh*(.006f*sinf(t*51)+.003f*sinf(t*97));
            const float sp = std::max(-1.55f, std::min(1.55f, a.pitch + lPitch + rk + kP + pitchMotion +
                                                    sh*(.007f*sinf(t*63)+.003f*cosf(t*103))));
            float vf[3] = {cosf(sp) * cosf(sy), cosf(sp) * sinf(sy), sinf(sp)};
            if (landView) { float p2 = std::max(-1.55f, std::min(1.55f, a.pitch + lPitch)), y2 = a.yaw + lYaw; viewF[0] = cosf(p2) * cosf(y2); viewF[1] = cosf(p2) * sinf(y2); viewF[2] = sinf(p2); }
            lookDir(a.cam, vf, V);
            float rl = a.fly || a.cardboard || a.sb.ride>=0 ? 0.f : (a.motion.roll + lRoll) * quality.cameraRoll +
                       (a.gameOk ? a.game.kickR : 0.f) + sinf(t*43) * sh * .004f;
            if (fabsf(rl) > 1e-5f) {   // крен: поворот вида вокруг оси взгляда
                float c = cosf(rl), sn = sinf(rl), Rz[16] = {c, sn, 0, 0, -sn, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, T[16];
                mul(Rz, V, T); memcpy(V, T, 64);
            }
        }
        if (a.upgradeOpen && !a.cardboard) {
            const float aspect=(float)a.W/a.H;
            const float dist=std::max(1.95f,.77f+1.40f/std::max(.45f,aspect));
            const float zoom=std::min(1.f,(a.time-a.terminal.openedAt)*2.8f);
            const float ease=zoom*zoom*(3.f-2.f*zoom);
            float model[16]={-1.6f,0,0,0,0,-1.6f,0,0,0,0,1.6f,0,0,0,0,1};
            if (a.game.terminalEnt>=0 && a.game.terminalEnt<(int)a.world.ents.size()) {
                const Ent& station=a.world.ents[a.game.terminalEnt];
                float local[16]; memcpy(local,model,sizeof local);
                local[13]=-1.5f; local[14]=1.75098f;
                mul(station.m,local,model);
                for (int kid : station.kids) if (a.world.ents[kid].name=="upgrade_000")
                    memcpy(model+12,a.world.ents[kid].m+12,3*sizeof(float));
                float direction[3]{};
                for (int j=0;j<3;j++) {
                    float target=model[12+j]-station.m[4+j]*dist;
                    a.cam[j]+=(target-a.cam[j])*ease;
                    direction[j]=viewF[j]*(1.f-ease)+station.m[4+j]*ease;
                }
                float norm=std::max(.001f,sqrtf(direction[0]*direction[0]+direction[1]*direction[1]+direction[2]*direction[2]));
                for (int j=0;j<3;j++) viewF[j]=direction[j]/norm;
                perspective(1.04719755f,aspect,.075f,4096.f,P);
                lookDir(a.cam,viewF,V);
                float pv[16]; mul(P,V,pv); mul(pv,model,a.terminal.transform);
            } else {
                // Portable access away from a station uses the same surface in view space.
                float projection[16]; perspective(1.04719755f,aspect,.075f,100.f,projection);
                float portable[16]={-1.6f,0,0,0,0,0,1.6f,0,0,1.6f,0,0,0,0,-dist-.17f*(1.f-ease),1};
                mul(projection,portable,a.terminal.transform);
            }
        }
        mul(P, V, VP);
        frustum(VP, pl);
        int drawn, tris;
        {   // вспышка выстрела — источник света на стенах и на оружии (CLN — оранжевая, NRG — голубая)
            float m = a.gameOk && !a.fly ? a.game.muzzle : 0.f;
            // light_w1_gun оригинала: Color (1, 1, 0.6), AttenuationEnd 3.5 м, у ствола. Раньше было 9 м и x1.6 —
            // торцы стен и столбов вплотную к игроку при стрельбе выжигались в ровную бежевую полосу
            float fp[3] = {a.cam[0] + fwd[0] * 0.6f, a.cam[1] + fwd[1] * 0.6f, a.cam[2] + fwd[2] * 0.6f - 0.12f};
            float fc[3] = {1.0f * m, 1.0f * m, 0.6f * m};
            if (a.game.weapon() == 1) { fc[0] = 0.4f * m; fc[1] = 0.85f * m; fc[2] = 1.4f * m; }
            a.level->setFlash(fp, fc, m > 0.01f ? 3.5f : 0.f);
            float LP[3][3], LC[3][3], LR[3];
            float z3[3] = {0, 0, 0};
            if (a.gameOk && a.game.flashlightOn) {
                const float fc[3] = {1.15f, 1.05f, 0.82f};
                a.level->setSpot(1, a.game.flashlightPos, fc, 10.5f, fwd, 0.64f);
            } else a.level->setDyn(1, z3, z3, 0.f);
            int nl = a.gameOk && a.menu.flags.dlights ? a.game.collectLights(a.cam, LP, LC, LR, 2) : 0;
            for (int i = 0; i < 2; i++) a.level->setDyn(2 + i, i < nl ? LP[i] : z3, i < nl ? LC[i] : z3, i < nl ? LR[i] : 0.f);
            a.game.setLightLevel(a.level.get());
        }
        a.level->normalMaps = a.menu.flags.nmaps;
        { static int ne = -1; if (ne < 0) { const char* v = getenv("HR_NOENV"); ne = v ? atoi(v) : 0; } a.level->envMaps = ne != 1; a.level->envDbg = ne == 2; }
        a.level->envMaps &= quality.reflection;
        a.level->details = quality.detail && !(getenv("HR_NODET") && *getenv("HR_NODET") == '1');
        a.level->wetness = quality.wetness*a.rainExposure; a.level->ripple = quality.ripple; a.level->reflectGain = quality.reflectGain;
        a.level->lowCostWet = quality.lowCostWet;
        { static const float DD[3] = {0.65f, 1.f, 1.5f}; a.level->drawDist = DD[a.menu.flags.dist]; }
        a.game.fxHigh = a.menu.flags.fx != 0;
        a.game.setNormalMaps(a.menu.flags.nmaps);
        a.level->sunShadows = quality.shadowMode != 0 && !(getenv("HR_NOSHADOW") && *getenv("HR_NOSHADOW") == '1');
        a.level->shadowMode = quality.shadowMode;
        a.level->matTime = fmodf(a.time, 600.f);
        a.level->updateSunShadow(a.cam);
        a.sb.drawSky(VP,a.cam,a.time);
        a.level->draw(VP, a.cam, pl, drawn, tris);
        {   // ореолы ламп: оси камеры из строк матрицы вида
            float R[3] = {V[0], V[4], V[8]}, U[3] = {V[1], V[5], V[9]};
            if (a.menu.flags.flares && !getenv("HR_NOFLARE")) a.level->drawFlares(VP, a.cam, R, U);
        }
        if (a.screens.ok()) {   // экраны кнопок: animatix-ребёнок кнопки (Position/Orientation/Scale из шаблона)
            static std::vector<Screens::Item> items; items.clear();
            for (auto& E : a.world.ents) {
                if (E.kind != Ent::Button || E.destroyed || !E.visible) continue;
                {   // экран — часть корпуса кнопки: без видимой модели кнопки или её родителя он висел бы в воздухе
                    bool body = E.mesh || E.inst >= 0;
                    if (!body && E.parent >= 0) { const Ent& P = a.world.ents[E.parent]; body = (P.mesh || P.inst >= 0) && P.visible && !P.destroyed; }
                    if (!body) continue;
                }
                float dx = E.m[12] - a.cam[0], dy = E.m[13] - a.cam[1];
                if (dx * dx + dy * dy > 35.f * 35.f) continue;
                for (int k : E.kids) {
                    const Ent& K = a.world.ents[k];
                    if (K.ext.rfind("animatix_env_button", 0) != 0) continue;
                    Screens::Item it; memcpy(it.m, K.m, 64);
                    it.state = E.used ? 2 : !E.active ? 0 : E.locked ? 3 : 1; it.extra = E.extra;
                    items.push_back(it);
                    break;
                }
            }
            a.screens.draw(VP, a.cam, items, a.time);
            static std::vector<Screens::Holo> holo;
            collectHolograms(a, a.cam, holo);
            a.screens.drawHolo(VP, a.cam, holo, a.time);
        }
        if (a.gameOk) {
            a.game.draw(a.A, VP, a.cam, a.level->fogColor, a.level->fogD(), a.level->fogM(), pl);
            a.sb.render(a,VP,a.cam,viewF);
            if (scaled && a.depthFxReady) applyDepthFx(a, P, V);
            {
                float R3[3] = {V[0], V[4], V[8]}, U3[3] = {V[1], V[5], V[9]};
                a.game.drawWorldFx(VP, a.cam, R3, U3);
            }
            a.game.gunFov = a.menu.flags.gunFov;
            // Cardboard: кадр глаза потом выводится в половину ширины — пропорции как у карты, иначе оружие сплющено
            if (!a.fly && !a.upgradeOpen) a.game.drawWeapon(a.A, a.cardboard ? a.W * 0.5f / a.H : (float)a.W / a.H, a.cam, viewF, a.level->fogColor);
        }
        memcpy(a.cam, camBase, 12);   // смещение камеры приземления — только для кадра
        a.fpsT += rawDt; a.fpsN++;
        if (a.fpsT > 2.f) {
            LOGI("fps %.1f, draws %d, tris %d, cam %.1f %.1f %.1f", a.fpsN / a.fpsT, drawn, tris, a.cam[0], a.cam[1], a.cam[2]);
            if (a.gameOk) LOGI("%s", a.game.status.c_str());
            a.fpsT = 0; a.fpsN = 0;
        }
    }
    if (scaled && a.cardboard && a.level) {   // HUD в кадр глаза — попадёт в обе половины
        // кадр глаза выводится в половину ширины экрана: HUD раскладываем на ширину W/2, растянется обратно — без сплющивания
        int W0 = a.W; a.W = W0 / 2; drawUI(a, progress, true); a.W = W0;
    }
    if (scaled) {
        const AreaLight* zone = a.level && a.level->hasArea() && a.level->postGrade ? &a.level->areaParams() : nullptr;
        postEnd(a, zone, a.cardboard);
    }
    if (!(a.cardboard && a.level && !a.inMenu)) drawUI(a, progress);
#ifdef HR_PC
    if (getenv("HR_SMOKE") && a.level && a.level->ready() && a.gameOk) {
        static int frames = 0;
        if(getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"ads")){
            static std::vector<int> seen;
            if(frames==0){
                for(int i=0;i<int(a.world.ents.size());i++){
                    const auto& e=a.world.ents[i];
                    if(e.aixW<=0||!e.active||!e.visible||e.destroyed)continue;
                    const float* t=e.m;
                    const int scene=a.screens.holoScene(e.aix);
                    LOGI("ad test: #%d %s parent=%s scene=%s id=%d size=%.2fx%.2f center=%.3f,%.3f,%.3f R=%.3f,%.3f,%.3f U=%.3f,%.3f,%.3f",i,e.name.c_str(),e.parent>=0?a.world.ents[e.parent].name.c_str():"-",e.aix.c_str(),scene,e.aixW,e.aixH,t[12],t[13],t[14],t[0],t[1],t[2],t[8],t[9],t[10]);
                    bool found=false;
                    for(int j:seen)if(a.world.ents[j].aix==e.aix)found=true;
                    if(!found&&scene>=0)seen.push_back(i);
                }
                LOGI("ad test: variants=%zu",seen.size());
            }
            if(frames<int(seen.size())&&frames<10){
                const auto& e=a.world.ents[seen[frames]];
                const float* m=e.m;
                float d[]={m[1]*m[10]-m[2]*m[9],m[2]*m[8]-m[0]*m[10],m[0]*m[9]-m[1]*m[8]};
                if(e.aixW!=3||e.aixH!=2)for(auto& x:d)x=-x;
                const float len=std::max(.0001f,hypotf(hypotf(d[0],d[1]),d[2]));
                float range=std::max(1.05f*e.aixH*hypotf(hypotf(m[8],m[9]),m[10]),.63f*e.aixW*hypotf(hypotf(m[0],m[1]),m[2]));
                float eye[3];for(int j=0;j<3;j++)eye[j]=m[j+12]+d[j]*range/len;
                a.fly=true;memcpy(a.cam,eye,12);a.yaw=atan2f(-d[1],-d[0]);a.pitch=asinf(std::clamp(-d[2]/len,-1.f,1.f));
                LOGI("ad shot: %d #%d %s",frames+1,seen[frames],e.aix.c_str());
            }
#ifdef _WIN32
            if(frames>0&&frames<=10&&frames<=int(seen.size())){
                extern void pcTestShot(const char*);pcTestShot(("ad"+std::to_string(frames)).c_str());
            }
#endif
        }
        if(testRide&&a.sb.active)testSandboxDrive(a,frames);
        if(testWeather&&a.sb.active)testSandboxWeather(a,frames);
        if(testInventory&&a.sb.active){
            auto& g=a.game;auto& sb=a.sb;
            static int first=0;static bool single=false,busy=false,complete=false;
            if(frames==0){sb.choose(a,Sandbox::Pistol);first=g.shotCount;}
            if(frames==2)a.kFire=true;
            if(frames==33){
                single=g.shotCount==first+1&&g.ammo()==17&&g.avatarReserve()==150;
                LOGI("inventory trigger: shots=%d loaded=%d reserve=%d",g.shotCount-first,g.ammo(),g.avatarReserve());
                a.kFire=false;g.reloadAvatarItem();
            }
            if(frames==43){
                busy=g.avatarReloading();a.kFire=true;
#ifdef _WIN32
                extern void pcTestShot(const char*);pcTestShot("reload");
#endif
            }
            if(frames==90){
                complete=!g.avatarReloading()&&g.ammo()==18&&g.avatarReserve()==149&&g.shotCount==first+1;
                LOGI("inventory reload: shots=%d loaded=%d reserve=%d",g.shotCount-first,g.ammo(),g.avatarReserve());
                a.kFire=false;sb.choose(a,Sandbox::Compact);
            }
            if(frames==93)sb.choose(a,Sandbox::Pistol);
            if(frames==95)LOGI("inventory test: single=%d reload=%d complete=%d persisted=%d",single,busy,complete,g.ammo()==18&&g.avatarReserve()==149);
        }
        if(testSandbox&&a.sb.active){
            auto& sb=a.sb;
            static int prop=-1;
            static bool grabOK=false,frozen=false,removed=false,boarded=false;
            if(frames==0)sb.toggle(a);
#ifdef _WIN32
            extern void pcTestShot(const char*);
            if(frames==2)pcTestShot("tools");
            if(frames==7)pcTestShot("phys");
            if(frames==14)pcTestShot("hold");
            if(frames==18)pcTestShot("tool");
            if(frames==31)pcTestShot("car");
            if(frames==42)pcTestShot("third");
            if(frames==53)pcTestShot("view");
            if(frames==62)pcTestShot("night");
#endif
            if(frames==3){sb.action(a,0);prop=sb.place(a,Sandbox::Crate);a.pitch=-.275f;}
            if(frames==8)a.kFire=true;
            if(frames==14){grabOK=sb.held>=0&&sb.held==prop;sb.grab(a,true);frozen=prop>=0&&sb.props[prop].fixed;a.kFire=false;sb.choose(a,Sandbox::Tool);}
            if(frames==18)a.kFire=true;
            if(frames==20){removed=sb.activeCount()==0;a.kFire=false;sb.choose(a,-1);a.pitch=0;}
            if(frames==22){
                int idx=sb.place(a,Sandbox::Car);
                if(idx>=0){auto& car=sb.props[idx];a.player.pos[0]=car.p[0]+2*cosf(a.yaw+1.57f);a.player.pos[1]=car.p[1]+2*sinf(a.yaw+1.57f);sb.interact(a);boarded=idx==sb.ride;}
                a.kF=true;
            }
            if(frames==33){a.kF=false;if(sb.ride>=0)sb.interact(a);sb.third=true;a.pitch=-.13f;}
            if(frames==43){sb.third=false;sb.choose(a,Sandbox::Compact);}
            if(frames==54){sb.tab=3;sb.action(a,0);sb.action(a,1);}
            if(frames==63)LOGI("sandbox test: grab=%d fixed=%d remove=%d vehicle=%d left=%d view=%d rain=%d unlock=%d",grabOK,frozen,removed,boarded,sb.ride<0,a.game.hasAvatarViewModel(),a.game.rainEnabled(),a.game.slotThreeAvailable());
            if(frames==64){sb.tab=3;sb.action(a,8);sb.action(a,2);}
            if(frames==65){
                bool off=!a.hdrBuffer&&!frameSettings(a).bloom&&!frameSettings(a).fxaa;
                sb.action(a,2);sb.action(a,4);
                sb.tab=5;sb.action(a,0);sb.action(a,1);
                int pickups=0;
                for(int i=3;i<=5;i++){a.yaw+=.34f;sb.action(a,i);}
                pickups=a.game.testActivePickups();
                sb.tab=2;
                for(int i=0;i<6;i++){sb.action(a,i);a.yaw-=.30f;}
                LOGI("sandbox spawn: robots=%zu pickups=%d god=%d ammo=%d off=%d",a.game.testRobots(),pickups,a.game.god,a.game.infAmmo,off);
            }
            if(frames==68){
                LOGI("sandbox target: rgba8=%d",!a.hdrBuffer);sb.tab=3;sb.action(a,4);
            }
            if(frames==73){
                LOGI("sandbox target: floating=%d",a.hdrBuffer);
#ifdef _WIN32
                pcTestShot("robots");
#endif
            }
        }
        if(frames==0 && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"route")){
            campaignAudit(a);pathTest(a);
        }
        if(getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"resume")){
            if(frames==2){
                // This path is inside the isolated smoke directory. Never load the user's progress.
                a.saves.base="save/beta40-smoke-";
                a.game.health=47.f;
                for(int i=0;i<int(a.world.ents.size());i++)if(Checkpoint::marker(a.world.ents[i])&&!a.world.ents[i].destroyed){
                    a.world.call(i,"Activate()");Checkpoint::tick(a);break;
                }
            }
            if(frames==4)a.game.health=0.f;
            if(frames==6)LOGI("resume test: health=%.1f ok=%d",a.game.health,a.game.health==47.f);
        }
        if(frames==4 && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"checkpoint")) {
            Checkpoint::test(a); a.checkpointNotice=a.time+2.25f;
        }
        if(frames==4 && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"death")) showDefeat(a);
        if(frames==4 && getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"factory")) {
            auto& w=a.world;
            bool inside=levelDirName(a.levels[a.levelIdx])=="dlc1_factory_inside";
            int upper=w.named(inside?"gate_02_a_003":"factory_fop_gate_000");
            int lowerGate=inside?w.named("roller_gate_01_d_003"):-1;
            int panel=w.named(inside?"button_01_useable_shield_003":"button_panel_02_a_useable_shield_001");
            auto z=[&](int i){return i>=0?w.ents[i].m[14]:-1000.f;};
            bool input=inside;
            if(!inside && panel>=0) {
                const Ent& e=w.ents[panel];
                float eye[]={e.m[12]+1.2f,e.m[13],e.m[14]+.22f}, look[]={-1,0,0};
                input=w.usable(eye,look)==panel;
                LOGI("test factory: use=%d active=%d locked=%d",int(input),int(e.active),int(e.locked));
                if(input) w.use(panel);
            }
            for(int i=0;i<(inside?140:35);++i) w.update(.1f,a.player.pos,a.cam,fwd,&a.yaw);
            bool open=input && fabsf(z(upper)-(inside?11.7339f:5.44247f))<.04f &&
                (!inside || fabsf(z(lowerGate)+6.27841f)<.04f);
            LOGI("test factory: inside=%d upper=%.3f lower=%.3f open=%d",int(inside),z(upper),z(lowerGate),int(open));
        }
        if (getenv("HR_TEST_UI") && !strcmp(getenv("HR_TEST_UI"),"switch") && frames==5) {
            static int next=0;
            const char* sequence[]={"low3","mid3","level2"};
            LOGI("test switch: step=%d map=%s GL=%x", next,levelDirName(a.levels[a.levelIdx]).c_str(),glGetError());
            if(next<3) {
                for(int i=0;i<int(a.levels.size());i++) if(levelDirName(a.levels[i])==sequence[next]){
                    next++; frames=0; a.levelIdx=i;
                    beginLoad(a,true);
                    return;
                }
            }
        }
        if (testEmp) {
            static float center[3] = {};
            a.game.god = true;
            if (frames==0 || frames==10 || frames==30 || frames==45) {
                int phase=frames==0?0:frames==10?1:frames==30?2:3;
                bool result=a.game.testEmp(*a.level,phase,center);
                LOGI("test emp phase=%d ok=%d at=%.2f %.2f %.2f",phase,(int)result,center[0],center[1],center[2]);
            }
#ifdef _WIN32
            extern void pcTestShot(const char*);
            if (frames==14) pcTestShot("pulse");
            if (frames==27) pcTestShot("frozen");
#endif
        }
        if (testNovak) {
            static int ids[4] = {-1,-1,-1,-1};
            static bool ok = true;
            if (frames == 0) {
                a.game.god = true;
                const int before = a.game.total;
                for (int i = 0; i < 4; ++i) {
                    ids[i] = a.world.named("spawnpoint_profesor_0" + std::to_string(i + 1));
                    if (ids[i] < 0) { ok = false; continue; }
                    a.world.call(ids[i], "Activate()");
                }
                ok = ok && a.game.total == before && a.game.escapes.size() == 2;
                LOGI("test novak spawn ok=%d actors=%zu", (int)ok, a.game.escapes.size());
            }
            if (frames == 35) {
                bool run = false, clip = false;
                for (const auto& actor : a.game.escapes) {
                    if (actor.source == ids[0] && actor.path >= 0)
                        run = fabsf(actor.pos[0]-37.3569f)<.1f && fabsf(actor.pos[1]+48.79266f)<.1f;
                    if (actor.source == ids[1] && actor.path < 0)
                        clip = actor.clip && actor.clip->name=="professor_escape_000" && fabsf(actor.duration-8.f)<.01f;
                }
                ok = ok && run && clip;
                LOGI("test novak midway ok=%d run=%d clip=%d", (int)ok, (int)run, (int)clip);
            }
            if (frames == 72) ok = ok && a.game.escapes.size()==1 && a.game.escapes.front().source==ids[1];
            if (frames == 82) {
                for (int i=0; i<4; ++i) if (ids[i]>=0) {
                    const auto& e = a.world.ents[ids[i]];
                    ok = ok && !e.spawnAlive && e.spawnDone == (i<2 ? 1 : 0);
                }
                ok = ok && a.game.escapes.empty();
                LOGI("test novak complete ok=%d actors=%zu", (int)ok, a.game.escapes.size());
            }
        }
        if (testGorilla) {
            const float distance=getenv("HR_TEST_DISTANCE")?float(atof(getenv("HR_TEST_DISTANCE"))):4.4f;
            const float at[3]={a.player.pos[0]+distance*cosf(a.yaw),a.player.pos[1]+distance*sinf(a.yaw),a.player.pos[2]+.03f};
            const bool burst=getenv("HR_TEST_BURST")!=nullptr;
            if(frames==0 || frames==18 || (!burst && (frames==36 || frames==54))) {
                int phase=burst && frames==18?4:frames/18;
                bool result=a.game.testGorilla(*a.level,at,a.yaw+3.14159265f,phase);
                LOGI("test gorilla phase=%d ok=%d at=%.2f %.2f %.2f",phase,(int)result,at[0],at[1],at[2]);
            }
#ifdef _WIN32
            extern void pcTestShot(const char*);
            if (frames==15) pcTestShot("armour");
            if (frames==25) pcTestShot("plate");
            if (frames==43) pcTestShot("arm");
            if (frames==68) pcTestShot("end");
#endif
        }
        if (frames == 0) {
            const char* ui = getenv("HR_TEST_UI");
            if (testPower) a.game.testCircuits(*a.level,true);
            if (testTerminal) {
                for (const auto& skin : a.skinProps) if (skin.terminal) {a.useEnt=skin.ent;break;}
                openTerminal(a);
            }
            else if (ui && !strcmp(ui,"story") && !strcmp(getenv("HR_SMOKE"),"1") && a.menuOk) {
                a.menu.loadLevelText("level2");
                a.hud.storyPreview = true;
                LOGI("smoke: story level2_m1 + level2_h14, cln2=%d mech=%d",
                     a.hud.has("frame_anim_cln2_0"), a.hud.has("frame_anim_mech_0"));
            }
        }
        if (testTerminal && frames==36) a.upgradeSel=1;
        const bool objectiveReady = a.objectiveRemaining > 0.f && a.objectiveRemaining <= 4.2f;
        if (testSurvival && frames==69) a.survival.testAdvance(a.game,a.world,a.player.pos);
        if (++frames == (testRide ? 26 : testWeather ? 105 : testInventory ? 97 : testSandbox ? 77 : testSurvival ? 84 : testNovak ? 84 : testEmp ? 48 : testGorilla ? 72 : testPower ? 45 : testTerminal ? 65 : testObjectives ? 250 : 12) ||
            (testObjectives && objectiveReady)) {
            if (testObjectives) LOGI("smoke: objectives %s title=%s status=%d tasks=%zu queue=%zu looks=%zu time=%.2f",
                objectiveReady ? "visible" : "timeout", a.objective.title.c_str(), (int)a.objective.status,
                a.objectives.size(), a.storyQueue.size(), a.world.lookHints.size(), a.world.time);
            if (testTerminal) LOGI("terminal pick: center=%d mapped=%d ent=%d",
                terminalHit(a,a.W*.5f,a.H*.5f),a.terminal.mapped,a.game.terminalEnt);
            if (testPower) a.game.testCircuits(*a.level,false);
            if(getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"cargo"))a.game.testCargo(*a.level);
            if(getenv("HR_TEST_UI")&&!strcmp(getenv("HR_TEST_UI"),"physics")&&a.sb.active)a.sb.testPhysics(a);
            LOGI("smoke: game ready, %d frames, GL=%x, scale=%.2f", frames, glGetError(), a.renderScale);
            ANativeActivity_finish(a.app->activity);
        }
    }
#endif
    eglSwapBuffers(a.dpy, a.surf);
}

// пауза: в главное меню, уровень остаётся загруженным — «Продолжить игру» возвращает с того же места
static void pauseToMenu(App& a) {
    if (a.gameOk) a.game.stopSounds();
    a.mixer.holdAll(true);
    a.inMenu = true; releaseControls(a);
    a.menu.enter(a.level && a.level->ready() && a.gameOk);
}

static int32_t onInput(android_app* app, AInputEvent* ev) {
    App& a = *(App*)app->userData;
#ifndef HR_PC
    {   // геймпад (Xbox, DualShock, DualSense и др. через Android InputDevice)
        int32_t src = AInputEvent_getSource(ev);
        bool padSrc = (src & AINPUT_SOURCE_GAMEPAD) == AINPUT_SOURCE_GAMEPAD || (src & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK;
        if (padSrc && AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_MOTION) {
            auto ax = [&](int32_t k) { return AMotionEvent_getAxisValue(ev, k, 0); };
            gPad.active = true;
            gPad.lx = ax(AMOTION_EVENT_AXIS_X); gPad.ly = ax(AMOTION_EVENT_AXIS_Y);
            gPad.rx = ax(AMOTION_EVENT_AXIS_Z); gPad.ry = ax(AMOTION_EVENT_AXIS_RZ);
            gPad.lt = std::max(ax(AMOTION_EVENT_AXIS_LTRIGGER), ax(AMOTION_EVENT_AXIS_BRAKE));
            gPad.rt = std::max(ax(AMOTION_EVENT_AXIS_RTRIGGER), ax(AMOTION_EVENT_AXIS_GAS));
            float hx = ax(AMOTION_EVENT_AXIS_HAT_X), hy = ax(AMOTION_EVENT_AXIS_HAT_Y);
            static uint32_t hat = 0;   // крестовина осями HAT (у других — кнопками DPAD_*, ниже)
            uint32_t nh = (hx < -0.5f ? PAD_LEFT : 0) | (hx > 0.5f ? PAD_RIGHT : 0) | (hy < -0.5f ? PAD_UP : 0) | (hy > 0.5f ? PAD_DOWN : 0);
            gPad.btn = (gPad.btn & ~hat) | nh; hat = nh;
            return 1;
        }
        if (padSrc && AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
            int32_t kc = AKeyEvent_getKeyCode(ev), ka = AKeyEvent_getAction(ev);
            uint32_t m = 0;
            switch (kc) {
            case AKEYCODE_BUTTON_A: m = PAD_A; break;
            case AKEYCODE_BUTTON_B: m = PAD_B; break;
            case AKEYCODE_BUTTON_X: m = PAD_X; break;
            case AKEYCODE_BUTTON_Y: m = PAD_Y; break;
            case AKEYCODE_BUTTON_L1: m = PAD_LB; break;
            case AKEYCODE_BUTTON_R1: m = PAD_RB; break;
            case AKEYCODE_BUTTON_THUMBL: m = PAD_LS; break;
            case AKEYCODE_BUTTON_THUMBR: m = PAD_RS; break;
            case AKEYCODE_BUTTON_START: m = PAD_START; break;
            case AKEYCODE_BUTTON_SELECT: case AKEYCODE_BACK: m = PAD_BACK; break;
            case AKEYCODE_DPAD_UP: m = PAD_UP; break;
            case AKEYCODE_DPAD_DOWN: m = PAD_DOWN; break;
            case AKEYCODE_DPAD_LEFT: m = PAD_LEFT; break;
            case AKEYCODE_DPAD_RIGHT: m = PAD_RIGHT; break;
            case AKEYCODE_BUTTON_L2: gPad.lt = ka == AKEY_EVENT_ACTION_DOWN ? 1.f : 0.f; break;
            case AKEYCODE_BUTTON_R2: gPad.rt = ka == AKEY_EVENT_ACTION_DOWN ? 1.f : 0.f; break;
            }
            if (m || kc == AKEYCODE_BUTTON_L2 || kc == AKEYCODE_BUTTON_R2) {
                gPad.active = true;
                if (ka == AKEY_EVENT_ACTION_DOWN) { gPad.btn |= m; gPad.pressed |= m; } else if (ka == AKEY_EVENT_ACTION_UP) gPad.btn &= ~m;
                return 1;
            }
        }
    }
#endif
    if (AInputEvent_getType(ev) == AINPUT_EVENT_TYPE_KEY) {
        int32_t kc = AKeyEvent_getKeyCode(ev), ka = AKeyEvent_getAction(ev);
        if (ka != AKEY_EVENT_ACTION_DOWN && ka != AKEY_EVENT_ACTION_UP) return 0;
        bool dn = ka == AKEY_EVENT_ACTION_DOWN, first = dn && AKeyEvent_getRepeatCount(ev) == 0;
        if (kc == AKEYCODE_VOLUME_UP || kc == AKEYCODE_VOLUME_DOWN || kc == AKEYCODE_VOLUME_MUTE || kc == AKEYCODE_POWER) return 0;
        if (a.introIdx >= 0 || a.load.active()) { if (first) a.load.tap(); return 1; }
        if (a.inMenu && a.menuOk) {   // меню: стрелки/WS, Enter/Пробел, Esc/Backspace — назад
            if (a.menu.captureKey(kc,first)) return 1;
            if (dn) switch (kc) {
            case AKEYCODE_DPAD_UP: case AKEYCODE_W: a.menu.key(1); break;
            case AKEYCODE_DPAD_DOWN: case AKEYCODE_S: case AKEYCODE_TAB: a.menu.key(2); break;
            case AKEYCODE_DPAD_LEFT: case AKEYCODE_A: a.menu.key(5); break;
            case AKEYCODE_DPAD_RIGHT: case AKEYCODE_D: a.menu.key(6); break;
            case AKEYCODE_ENTER: case AKEYCODE_SPACE: if (first) a.menu.key(3); break;
            case AKEYCODE_ESCAPE: case AKEYCODE_BACK: if (first) a.menu.key(4); break;
            }
            return 1;
        }
        if(a.defeat.on){
            if(dn&&(kc==AKEYCODE_DPAD_UP||kc==AKEYCODE_W))a.defeat.move(-1);
            if(dn&&(kc==AKEYCODE_DPAD_DOWN||kc==AKEYCODE_S||kc==AKEYCODE_TAB))a.defeat.move(1);
            if(first&&(kc==AKEYCODE_ENTER||kc==AKEYCODE_SPACE))a.defeat.select(a.defeat.focus);
            if(first&&(kc==AKEYCODE_ESCAPE||kc==AKEYCODE_BACK))a.defeat.focus=3;
            return 1;
        }
        const int mapped = a.menu.controls.gameKey(kc);
        if(a.sb.active){
            if(mapped==AKEYCODE_B){if(first)a.sb.toggle(a);return 1;}
            if(a.sb.open){if(first)a.sb.key(a,kc);return 1;}
            if(mapped==AKEYCODE_T){if(first)a.sb.third=!a.sb.third;return 1;}
            if(mapped==AKEYCODE_E){if(first)a.sb.interact(a);return 1;}
            if(mapped==AKEYCODE_U)return 1;
            if(!mapped&&kc==AKEYCODE_R){if(first)a.game.reloadAvatarItem();return 1;}
            if(first&&(kc==AKEYCODE_4||kc==AKEYCODE_5)){a.sb.choose(a,kc==AKEYCODE_4?Sandbox::Phys:Sandbox::Tool);return 1;}
            if(first&&((kc>=AKEYCODE_1&&kc<=AKEYCODE_3)||kc==AKEYCODE_Q||kc==AKEYCODE_TAB||kc==AKEYCODE_X||kc==AKEYCODE_Z))a.sb.choose(a,-1);
        }
        if (a.upgradeOpen) {
            if (first) {
                if (kc == AKEYCODE_ESCAPE || kc == AKEYCODE_BACK || mapped == AKEYCODE_U) a.upgradeOpen = false;
                else if (kc == AKEYCODE_DPAD_UP || kc == AKEYCODE_W) a.upgradeSel = (a.upgradeSel + 2) % 3;
                else if (kc == AKEYCODE_DPAD_DOWN || kc == AKEYCODE_S) a.upgradeSel = (a.upgradeSel + 1) % 3;
                else if (kc == AKEYCODE_ENTER || kc == AKEYCODE_SPACE) buyUpgrade(a, a.upgradeSel);
                else if (kc == AKEYCODE_1 || kc == AKEYCODE_2 || kc == AKEYCODE_3) { a.upgradeSel = kc - AKEYCODE_1; buyUpgrade(a, a.upgradeSel); }
            }
            return 1;
        }
        switch (mapped) {
        case AKEYCODE_W: case AKEYCODE_DPAD_UP: a.kF = dn; break;
        case AKEYCODE_S: case AKEYCODE_DPAD_DOWN: a.kB = dn; break;
        case AKEYCODE_A: case AKEYCODE_DPAD_LEFT: a.kL = dn; break;
        case AKEYCODE_D: case AKEYCODE_DPAD_RIGHT: a.kR = dn; break;
        case AKEYCODE_SHIFT_LEFT: case AKEYCODE_SHIFT_RIGHT:
            if (a.menu.controls.sprint==1) { if (first) a.kSprint = !a.kSprint; }
            else a.kSprint = dn;
            break;
        case AKEYCODE_SPACE: a.kJump = dn; if (first) a.jumpReq = true; break;
        case AKEYCODE_CTRL_LEFT: case AKEYCODE_CTRL_RIGHT: case AKEYCODE_ALT_LEFT: case AKEYCODE_C: if (first) a.dashReq = true; break;
        case AKEYCODE_E: case AKEYCODE_F: if (first && a.useEnt >= 0) useInteract(a); break;
        case AKEYCODE_G: if (first && a.gameOk) a.game.toggleFlashlight(); break;
        case AKEYCODE_U: if (first) openTerminal(a); break;
        case AKEYCODE_V:   // ноклип: полёт сквозь стены (в VR — как L3)
            if (first) toggleNoclip(a);
            break;
        case AKEYCODE_F9: if (first && a.level && !a.world.levelDone) { a.world.levelDone = true; a.world.levelNext.clear(); LOGI("debug: F9 — конец уровня"); } break;   // отладка: пропустить уровень
        case AKEYCODE_ENTER: a.kFire = dn; break;
        case AKEYCODE_1: if (first && a.gameOk) a.game.selectWeapon(0); break;
        case AKEYCODE_2: if (first && a.gameOk) a.game.selectWeapon(1); break;
        case AKEYCODE_3: if (first && a.gameOk) a.game.selectKatana(); break;
        case AKEYCODE_Q: case AKEYCODE_TAB: if (first && a.gameOk) a.game.cycleWeapon(); break;
        case AKEYCODE_X: if (first && a.gameOk) a.game.nextMode(1); break;
        case AKEYCODE_Z: if (first && a.gameOk) a.game.nextMode(-1); break;
        case AKEYCODE_ESCAPE:
            if (first && a.menuOk) {
                pauseToMenu(a);
                a.kF = a.kB = a.kL = a.kR = a.kSprint = a.kJump = a.kFire = false;
            }
            break;
        default: return 0;
        }
        return 1;
    }
    if (AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;
    {   // мышь без захвата (меню): наведение и колесо — не касания; правая кнопка — не «назад»
        int32_t src = AInputEvent_getSource(ev);
        int32_t c0 = AMotionEvent_getAction(ev) & AMOTION_EVENT_ACTION_MASK;
        if ((src & AINPUT_SOURCE_MOUSE) == AINPUT_SOURCE_MOUSE && (c0 == AMOTION_EVENT_ACTION_HOVER_MOVE || c0 == AMOTION_EVENT_ACTION_SCROLL
            || c0 == AMOTION_EVENT_ACTION_HOVER_ENTER || c0 == AMOTION_EVENT_ACTION_HOVER_EXIT)) {
            if (c0 == AMOTION_EVENT_ACTION_HOVER_MOVE && a.inMenu && a.menuOk) a.menu.hover(cbMenuX(a, AMotionEvent_getX(ev, 0)), AMotionEvent_getY(ev, 0));
            else if (c0 == AMOTION_EVENT_ACTION_HOVER_MOVE && a.upgradeOpen) {
                int idx = terminalHit(a,cbMenuX(a,AMotionEvent_getX(ev,0)),AMotionEvent_getY(ev,0));
                if (idx >= 0 && idx < 3) a.upgradeSel = idx;
            }
            return 1;
        }
    }
    int32_t act = AMotionEvent_getAction(ev), code = act & AMOTION_EVENT_ACTION_MASK;
    size_t pi = (act & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    if (code == AMOTION_EVENT_ACTION_DOWN || code == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        int id = AMotionEvent_getPointerId(ev, pi);
        float x = AMotionEvent_getX(ev, pi), y = AMotionEvent_getY(ev, pi);
        if (a.introIdx >= 0) { a.load.tap(); return 1; }
        if (a.inMenu && a.menuOk) {
            // Только первый контакт выбирает строку. Второй палец не открывает другую страницу.
            if (code == AMOTION_EVENT_ACTION_DOWN) a.menu.tap(cbMenuX(a, x), y, id, x);
            return 1;
        }
        if (a.load.active()) { a.load.tap(); return 1; }
        if(a.defeat.on){
            if(code==AMOTION_EVENT_ACTION_DOWN)defeatTap(a,x,y,a.W,a.H);
            return 1;
        }
        if(a.sb.active){
            x=cbMenuX(a,x);
            if(a.sb.open){if(code==AMOTION_EVENT_ACTION_DOWN)a.sb.tap(a,x,y);return 1;}
            int hit=sbButton(a.W,a.H,x,y);
            if(hit==0){a.sb.toggle(a);return 1;}
            if(hit==1){a.sb.third=!a.sb.third;return 1;}
            if(hit==2){a.sb.interact(a);return 1;}
            if(hit==3&&!a.game.avatarAmmoText().empty()){a.game.reloadAvatarItem();return 1;}
        }
        if (a.upgradeOpen) {
            int idx = terminalHit(a,cbMenuX(a,x),y);
            if (idx >= 0 && idx < 3) {
                a.upgradeSel = idx; buyUpgrade(a, idx);
            } else if (idx == 3) a.upgradeOpen = false;
            return 1;
        }
        int b = hitBtn(a, x, y);
        if (b == 0) {   // в главное меню
            if (a.menuOk) pauseToMenu(a);
            else { a.levelIdx = (a.levelIdx + 1) % std::max<size_t>(1, a.levels.size()); beginLoad(a,true); }
        }
        else if (b == 3) { if (a.fly) a.fast = !a.fast; else a.dashReq = true; }
        else if (b == 8) { a.game.toggleFlashlight(); }
        else if (b == 7) { if (a.useEnt >= 0) useInteract(a); }
        else if (b == 2) toggleNoclip(a);
        else if (b == 1) { a.btnHeld = 1; a.jumpReq = true; }
        else if (b == 5) {if(a.sb.active)a.sb.choose(a,-1);a.game.cycleWeapon();}
        else if (b == 6) {if(a.sb.active)a.sb.choose(a,-1);a.game.nextMode(1);}
        else if (b == 4) { a.fireId = id; if (a.look.id < 0) a.look = Touch{id, x, y, x, y}; }
        else if (x < a.W * 0.45f && a.stick.id < 0) a.stick = Touch{id, x, y, x, y};
        else if (a.look.id < 0) a.look = Touch{id, x, y, x, y};
    } else if (code == AMOTION_EVENT_ACTION_MOVE) {
        if (a.inMenu && a.menuOk) {
            for (size_t i = 0; i < AMotionEvent_getPointerCount(ev); ++i)
                a.menu.dragSlider(AMotionEvent_getPointerId(ev, i), AMotionEvent_getX(ev, i));
            return 1;
        }
        for (size_t i = 0; i < AMotionEvent_getPointerCount(ev); i++) {
            int id = AMotionEvent_getPointerId(ev, i);
            float x = AMotionEvent_getX(ev, i), y = AMotionEvent_getY(ev, i);
            if (id == a.stick.id) { a.stick.x = x; a.stick.y = y; }
            if (id == a.look.id) {
                float k = 3.0f / a.H * a.menu.flags.sens;
                a.yaw -= (x - a.look.x) * k; a.pitch -= (y - a.look.y) * k * a.menu.controls.yFactor();
                a.pitch = std::max(-1.5f, std::min(1.5f, a.pitch));
                a.look.x = x; a.look.y = y;
            }
        }
    } else if (code == AMOTION_EVENT_ACTION_UP || code == AMOTION_EVENT_ACTION_POINTER_UP || code == AMOTION_EVENT_ACTION_CANCEL) {
        int id = code == AMOTION_EVENT_ACTION_CANCEL ? -2 : AMotionEvent_getPointerId(ev, pi);
        if (a.inMenu && a.menuOk) {
            if (id >= 0) a.menu.dragSlider(id, AMotionEvent_getX(ev, pi));
            a.menu.finishSlider(code == AMOTION_EVENT_ACTION_POINTER_UP ? id : -1);
            return 1;
        }
        if (id == a.stick.id || id == -2) a.stick.id = -1;
        if (id == a.look.id || id == -2) a.look.id = -1;
        if (id == a.fireId || id == -2) a.fireId = -1;
        if (code != AMOTION_EVENT_ACTION_POINTER_UP || hitBtn(a, AMotionEvent_getX(ev, pi), AMotionEvent_getY(ev, pi)) > 0) a.btnHeld = 0;
    }
    return 1;
}

static void onCmd(android_app* app, int32_t cmd) {
    App& a = *(App*)app->userData;
#ifndef HR_PC
    if (cmd == APP_CMD_PAUSE) a.resumed = false;
    if (cmd == APP_CMD_RESUME) { a.resumed = true; a.last = std::chrono::steady_clock::now(); }
#endif
    if (cmd == APP_CMD_TERM_WINDOW || cmd == APP_CMD_PAUSE || cmd == APP_CMD_LOST_FOCUS)
        a.menu.finishSlider();
    if (cmd == APP_CMD_INIT_WINDOW && app->window) {
        if (!initGL(a)) {
#ifndef HR_PC
            reportStartup(a,a.startupError);
#else
            ANativeActivity_finish(app->activity);
#endif
            termGL(a);
        }
    }
    else if (cmd == APP_CMD_TERM_WINDOW) termGL(a);
    else if (cmd == APP_CMD_PAUSE) { saveCampaign(a); releaseControls(a); if (a.gameOk) a.game.stopSounds(); a.mixer.pause(true); }
    else if (cmd == APP_CMD_LOST_FOCUS) releaseControls(a);
    else if (cmd == APP_CMD_RESUME) a.mixer.pause(false);
}

void android_main(android_app* app) {
    App a; a.app = app;
    app->userData = &a;
    app->onAppCmd = onCmd;
    app->onInputEvent = onInput;
    ANativeActivity_setWindowFlags(app->activity, AWINDOW_FLAG_KEEP_SCREEN_ON | AWINDOW_FLAG_FULLSCREEN, 0);
#ifndef HR_PC
    // гироскоп и акселерометр (Cardboard): события через looper приложения
    ASensorManager* sm = ASensorManager_getInstance();
    const ASensor* gyro = sm ? ASensorManager_getDefaultSensor(sm, ASENSOR_TYPE_GYROSCOPE) : nullptr;
    const ASensor* acc = sm ? ASensorManager_getDefaultSensor(sm, ASENSOR_TYPE_ACCELEROMETER) : nullptr;
    ASensorEventQueue* sq = sm ? ASensorManager_createEventQueue(sm, app->looper, LOOPER_ID_USER, nullptr, nullptr) : nullptr;
    if (sq && gyro) { ASensorEventQueue_enableSensor(sq, gyro); ASensorEventQueue_setEventRate(sq, gyro, 5000); }
    if (sq && acc) { ASensorEventQueue_enableSensor(sq, acc); ASensorEventQueue_setEventRate(sq, acc, 20000); }
    int64_t gyroT = 0;
#endif
    while (!app->destroyRequested) {
        int events; android_poll_source* src;
        int timeout = a.surf != EGL_NO_SURFACE ? 0 : -1;
#ifndef HR_PC
        if (!a.resumed) timeout = -1;
#endif
        int ident;
        while ((ident = ALooper_pollOnce(timeout, nullptr, &events, (void**)&src)) >= 0) {
#ifndef HR_PC
            if (ident == LOOPER_ID_USER && sq) {
                ASensorEvent ev;
                while (ASensorEventQueue_getEvents(sq, &ev, 1) > 0) {
                    if (ev.type == ASENSOR_TYPE_ACCELEROMETER) gAccX = gAccX * 0.9f + ev.acceleration.x * 0.1f;
                    else if (ev.type == ASENSOR_TYPE_GYROSCOPE) {
                        float dt = gyroT ? (ev.timestamp - gyroT) * 1e-9f : 0.f; gyroT = ev.timestamp;
                        if (dt <= 0 || dt > 0.1f) continue;
                        // альбомная: верх экрана — +X устройства (или -X в перевёрнутой), вправо — -Y
                        float sgn = gAccX >= 0 ? 1.f : -1.f;
                        gGyroYaw += sgn * ev.vector.x * dt;
                        gGyroPitch += -sgn * ev.vector.y * dt;
                    }
                }
            }
#endif
            if (src) src->process(app, src);
            if (app->destroyRequested) break;
            timeout = 0;
        }
        if (app->destroyRequested) break;
#ifndef HR_PC
        if (!a.resumed) continue;
#endif
        if (a.surf != EGL_NO_SURFACE && a.ctx != EGL_NO_CONTEXT) {
            frame(a);
#ifndef HR_PC
            if (a.firstFrame) { a.firstFrame=false; reportStartup(a,0); }
#endif
        }
    }
    termGL(a);
    a.mixer.stop();
}
