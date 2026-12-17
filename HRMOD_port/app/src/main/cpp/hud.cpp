// HR Redux Mobile — интерфейс игры. Автор: dimobox
// Атлас: data/textures/animatix/output/menu_windows.hat — строки "<имя>.sprite ... 1 Sprite x y w h <текстура>",
// текстура _menu_windows_output.dds 4096x2048 (DXT5).
// hud_stats.aix (координаты 0..1 внутри квадрата панели, ось y вверх):
//   иконки x = 0.23: здоровье y = 0.72, щит y = 0.5, патроны/энергия y = 0.3; числа x = 0.55, три цифры.
//   цвета: здоровье 00FF00 (мало — FF0000), щит FFCE00, патроны FF0000, энергия 00FFFF.
// hud_bars.aix: каждая дуга — спрайт-кольцо hud_stats_bar (верхняя половина яркая), повёрнутый
//   на угол из кривой rotation и обрезанный многоугольником clipping. Значение 0..1 двигает угол.
#include "hud.h"
#include "menu.h"
#include <sstream>
#include "dds.h"
#include "level.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "game.h"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static const char* HVS = R"(#version 300 es
layout(location=0) in vec2 aPos;
uniform mat4 uMVP; uniform vec4 uRect, uUV; uniform vec2 uRot; uniform float uYSign;
out vec2 vUV;
void main(){
  vUV = uUV.xy + aPos * uUV.zw;
  vec2 l = vec2((aPos.x - 0.5) * uRect.z, (aPos.y - 0.5) * uRect.w * uYSign);
  l = vec2(l.x * uRot.x - l.y * uRot.y, l.x * uRot.y + l.y * uRot.x);
  gl_Position = uMVP * vec4(uRect.xy + l, 0.0, 1.0);
})";
static const char* HFS = R"(#version 300 es
precision mediump float;
in vec2 vUV; uniform sampler2D uTex; uniform vec4 uColor; out vec4 o;
void main(){ vec4 t = texture(uTex, vUV); o = vec4(t.rgb * uColor.rgb, t.a * uColor.a); })";
static const char* PVS = R"(#version 300 es
layout(location=0) in vec2 aPos; uniform mat4 uMVP;
void main(){ gl_Position = uMVP * vec4(aPos, 0.0, 1.0); })";
static const char* PFS = R"(#version 300 es
precision mediump float; out vec4 o; void main(){ o = vec4(1.0); })";

bool Hud::init(const Archives& A) {
    std::vector<uint8_t> d;
    if (!A.read("data/textures/animatix/output/menu_windows.hat", d)) { LOGI("hud: нет menu_windows.hat"); return false; }
    std::string s(d.begin(), d.end());
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size();
        std::string line = s.substr(i, e - i); i = e + 1;
        size_t dot = line.find(".sprite");
        size_t k = line.find(" Sprite ");
        if (dot == std::string::npos || k == std::string::npos) continue;
        Spr r;
        if (sscanf(line.c_str() + k + 8, "%f %f %f %f", &r.x, &r.y, &r.w, &r.h) == 4) spr[line.substr(0, dot)] = r;
    }
    std::vector<uint8_t> t; Image img;
    if (!A.read("data/textures/animatix/output/_menu_windows_output.dds", t) || !decodeDDS(t, img, 2048)) { LOGI("hud: нет атласа"); return false; }
    texScale = img.w / 4096.f; texW = (float)img.w; texH = (float)img.h;
    glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    prog = compileProgram(HVS, HFS);
    uMVP = glGetUniformLocation(prog, "uMVP"); uRect = glGetUniformLocation(prog, "uRect"); uUV = glGetUniformLocation(prog, "uUV");
    uRot = glGetUniformLocation(prog, "uRot"); uYSign = glGetUniformLocation(prog, "uYSign"); uColor = glGetUniformLocation(prog, "uColor");
    polyProg = compileProgram(PVS, PFS);
    uPolyMVP = glGetUniformLocation(polyProg, "uMVP");
    float q[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(q), q, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glGenVertexArrays(1, &polyVao); glBindVertexArray(polyVao);
    glGenBuffers(1, &polyVbo); glBindBuffer(GL_ARRAY_BUFFER, polyVbo);
    glBufferData(GL_ARRAY_BUFFER, 16 * 8, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glBindVertexArray(0);
    LOGI("hud: %zu sprites, atlas %dx%d", spr.size(), img.w, img.h);
    { std::string all; for (auto& kv : spr) if (kv.first.find("icon") != std::string::npos || kv.first.find("ammo") != std::string::npos) all += kv.first + " "; LOGI("hud icons: %s", all.c_str()); }
    return true;
}

void Hud::begin(const float* mvp, float ySign) {
    glUseProgram(prog); glBindVertexArray(vao);
    glUniformMatrix4fv(uMVP, 1, GL_FALSE, mvp);
    glUniform1f(uYSign, ySign);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, tex); curAt = 0;
}

void Hud::bindAt(int at) {
    if (at == curAt) return;
    glBindTexture(GL_TEXTURE_2D, at == 3 ? upgradeTex : at == 2 ? frameTex : at ? xtex : tex); curAt = at;
}

void Hud::sprite(const char* name, float cx, float cy, float h, float r, float g, float b, float a, float rot) {
    auto it = spr.find(name);
    if (it == spr.end()) return;
    const Spr& s = it->second;
    spriteRect(name, cx, cy, h * s.w / s.h, h, r, g, b, a, rot);
}

void Hud::spriteRect(const char* name, float cx, float cy, float w, float h, float r, float g, float b, float a, float rot,
                     float u0, float v0, float u1, float v1) {
    auto it = spr.find(name);
    if (it == spr.end()) return;
    const Spr& s = it->second;
    bindAt(s.at);
    float sc = s.at ? xScale : texScale, tw = s.at ? xW : texW, th = s.at ? xH : texH;
    if (s.at == 2) { sc = frameScale; tw = frameW; th = frameH; }
    if (s.at == 3) { sc = upgradeScale; tw = upgradeW; th = upgradeH; }
    glUniform4f(uRect, cx, cy, w, h);
    float ang = rot * 6.2831853f;
    glUniform2f(uRot, cosf(ang), sinf(ang));
    // полупиксельный отступ, чтобы не цеплять соседние спрайты атласа
    float px = 0.5f / tw, py = 0.5f / th;
    float x0 = s.x * sc / tw + px, y0 = s.y * sc / th + py, sw = s.w * sc / tw - 2 * px, sh = s.h * sc / th - 2 * py;
    glUniform4f(uUV, x0 + sw * u0, y0 + sh * v0, sw * (u1 - u0), sh * (v1 - v0));
    glUniform4f(uColor, r, g, b, a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void Hud::loadXray(const Archives& A, int lang) {
    story = {};
    previewHint = {};
    if (lang != upgradeLang || !upgradeTex) {
        if ((lang != 1 && loadAux(A, "upgrade_ru", 3)) || loadAux(A, "upgrade", 3)) {
            upgradeLang = lang;
            LOGI("hud: upgrade icons=%d/%d/%d ext=%d", has("upg_menu_icon_0"), has("upg_menu_icon_1"),
                 has("upg_menu_icon_2"), has("upg_menu_ext_0a"));
        }
    }
    if (lang != frameLang || !frameTex) {
        if ((lang != 1 && loadAux(A, "frame_ru", 2)) || loadAux(A, "frame", 2)) frameLang = lang;
    }
    if (lang != xLang || !xtex) {
        if ((lang != 1 && loadAux(A, "xray_ru", 1)) || loadAux(A, "xray", 1)) xLang = lang;
    }
}

bool Hud::loadAux(const Archives& A, const std::string& base, int slot) {
    std::vector<uint8_t> d;
    if (!A.read("data/textures/animatix/output/" + base + ".hat", d)) return false;
    std::vector<uint8_t> t; Image img;
    const int maxSize = slot == 3 && sizeof(void*) == 8 ? 2048 : 1024;
    if (!A.read("data/textures/animatix/output/_" + base + "_output.dds", t) || !decodeDDS(t, img, maxSize)) { LOGI("hud: нет атласа %s", base.c_str()); return false; }
    for (auto it = spr.begin(); it != spr.end();) { if (it->second.at == slot) it = spr.erase(it); else ++it; }
    std::string s(d.begin(), d.end());
    float full = 1024;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size();
        std::string line = s.substr(i, e - i); i = e + 1;
        size_t tx = line.find(" Texture ");
        if (tx != std::string::npos) { float fw, fh; if (sscanf(line.c_str() + tx + 9, "%f %f", &fw, &fh) == 2 && fw > 0) full = fw; continue; }
        size_t dot = line.find(".sprite"), k = line.find(" Sprite ");
        if (dot == std::string::npos || k == std::string::npos) continue;
        Spr r; r.at = slot;
        if (sscanf(line.c_str() + k + 8, "%f %f %f %f", &r.x, &r.y, &r.w, &r.h) == 4) spr[line.substr(0, dot)] = r;
    }
    GLuint& target = slot == 3 ? upgradeTex : slot == 2 ? frameTex : xtex;
    if (!target) glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    if (slot == 3) { upgradeScale = img.w / full; upgradeW = (float)img.w; upgradeH = (float)img.h; }
    else if (slot == 2) { frameScale = img.w / full; frameW = (float)img.w; frameH = (float)img.h; }
    else { xScale = img.w / full; xW = (float)img.w; xH = (float)img.h; }
    curAt = -1;
    LOGI("hud: atlas %s %dx%d", base.c_str(), img.w, img.h);
    return true;
}

#include "hud_story.inc"

// сканер M.E.U. (animatix/hud/xray.aix, xray_scan.aix, xray_scan2.aix): квадрат высотой с экран по центру, y вверх
void Hud::drawScan(int W, int H, const HudState& st, float time) {
    if (!xtex) return;
    float k = (float)H / W;
    float m[16] = {2 * k, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, -k, -1, 0, 1};
    begin(m, -1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    const float R = 0x19 / 255.f * 1.3f, G = 0xDD / 255.f * 1.3f, B = 0xF4 / 255.f * 1.3f;   // Root color FF19DDF4
    float t = st.scanT;
    auto in = [&](float st0) { return std::max(0.f, std::min(1.f, (t - st0) / 0.15f)); };   // появление частей по очереди
    float aAll = std::min(1.f, t / 0.1f);
    // круг и стрелки i1..i3 (у верха и внизу по бокам, остриём к центру)
    spriteRect("xray_circle", 0.5f, 0.5f, 0.5f * aspect("xray_circle"), 0.5f, R, G, B, 0.55f * aAll);
    {
        struct Ar { float x, y, rot; } ar[3] = {{0.5f, 0.745f, 0.f}, {0.7f, 0.361f, 0.66f}, {0.3f, 0.361f, 0.34f}};
        float ah = 0.07f, aw = ah * aspect("xray_arrow");
        for (auto& q : ar) {
            float an = q.rot * 6.2831853f, ux = -sinf(an), uy = cosf(an);   // anchor bottom: спрайт растёт «вверх» от точки
            spriteRect("xray_arrow", q.x + ux * ah * 0.5f, q.y + uy * ah * 0.5f, aw, ah, R, G, B, in(0.1f), q.rot);
        }
    }
    // имя типа врага сверху
    std::string nm = "xray_name_" + st.scanType;
    if (!has(nm.c_str())) nm = "xray_name_unidentified";
    float nh = 0.045f; spriteRect(nm.c_str(), 0.5f, 0.84f, nh * aspect(nm.c_str()), nh, R, G, B, in(0.1f));
    auto digits = [&](int v, float cx, float cy, float h, float step, float a) {
        char b[8]; snprintf(b, sizeof b, "%03d", std::max(0, std::min(999, v)));
        for (int i = 0; i < 3; i++) { char n[16]; snprintf(n, sizeof n, "xray_%c", b[i]); spriteRect(n, cx + (i - 1) * step, cy, h, h, R, G, B, a); }
    };
    // дистанция: подпись, рамка волны опасности, волна (кадр — случайное окно спрайта раз в 0.1 с), цифры
    { float w = 0.2f; spriteRect("xray_distance", 0.5f, 0.16f, w, w / aspect("xray_distance"), R, G, B, in(0.2f)); }
    { float w = 0.25f; spriteRect("xray_danger_background", 0.5f, 0.21f, w, w / aspect("xray_danger_background"), R, G, B, in(0.2f)); }
    {
        static const float WIN[10][2] = {{0, 0.5f}, {0.1f, 0.5f}, {0.2f, 0.7f}, {0.4f, 0.9f}, {0.5f, 1}, {1, 0.5f}, {0.9f, 0.4f}, {0.8f, 0.3f}, {0.7f, 0.2f}, {0.6f, 0.1f}};
        int f = ((int)(time * 10.f) * 7 + 3) % 10;
        char dn[24]; snprintf(dn, sizeof dn, "xray_danger_%d", std::max(1, std::min(3, st.scanDanger)));
        spriteRect(dn, 0.5f, 0.21f, 0.15f, 0.075f, R, G, B, in(0.25f), 0, WIN[f][0], 0, WIN[f][1], 1);
    }
    digits(st.scanDist, 0.5f, 0.106f, 0.1f, 0.048f, in(0.25f));
    // здоровье слева, защита справа
    { float h = 0.05f; spriteRect("xray_health", 0.14f, 0.293f, h * aspect("xray_health"), h, R, G, B, in(0.2f));
      spriteRect("xray_shield", 0.86f, 0.293f, h * aspect("xray_shield"), h, R, G, B, in(0.2f)); }
    digits(st.scanHp, 0.14f, 0.251f, 0.07f, 0.034f, in(0.25f));
    digits(st.scanShield, 0.862f, 0.251f, 0.07f, 0.034f, in(0.25f));
    // окошки скана: появляются с увеличением (scale 0 -> 1 за 0.17 доли от 10 с — здесь за 0.3 с)
    float sc = std::min(1.f, std::max(0.f, (t - 0.15f) / 0.3f)), bs = 0.2f * sc;
    if (sc > 0.01f) {
        auto L = [&](float bx, float by, float lx, float ly, float* o) { o[0] = bx + (lx - 0.5f) * bs; o[1] = by + (ly - 0.5f) * bs; };
        float p[2], scanA = fabsf(fmodf(time, 2.5f) / 1.25f - 1.f);   // alpha 1 -> 0 -> 1 за 2.5 с
        for (int side = 0; side < 2; side++) {
            float bx = side ? 0.86f : 0.14f, by = 0.41f;
            L(bx, by, 0.5f, 0.83f, p); spriteRect("xray_line", p[0], p[1], bs, bs * 0.05f, R, G, B, sc);
            L(bx, by, 0.5f, 0.04f, p); spriteRect("xray_line", p[0], p[1], bs, bs * 0.05f, R, G, B, sc);
            L(bx, by, 0.5f, 0.91f, p); spriteRect("xray_scan", p[0], p[1], bs * 0.72f, bs * 0.18f, R, G, B, scanA * sc);
        }
        // слева (xray_scan2): силуэт типа врага и «нюхач», перебегающий по точкам
        std::string sil = "xray_silhouette_" + st.scanType;
        if (!has(sil.c_str())) sil = "xray_silhouette_unidentified";
        { float h = bs * 0.9f, w = h * aspect(sil.c_str()); if (w > bs * 0.9f) { h *= bs * 0.9f / w; w = bs * 0.9f; }
          L(0.14f, 0.41f, 0.5f, 0.42f, p); spriteRect(sil.c_str(), p[0], p[1], w, h, R, G, B, 0.8f * sc); }
        {
            static const float PT[7][2] = {{0.25f, 0.34f}, {0.41f, 0.66f}, {0.6f, 0.54f}, {0.72f, 0.3f}, {0.45f, 0.35f}, {0.26f, 0.58f}, {0.49f, 0.54f}};
            float tt = fmodf(time, 14.f); int seg = (int)(tt / 2.f); float f = std::min(1.f, fmodf(tt, 2.f));   // 1 с переход, 1 с стоит
            const float* a0 = PT[seg % 7]; const float* a1 = PT[(seg + 1) % 7];
            float sx = a0[0] + (a1[0] - a0[0]) * f, sy = a0[1] + (a1[1] - a0[1]) * f;
            float rt = fmodf(time, 4.28f) / 4.28f, rot = rt < 0.75f ? rt / 0.75f * 0.2f : rt < 0.9f ? 0.2f + (rt - 0.75f) / 0.15f * 0.77f : 0.97f + (rt - 0.9f) * 0.3f;
            float ss = (rt > 0.75f && rt < 0.9f) ? 0.64f : 0.85f;
            L(0.14f, 0.41f, sx, sy, p); spriteRect("xray_sniffer", p[0], p[1], bs * 0.2f * ss, bs * 0.2f * ss, 0, 1.3f, 1.3f, sc, rot);
        }
        // справа (xray_scan): бегущие столбцы цифр в окне и стрелки по краям
        {
            float cxp = 0.86f, cyp = 0.41f + (0.43f - 0.5f) * bs, nb = bs * 0.7f;
            int x0 = (int)(W * 0.5f + (cxp - nb * 0.5f - 0.5f) * H), y0 = (int)((cyp - nb * 0.5f) * H);
            glEnable(GL_SCISSOR_TEST); glScissor(x0, y0, (int)(nb * H) + 1, (int)(nb * H) + 1);
            float f = fmodf(time, 10.f) / 10.f, cw = nb * 0.5f;
            for (int c = 0; c < 2; c++) {
                float dir = c ? -1.f : 1.f, x = cxp + (c ? 0.25f : -0.25f) * nb;
                for (int j = -1; j <= 1; j++) {
                    float y = cyp + (j + f * dir) * nb;
                    spriteRect("xray_copy", x, y, cw, nb, R, G, B, 0.7f * sc);
                }
            }
            glDisable(GL_SCISSOR_TEST);
            static const float LY[9] = {0.18f, 0.57f, 0.3f, 0.69f, 0.44f, 0.76f, 0.36f, 0.62f, 0.18f};
            static const float RY[7] = {0.75f, 0.37f, 0.65f, 0.16f, 0.5f, 0.31f, 0.75f};
            float tl = fmodf(time, 10.f) / 10.f;
            auto curve = [&](const float* v, int n) { float x = tl * (n - 1); int i = std::min(n - 2, (int)x); float u = x - i; return v[i] + (v[i + 1] - v[i]) * u; };
            float aw = bs * 0.2f, ah = bs * 0.1f;
            L(cxp, 0.41f, 0.f, curve(LY, 9), p); spriteRect("xray_arrow_horizontal", p[0] + aw * 0.5f, p[1], aw, ah, R, G, B, sc);
            L(cxp, 0.41f, 1.f, curve(RY, 7), p); spriteRect("xray_arrow_horizontal", p[0] - aw * 0.5f, p[1], aw, ah, R, G, B, sc, 0, 1, 0, 0, 1);
        }
    }
}

void Hud::number(int v, int digits, float cx, float cy, float h, float r, float g, float b, float a) {
    v = std::max(0, v);
    char buf[16]; snprintf(buf, sizeof buf, "%0*d", digits, std::min(v, (int)pow(10, digits) - 1));
    float step = h * 0.42f;
    for (int i = 0; i < digits; i++) {
        char name[16]; snprintf(name, sizeof name, "hud_font_%c", buf[i]);
        sprite(name, cx + (i - (digits - 1) * 0.5f) * step, cy, h, r, g, b, a);
    }
}

void Hud::panelSprite(const float* mvp, const char* name, float cx, float cy, float h, float r, float g, float b, float a, float w) {
    if (!tex) return;
    auto it = spr.find(name);
    if (it == spr.end()) return;
    begin(mvp, -1);
    if (w <= 0) { sprite(name, cx, cy, h, r, g, b, a); return; }
    spriteRect(name, cx, cy, w, h, r, g, b, a);
}

void Hud::quadTex(const float* mvp, GLuint t, float r, float g, float b, float a) {
    if (!prog || !t) return;
    begin(mvp, -1);
    glBindTexture(GL_TEXTURE_2D, t); curAt = -1;
    glUniform4f(uRect, 0.5f, 0.5f, 1.f, 1.f);
    glUniform2f(uRot, 1, 0);
    glUniform4f(uUV, 0, 0, 1, 1);
    glUniform4f(uColor, r, g, b, a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void Hud::drawScreen(int W, int H, const HudState& st, float time) {
    if (!tex) return;
    glDisable(GL_DEPTH_TEST); glEnable(GL_BLEND);
    // пиксели экрана (y вниз) -> clip
    float m[16] = {2.f / W, 0, 0, 0, 0, -2.f / H, 0, 0, 0, 0, 1, 0, -1, 1, 0, 1};
    begin(m, 1);
    // прицел режима: animatix/hud/crosshair_weapon_<kin|el>_<режим>.aix (спрайты атласа уже цветные: CLN красные, NRG голубые)
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);   // светящийся, как в игре
    const float cx = W * 0.5f, cy = H * 0.5f, I = 1.5f;
    int md = std::max(0, std::min(4, st.weaponIcon));
    float rl = std::max(0.f, std::min(1.f, st.reload));
    // при переключении режима прицел проявляется (BlendInTime 0.1 — здесь заметнее, вместе с подписью на кольце)
    float fade = st.modeShow > 1.7f ? std::max(0.f, (2.f - st.modeShow) / 0.3f) : 1.f;
    auto S = [&](const char* n, float h, float a, float rot = 0) { if (has(n)) sprite(n, cx, cy, H * h, I, I, I, a * fade, rot); };
    float ch = 0.1f;
    if (!st.energyWeapon) {
        switch (md) {
        case 0: ch = 0.1f; S("crosshair_assault_rifle", ch, 1); break;
        case 1: ch = 0.12f; S("crosshair_shotgun", ch, 1); S("crosshair_shotgun_indicator", ch, rl < 1 ? 0.35f + 0.65f * rl : 1); break;
        case 2: ch = 0.17f; S("crosshair_grenade_lauccher", ch, 1); S("crosshair_grenade_lauccher_reticle", ch, 1); break;
        case 3: ch = 0.15f; S("crosshair_recoilless_rifle_indicator", ch, 0.3f + 0.7f * rl); S("crosshair_recoilless_rifle", ch, 1); break;
        default: ch = 0.13f; S("crosshair_special_purpose_weapon_reticle", ch, 1); S("crosshair_special_purpose_weapon", ch, 1); break;
        }
    } else {
        switch (md) {
        case 0: ch = 0.12f; S("crosshair2_plasma_basic", ch, 1); break;
        case 1: ch = 0.12f; S("crosshair2_spawarka_basic", ch, 1); S("crosshair2_spawarka_rotor", ch, 0.8f); break;   // base_anim в оригинале не запускается: ротор стоит
        case 2: ch = 0.25f; S("crosshair2_grenade_launcher_basic", ch, 1); break;
        case 3: ch = 0.13f; S("crosshair2_railgun_basic", ch, 1);
                S("crosshair2_railgun_charge_bar_primary", ch, rl >= 1 ? 1.f : 0.2f + 0.5f * rl);
                if (rl >= 1) S("crosshair2_railgun_charge_bar_secondary_glow", ch, 0.6f + 0.4f * sinf(time * 6.f)); break;
        default:   // x-ray: radar — зелёная полоса обходит прицел по кругу, оборот за 1 с (rotation 0..1), alpha 0.3
                ch = 0.15f; S("crosshair2_perelka_radar", ch, 0.45f, fmodf(time, 1.f)); S("crosshair2_perelka_basic2", ch, 1); break;
        }
    }
    if (st.scan && st.energyWeapon && md == 4) {
        drawScan(W, H, st, time);
        begin(m, 1);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    }
    if (st.hitMark > 0) {   // попадание: вспышка прицела
        const char* hn = st.energyWeapon ? (md == 0 ? "crosshair2_plasma_basic" : md == 1 ? "crosshair2_spawarka_basic" : md == 2 ? "crosshair2_grenade_launcher_basic" : md == 3 ? "crosshair2_railgun_basic" : "crosshair2_perelka_basic2")
                                         : (md == 0 ? "crosshair_assault_rifle" : md == 1 ? "crosshair_shotgun" : md == 2 ? "crosshair_grenade_lauccher" : md == 3 ? "crosshair_recoilless_rifle" : "crosshair_special_purpose_weapon");
        if (has(hn)) sprite(hn, cx, cy, H * ch * 1.12f, 1.0f, 0.5f, 0.3f, std::min(1.f, st.hitMark * 8));
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

// дуга: многоугольник обрезки пишется в свой бит трафарета, затем кольцо рисуется только внутри него
void Hud::bar(int bit, const float* poly, int n, float cx, float cy, float h, float rot, float r, float g, float b, float a, const float* mvp) {
    glUseProgram(polyProg); glBindVertexArray(polyVao);
    glUniformMatrix4fv(uPolyMVP, 1, GL_FALSE, mvp);
    glBindBuffer(GL_ARRAY_BUFFER, polyVbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, n * 8, poly);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glStencilMask(bit);
    glStencilFunc(GL_ALWAYS, 0, bit);
    glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);   // чёт-нечет: работает и для невыпуклых контуров
    glDrawArrays(GL_TRIANGLE_FAN, 0, n);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, bit, bit);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    begin(mvp, -1);
    sprite("hud_stats_bar", cx, cy, h, r, g, b, a, rot);
}

// кривая rotation проходится от полной дуги (x = 0) к пустой (x = 1): ForceStartComplex(-(1 - доля))
static float lerp(float a, float b, float v) { float t = 1 - std::max(0.f, std::min(1.f, v)); return a + (b - a) * t; }

void Hud::drawPanels(const float* bars, const float* stats, const HudState& st, float time) {
    if (!tex) return;
    glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glEnable(GL_BLEND);
    float hp = std::max(0.f, st.health) / std::max(1.f, st.healthMax);

    if (bars) {
        // ---- hud_bars.aix ----
        glEnable(GL_STENCIL_TEST);
        glStencilMask(0xFF); glClearStencil(0); glClear(GL_STENCIL_BUFFER_BIT);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        const float I = 2.2f;   // intensity_power: дуги светятся
        static const float pHp[] = {0.38f, 0.92f, 0.397f, 0.84f, 0.66f, 0.67f, 0.865f, 0.531f, 0.972f, 0.558f, 0.85f, 0.785f, 0.62f, 0.95f};
        static const float pSp[] = {0.423f, 0.84f, 0.432f, 0.743f, 0.777f, 0.465f, 0.905f, 0.482f, 0.74f, 0.78f};
        static const float pRun[] = {0.6f, 0.75f, 0.56f, 0.73f, 0.78f, 0.45f, 0.82f, 0.46f, 0.79f, 0.56f, 0.75f, 0.64f, 0.68f, 0.71f};
        static const float pEp[] = {0.32f, 0.134f, 0.26f, 0.024f, 0.59f, 0.05f, 0.848f, 0.206f, 0.75f, 0.264f, 0.523f, 0.204f};
        static const float pXp[] = {0.082f, 0.604f, 0.11f, 0.33f, 0.159f, 0.341f, 0.21f, 0.51f, 0.2615f, 0.6804f, 0.2139f, 0.7316f};
        // здоровье: цвет по (1 - hp): 0..0.25 — 0C7812, до 0.7 — середина, дальше — A50606
        float cp = 1 - hp, hr, hg, hb;
        if (cp < 0.25f) { hr = 0x0C / 255.f; hg = 0x78 / 255.f; hb = 0x12 / 255.f; }
        else if (cp < 0.7f) { hr = (0x0C + 0xA5) / 510.f; hg = (0x78 + 0x06) / 510.f; hb = (0x12 + 0x06) / 510.f; }
        else { hr = 0xA5 / 255.f; hg = 0x06 / 255.f; hb = 0x06 / 255.f; }
        float pulse = hp <= 0.3f ? 0.7f + 0.3f * sinf(time * 10) : 1.f;
        bar(1, pHp, 7, 0.47f, 0.43f, 0.99f, lerp(0.041f, 0.285f, hp), hr * I, hg * I, hb * I, 0.5f * pulse, bars);
        bar(2, pSp, 5, 0.486f, 0.445f, 0.73f, lerp(0.015f, 0.28f, st.shield / std::max(1.f, st.shieldMax)), 1 * I, 0x64 / 255.f * I, 0, 0.75f, bars);
        bar(4, pRun, 7, 0.49f, 0.442f, 0.67f, lerp(0.01f, 0.21f, st.sprint), 0, 0x24 / 255.f * I, 1 * I, 0.75f, bars);
        if (st.energyWeapon) bar(8, pEp, 6, 0.473f, 0.427f, 0.75f, lerp(0.412f, 0.17f, st.energy), 0, I, I, 0.5f, bars);
        else bar(8, pEp, 6, 0.473f, 0.427f, 0.75f, lerp(0.412f, 0.17f, st.energy), 0xDF / 255.f * I, 0x21 / 255.f * I, 0x21 / 255.f * I, 0.5f, bars);
        bar(16, pXp, 6, 0.482f, 0.43f, 0.75f, lerp(0.375f, 0.545f, st.xp), I, 0x46 / 255.f * I, 0, 0.5f, bars);
        glDisable(GL_STENCIL_TEST);
        glStencilMask(0xFF);
        // значок оружия и шарик опыта
        begin(bars, -1);
        char icon[32];
        snprintf(icon, sizeof icon, st.energyWeapon ? "hud_weapon_el_icon_%d" : "hud_weapon_kin_icon_%d", st.weaponIcon);
        if (st.katana) {}
        else if (st.energyWeapon) sprite(icon, 0.145f, 0.18f, 0.13f, 0, 1.5f, 1.5f, 0.6f);
        else sprite(icon, 0.145f, 0.18f, 0.13f, 1.5f, 0, 0, 0.6f);
        sprite("hud_xp_ball", 0.278f, 0.72f, 0.1f, 1.5f, 0x46 / 255.f * 1.5f, 0, 0.15f + 0.5f * st.xp, 0.87f);
    }

    if (stats) {
        // ---- hud_stats.aix: два прохода — мягкое свечение и чёткий слой ----
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        begin(stats, -1);
        float r = hp <= 0.3f ? 1.f : hp <= 0.7f ? 0.6f : 0.f, g = hp <= 0.3f ? 0.f : hp <= 0.7f ? 0.8f : 1.f;
        float pulse = hp <= 0.3f ? 0.6f + 0.4f * sinf(time * 10) : 1.f;
        // как на скриншотах оригинала: две крупные строки в центре кольца — здоровье и броня
        // (ammo1 в hud_stats.aix по умолчанию скрыт — расход энергии виден по полосе)
        // как на скриншотах оригинала: три строки — здоровье (зелёное), броня (жёлтая), боезапас (красный CLN / голубой NRG)
        float ih = 0.15f, nh = 0.235f;
        float ar = st.energyWeapon ? 0.f : 1.f, ag = st.energyWeapon ? 0.85f : 0.13f, ab = st.energyWeapon ? 1.f : 0.13f;
        const char* aicon = st.energyWeapon && has("hud_icon_energy") ? "hud_icon_energy" : has("hud_icon_ammo") ? "hud_icon_ammo" : nullptr;
        char wic[32];
        snprintf(wic, sizeof wic, st.energyWeapon ? "hud_weapon_el_icon_%d" : "hud_weapon_kin_icon_%d", st.weaponIcon);
        for (int glow = 0; glow < 2; glow++) {
            float k = glow == 0 ? 1.3f : 1.f, al = glow == 0 ? 0.25f : 0.95f;
            sprite("hud_icon_health", 0.23f, 0.72f, ih * k, r, g, 0, al * pulse);
            number((int)(st.health + 0.9999f), 3, 0.55f, 0.71f, nh * k, r, g, 0, al * pulse);
            sprite("hud_icon_shield", 0.23f, 0.5f, ih * k, 1, 0.81f, 0, al);
            number((int)(st.shield + 0.9999f), 3, 0.55f, 0.5f, nh * k, 1, 0.81f, 0, al);
            if (!st.katana) sprite(aicon ? aicon : wic, 0.23f, 0.3f, ih * k * (aicon ? 1.f : 1.2f), ar, ag, ab, al);
            if (!st.katana) number(std::max(0, st.ammo), 3, 0.55f, 0.29f, nh * k, ar, ag, ab, al);
        }
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glBindVertexArray(0);
    glEnable(GL_DEPTH_TEST);
}

void Hud::destroy() {
    if (upgradeTex) glDeleteTextures(1, &upgradeTex);
    upgradeTex = 0;
    upgradeLang = -1;
    if (frameTex) glDeleteTextures(1, &frameTex);
    if (xtex) glDeleteTextures(1, &xtex);
    xtex = frameTex = 0;
    frameLang = xLang = curAt = -1;
    spr.clear();
    story = {};
    if (tex) glDeleteTextures(1, &tex);
    if (prog) glDeleteProgram(prog);
    if (polyProg) glDeleteProgram(polyProg);
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    if (polyVbo) glDeleteBuffers(1, &polyVbo);
    if (polyVao) glDeleteVertexArrays(1, &polyVao);
    tex = prog = polyProg = vbo = vao = polyVbo = polyVao = 0;
}
