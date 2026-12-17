// HR Redux — VR-кадр (OpenXR через Quest Link / Air Link / SteamVR, или эмулятор шлема -vremu).
// Настоящий стереорендер уровня по глазам (не виртуальный экран), меню-машина в 3D с выбором лучом,
// ролики и загрузка — на экране в пространстве. Руки героя, оружие в любой руке, хват двумя руками,
// кобуры, колесо режимов, катана, рукопашная, жесты, притягивание предметов, HUD на тыльной стороне левой кисти.
// Включается в main.cpp (нужны App и его функции). Автор: dimobox
#include "vr.h"

// ---------------- математика ----------------
static const float VR_PI_F = 3.14159265f, VR_PI_K = 3.14159265f / 180.f;
static inline float vdot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline void vcross(const float* a, const float* b, float* o) { float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0]; o[0] = x; o[1] = y; o[2] = z; }
static inline float vlen(const float* v) { return sqrtf(vdot(v, v)); }
static inline void vnorm(float* v) { float l = vlen(v); if (l > 1e-8f) { v[0] /= l; v[1] /= l; v[2] /= l; } }
static inline float vdist(const float* a, const float* b) { float d[3] = {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; return vlen(d); }
static inline void vmad(const float* a, const float* b, float k, float* o) { for (int i = 0; i < 3; i++) o[i] = a[i] + b[i] * k; }
static void vrot(float* v, const float* k, float ang) {   // поворот вектора вокруг единичной оси (Родриг)
    float c = cosf(ang), s = sinf(ang), kv[3]; vcross(k, v, kv); float kd = vdot(k, v);
    for (int i = 0; i < 3; i++) v[i] = v[i] * c + kv[i] * s + k[i] * kd * (1 - c);
}

// ---------------- состояние ----------------
struct VrEye { float VP[16], VPrel[16], V[16], pos[3], R[3], U[3], F[3]; float pl[6][4]; };
struct VrHW {   // рука в мире игры
    bool ok = false;
    float p[3] = {0, 0, 0}, X[3] = {1, 0, 0}, Y[3] = {0, 0, 1}, Z[3] = {0, 1, 0};   // хват: оси позы grip
    float ap[3] = {0, 0, 0}, aR[3] = {1, 0, 0}, aU[3] = {0, 0, 1}, aF[3] = {0, 1, 0};   // указка
    float vel[3] = {0, 0, 0}, prev[3] = {0, 0, 0}; bool prevOk = false;
    float trig = 0, sq = 0, sx = 0, sy = 0; bool click = false, b1 = false, b2 = false, menu = false, thumb = false, idx = false;
    bool trigP = false, sqP = false, sqR = false, b1P = false, b2P = false, clickP = false, clickR = false, menuP = false;
    bool trigOn = false, sqOn = false, b1On = false, b2On = false, clickOn = false, menuOn = false;
};
struct VrState {
    VrFrame f;
    VrHW h[2];
    float yaw = 0, origin[3] = {0, 0, 0};       // активное пространство: комната -> мир
    float gameYaw = 0; bool gameInit = false; const void* levelPtr = nullptr;
    float menuYaw = 0, menuHead0[3] = {0, 1.7f, 0}; bool menuInit = false;
    float scrPos[3], scrR[3], scrU[3]; bool scrSet = false;
    GLuint prog = 0, vao = 0; GLint uMVP = -1, uC = -1, uCol = -1, uMode = -1, uInner = -1, uT = -1;
    GLuint scrFbo = 0, scrTex = 0, scrDepth = 0; int scrW = 1280, scrH = 720;
    int hold[2] = {0, 1};                          // 0 пусто, 1 оружие, 2 катана
    int support = -1; bool supFront = true;      // вторая рука на оружии: спереди (цевьё) или сзади (приклад)
    int swordSup = -1;                            // вторая рука на рукояти катаны
    float kick = 0, kickV = 0, driftY = 0, driftYV = 0; int lastShot = 0;
    bool trigLock = false;   // оружие только что взято/убрано: огонь только после отпускания курка
    float gunMeleeCd = 0, fistCd[2] = {0, 0}, swordCd = 0;
    float gunPrevFront[3] = {0, 0, 0}; bool gunPrevOk = false;
    float swordM[16]; bool swordPrevOk = false; float tipPrev[3] = {0, 0, 0}; bool swordStuck = false;
    int pointHand = 1;                            // рука-указка в меню
    bool turnLatch = false; bool tele = false, teleOk = false; float teleP[3] = {0, 0, 0}; std::vector<float> arc;
    bool wheel = false; int wheelSel = -1;
    bool wheelModes = false, wheelWait = false; int hrGun = 0, hrMode = 0;
    bool quick = false; int quickSel = -1; float qPos[3], qR[3], qU[3];
    bool smooth = true, snap = true;              // ход: плавный / телепорт; поворот: рывком 30° / плавный
    float vignette = 0, fade = 0;
    int pullArm[2] = {-1, -1}, held[2] = {-1, -1}, flying = -1, flyHand = -1; float flyT = 0;
    int hiObj[2] = {-1, -1};
    bool sprint = false;
    bool noclip = false;
    float aimTick = 0;   // вибрация наведения на врага   // L3 — ноклип: полёт сквозь стены по направлению левого контроллера
    float headW[3] = {0, 0, 0}, headF[3] = {1, 0, 0}, headR[3] = {0, -1, 0}, headL[3] = {0, 0, 1.7f};
};
static VrState gVr;

// комната OpenXR (Y вверх, -Z вперёд) -> оси игры (Z вверх, X вперёд), поворот vrYaw, сдвиг origin
static void vrQRot(const float* q, const float* v, float* o) {
    float t[3] = {2 * (q[1] * v[2] - q[2] * v[1]), 2 * (q[2] * v[0] - q[0] * v[2]), 2 * (q[0] * v[1] - q[1] * v[0])};
    o[0] = v[0] + q[3] * t[0] + (q[1] * t[2] - q[2] * t[1]);
    o[1] = v[1] + q[3] * t[1] + (q[2] * t[0] - q[0] * t[2]);
    o[2] = v[2] + q[3] * t[2] + (q[0] * t[1] - q[1] * t[0]);
}
static void vrLocal(const float* r, float* g) {
    float x = -r[2], y = -r[0], z = r[1], c = cosf(gVr.yaw), s = sinf(gVr.yaw);
    g[0] = c * x - s * y; g[1] = s * x + c * y; g[2] = z;
}
static void vrPos(const float* p, float* g) { vrLocal(p, g); for (int k = 0; k < 3; k++) g[k] += gVr.origin[k]; }
static void vrDir(const VrPose& P, float x, float y, float z, float* g) { float v[3] = {x, y, z}, r[3]; vrQRot(P.q, v, r); vrLocal(r, g); }

static void vrEyeSetup(const VrPose& e, const float* fov, VrEye& E) {
    vrPos(e.p, E.pos);
    vrDir(e, 1, 0, 0, E.R); vrDir(e, 0, 1, 0, E.U); vrDir(e, 0, 0, -1, E.F);
    float Rm[16] = {E.R[0], E.U[0], -E.F[0], 0, E.R[1], E.U[1], -E.F[1], 0, E.R[2], E.U[2], -E.F[2], 0, 0, 0, 0, 1};
    float l = tanf(fov[0]), r = tanf(fov[1]), u = tanf(fov[2]), d = tanf(fov[3]), n = 0.05f, f = 1500.f;
    float P[16] = {0};
    P[0] = 2 / (r - l); P[5] = 2 / (u - d); P[8] = (r + l) / (r - l); P[9] = (u + d) / (u - d);
    P[10] = -(f + n) / (f - n); P[11] = -1; P[14] = -2 * f * n / (f - n);
    mul(P, Rm, E.VPrel);
    memcpy(E.V, Rm, 64);
    E.V[12] = -vdot(E.R, E.pos); E.V[13] = -vdot(E.U, E.pos); E.V[14] = vdot(E.F, E.pos);
    mul(P, E.V, E.VP);
    frustum(E.VP, E.pl);
}

// ---------------- рисование: четырёхугольники, лучи, затемнение ----------------
static void vrProgInit() {
    if (gVr.prog) return;
    const char* VS = "#version 300 es\nuniform mat4 uMVP; uniform vec3 uC[4]; uniform int uMode; out vec2 vUV;\n"
                     "void main(){ int i = gl_VertexID; vec2 uv = vec2(float(i & 1), float(i >> 1)); vUV = uv;\n"
                     " gl_Position = uMode == 2 ? vec4(uv * 2.0 - 1.0, 0.0, 1.0) : uMVP * vec4(uC[i], 1.0); }";
    const char* FS = "#version 300 es\nprecision mediump float; precision highp int; in vec2 vUV; uniform sampler2D uT; uniform vec4 uCol; uniform int uMode; uniform float uInner; out vec4 o;\n"
                     "void main(){ vec2 q = vUV * 2.0 - 1.0; float r = length(q);\n"
                     " if (uMode == 0) o = vec4(texture(uT, vUV).rgb, 1.0) * uCol;\n"
                     " else if (uMode == 1) o = uCol;\n"
                     " else if (uMode == 3) { if (r > 1.0 || r < uInner) discard; o = uCol; }\n"
                     " else if (uMode == 4) { if (r > 1.0) discard; o = vec4(uCol.rgb, uCol.a * (1.0 - r * r)); }\n"
                     " else { float k = clamp((r - uInner) / max(0.05, 1.35 - uInner), 0.0, 1.0); o = vec4(uCol.rgb, uCol.a * k * k); } }";
    gVr.prog = compileProgram(VS, FS);
    if (!gVr.prog) { LOGI("vr: шейдер не собран"); return; }
    gVr.uMVP = glGetUniformLocation(gVr.prog, "uMVP"); gVr.uC = glGetUniformLocation(gVr.prog, "uC");
    gVr.uCol = glGetUniformLocation(gVr.prog, "uCol"); gVr.uMode = glGetUniformLocation(gVr.prog, "uMode");
    gVr.uInner = glGetUniformLocation(gVr.prog, "uInner"); gVr.uT = glGetUniformLocation(gVr.prog, "uT");
    glGenVertexArrays(1, &gVr.vao);
}
// mode: 0 текстура, 1 цвет, 2 затемнение по краям (весь глаз), 3 кольцо, 4 мягкая точка
static void vrQuad(const float* VP, const float* c, const float* ax, const float* ay, int mode, float r, float g, float b, float al, float inner = 0, GLuint tex = 0, bool depth = true) {
    if (!gVr.prog) return;
    float C[12];
    for (int k = 0; k < 3; k++) {
        C[0 + k] = c[k] - ax[k] - ay[k]; C[3 + k] = c[k] + ax[k] - ay[k];
        C[6 + k] = c[k] - ax[k] + ay[k]; C[9 + k] = c[k] + ax[k] + ay[k];
    }
    glUseProgram(gVr.prog);
    glUniformMatrix4fv(gVr.uMVP, 1, GL_FALSE, VP);
    glUniform3fv(gVr.uC, 4, C);
    glUniform4f(gVr.uCol, r, g, b, al); glUniform1i(gVr.uMode, mode); glUniform1f(gVr.uInner, inner);
    glUniform1i(gVr.uT, 0);
    if (tex) { glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex); }
    if (depth && mode != 2) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (mode == 0) glDisable(GL_BLEND);
    glBindVertexArray(gVr.vao);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glBindVertexArray(0);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
}
static void vrBeam(const VrEye& E, const float* a, const float* b, float w, float r, float g, float bl, float al) {
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, c[3], toE[3], s[3];
    for (int k = 0; k < 3; k++) { c[k] = (a[k] + b[k]) * 0.5f; toE[k] = E.pos[k] - c[k]; }
    vcross(d, toE, s); vnorm(s);
    float ax[3] = {d[0] * 0.5f, d[1] * 0.5f, d[2] * 0.5f}, ay[3] = {s[0] * w, s[1] * w, s[2] * w};
    vrQuad(E.VP, c, ax, ay, 1, r, g, bl, al);
}
static void vrDot(const VrEye& E, const float* p, float sz, float r, float g, float b, float al, bool depth = true) {
    float ax[3] = {E.R[0] * sz, E.R[1] * sz, E.R[2] * sz}, ay[3] = {E.U[0] * sz, E.U[1] * sz, E.U[2] * sz};
    vrQuad(E.VP, p, ax, ay, 4, r, g, b, al, 0, 0, depth);
}
static void vrVignette(float inner, float r, float g, float b, float al) {
    static const float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, z[3] = {0, 0, 0};
    vrQuad(I, z, z, z, 2, r, g, b, al, inner, 0, false);
}
// текст на плоскости: (x, y) в метрах вдоль осей R, U от точки o
static void vrText(App& a, const VrEye& E, const std::string& s, const float* o, const float* R, const float* U, float x, float y, float h, float r, float g, float b, float al) {
    if (!a.menuOk || !a.menu.uiFont().ok()) return;
    float M[16] = {R[0], R[1], R[2], 0, U[0], U[1], U[2], 0, 0, 0, 0, 0, o[0], o[1], o[2], 1}, MVP[16];
    mul(E.VP, M, MVP);
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    a.menu.uiFont().draw(MVP, s, x, y + h * (a.menu.uiFontK() - 1) * 0.5f, h * a.menu.uiFontK(), r, g, b, al, 1);
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
}
// плоская табличка окна меню (спрайт menu_window_1x1 из HUD), центр c, полуоси R*w, U*h
static void vrPanel(App& a, const VrEye& E, const float* c, const float* R, const float* U, float w, float h, float al) {
    float M[16] = {R[0] * 2 * w, R[1] * 2 * w, R[2] * 2 * w, 0, U[0] * 2 * h, U[1] * 2 * h, U[2] * 2 * h, 0, 0, 0, 0, 0,
                   c[0] - R[0] * w - U[0] * h, c[1] - R[1] * w - U[1] * h, c[2] - R[2] * w - U[2] * h, 1}, MVP[16];
    mul(E.VP, M, MVP);
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (a.hud.ok()) {
        a.hud.panelSprite(MVP, "menu_window_1x1", 0.5f, 0.5f, 1.f, 1, 1, 1, al, 1.f);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        a.hud.panelSprite(MVP, "menu_window_1x1_blenda", 0.5f, 0.5f, 1.f, 1, 1, 1, al * 0.25f, 1.f);
    } else {
        float ax[3] = {R[0] * w, R[1] * w, R[2] * w}, ay[3] = {U[0] * h, U[1] * h, U[2] * h};
        vrQuad(E.VP, c, ax, ay, 1, 0.05f, 0.12f, 0.16f, al * 0.85f, 0, 0, false);
    }
    glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST);
}
// пересечение луча с плоскостью (c, R, U): локальные x, y (метры), false — мимо/сзади
static bool vrRayPlane(const float* o, const float* d, const float* c, const float* R, const float* U, float& x, float& y, float* hit) {
    float n[3]; vcross(R, U, n);
    float dn = vdot(n, d); if (fabsf(dn) < 1e-6f) return false;
    float cm[3] = {c[0] - o[0], c[1] - o[1], c[2] - o[2]};
    float t = vdot(n, cm) / dn; if (t <= 0) return false;
    float p[3]; vmad(o, d, t, p);
    if (hit) memcpy(hit, p, 12);
    float pc[3] = {p[0] - c[0], p[1] - c[1], p[2] - c[2]};
    x = vdot(pc, R); y = vdot(pc, U);
    return true;
}

// ---------------- ввод ----------------
static void vrReadHands(float dt, bool poseOnly=false) {
    for (int i = 0; i < 2; i++) {
        VrHW& H = gVr.h[i]; const VrHand& S = gVr.f.hand[i];
        H.ok = S.grip.ok;
        if (H.ok) {
            vrPos(S.grip.p, H.p);
            vrDir(S.grip, 1, 0, 0, H.X); vrDir(S.grip, 0, 1, 0, H.Y); vrDir(S.grip, 0, 0, 1, H.Z);
            const VrPose& A = S.aim.ok ? S.aim : S.grip;
            vrPos(A.p, H.ap);
            vrDir(A, 1, 0, 0, H.aR); vrDir(A, 0, 1, 0, H.aU); vrDir(A, 0, 0, -1, H.aF);
            if (H.prevOk && dt > 1e-4f)
                for (int k = 0; k < 3; k++) H.vel[k] += ((H.p[k] - H.prev[k]) / dt - H.vel[k]) * std::min(1.f, dt * 25.f);
            memcpy(H.prev, H.p, 12); H.prevOk = true;
        } else H.prevOk=false;
        if(poseOnly)continue;
        H.trig = S.trigger; H.sq = S.squeeze; H.sx = S.sx; H.sy = S.sy;
        H.click = S.click; H.b1 = S.b1; H.b2 = S.b2; H.menu = S.menu; H.thumb = S.thumbTouch; H.idx = S.idxTouch;
        bool tOn = H.trigOn ? H.trig > 0.35f : H.trig > 0.6f, sOn = H.sqOn ? H.sq > 0.35f : H.sq > 0.6f;
        H.trigP = tOn && !H.trigOn; H.sqP = sOn && !H.sqOn; H.sqR = !sOn && H.sqOn;
        H.b1P = H.b1 && !H.b1On; H.b2P = H.b2 && !H.b2On; H.clickP = H.click && !H.clickOn; H.clickR = !H.click && H.clickOn;
        H.menuP = H.menu && !H.menuOn;
        H.trigOn = tOn; H.sqOn = sOn; H.b1On = H.b1; H.b2On = H.b2; H.clickOn = H.click; H.menuOn = H.menu;
    }
}
static bool vrAnyPress() {
    for (auto& H : gVr.h) if (H.trigP || H.b1P || H.b2P || H.menuP || H.clickP) return true;
    return false;
}

// ---------------- экран в пространстве (ролики, загрузка) ----------------
static void vrScreenTarget() {
    VrState& v = gVr;
    if (!v.scrFbo) {
        glGenTextures(1, &v.scrTex); glBindTexture(GL_TEXTURE_2D, v.scrTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, v.scrW, v.scrH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glGenRenderbuffers(1, &v.scrDepth); glBindRenderbuffer(GL_RENDERBUFFER, v.scrDepth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, v.scrW, v.scrH);
        glGenFramebuffers(1, &v.scrFbo); glBindFramebuffer(GL_FRAMEBUFFER, v.scrFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, v.scrTex, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, v.scrDepth);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, v.scrFbo);
    glViewport(0, 0, v.scrW, v.scrH);
    glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
// кадр с экраном: комната без сдвига, экран 2.6 м в 2.4 м перед взглядом (ставится один раз)
static void vrScreenPresent(App& a) {
    VrState& v = gVr; VrFrame& f = v.f;
    float sy = v.yaw, so[3]; memcpy(so, v.origin, 12);
    v.yaw = 0; v.origin[0] = v.origin[1] = v.origin[2] = 0;
    if (!v.scrSet) {
        float hp[3], hf[3]; vrPos(f.head.p, hp); vrDir(f.head, 0, 0, -1, hf);
        hf[2] = 0; if (vlen(hf) < 1e-3f) { hf[0] = 1; hf[1] = 0; } vnorm(hf);
        for (int k = 0; k < 3; k++) v.scrPos[k] = hp[k] + hf[k] * 2.4f;
        v.scrPos[2] = hp[2];
        v.scrR[0] = hf[1]; v.scrR[1] = -hf[0]; v.scrR[2] = 0; v.scrU[0] = 0; v.scrU[1] = 0; v.scrU[2] = 1;
        v.scrSet = true;
    }
    float wd = 1.3f, ht = wd * v.scrH / v.scrW;
    float ax[3] = {v.scrR[0] * wd, v.scrR[1] * wd, 0}, ay[3] = {0, 0, ht};
    for (int e = 0; e < 2; e++) {
        VrEye E; vrEyeSetup(f.eye[e], f.fov[e], E);
        glBindFramebuffer(GL_FRAMEBUFFER, vrEyeFbo(e)); glViewport(0, 0, f.w, f.h);
        glClearColor(0.015f, 0.017f, 0.02f, 1); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        // слабое свечение пола под экраном, чтобы было ощущение места
        float fl[3] = {v.scrPos[0], v.scrPos[1], 0.f}, fx[3] = {v.scrR[0] * 2.5f, v.scrR[1] * 2.5f, 0}, fy[3] = {-v.scrR[1] * 2.5f, v.scrR[0] * 2.5f, 0};
        vrQuad(E.VP, fl, fx, fy, 4, 0.1f, 0.25f, 0.35f, 0.25f);
        vrQuad(E.VP, v.scrPos, ax, ay, 0, 1, 1, 1, 1, 0, v.scrTex);
    }
    v.yaw = sy; memcpy(v.origin, so, 12);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    vrEnd();
}

// ---------------- руки: поза для рисования ----------------
// оси кисти по позе grip (OpenXR): -Z — вдоль трубки кулака (к указательному), значит от указательного к мизинцу (S) — +Z;
// выпрямленные пальцы (F) — -Y; +X — нормаль ладони (у левой наружу из ладони, у правой внутрь). F x S = -N у левой, +N у правой — как у модели
static void vrSetHand(App& a, int i, const float* curl) {
    VrHW& H = gVr.h[i];
    Game::VrHandDraw& D = a.game.vrHands[i];
    D.show = H.ok;
    if (!H.ok) return;
    float sgn = i == 0 ? 1.f : -1.f;   // левая: ладонь смотрит на +X, правая — на -X
    for (int k = 0; k < 3; k++) { D.F[k] = -H.Y[k]; D.S[k] = H.Z[k]; D.N[k] = H.X[k] * sgn; }
    // запястье: на 8 см ниже кулака вдоль пальцев и чуть к тыльной стороне
    for (int k = 0; k < 3; k++) D.wrist[k] = H.p[k] - D.F[k] * 0.085f - D.N[k] * 0.015f + D.S[k] * 0.01f;
    for (int f = 0; f < 5; f++) D.curl[f] = curl[f];
}

// ---------------- игра ----------------
static HudState vrHudState(App& a) {
    Game& g = a.game; HudState hs;
    hs.health = g.health; hs.healthMax = Game::healthMax; hs.shield = g.armor; hs.shieldMax = Game::armorMax;
    hs.ammo = g.ammo(); hs.hitMark = g.hitMark; hs.hurt = g.hurt;
    hs.energy = g.ammoFrac();
    hs.energyWeapon = g.weapon() == 1; hs.weaponIcon = g.modeIndex(); hs.modeShow = g.modeShowT; hs.reload = g.reloadFrac();
    hs.sprint = 1;
    hs.scan = g.scan.on; hs.scanT = g.scan.t; hs.scanType = g.scan.type;
    hs.scanHp = g.scan.hp; hs.scanShield = g.scan.shield; hs.scanDist = g.scan.dist; hs.scanDanger = g.scan.danger;
    hs.xp = fmodf(g.xp, 1000.f) / 1000.f;
    return hs;
}
static const std::string& vrModeName(App& a, int gun, int k) {
    static std::string cache[2][5]; static bool got = false;
    if (!got && a.menuOk) {
        static const char* D[2][5] = {{"Rifle", "Shotgun", "Grenade", "RPG", "Mines"}, {"Plasma", "Blaster", "Mortar", "Railgun", "Smartgun"}};
        for (int w = 0; w < 2; w++) for (int i = 0; i < 5; i++)
            cache[w][i] = a.menu.text(std::string(w ? "weapon_name_el_" : "weapon_name_kin_") + std::to_string(i), D[w][i]);
        got = true;
    }
    return cache[gun ? 1 : 0][std::max(0, std::min(4, k))];
}
// сдвиг игрока по комнате (шаг головой): капсула не проходит сквозь стены — тогда сдвигается комната
static void vrNudge(App& a, float dx, float dy) {
    Player& p = a.player; const Collision& col = a.level->col;
    float len = sqrtf(dx * dx + dy * dy);
    int steps = std::max(1, (int)ceilf(len / 0.1f));
    const float hs[3] = {0.45f + Player::radius, 1.05f, 1.75f - Player::radius};
    for (int s = 0; s < steps; s++) {
        p.pos[0] += dx / steps; p.pos[1] += dy / steps;
        for (int it = 0; it < 2; it++)
            for (float h : hs) {
                float c[3] = {p.pos[0], p.pos[1], p.pos[2] + h}, n[3];
                if (col.pushSphere(c, Player::radius * 0.8f, n)) { p.pos[0] = c[0]; p.pos[1] = c[1]; }
            }
    }
}
// кобуры (мир): правое бедро — CLN, левое — NRG, за плечом — катана
static void vrHolsters(App& a, float* hipR, float* hipL, float* shoulder) {
    VrState& v = gVr;
    float hz = a.player.pos[2] + std::max(0.6f, v.headL[2] * 0.56f);
    for (int k = 0; k < 2; k++) {
        hipR[k] = v.headW[k] + v.headR[k] * 0.24f + v.headF[k] * 0.02f;
        hipL[k] = v.headW[k] - v.headR[k] * 0.24f + v.headF[k] * 0.02f;
        shoulder[k] = v.headW[k] - v.headF[k] * 0.16f;
    }
    hipR[2] = hipL[2] = hz; shoulder[2] = v.headW[2] - 0.08f;
}
static const float kGunGrip[2][3] = {{0, 0.13f, 0.11f}, {0, 0.16f, 0.10f}};     // хват в модели оружия (X вправо, Y ствол, Z вверх)
static const float kGunFront[2][3] = {{0, 0.46f, 0.10f}, {0, 0.48f, 0.12f}};    // цевьё
static const float kGunRear[2][3] = {{0, -0.02f, 0.14f}, {0, -0.02f, 0.16f}};   // приклад
static const float kGunMuz[2][3] = {{0, 0.72f, 0.20f}, {0, 0.76f, 0.22f}};      // дуло
static void vrGunPoint(const float* M, const float* p, float* o) { for (int k = 0; k < 3; k++) o[k] = M[k] * p[0] + M[4 + k] * p[1] + M[8 + k] * p[2] + M[12 + k]; }

static void vrTakeGun(App& a, int h, int gun) {
    VrState& v = gVr;
    if (a.game.weapon() != gun) a.game.selectWeapon(gun);
    for (int i = 0; i < 2; i++) if (v.hold[i] == 1) v.hold[i] = 0;
    if (v.hold[h] == 2) v.swordSup = -1;
    v.hold[h] = 1; v.support = -1; a.game.gunAway = false; v.trigLock = true;
    vrHaptic(h, 0.4f, 0.05f);
    LOGI("vr: %s рука взяла %s", h ? "правая" : "левая", gun ? "NRG" : "CLN");
}

#include "vr_sandbox.inc"
// The menu uses Sandbox::Shape IDs. Keep this wheel in the same clockwise
// order as the campaign loader, with the two construction tools at the end.
struct VrArsenalEntry { int item; const char *tag,*ru,*en; };
static constexpr VrArsenalEntry vrArsenal[]={
    {-1,              "HR",   "Оружие Hard Reset", "Hard Reset"},
    {Sandbox::Pistol, "9MM",  "Пистолет",           "Pistol"},
    {Sandbox::Magnum, ".357", "Револьвер",          "Magnum"},
    {Sandbox::Compact,"SMG",  "Пистолет-пулемёт",   "SMG1"},
    {Sandbox::Pulse,  "AR2",  "Импульсная винтовка","Pulse rifle"},
    {Sandbox::Shot,   "SPAS", "Дробовик",           "Shotgun"},
    {Sandbox::Bow,    "BOW",  "Арбалет",            "Crossbow"},
    {Sandbox::Rocket, "RPG",  "Ракетница",          "RPG"},
    {Sandbox::Frag,   "FRAG", "Граната",            "Grenade"},
    {Sandbox::Bar,    "BAR",  "Монтировка",         "Crowbar"},
    {Sandbox::Gravity,"GRAV", "Гравипушка",         "Gravity gun"},
    {Sandbox::Bait,   "BAIT", "Фероподы",           "Bugbait"},
    {Sandbox::Baton,  "STUN", "Электродубинка",     "Stunstick"},
    {Sandbox::Slam,   "SLAM", "Мина SLAM",          "SLAM"},
    {Sandbox::Phys,   "PHYS", "Физган",             "Physics gun"},
    {Sandbox::Tool,   "DEL",  "Ремувер",            "Remover"}
};
static_assert(sizeof(vrArsenal)/sizeof(*vrArsenal)==Sandbox::Crate+1);
static int vrWheelCount(const App& a) {
    return gVr.wheelModes ? a.game.availableModes(gVr.hrGun) : (a.sb.hl2 ? 16 : 4);
}
static const VrArsenalEntry& vrWheelEntry(const App& a,int i) {
    // Gravity is also available in the base sandbox, without the HL2 pack.
    static constexpr int tools[]={0,10,14,15};
    return vrArsenal[a.sb.hl2 ? i : tools[i]];
}
static void vrCancelWheel(bool wait) {
    auto& v=gVr;
    v.wheel=false;v.wheelModes=false;v.wheelSel=-1;v.wheelWait=wait;
}
static void vrWheelEquip(App& a,int index) {
    auto& v=gVr;auto& g=a.game;
    int id=v.wheelModes ? -1 : vrWheelEntry(a,index).item;
    int hand=v.hold[0]==1 && v.h[0].ok ? 0 : 1;
    // The hand can be empty, holstered, or carrying a prop when R3 opens.
    // End the previous grab before assigning a new item to that same hand.
    if(v.held[hand]>=0) {
        float stop[3]={};
        g.vrPhysSet(v.held[hand],nullptr,stop);
        v.held[hand]=-1;
    }
    v.pullArm[hand]=-1;
    if(v.flyHand==hand)v.flying=-1;
    a.sb.choose(a,id);
    if(id<0){
        g.selectWeapon(v.hrGun);
        g.setMode(v.wheelModes ? index : v.hrMode);
        a.sb.message(a,vrModeName(a,g.weapon(),g.modeIndex()));
    }
    vrTakeGun(a,hand,g.weapon());
    v.gunPrevOk=false;v.swordPrevOk=false;
    v.kick=v.kickV=v.driftY=v.driftYV=0;
    if(hand!=1)vrHaptic(1,.24f,.03f);
}
// Consume the right stick through neutral after confirming. A selection made
// with the stick pointing up must never start a teleport on the next frame.
static bool vrSandboxWheel(App& a) {
    auto& v=gVr;auto& r=v.h[1];auto& l=v.h[0];
    if(a.sb.ride>=0) {vrCancelWheel(false);return false;}
    if(a.sb.item<0){v.hrGun=a.game.weapon();v.hrMode=a.game.modeIndex();}
    float len=sqrtf(r.sx*r.sx+r.sy*r.sy);
    if(!r.ok){bool active=v.wheel;vrCancelWheel(active||r.click);return active;}
    if(v.wheelWait){
        if(!r.click && len<.30f)v.wheelWait=false;
        return true;
    }
    if(!v.wheel){
        if(!r.clickP)return false;
        v.wheel=true;v.wheelSel=-1;v.wheelModes=false;
        v.tele=false;v.arc.clear();
        vrHaptic(1,.22f,.025f);
    }
    if(l.b1 && !v.wheelModes){
        v.wheelModes=true;v.wheelSel=-1;
        vrHaptic(0,.22f,.025f);
    }
    l.b1P=false;
    v.trigLock=true;
    const int count=vrWheelCount(a);
    if(!r.click){
        if(r.clickR && v.wheelSel>=0 && v.wheelSel<count)vrWheelEquip(a,v.wheelSel);
        vrCancelWheel(len>=.30f);
        return true;
    }
    if(len>.55f && count>0){
        float angle=atan2f(r.sx,r.sy),step=2.f*VR_PI_F/count;
        if(angle<0)angle+=2.f*VR_PI_F;
        int s=int(floorf(angle/step+.5f))%count;
        // A small angular dead band keeps neighboring 22.5-degree sectors
        // from alternating under a stationary thumb.
        if(s!=v.wheelSel && (v.wheelSel<0 || cosf(angle-step*v.wheelSel)<cosf(step*.56f))){
            v.wheelSel=s;vrHaptic(1,.15f,.018f);
        }
    }
    return true;
}
// Both eyes use the same head-space plane, including in the chase camera.
// The short tags fit all 16 sectors. The hub displays the full localized name.
static void vrDrawSandboxWheel(App& a,const VrEye& eye) {
    auto& v=gVr;
    const int n=vrWheelCount(a);
    if(n<=0)return;
    const bool en=a.menu.flags.lang!=0;
    float center[3],right[3],up[3],front[3];
    vrPos(v.f.head.p,center);vrDir(v.f.head,1,0,0,right);
    vrDir(v.f.head,0,1,0,up);vrDir(v.f.head,0,0,-1,front);
    vmad(center,front,1.12f,center);
    auto disc=[&](const float* p,float rad,float r,float g,float b,float alpha,float inner=0.f){
        float x[3],y[3];
        for(int k=0;k<3;++k){x[k]=right[k]*rad;y[k]=up[k]*rad;}
        vrQuad(eye.VP,p,x,y,3,r,g,b,alpha,inner,0,false);
    };
    disc(center,.402f,.015f,.046f,.064f,.91f);
    disc(center,.403f,.22f,.74f,.91f,.8f,.991f);
    disc(center,.253f,.19f,.60f,.76f,.7f,.99f);
    std::string label=v.wheelModes ? (v.hrGun ? "NRG" : "CLN") : (en?"ARSENAL":"АРСЕНАЛ");
    for(int i=0;i<n;++i){
        const float ang=i*2.f*VR_PI_F/n,x=sinf(ang)*.326f,y=cosf(ang)*.326f;
        float p[3];for(int k=0;k<3;++k)p[k]=center[k]+right[k]*x+up[k]*y;
        const bool selected=i==v.wheelSel;
        bool current;std::string tag;
        if(v.wheelModes){
            current=i==v.hrMode;
            tag=std::to_string(i+1);
            if(selected)label=vrModeName(a,v.hrGun,i);
        }else{
            auto& e=vrWheelEntry(a,i);
            current=e.item==a.sb.item;
            tag=e.tag;
            if(selected)label=en?e.en:e.ru;
        }
        if(current)disc(p,.062f,.25f,.93f,1,.95f,.91f);
        if(selected)disc(p,.055f,.99f,.45f,.13f,.98f);
        else disc(p,.055f,.08f,.30f,.39f,current?.93f:.55f);
        vrText(a,eye,tag,center,right,up,x,y-.013f,.027f,1,1,1,1);
    }
    vrText(a,eye,label,center,right,up,0,.012f,.032f,1,.89f,.69f,1);
    vrText(a,eye,v.wheelModes ? (en?"Release R3 to equip":"Отпустите R3 для выбора")
                             : (en?"X   /   HR modes":"X   /   Режимы HR"),
           center,right,up,0,-.055f,.024f,.50f,.90f,1,1);
}
static void vrSandboxDestroy(){
    vrSb.post.destroy();
    vrSb=VrSandboxState{};
}
// ход, повороты, телепорт, руки, оружие; false — кадр закончен (смерть, падение)
static bool vrGameUpdate(App& a, float dt) {
    VrState& v = gVr; VrFrame& f = v.f; Game& g = a.game;
    v.yaw = v.gameYaw;
    if (!v.gameInit || v.levelPtr != (const void*)a.level.get()) {   // начало уровня: взгляд — по направлению героя
        v.yaw = 0; float hf[3]; vrDir(f.head, 0, 0, -1, hf);
        v.yaw = a.yaw - atan2f(hf[1], hf[0]); v.gameYaw = v.yaw;
        v.gameInit = true; v.levelPtr = a.level.get();
        if(a.sb.active){
            vrSb.panel=vrSb.chasing=vrSb.gripOK=false;
            v.quick=v.tele=v.noclip=false;
            vrCancelWheel(false);
            v.hrGun=g.weapon();v.hrMode=g.modeIndex();
            v.trigLock=true;
            a.sb.message(a,a.menu.flags.lang ? "Y  /  Sandbox    R3  /  Arsenal    R3 + X  /  HR modes"
                                            : "Y  /  Меню    R3  /  Арсенал    R3 + X  /  Режимы HR");
        }
        v.hold[0] = 0; v.hold[1] = 1; v.support = v.swordSup = -1; g.gunAway = false;
        v.held[0] = v.held[1] = v.pullArm[0] = v.pullArm[1] = v.flying = -1;
        float hl[3]; vrLocal(f.head.p, hl);
        v.origin[0] = a.player.pos[0] - hl[0]; v.origin[1] = a.player.pos[1] - hl[1]; v.origin[2] = a.player.pos[2];
        LOGI("vr: уровень, комната повёрнута на %.0f°", v.yaw * 57.3f);
    }
    vrLocal(f.head.p, v.headL);
    VrHW& L = v.h[0]; VrHW& R = v.h[1];
    // быстрое меню (Menu на левом контроллере): пауза, центр, режимы хода и поворота, главное меню
    if (L.menuP) {
        v.quick = !v.quick; v.quickSel = -1;
        if (v.quick) {
            float hp[3]; vrPos(f.head.p, hp); float hf[3]; vrDir(f.head, 0, 0, -1, hf); hf[2] = 0; vnorm(hf);
            for (int k = 0; k < 3; k++) v.qPos[k] = hp[k] + hf[k] * 0.85f;
            v.qPos[2] = hp[2] - 0.1f;
            v.qR[0] = hf[1]; v.qR[1] = -hf[0]; v.qR[2] = 0; v.qU[0] = 0; v.qU[1] = 0; v.qU[2] = 1;
        }
    }
    if (v.quick) {   // игра на паузе; луч правой руки и курок, или стик и A
        float x, y, hit[3];
        int sel = -1;
        for (int hi = 0; hi < 2; hi++) {
            VrHW& H = v.h[hi];
            if (!H.ok || !vrRayPlane(H.ap, H.aF, v.qPos, v.qR, v.qU, x, y, hit)) continue;
            if (fabsf(x) < 0.24f && y < 0.17f && y > -0.25f) { int s = (int)floorf((0.13f - y) / 0.075f); if (s >= 0 && s < 5) { sel = s; v.pointHand = hi; } }
        }
        if (sel != v.quickSel && sel >= 0) vrHaptic(v.pointHand, 0.15f, 0.02f);
        if (sel >= 0) v.quickSel = sel;
        if ((sel >= 0 && v.h[v.pointHand].trigP) || R.b1P) {
            int s = v.quickSel;
            if (s == 0) v.quick = false;
            else if (s == 1) { float hf[3]; vrDir(f.head, 0, 0, -1, hf); (void)hf; v.menuInit = false; v.scrSet = false; v.quick = false; LOGI("vr: центр"); }
            else if (s == 2) v.smooth = !v.smooth;
            else if (s == 3) v.snap = !v.snap;
            else if (s == 4) { v.quick = false; v.menuInit = false; if (a.menuOk) pauseToMenu(a); return false; }
        }
        if (R.b2P) v.quick = false;
        a.last = std::chrono::steady_clock::now();
        return true;
    }
    // голова и тело в мире
    float hf[3]; vrDir(f.head, 0, 0, -1, hf);
    float hyaw = atan2f(hf[1], hf[0]);
    v.headF[0] = cosf(hyaw); v.headF[1] = sinf(hyaw); v.headF[2] = 0;
    v.headR[0] = sinf(hyaw); v.headR[1] = -cosf(hyaw); v.headR[2] = 0;
    a.yaw = hyaw; a.pitch = asinf(std::max(-1.f, std::min(1.f, hf[2])));
    const bool wheelBusy=a.sb.active&&vrSandboxWheel(a);
    if(a.sb.active&&L.b1P&&!wheelBusy&&(a.sb.held>=0||a.sb.ride>=0||a.useEnt<0)){
        vrSandboxInteract(a);L.b1P=false;
    }
    const bool driving=a.sb.active&&a.sb.ride>=0;
    const bool movingProp=a.sb.active&&a.sb.held>=0;
    if(driving){
        v.noclip=false;v.tele=false;a.dashT=0;
        if(R.clickP){a.sb.switchView();vrSb.changeView(a);R.clickP=false;}
    }
    if(movingProp&&!wheelBusy){
        v.tele=false;
        a.sb.distance=std::clamp(a.sb.distance+(fabsf(R.sy)>.14f?R.sy:0.f)*dt*8.f,2.4f,24.f);
        a.sb.turn=(fabsf(R.sx)>.14f?R.sx:0.f)*-2.7f;
    }else if(a.sb.active)a.sb.turn=0;
    // 1) шаг головой по комнате
    if(!driving){
        float wx = v.origin[0] + v.headL[0] - a.player.pos[0], wy = v.origin[1] + v.headL[1] - a.player.pos[1];
        float d = sqrtf(wx * wx + wy * wy);
        if (d > 1e-4f && d < 1.f && a.level && a.level->ready()) {
            if (v.noclip) { a.player.pos[0] += wx; a.player.pos[1] += wy; }
            else vrNudge(a, wx, wy);
        }
    }
    // 2) стики: левый — ход от взгляда (L3 — ноклип, до упора вперёд — бег), правый — поворот 30° / телепорт вперёд, R3 — колесо режимов
    float sx = L.sx, sy = L.sy, sl = sqrtf(sx * sx + sy * sy);
    float wish[2] = {0, 0};
    if ((v.smooth || v.noclip) && sl > 0.15f) {
        float k = std::min(1.f, (sl - 0.15f) / 0.85f) / sl;
        // направление — по левому контроллеру (удобно смотреть в сторону и идти прямо), если он есть, иначе по голове
        float bf[3] = {v.headF[0], v.headF[1], 0};
        if (L.ok) { bf[0] = L.aF[0]; bf[1] = L.aF[1]; if (sqrtf(bf[0] * bf[0] + bf[1] * bf[1]) < 0.2f) { bf[0] = v.headF[0]; bf[1] = v.headF[1]; } }
        float bl = sqrtf(bf[0] * bf[0] + bf[1] * bf[1]); bf[0] /= bl; bf[1] /= bl;
        float br[2] = {bf[1], -bf[0]};
        wish[0] = (bf[0] * sy + br[0] * sx) * k; wish[1] = (bf[1] * sy + br[1] * sx) * k;
    }
    // L3 — ноклип вкл/выкл; бег — стик до упора вперёд
    if (L.clickP&&!driving) {
        v.noclip = !v.noclip; if (v.noclip) stuckLog(a, nullptr, "ноклип VR"); a.player.vel[0] = a.player.vel[1] = a.player.vel[2] = 0;
        vrHaptic(0, 0.5f, v.noclip ? 0.08f : 0.03f);
        LOGI("vr: ноклип %s", v.noclip ? "вкл" : "выкл");
    }
    v.sprint = !driving && sl > 0.92f && sy > 0.8f;
    if(!a.sb.active)v.wheel = R.click && (v.hold[0] == 1 || v.hold[1] == 1);
    if (!v.wheel&&!wheelBusy&&!movingProp) {
        if (fabsf(R.sx) > 0.7f && fabsf(R.sx) > fabsf(R.sy)) {
            if (v.snap) { if (!v.turnLatch) { v.gameYaw -= (R.sx > 0 ? 1 : -1) * 30.f * VR_PI_K; v.turnLatch = true; v.fade = std::max(v.fade, 0.25f); } }
            else v.gameYaw -= R.sx * 2.2f * dt;
        } else if (fabsf(R.sx) < 0.35f) v.turnLatch = false;
        v.yaw = v.gameYaw;
        // телепорт: стик вперёд — дуга из правой руки, отпустить — переместиться
        if (!driving && R.sy > 0.7f && fabsf(R.sx) < 0.6f && R.ok) {
            v.tele = true; v.teleOk = false; v.arc.clear();
            float p[3], vel[3]; memcpy(p, R.ap, 12); for (int k = 0; k < 3; k++) vel[k] = R.aF[k] * 9.f;
            for (int s = 0; s < 60; s++) {
                float np[3]; float st = 0.035f;
                for (int k = 0; k < 3; k++) np[k] = p[k] + vel[k] * st;
                np[2] -= 0.5f * 9.8f * st * st; vel[2] -= 9.8f * st;
                float d[3] = {np[0] - p[0], np[1] - p[1], np[2] - p[2]}, dl = vlen(d), t;
                for (int k = 0; k < 3; k++) { v.arc.push_back(p[k]); }
                if (dl > 1e-5f) {
                    for (int k = 0; k < 3; k++) d[k] /= dl;
                    if (a.level->col.raycast(p, d, dl, t)) {
                        float hp[3]; vmad(p, d, t, hp);
                        for (int k = 0; k < 3; k++) v.arc.push_back(hp[k]);
                        float gz, gn;
                        if (a.level->col.hitN[2] > 0.65f && a.level->col.groundBelow(hp[0], hp[1], hp[2] + 0.3f, hp[2] - 0.5f, gz, gn)) {
                            // место должно вмещать героя
                            float c[3] = {hp[0], hp[1], gz + 1.05f}, n[3];
                            bool fit = !a.level->col.pushSphere(c, Player::radius * 0.9f, n) || vdist(c, hp) < 0.05f;
                            float ddx = hp[0] - a.player.pos[0], ddy = hp[1] - a.player.pos[1];
                            if (fit && ddx * ddx + ddy * ddy < 15.f * 15.f) { v.teleOk = true; v.teleP[0] = c[0]; v.teleP[1] = c[1]; v.teleP[2] = gz; }
                        }
                        break;
                    }
                }
                memcpy(p, np, 12);
            }
        } else if (v.tele && R.sy < 0.35f) {
            if (v.teleOk) {
                a.player.pos[0] = v.teleP[0]; a.player.pos[1] = v.teleP[1]; a.player.pos[2] = v.teleP[2];
                a.player.vel[0] = a.player.vel[1] = a.player.vel[2] = 0;
                v.fade = 1.f; vrHaptic(1, 0.25f, 0.04f);
            }
            v.tele = false; v.arc.clear();
        }
    } else v.tele = false;
    // 3) рывок (B), прыжок (A), использовать (X или курок свободной руки на кнопке)
    a.dashCd = std::max(0.f, a.dashCd - dt);
    if (R.b2P && !driving && a.dashCd <= 0 && a.player.onGround) {
        float dl = sqrtf(wish[0] * wish[0] + wish[1] * wish[1]);
        if (dl > 0.2f) { a.dashDir[0] = wish[0] / dl; a.dashDir[1] = wish[1] / dl; } else { a.dashDir[0] = v.headF[0]; a.dashDir[1] = v.headF[1]; }
        a.dashT = 0.2f; a.dashCd = 0.75f; g.playDash();
    }
    if (a.dashT > 0) {
        a.dashT -= dt;
        a.player.vel[0] = a.dashDir[0] * 19.f; a.player.vel[1] = a.dashDir[1] * 19.f;
        wish[0] = a.dashDir[0]; wish[1] = a.dashDir[1];
        v.vignette = std::max(v.vignette, 0.55f);   // комфорт: края темнеют на рывке
    }
    if (R.b1P&&!driving) a.jumpReq = true;
    a.sprint = v.sprint && a.stamina > 0.05f && a.dashT <= 0;
    if (a.sprint) { a.stamina = std::max(0.f, a.stamina - dt); a.staminaCd = 0.2f; }
    else if ((a.staminaCd -= dt) <= 0) a.stamina = std::min(3.f, a.stamina + 0.5f * dt);
    a.player.speedMul = a.sprint ? 1.25f : 1.f;
    if (sl > 0.15f && v.smooth) v.vignette = std::max(v.vignette, a.sprint ? 0.3f : 0.12f);
    bool wasAir = !a.player.onGround; float vz0 = a.player.vel[2];
    if(driving){
        g.vr=true;
        const float before=a.sb.rideYaw;
        a.sb.drive(a,wish,fabsf(sx)>.13f?sx:0.f,fabsf(sy)>.13f?-sy:0.f,dt);
        v.gameYaw+=a.sb.rideYaw-before;v.yaw=v.gameYaw;
        v.vignette=std::max(v.vignette,std::min(.34f,.02f*fabsf(a.sb.speed)));
    }
    if (v.noclip) {   // полёт: вверх-вниз — наклоном левого контроллера; бег (стик до упора) — быстрее
        float sp = (v.sprint ? 16.f : 6.f) * dt;
        float fz = L.ok ? L.aF[2] : v.headF[2];
        a.player.pos[0] += wish[0] * sp; a.player.pos[1] += wish[1] * sp;
        if (sl > 0.15f) a.player.pos[2] += fz * sy * std::min(1.f, (sl - 0.15f) / 0.85f) * sp;
        a.player.vel[0] = a.player.vel[1] = a.player.vel[2] = 0; a.player.onGround = false;
        wasAir = false; a.jumpReq = false;
    } else { a.player.update(a.level->col, dt, wish, true, a.jumpReq); stuckWatch(a, wish, dt); }
    a.jumpReq = false;
    // жёсткое приземление: без движения камеры — затемнение краёв и вибрация обеих рук
    if (wasAir && a.player.onGround && vz0 < -5.f) {
        float k = std::min(1.f, (-vz0 - 5.f) / 10.f);
        v.vignette = std::max(v.vignette, 0.35f + 0.55f * k);
        vrHaptic(0, 0.3f + 0.6f * k, 0.06f + 0.1f * k); vrHaptic(1, 0.3f + 0.6f * k, 0.06f + 0.1f * k);
        g.playLand(k);
    }
    if (!v.noclip && a.player.pos[2] < a.level->bmin[2] - 50.f) { beginLoad(a, false); return false; }
    // 4) комната — за героем: голова стоит над капсулой
    if(a.sb.active){
        vrLocal(f.head.p,v.headL);vrDir(f.head,0,0,-1,hf);
        a.yaw=atan2f(hf[1],hf[0]);
        v.headF[0]=cosf(a.yaw);v.headF[1]=sinf(a.yaw);
        v.headR[0]=v.headF[1];v.headR[1]=-v.headF[0];
    }
    v.origin[0] = a.player.pos[0] - v.headL[0]; v.origin[1] = a.player.pos[1] - v.headL[1]; v.origin[2] = a.player.pos[2];
    if(driving)vrSb.anchorDriver(a);
    vrPos(f.head.p, v.headW);
    // Sandbox input edges were already sampled before movement.
    vrReadHands(a.sb.active?0.f:dt,a.sb.active);
    memcpy(a.cam, v.headW, 12);

    // 5) руки: кобуры, хват, предметы
    float hipR[3], hipL[3], sh[3]; vrHolsters(a, hipR, hipL, sh);
    int gh = v.hold[0] == 1 ? 0 : v.hold[1] == 1 ? 1 : -1;   // рука с оружием
    int kh = v.hold[0] == 2 ? 0 : v.hold[1] == 2 ? 1 : -1;   // рука с катаной
    const int gun = g.weapon();
    {   // кобуры видны: оружие, которого нет в руке, висит у бедра стволом вниз; катана — за спиной
        float F[3] = {v.headF[0], v.headF[1], 0}; vnorm(F);
        float R[3] = {F[1], -F[0], 0}, U[3] = {0, 0, 1};
        const float* hp[2] = {hipR, hipL};
        for (int gI = 0; gI < 2; gI++) {
            float* M = g.vrHolsterM[gI];
            float Y[3] = {-U[0] + F[0] * 0.25f, -U[1] + F[1] * 0.25f, -U[2] + F[2] * 0.25f}; vnorm(Y);   // ствол вниз, чуть вперёд
            float Z[3] = {F[0], F[1], F[2]}; float d = vdot(Z, Y); for (int k = 0; k < 3; k++) Z[k] -= Y[k] * d; vnorm(Z);
            float X[3]; vcross(Y, Z, X);
            float side = gI == 0 ? 1.f : -1.f;
            float o[3]; for (int k = 0; k < 3; k++) o[k] = hp[gI][k] + R[k] * side * 0.05f - U[k] * 0.04f;   // рукоять — у бедра, чуть наружу
            for (int k = 0; k < 3; k++) { M[k] = X[k]; M[4 + k] = Y[k]; M[8 + k] = Z[k]; }
            M[3] = M[7] = M[11] = 0; M[15] = 1;
            for (int k = 0; k < 3; k++) M[12 + k] = o[k] - (X[k] * kGunGrip[gI][0] + Y[k] * kGunGrip[gI][1] + Z[k] * kGunGrip[gI][2]);
            memcpy(g.vrHolsterP[gI], hp[gI], 12);
            g.vrHolsterShow[gI] = !(gh >= 0 && gun == gI);
        }
        {   // катана: рукоять над правым плечом, клинок вниз-влево за спиной
            float* M = g.vrHolsterM[2];
            float Y[3] = {-U[0] * 0.85f - R[0] * 0.45f, -U[1] * 0.85f - R[1] * 0.45f, -U[2] * 0.85f}; vnorm(Y);
            float X[3] = {F[0], F[1], F[2]}; float d = vdot(X, Y); for (int k = 0; k < 3; k++) X[k] -= Y[k] * d; vnorm(X);
            float Z[3]; vcross(X, Y, Z);
            for (int k = 0; k < 3; k++) { M[k] = X[k]; M[4 + k] = Y[k]; M[8 + k] = Z[k]; M[12 + k] = sh[k] + U[k] * 0.14f + R[k] * 0.12f - F[k] * 0.05f; }
            M[3] = M[7] = M[11] = 0; M[15] = 1;
            memcpy(g.vrHolsterP[2], sh, 12);
            g.vrHolsterShow[2] = g.swordOk && kh < 0;
        }
        const float* pts[3] = {hipR, hipL, sh}; const float rr[3] = {0.24f, 0.24f, 0.26f};
        for (int h = 0; h < 3; h++) {
            float hot = 0;
            for (int i = 0; i < 2; i++) if (v.h[i].ok) { float dd = vdist(v.h[i].p, pts[h]); if (dd < rr[h]) hot = std::max(hot, 1.f - dd / rr[h] * 0.5f); }
            g.vrHolsterHot[h] += (hot - g.vrHolsterHot[h]) * std::min(1.f, dt * 12.f);
        }
    }
    // матрица оружия по прошлой позе — для точек хвата второй руки
    for (int i = 0; i < 2; i++) {
        VrHW& H = v.h[i]; if (!H.ok) continue;
        int o = 1 - i;
        if (H.sqP&&!driving&&!wheelBusy) {
            bool nearR = vdist(H.p, hipR) < 0.24f, nearL = vdist(H.p, hipL) < 0.24f, nearS = vdist(H.p, sh) < 0.26f;
            if (v.hold[i] == 0) {
                if (gh == o && v.h[o].ok) {   // вторая рука на оружие: цевьё или приклад
                    float fp[3], rp[3]; vrGunPoint(g.vrGun, kGunFront[gun], fp); vrGunPoint(g.vrGun, kGunRear[gun], rp);
                    float df = vdist(H.p, fp), dr = vdist(H.p, rp);
                    if (std::min(df, dr) < 0.17f) { v.support = i; v.supFront = df <= dr; vrHaptic(i, 0.25f, 0.03f); continue; }
                }
                if (kh == o && g.swordOk && v.swordPrevOk) {   // вторая рука на рукоять катаны
                    const float hl[3] = {0, -g.swordHandle, 0};
                    float hb[3]; vrGunPoint(v.swordM, hl, hb);
                    float hg[3] = {v.swordM[12], v.swordM[13], v.swordM[14]};
                    float seg[3] = {hb[0] - hg[0], hb[1] - hg[1], hb[2] - hg[2]}, rel[3] = {H.p[0] - hg[0], H.p[1] - hg[1], H.p[2] - hg[2]};
                    float t = std::max(0.f, std::min(1.f, vdot(rel, seg) / std::max(1e-6f, vdot(seg, seg)))), cp[3];
                    vmad(hg, seg, t, cp);
                    if (vdist(cp, H.p) < 0.13f) { v.swordSup = i; vrHaptic(i, 0.25f, 0.03f); continue; }
                }
                if (nearR) { vrTakeGun(a, i, 0); continue; }
                if (nearL) { vrTakeGun(a, i, 1); continue; }
                if (nearS && g.swordOk) { if (kh >= 0) v.hold[kh] = 0; v.hold[i] = 2; v.swordSup = -1; v.swordPrevOk = false; vrHaptic(i, 0.4f, 0.05f); LOGI("vr: катана"); continue; }
                // предмет рядом — взять; дальше по лучу — подготовить притягивание (рывок рукой к себе)
                int best = -1; float bd = 0.32f;
                for (int pi = 0; pi < 4096; pi++) {
                    float pp[3], r; if (!g.vrPhysGet(pi, pp, r)) { if (pi > 2048) break; continue; }
                    float d = vdist(pp, H.p) - r * 0.6f; if (d < bd) { bd = d; best = pi; }
                }
                if (best >= 0) { v.held[i] = best; vrHaptic(i, 0.3f, 0.04f); continue; }
                if (v.hiObj[i] >= 0) { v.pullArm[i] = v.hiObj[i]; vrHaptic(i, 0.15f, 0.03f); }
            } else if (v.hold[i] == 1) {   // оружие к бедру — убрать или сменить; к плечу — катана
                if (nearR || nearL) { if ((nearR ? 0 : 1) == gun) { v.hold[i] = 0; v.support = -1; g.gunAway = true; vrHaptic(i, 0.3f, 0.04f); LOGI("vr: оружие в кобуре"); } else vrTakeGun(a, i, nearR ? 0 : 1); }
                else if (nearS && g.swordOk) { v.hold[i] = 2; v.support = -1; g.gunAway = true; v.swordPrevOk = false; vrHaptic(i, 0.4f, 0.05f); }
            } else if (v.hold[i] == 2) {   // катана за плечо или сменить на оружие
                if (nearS) { v.hold[i] = 0; v.swordSup = -1; vrHaptic(i, 0.3f, 0.04f); }
                else if (nearR) vrTakeGun(a, i, 0);
                else if (nearL) vrTakeGun(a, i, 1);
            }
        }
        if (H.sqR) {
            if (v.support == i) v.support = -1;
            if (v.swordSup == i) v.swordSup = -1;
            if (v.held[i] >= 0) {   // бросок: скорость руки
                float tv[3] = {H.vel[0] * 1.35f, H.vel[1] * 1.35f, H.vel[2] * 1.35f};
                g.vrPhysSet(v.held[i], nullptr, tv); v.held[i] = -1;
            }
            v.pullArm[i] = -1;
        }
    }
    if (gh >= 0 && v.hold[gh] != 1) v.support = -1;
    gh = v.hold[0] == 1 ? 0 : v.hold[1] == 1 ? 1 : -1;
    kh = v.hold[0] == 2 ? 0 : v.hold[1] == 2 ? 1 : -1;
    if (gh < 0) g.gunAway = true;
    // Keep an item in the holster. Explicitly drawing the katana returns
    // ownership of the hand to Redux, even if the previous item was a tool.
    if(a.sb.active&&a.sb.item>=0&&gh<0&&kh>=0&&!driving)a.sb.choose(a,-1);
    if (v.support >= 0 && (gh < 0 || v.support == gh || v.hold[v.support] != 0)) v.support = -1;
    if (v.swordSup >= 0 && (kh < 0 || v.swordSup == kh || v.hold[v.swordSup] != 0)) v.swordSup = -1;

    // притягивание (как в HL: Alyx): луч свободной руки подсвечивает предмет, хват + рывок к себе — предмет летит в руку
    for (int i = 0; i < 2; i++) {
        VrHW& H = v.h[i]; v.hiObj[i] = -1;
        if (!H.ok || v.hold[i] != 0 || v.held[i] >= 0 || v.support == i || v.swordSup == i) continue;
        float t;
        int o = g.vrPhysRay(H.ap, H.aF, 9.f, t);
        if (o >= 0) { float tw; if (!a.level->col.raycast(H.ap, H.aF, t, tw) || tw >= t - 0.05f) v.hiObj[i] = o; }
        if (v.pullArm[i] >= 0 && H.sqOn) {
            float pp[3], r;
            if (!g.vrPhysGet(v.pullArm[i], pp, r)) { v.pullArm[i] = -1; continue; }
            float toH[3] = {v.headW[0] - H.p[0], v.headW[1] - H.p[1], v.headW[2] - H.p[2]}; vnorm(toH);
            float flick = vdot(H.vel, toH) + std::max(0.f, H.vel[2]) * 0.5f;
            if (flick > 1.3f) {   // баллистика до руки за T
                float T = std::max(0.35f, std::min(0.8f, vdist(pp, H.p) / 9.f));
                float vel[3]; for (int k = 0; k < 3; k++) vel[k] = (H.p[k] - pp[k]) / T;
                vel[2] += 0.5f * 22.f * T;
                g.vrPhysSet(v.pullArm[i], nullptr, vel);
                v.flying = v.pullArm[i]; v.flyHand = i; v.flyT = T + 0.6f; v.pullArm[i] = -1;
                vrHaptic(i, 0.35f, 0.05f);
            }
        }
    }
    if (v.flying >= 0) {   // летящий предмет ловится рукой, если хват ещё зажат
        v.flyT -= dt;
        float pp[3], r; VrHW& H = v.h[v.flyHand];
        if (v.flyT <= 0 || !g.vrPhysGet(v.flying, pp, r)) v.flying = -1;
        else if (H.sqOn && v.hold[v.flyHand] == 0 && vdist(pp, H.p) < 0.4f + r) { v.held[v.flyHand] = v.flying; v.flying = -1; vrHaptic(v.flyHand, 0.45f, 0.05f); }
    }
    for (int i = 0; i < 2; i++) if (v.held[i] >= 0) {   // предмет в руке
        VrHW& H = v.h[i]; float pp[3], r;
        if (!g.vrPhysGet(v.held[i], pp, r)) { v.held[i] = -1; continue; }
        float tp[3]; for (int k = 0; k < 3; k++) tp[k] = H.p[k] - (i ? -1.f : 1.f) * H.X[k] * (r * 0.7f + 0.03f);
        g.vrPhysSet(v.held[i], tp, H.vel);
    }

    // 6) оружие: поза из руки, хват двумя руками, отдача, прицел
    g.vr = true;
    for (float& b : g.bob) b = 0;
    bool fire = false;
    if (gh >= 0) {
        VrHW& H = v.h[gh];
        float X[3], Y[3], Z[3];
        memcpy(X, H.aR, 12); memcpy(Y, H.aF, 12); memcpy(Z, H.aU, 12);
        bool two = v.support >= 0 && v.h[v.support].ok;
        if (two) {   // ствол — по линии между руками
            VrHW& S = v.h[v.support];
            float d[3]; for (int k = 0; k < 3; k++) d[k] = v.supFront ? S.p[k] - H.p[k] : H.p[k] - S.p[k];
            if (vlen(d) > 0.08f) {
                vnorm(d); memcpy(Y, d, 12);
                float zz = vdot(Z, Y); for (int k = 0; k < 3; k++) Z[k] -= Y[k] * zz; vnorm(Z);
                vcross(Y, Z, X);
            }
        }
        // отдача: подброс ствола и лёгкий увод (одной рукой сильнее; хват двумя руками — на 62% меньше)
        if (g.shotCount != v.lastShot) {
            int n = g.shotCount - v.lastShot; v.lastShot = g.shotCount;
            const char* mk = g.modeKind();
            float kk = gun ? 0.09f : 0.06f;
            if (mk && (strstr(mk, "shot") || strstr(mk, "rocket") || strstr(mk, "grenade") || strstr(mk, "mortar") || strstr(mk, "rail"))) kk *= 2.6f;
            kk *= two ? 0.38f : 1.f;
            v.kickV += kk * 22.f * std::min(3, n);
            v.driftYV += (frandM() - 0.5f) * kk * 14.f * (two ? 0.4f : 1.f);
            vrHaptic(gh, std::min(1.f, (gun ? 0.45f : 0.6f) + kk * 2.f), 0.035f);
            if (two) vrHaptic(v.support, 0.3f, 0.03f);
        }
        v.kickV += (-v.kick * 160.f - v.kickV * 18.f) * dt; v.kick += v.kickV * dt;
        v.driftYV += (-v.driftY * 120.f - v.driftYV * 16.f) * dt; v.driftY += v.driftYV * dt;
        vrot(Y, X, v.kick); vrot(Z, X, v.kick);
        vrot(Y, Z, v.driftY); vrot(X, Z, v.driftY);
        float* M = g.vrGun;
        for (int k = 0; k < 3; k++) { M[k] = X[k]; M[4 + k] = Y[k]; M[8 + k] = Z[k]; M[3] = M[7] = M[11] = 0; }
        const float* gp = kGunGrip[gun];
        for (int k = 0; k < 3; k++) M[12 + k] = H.p[k] - (X[k] * gp[0] + Y[k] * gp[1] + Z[k] * gp[2]) - Y[k] * v.kick * 0.25f;
        M[15] = 1;
        float muz[3]; vrGunPoint(M, kGunMuz[gun], muz);
        float rt[3] = {Y[1], -Y[0], 0};
        for (int k = 0; k < 3; k++) { g.vrAimD[k] = Y[k]; g.vrAimO[k] = muz[k] - Y[k] * 0.5f - rt[k] * 0.12f; }
        g.vrAimO[2] += 0.12f;
        // у кобуры (бедра, плечо) не стреляем: при убирании оружия курок задевается — ракетой себя же
        bool atHolster = vdist(H.p, hipR) < 0.36f || vdist(H.p, hipL) < 0.36f || vdist(H.p, sh) < 0.34f;
        if (!wheelBusy && H.trig < 0.3f) v.trigLock = false;
        fire = H.trig > 0.55f && !v.wheel && !wheelBusy && !atHolster && !v.trigLock;
        // прицел: по лучу ствола до стены/врага/предмета; форма по режиму, без увеличения
        {
            float t = 120.f, tw, tp;
            a.level->col.raycast(muz, Y, 120.f, tw); t = tw;
            float n[3] = {a.level->col.hitN[0], a.level->col.hitN[1], a.level->col.hitN[2]};
            if (g.vrPhysRay(muz, Y, t, tp) >= 0 && tp < t) { t = tp; n[0] = -Y[0]; n[1] = -Y[1]; n[2] = -Y[2]; }
            float te;   // наведение на врага: прицел краснеет (вибрация — только при выстреле)
            g.vrAimEnemy = g.vrEnemyRay(muz, Y, t, te);
            if (g.vrAimEnemy) { t = te; n[0] = -Y[0]; n[1] = -Y[1]; n[2] = -Y[2]; }
            const char* mk = g.modeKind();
            g.vrReticle = gun == 1 ? 2 : (mk && strstr(mk, "shot")) ? 1 : 0;
            vmad(muz, Y, t, g.vrReticleP);
            if (vdot(n, Y) > 0) for (float& c : n) c = -c;
            memcpy(g.vrReticleN, n, 12);
            g.vrRetSize = std::max(0.01f, t * 0.011f);
        }
        // удар оружием: мало урона, мелочь разбивается с одного удара
        v.gunMeleeCd -= dt;
        float front[3]; vrGunPoint(M, kGunMuz[gun], front);
        if (v.gunPrevOk && v.gunMeleeCd <= 0 && !driving && !wheelBusy &&
            !(a.sb.active&&a.sb.isTool())) {
            float sp = vdist(front, v.gunPrevFront) / std::max(1e-3f, dt);
            if (sp > 3.2f) {
                float dir[3] = {front[0] - v.gunPrevFront[0], front[1] - v.gunPrevFront[1], front[2] - v.gunPrevFront[2]}; vnorm(dir);
                float rear[3] = {M[12], M[13], M[14]}, hp[3];
                int r = g.vrMelee(*a.level, rear, front, 0.09f, 12.f, sp * 2.f, dir, hp, true);
                if (r) { vrHaptic(gh, r == 2 ? 0.9f : 0.5f, 0.07f); v.gunMeleeCd = 0.35f; }
            }
        }
        memcpy(v.gunPrevFront, front, 12); v.gunPrevOk = true;
    } else { g.vrReticle = -1; v.gunPrevOk = false; }
    // Вне песочницы сохраняется обычное колесо режимов.
    if(!a.sb.active) {
        static bool wasWheel = false;
        int wh = gh >= 0 ? gh : 1;
        if (v.wheel && gh >= 0) {
            VrHW& H = v.h[wh];
            int n = g.modeCount();
            if (sqrtf(H.sx * H.sx + H.sy * H.sy) > 0.55f && n > 0) {
                float ang = atan2f(H.sx, H.sy);   // 0 — вверх, по часовой
                if (ang < 0) ang += 2 * VR_PI_F;
                int s = ((int)floorf(ang / (2 * VR_PI_F / n) + 0.5f)) % n;
                if (s != v.wheelSel) vrHaptic(wh, 0.15f, 0.02f);
                v.wheelSel = s;
            }
        } else if (wasWheel) {
            if (v.wheelSel >= 0 && gh >= 0) { g.setMode(v.wheelSel); vrHaptic(gh, 0.3f, 0.04f); }
            v.wheelSel = -1;
        }
        if (v.wheel && v.wheelSel < 0 && !wasWheel) v.wheelSel = g.modeIndex();
        wasWheel = v.wheel && gh >= 0;
    }

    // 7) катана: клинок из кулака; вторая рука на рукояти; вязнет во враге; удары по врагам и предметам
    g.vrSwordShow = kh >= 0 && g.swordOk && !g.avatarExternalItem && !driving;
    if (g.vrSwordShow) {
        VrHW& H = v.h[kh];
        float Y[3] = {-H.Z[0], -H.Z[1], -H.Z[2]}, Z[3] = {H.Y[0], H.Y[1], H.Y[2]}, X[3];
        if (v.swordSup >= 0 && v.h[v.swordSup].ok) {
            VrHW& S = v.h[v.swordSup];
            float d[3] = {S.p[0] - H.p[0], S.p[1] - H.p[1], S.p[2] - H.p[2]};
            if (vlen(d) > 0.05f) { if (vdot(d, Y) < 0) for (float& c : d) c = -c; vnorm(d); memcpy(Y, d, 12); }
        }
        float zz = vdot(Z, Y); for (int k = 0; k < 3; k++) Z[k] -= Y[k] * zz; vnorm(Z);
        vcross(Y, Z, X);
        float T[16] = {X[0], X[1], X[2], 0, Y[0], Y[1], Y[2], 0, Z[0], Z[1], Z[2], 0, 0, 0, 0, 1};
        // кулак — на середине рукояти; при двух руках — у гарды
        float off = v.swordSup >= 0 ? 0.03f : g.swordHandle * 0.5f;
        for (int k = 0; k < 3; k++) T[12 + k] = H.p[k] + Y[k] * off;
        float mid[3]; vmad(&T[12], Y, (g.swordLen - g.swordHandle) * 0.45f, mid);
        bool stuck = v.swordPrevOk && g.vrInEnemy(mid, 0.04f);
        if (stuck && v.swordPrevOk) {   // клинок вязнет: догоняет руку медленно
            float k1 = std::min(1.f, dt * 3.f);
            for (int k = 0; k < 16; k++) T[k] = v.swordM[k] + (T[k] - v.swordM[k]) * k1;
            float y2[3] = {T[4], T[5], T[6]}, z2[3] = {T[8], T[9], T[10]}; vnorm(y2);
            float d2 = vdot(z2, y2); for (int k = 0; k < 3; k++) z2[k] -= y2[k] * d2; vnorm(z2);
            float x2[3]; vcross(y2, z2, x2);
            for (int k = 0; k < 3; k++) { T[k] = x2[k]; T[4 + k] = y2[k]; T[8 + k] = z2[k]; }
            vrHaptic(kh, 0.25f, 0.03f);
            if (v.swordSup >= 0) vrHaptic(v.swordSup, 0.2f, 0.03f);
        }
        if (stuck != v.swordStuck && stuck) vrHaptic(kh, 0.8f, 0.08f);
        v.swordStuck = stuck;
        memcpy(g.vrSword, T, 64); memcpy(v.swordM, T, 64);
        float base[3] = {T[12], T[13], T[14]}, tip[3]; vmad(base, Y, g.swordLen - g.swordHandle, tip);
        v.swordCd -= dt;
        if (v.swordPrevOk) {
            float dv[3] = {tip[0] - v.tipPrev[0], tip[1] - v.tipPrev[1], tip[2] - v.tipPrev[2]};
            float sp = vlen(dv) / std::max(1e-3f, dt); vnorm(dv);
            float dmg = sp > 1.5f ? std::min(70.f, 10.f + (sp - 1.5f) * 9.f) : 0.f;
            float hp[3];
            g.cutHit = true; memcpy(g.cutDir, dv, 12);   // клинок режет: кровь струёй, у зомби отлетают части
            int r = g.vrMelee(*a.level, base, tip, 0.045f, stuck ? 0.f : dmg, 1.5f + sp * 2.f, dv, hp);
            if (!r && sp > 4.f) r = g.vrMelee(*a.level, v.tipPrev, tip, 0.045f, stuck ? 0.f : dmg, sp * 2.f, dv, hp);   // быстрый взмах
            g.cutHit = false;
            if (r && v.swordCd <= 0) {
                vrHaptic(kh, r == 2 ? 1.f : 0.45f, r == 2 ? 0.09f : 0.04f);
                if (v.swordSup >= 0) vrHaptic(v.swordSup, r == 2 ? 0.7f : 0.3f, 0.06f);
                v.swordCd = 0.12f;
            }
        }
        memcpy(v.tipPrev, tip, 12); v.swordPrevOk = true;
    } else { v.swordPrevOk = false; v.swordStuck = false; }

    // 8) кулак свободной руки: слабый удар по предметам и врагам
    for (int i = 0; i < 2; i++) {
        VrHW& H = v.h[i]; v.fistCd[i] -= dt;
        if (!H.ok || v.hold[i] != 0 || v.held[i] >= 0 || v.support == i || v.swordSup == i || driving) continue;
        if (H.sq < 0.7f || H.trig < 0.5f || v.fistCd[i] > 0) continue;
        float sp = vlen(H.vel);
        if (sp < 2.4f) continue;
        float kn[3]; float kf[3] = {-H.Z[0], -H.Z[1], -H.Z[2]}; vmad(H.p, kf, 0.04f, kn);   // костяшки — вперёд по кулаку
        float pr[3]; vmad(kn, H.vel, -dt, pr);
        float dir[3] = {H.vel[0], H.vel[1], H.vel[2]}; vnorm(dir);
        float hp[3];
        int r = g.vrMelee(*a.level, pr, kn, 0.07f, 5.f, sp * 1.4f, dir, hp);
        if (r) { vrHaptic(i, 0.7f, 0.05f); v.fistCd[i] = 0.3f; }
    }

    // 9) позы рук для рисования
    for (int i = 0; i < 2; i++) {
        VrHW& H = v.h[i];
        float c[5];
        if (v.hold[i] == 1) { float t = std::min(1.f, H.trig); c[0] = 0.75f; c[1] = 0.3f + 0.45f * t; c[2] = c[3] = c[4] = 0.92f; }
        else if (v.hold[i] == 2 || v.swordSup == i || v.support == i) { c[0] = 0.8f; c[1] = c[2] = c[3] = c[4] = 0.9f; }
        else {   // свободная рука: пальцы — по курку, хвату и датчикам; жесты
            float idx = std::max(H.trig, H.idx ? 0.25f : 0.f), grp = H.sq, th = H.thumb ? 0.75f : 0.08f;
            c[0] = th; c[1] = idx; c[2] = c[3] = c[4] = grp;
            if (H.b2 && i == 0) { c[0] = 0.9f; c[1] = 1.f; c[2] = 0.f; c[3] = 1.f; c[4] = 1.f; }   // Y на левой — средний палец
            if (v.held[i] >= 0) { c[0] = 0.55f; c[1] = c[2] = c[3] = c[4] = 0.6f; }
        }
        vrSetHand(a, i, c);
        if (v.hold[i] == 1) g.vrHands[i].show = false;   // в руке оружие — видно только его (кисть на рукояти выглядела криво)
    }
    // если оружие в руке — кисть сидит на рукояти: подправим так, чтобы пальцы обхватывали её
    // HUD на тыльной стороне левой кисти: виден, когда кисть повёрнута к глазам
    // (левая кисть с оружием скрыта — тогда HUD на тыльной стороне правой)
    g.vrHudShow = false;
    const int hudH = (v.hold[0] == 1 && v.h[1].ok && v.hold[1] != 1) ? 1 : 0;
    const VrHW& HL = v.h[hudH];
    if (HL.ok && v.hold[hudH] != 1) {
        const VrHW& L = HL;
        const float bs = hudH == 0 ? -1.f : 1.f;   // тыльная сторона: у левой -X, у правой +X
        float back[3] = {bs * L.X[0], bs * L.X[1], bs * L.X[2]};
        float toE[3] = {v.headW[0] - L.p[0], v.headW[1] - L.p[1], v.headW[2] - L.p[2]}; vnorm(toE);
        if (vdot(back, toE) > 0.25f) {
            // верх табло — «вверх» для глаза (мировая вертикаль в плоскости тыльной стороны), а не по пальцам:
            // так цифры читаются при любом повороте кисти, не встают боком и вверх ногами
            float fw[3] = {-back[0], -back[1], -back[2]}, u[3] = {0, 0, 1}, s[3];
            { float d = vdot(u, fw); for (int k = 0; k < 3; k++) u[k] -= fw[k] * d; }
            if (vlen(u) < 0.25f) { for (int k = 0; k < 3; k++) u[k] = v.headF[k]; float d = vdot(u, fw); for (int k = 0; k < 3; k++) u[k] -= fw[k] * d; }
            vnorm(u);
            vcross(fw, u, s);
            float* Hm = g.vrHud;
            for (int k = 0; k < 3; k++) { Hm[k] = s[k]; Hm[4 + k] = fw[k]; Hm[8 + k] = u[k]; Hm[12 + k] = L.p[k] + back[k] * 0.06f + L.Z[k] * 0.07f; }   // к запястью (против пальцев)
            Hm[3] = Hm[7] = Hm[11] = 0; Hm[15] = 1;
            g.vrHudShow = true;
        }
    }

    // 10) использовать: X — то, на что смотрит голова или указывает свободная рука; курок свободной руки на кнопке
    a.useEnt = -1;
    if (a.gameOk) {
        a.world.update(dt, a.player.pos);
        Checkpoint::tick(a);
        a.useEnt = a.world.usable(v.headW, hf);
        for (int i = 0; i < 2 && a.useEnt < 0; i++) if (v.h[i].ok && v.hold[i] == 0) a.useEnt = a.world.usable(v.h[i].ap, v.h[i].aF);
        if (a.useEnt >= 0 && (L.b1P || ((v.hold[0] == 0 && L.trigP) || (v.hold[1] == 0 && R.trigP)))) { a.world.use(a.useEnt); vrHaptic(L.b1P ? 0 : (v.hold[0] == 0 && L.trigP ? 0 : 1), 0.3f, 0.04f); }
    }
    // 11) игра
    a.mixer.listener(v.headW, hf);
    if (g.vibMs > 0) {
        if (a.menu.flags.vibro) { float am = std::min(1.f, g.vibAmp / 255.f); vrHaptic(0, am, g.vibMs / 1000.f); vrHaptic(1, am, g.vibMs / 1000.f); }
        g.vibMs = g.vibAmp = 0;
    }
    if(a.sb.active){
        auto& sb=a.sb;
        vrSb.gripOK=gh>=0&&v.h[gh].ok&&!driving;
        if(vrSb.gripOK){
            memcpy(vrSb.grip,g.vrGun,64);
            memcpy(vrSb.grip+12,v.h[gh].p,12);
        }
        bool tool=sb.isTool();
        sb.pull=!wheelBusy && vrSb.gripOK && v.h[1-gh].ok && v.h[1-gh].trigOn;
        const float* origin=vrSb.gripOK?vrSb.grip+12:v.headW;
        const float* ray=vrSb.gripOK?vrSb.grip+4:hf;
        fire=fire&&vrSb.gripOK;
        const int before=sb.held;
        sb.tick(a,origin,ray,fire,dt);
        if(before!=sb.held&&gh>=0)vrHaptic(gh,.32f,.03f);
        if(tool&&vrSb.gripOK){
            float t=38.f;
            if(!a.level->col.raycast(origin,ray,38.f,t))t=38.f;
            vmad(origin,ray,t,g.vrReticleP);
            g.vrRetSize=std::max(.012f,t*.009f);
            g.vrAimEnemy=false;
        }
        if(sb.third||driving){
            g.vrHudShow=g.vrSwordShow=false;
            for(auto& h:g.vrHands)h.show=false;
            for(int i=0;i<3;i++){g.vrHolsterShow[i]=false;g.vrHolsterHot[i]=0;}
        }
        if(driving||wheelBusy||!vrSb.gripOK)g.vrReticle=-1;
        fire=fire&&!sb.lockFire&&!tool&&!driving;
    }
    g.vrTick(dt);
    // Keep the seated body facing the vehicle while the headset looks around.
    const float seatDir[]={cosf(a.sb.rideYaw),sinf(a.sb.rideYaw),0};
    if (g.update(a.A, *a.level, a.player, v.headW, driving?seatDir:hf, fire, dt)) {
        showDefeat(a); v.gameInit = false;
        return false;
    }
    return true;
}

static void vrScreensItems(App& a, std::vector<Screens::Item>& items) {
    items.clear();
    for (auto& E : a.world.ents) {
        if (E.kind != Ent::Button || E.destroyed || !E.visible) continue;
        bool body = E.mesh || E.inst >= 0;
        if (!body && E.parent >= 0) { const Ent& P = a.world.ents[E.parent]; body = (P.mesh || P.inst >= 0) && P.visible && !P.destroyed; }
        if (!body) continue;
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
}

// цветокоррекция зоны по всему кадру глаза (pptonemapping, как postEnd на ПК: уровень, враги, оружие, руки, эффекты);
// без свечения и виньетки. Кадр глаза копируется в текстуру и рисуется обратно через шейдер тона.
static void vrGrade(App& a, int w, int h, GLuint dst) {
    static GLuint prog = 0, tex = 0, fbo = 0, vao = 0; static int tw = 0, th = 0; static GLint uI = -1, uS = -1, uT = -1;
    if (!prog) {
        const char* VS = "#version 300 es\nout vec2 vUV; void main(){ vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2)); vUV = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }";
        const char* FS = "#version 300 es\nprecision highp float; in vec2 vUV; uniform sampler2D uT; uniform vec3 uImg; uniform vec3 uSatC; out vec4 o;"
            "void main(){ vec3 c = max(texture(uT, vUV).rgb, 0.0); c = clamp(pow(c * 2.0, vec3(uImg.x)) * pow(0.5, uImg.y), 0.0, 1.0);"
            " c = mix(uSatC * dot(c, vec3(0.299, 0.587, 0.114)), c, uImg.z); o = vec4(c, 1.0); }";
        prog = compileProgram(VS, FS);
        if (!prog) return;
        uI = glGetUniformLocation(prog, "uImg"); uS = glGetUniformLocation(prog, "uSatC"); uT = glGetUniformLocation(prog, "uT");
        glGenVertexArrays(1, &vao); glGenFramebuffers(1, &fbo);
        LOGI("vr: тон зоны общим проходом (HR_VRGRADE=0 — выкл.)");
    }
    if (!tex || tw != w || th != h) {
        if (tex) glDeleteTextures(1, &tex);
        glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        tw = w; th = h;
    }
    AreaLight dflt; const AreaLight& Z = a.level && a.level->hasArea() ? a.level->areaParams() : dflt;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, dst); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, dst); glViewport(0, 0, w, h);
    GLboolean dt = glIsEnabled(GL_DEPTH_TEST), bl = glIsEnabled(GL_BLEND), cf = glIsEnabled(GL_CULL_FACE);
    glDisable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE); glDepthMask(GL_FALSE);
    glUseProgram(prog);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(uT, 0);
    glUniform3f(uI, Z.contrast, Z.gamma, Z.saturation); glUniform3fv(uS, 1, Z.satColor);
    glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES, 0, 3); glBindVertexArray(0);
    glDepthMask(GL_TRUE);
    if (dt) glEnable(GL_DEPTH_TEST);
    if (bl) glEnable(GL_BLEND);
    if (cf) glEnable(GL_CULL_FACE);
}

static void vrGameRender(App& a, float dt) {
    if(a.sb.active && (a.sb.open || gVr.quick))vrCancelWheel(true);
    VrState& v = gVr; VrFrame& f = v.f; Game& g = a.game;
    v.yaw = v.gameYaw;
    const auto& quality=a.sb.active?a.sb.quality:a.menu.flags;
    if(!a.sb.active&&vrSb.post.program)vrSb.post.destroy();
    const bool sandboxFx=vrSb.post.prepare(a.sb,f.w,f.h);
    vrSb.camera(a);
    if(a.sb.active){
        const float wet=(a.sb.rain&&g.rainExposed(*a.level,v.headW))?1.f:0.f;
        if(!a.rainSampled){a.rainExposure=wet;a.rainSampled=true;}
        else a.rainExposure+=std::clamp(wet-a.rainExposure,-2.f*dt,2.f*dt);
        auto& level=*a.level;
        level.matTime=fmodf(a.time,600.f);level.details=quality.detail;
        level.envMaps=a.sb.reflect;
        level.wetness=a.sb.reflect?std::max(.44f,quality.wetness)*a.rainExposure:0.f;
        level.ripple=quality.ripple;level.reflectGain=a.sb.reflect?quality.reflectGain:0.f;
        level.lowCostWet=quality.lowCostWet;level.sunShadows=quality.shadowMode!=0;
        level.shadowMode=quality.shadowMode;
        level.updateSunShadow(v.headW);
    }
    static int gradeEnv = -1; if (gradeEnv < 0) { const char* e = getenv("HR_VRGRADE"); gradeEnv = e && *e == '0' ? 0 : 1; }
    const bool vrGradeOn = gradeEnv != 0 && !a.sb.active;
    a.level->postGrade = vrGradeOn;         // флаг ставит и кадр на мониторе (шлем снят) — в VR задаём сами
    // свет выстрела у дула, динамические огни
    {
        float m = g.muzzle;
        float fp[3]; if (g.vrReticle >= 0 || !g.gunAway) vrGunPoint(g.vrGun, kGunMuz[g.weapon()], fp); else memcpy(fp, v.headW, 12);
        float fc[3] = {1.0f * m, 1.0f * m, 0.6f * m};
        if (g.weapon() == 1) { fc[0] = 0.4f * m; fc[1] = 0.85f * m; fc[2] = 1.4f * m; }
        a.level->setFlash(fp, fc, m > 0.01f ? 3.5f : 0.f);
        float LP[3][3], LC[3][3], LR[3];
        int nl = quality.dlights ? g.collectLights(v.headW, LP, LC, LR, 3) : 0;
        float z3[3] = {0, 0, 0};
        for (int i = 0; i < 3; i++) a.level->setDyn(1 + i, i < nl ? LP[i] : z3, i < nl ? LC[i] : z3, i < nl ? LR[i] : 0.f);
        g.setLightLevel(a.level.get());
        a.level->normalMaps = quality.nmaps;
        static const float DD[3] = {0.65f, 1.f, 1.5f}; a.level->drawDist = DD[quality.dist];
        g.fxHigh = quality.fx != 0;
        g.setNormalMaps(quality.nmaps);
    }
    static std::vector<Screens::Item> items;
    static std::vector<Screens::Holo> holograms;
    if (a.screens.ok()) {
        vrScreensItems(a, items);
        collectHolograms(a, v.headW, holograms);
    }
    HudState hs = vrHudState(a);
    v.vignette = std::max(0.f, v.vignette - dt * 1.6f);
    v.fade = std::max(0.f, v.fade - dt * 4.f);
    int drawn = 0, tris = 0;
    for (int e = 0; e < 2; e++) {
        float tracking[3];memcpy(tracking,v.origin,12);
        for(int k=0;k<3;++k)v.origin[k]+=vrSb.offset[k];
        VrEye E; vrEyeSetup(f.eye[e], f.fov[e], E);
        memcpy(v.origin,tracking,12);
        glBindFramebuffer(GL_FRAMEBUFFER, sandboxFx?vrSb.post.fbo:vrEyeFbo(e)); glViewport(0, 0, f.w, f.h);
        glClearColor(a.level->fogColor[0], a.level->fogColor[1], a.level->fogColor[2], 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glEnable(GL_DEPTH_TEST);
        a.sb.drawSky(E.VP,E.pos,a.time);
        a.level->draw(E.VP, E.pos, E.pl, drawn, tris);
        if (quality.flares) a.level->drawFlares(E.VP, E.pos, E.R, E.U);
        if (a.screens.ok()) {
            a.screens.draw(E.VP, E.pos, items, a.time);
            a.screens.drawHolo(E.VP, E.pos, holograms, a.time);
        }
        g.draw(a.A, E.VP, E.pos, a.level->fogColor, a.level->fogD(), a.level->fogM(), E.pl);
        if(a.sb.active){
            const float* grip=a.sb.third?g.avatarHand:vrSb.gripOK?vrSb.grip:nullptr;
#ifdef HR_PC
            vrRideTest.sample(a,E,e,false);
#endif
            a.sb.render(a,E.VP,E.pos,E.F,grip);
#ifdef HR_PC
            vrRideTest.sample(a,E,e,true);
#endif
        }
        g.drawWorldFx(E.VP, E.pos, E.R, E.U);
        memcpy(g.vrVPrel, E.VPrel, 64); memcpy(g.vrEyeP, E.pos, 12);
        g.gunFov = a.menu.flags.gunFov;
        g.drawWeapon(a.A, 1.f, E.pos, E.F, a.level->fogColor);
        g.vrDraw(a.level->fogColor);
        if(sandboxFx)vrSb.post.resolve(a.sb,vrEyeFbo(e));
        if (vrGradeOn) vrGrade(a, f.w, f.h, vrEyeFbo(e));
        if(a.checkpointNotice>a.time)
            a.deathArt.save(a.A,f.w,f.h,2.5f-(a.checkpointNotice-a.time));
        if (g.panelsOk && g.vrHudShow) { glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); a.hud.drawPanels(g.panelBars, g.panelStats, hs, a.time); glDisable(GL_BLEND); glEnable(GL_DEPTH_TEST); }
        // подсказки и указки
        for (int i = 0; i < 2; i++) if (v.hiObj[i] >= 0) {
            float pp[3], r; if (g.vrPhysGet(v.hiObj[i], pp, r)) vrDot(E, pp, std::max(0.06f, r * 0.9f), 0.35f, 0.85f, 1.f, v.pullArm[i] >= 0 ? 0.55f : 0.25f, false);
        }
        if (a.useEnt >= 0) {   // «использовать»: голубой маркер на кнопке
            const Ent& U = a.world.ents[a.useEnt];
            float up[3] = {U.m[12], U.m[13], U.m[14]};
            vrDot(E, up, 0.05f + 0.015f * sinf(a.time * 6.f), 0.3f, 0.85f, 1.f, 0.6f, false);
        }
        if (v.tele && v.arc.size() >= 6) {
            for (size_t i = 0; i + 5 < v.arc.size(); i += 3)
                vrBeam(E, &v.arc[i], &v.arc[i + 3], 0.012f, v.teleOk ? 0.3f : 1.f, v.teleOk ? 0.85f : 0.3f, v.teleOk ? 1.f : 0.2f, 0.75f);
            if (v.teleOk) {
                float c[3] = {v.teleP[0], v.teleP[1], v.teleP[2] + 0.03f}, ax[3] = {0.4f, 0, 0}, ay[3] = {0, 0.4f, 0};
                vrQuad(E.VP, c, ax, ay, 3, 0.3f, 0.85f, 1.f, 0.8f, 0.8f);
                vrQuad(E.VP, c, ax, ay, 4, 0.3f, 0.85f, 1.f, 0.25f);
            }
        }
        // колесо режимов у руки с оружием
        int gh = v.hold[0] == 1 ? 0 : v.hold[1] == 1 ? 1 : -1;
        if (!a.sb.active && v.wheel && gh >= 0 && v.h[gh].ok) {
            VrHW& H = v.h[gh];
            float c[3]; for (int k = 0; k < 3; k++) c[k] = H.ap[k] + H.aF[k] * 0.1f + v.headF[k] * 0.02f;
            c[2] += 0.08f;
            float Rr[3], Uu[3]; memcpy(Rr, E.R, 12); memcpy(Uu, E.U, 12);
            float bg[3] = {Rr[0] * 0.11f, Rr[1] * 0.11f, Rr[2] * 0.11f}, bu[3] = {Uu[0] * 0.11f, Uu[1] * 0.11f, Uu[2] * 0.11f};
            vrQuad(E.VP, c, bg, bu, 4, 0.02f, 0.06f, 0.08f, 0.85f, 0, 0, false);
            int n = g.modeCount();
            bool nrg = g.weapon() == 1;
            for (int i = 0; i < n; i++) {
                float an = i * 2 * VR_PI_F / n, x = sinf(an) * 0.07f, y = cosf(an) * 0.07f;
                float p[3]; for (int k = 0; k < 3; k++) p[k] = c[k] + Rr[k] * x + Uu[k] * y;
                bool sel = i == v.wheelSel, cur = i == g.modeIndex();
                vrDot(E, p, sel ? 0.028f : 0.02f, nrg ? 0.3f : 1.f, nrg ? 0.9f : 0.45f, nrg ? 1.f : 0.15f, sel ? 0.95f : cur ? 0.6f : 0.35f, false);
                vrText(a, E, vrModeName(a, nrg, i), c, Rr, Uu, x, y - 0.008f, 0.016f, 1, 1, 1, sel ? 1.f : 0.65f);
            }
        }
        if (v.quick) {   // быстрое меню
            // The pointer and pause panel live in tracking space. Do not
            // project them six metres away on the vehicle's chase boom.
            if(a.sb.active)vrEyeSetup(f.eye[e],f.fov[e],E);
            vrPanel(a, E, v.qPos, v.qR, v.qU, 0.27f, 0.27f, 0.95f);
            const bool en = a.menu.flags.lang != 0;
            std::string it[5] = {en ? "Resume" : "Продолжить", en ? "Recenter" : "Центрировать",
                                 v.smooth ? (en ? "Move: smooth" : "Ход: плавный") : (en ? "Move: teleport" : "Ход: телепорт"),
                                 v.snap ? (en ? "Turn: snap 30°" : "Поворот: 30°") : (en ? "Turn: smooth" : "Поворот: плавный"),
                                 en ? "Main menu" : "Главное меню"};
            vrText(a, E, en ? "PAUSE" : "ПАУЗА", v.qPos, v.qR, v.qU, 0, 0.19f, 0.035f, 0.75f, 0.95f, 1.f, 1.f);
            for (int i = 0; i < 5; i++) {
                float y = 0.13f - (i + 0.5f) * 0.075f;
                bool s = i == v.quickSel;
                if (s) { float c[3]; for (int k = 0; k < 3; k++) c[k] = v.qPos[k] + v.qU[k] * y; float ax[3] = {v.qR[0] * 0.22f, v.qR[1] * 0.22f, 0}, ay[3] = {0, 0, 0.033f}; vrQuad(E.VP, c, ax, ay, 1, 0.2f, 0.65f, 0.9f, 0.35f, 0, 0, false); }
                vrText(a, E, it[i], v.qPos, v.qR, v.qU, 0, y - 0.013f, 0.03f, s ? 1.f : 0.36f, s ? 1.f : 0.78f, 1.f, 1.f);
            }
            VrHW& P = v.h[v.pointHand];
            float x, y, hit[3];
            if (P.ok && vrRayPlane(P.ap, P.aF, v.qPos, v.qR, v.qU, x, y, hit)) { vrBeam(E, P.ap, hit, 0.004f, 0.4f, 0.85f, 1.f, 0.6f); vrDot(E, hit, 0.012f, 0.6f, 0.95f, 1.f, 0.9f, false); }
        }
        // затемнение: урон (красный), рывок/приземление/бег (края), телепорт и поворот (вспышка темноты)
        if (g.hurt > 0) vrVignette(0.25f, 0.6f, 0.02f, 0.01f, std::min(0.75f, g.hurt * 0.6f));
        if (v.vignette > 0.01f) vrVignette(0.55f - 0.25f * v.vignette, 0, 0, 0, std::min(1.f, v.vignette * 1.2f));
        if (v.fade > 0.01f) vrVignette(-1.f, 0, 0, 0, v.fade);
        if(a.sb.active){
            VrEye ui;vrEyeSetup(f.eye[e],f.fov[e],ui);
            if(a.sb.open&&vrSb.panel)vrSb.drawPanel(ui);
            else if(v.wheel && !v.quick)vrDrawSandboxWheel(a,ui);
            else if(!v.quick){
                auto& sb=a.sb;
                std::string label;
                if(a.time<sb.noticeTo)label=sb.notice;
                else if(sb.ride>=0)label=std::to_string(int(fabsf(sb.speed)*3.6f))+" км/ч     R3  /  Вид     X  /  Выйти";
                else if(sb.held>=0)label="X  /  Закрепить    Правый стик  /  Дальность и поворот";
                if(!label.empty()){
                    float center[3],right[3],up[3];
                    vrPos(f.head.p,center);vrDir(f.head,1,0,0,right);vrDir(f.head,0,1,0,up);
                    float forward[3];vrDir(f.head,0,0,-1,forward);vmad(center,forward,1.35f,center);
                    vrText(a,ui,label,center,right,up,0,-.39f,.033f,.5f,.95f,1,1);
                }
            }
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    a.fpsT += dt; a.fpsN++;
    if (a.fpsT > 2.f) {
        LOGI("vr fps %.1f, draws %d, tris %d, head %.1f %.1f %.1f, hold %d %d", a.fpsN / a.fpsT, drawn, tris, v.headW[0], v.headW[1], v.headW[2], v.hold[0], v.hold[1]);
        LOGI("%s", g.status.c_str());
        a.fpsT = 0; a.fpsN = 0;
    }
    vrEnd();
}

// меню-машина в 3D: голова сидит на камере машины, выбор — лучом контроллера и курком
static void vrMenuFrame(App& a) {
    if(!a.sb.active&&vrSb.post.program)vrSb.post.destroy();
    VrState& v = gVr; VrFrame& f = v.f;
    const float* cp = a.menu.viewPos(); const float* cf = a.menu.viewFwd();
    if (!v.menuInit) {
        v.yaw = 0; float hf[3]; vrDir(f.head, 0, 0, -1, hf);
        v.menuYaw = atan2f(cf[1], cf[0]) - atan2f(hf[1], hf[0]);
        memcpy(v.menuHead0, f.head.p, 12);
        v.menuInit = true;
    }
    v.yaw = v.menuYaw;
    float h0[3]; vrLocal(v.menuHead0, h0);
    for (int k = 0; k < 3; k++) v.origin[k] = cp[k] - h0[k];
    vrReadHands(0.f);
    for (int i = 0; i < 2; i++) if (v.h[i].trigP) v.pointHand = i;
    VrHW& P = v.h[v.pointHand];
    float hit[3] = {0, 0, 0}; int sel = -3;
    bool click = P.trigP || v.h[1].b1P;
    if (P.ok) sel = a.menu.pick(P.ap, P.aF, click, hit);
    if (v.h[1].b2P || v.h[0].menuP) a.menu.key(4);
    static int lastSel = -1;
    if (sel >= 0 && sel != lastSel) vrHaptic(v.pointHand, 0.15f, 0.02f);
    lastSel = sel;
    // руки в меню
    if (a.gameOk) {
        a.game.vr = true; a.game.vrReticle = -1; a.game.vrSwordShow = false; a.game.vrHudShow = false;
        for (int i = 0; i < 2; i++) {
            VrHW& H = v.h[i];
            float c[5] = {H.thumb ? 0.7f : 0.1f, i == v.pointHand ? 0.f : std::max(H.trig, H.idx ? 0.25f : 0.f), 0.85f, 0.85f, 0.85f};
            if (i != v.pointHand) { c[2] = c[3] = c[4] = H.sq; }
            vrSetHand(a, i, c);
        }
    }
    for (int e = 0; e < 2; e++) {
        VrEye E; vrEyeSetup(f.eye[e], f.fov[e], E);
        glBindFramebuffer(GL_FRAMEBUFFER, vrEyeFbo(e));
        a.menu.draw(f.w, f.h, E.VP, E.pos);
        if (a.gameOk) {
            memcpy(a.game.vrVPrel, E.VPrel, 64); memcpy(a.game.vrEyeP, E.pos, 12);
            float fog[3] = {0.14f, 0.16f, 0.16f};
            a.game.vrDraw(fog);
        }
        if (P.ok) {
            float end[3];   // -3 — меню не готово; иначе луч в плоскости окна
            if (sel != -3 && vdist(hit, P.ap) < 6.f) memcpy(end, hit, 12); else vmad(P.ap, P.aF, 3.f, end);
            vrBeam(E, P.ap, end, 0.003f, 0.4f, 0.85f, 1.f, 0.55f);
            vrDot(E, end, sel >= 0 ? 0.012f : 0.008f, 0.6f, 0.95f, 1.f, 0.9f, false);
        }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    vrEnd();
}
