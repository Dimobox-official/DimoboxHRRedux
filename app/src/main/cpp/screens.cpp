// HR Redux Mobile — экраны кнопок и рекламные голо-экраны (animatix). Автор: dimobox
#include "screens.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "dds.h"
#include "level.h"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static const char* SVS = R"(#version 300 es
layout(location=0) in vec2 aPos;
uniform mat4 uMVP; uniform vec3 uC, uAx, uAy; uniform vec4 uUV;
out vec2 vUV; out vec3 vW;
void main(){
  vUV = vec2(uUV.x + aPos.x * uUV.z, uUV.y + (1.0 - aPos.y) * uUV.w);
  vW = uC + (aPos.x - 0.5) * uAx + (aPos.y - 0.5) * uAy;
  gl_Position = uMVP * vec4(vW, 1.0);
})";
// uClipX/uClipY — полные оси рамки экрана (обрезка содержимого рекламы по сетке); нулевые — без обрезки
static const char* SFS = R"(#version 300 es
precision mediump float;
in vec2 vUV; in highp vec3 vW; uniform sampler2D uTex; uniform vec4 uCol; uniform vec2 uAd; uniform highp vec3 uClipC, uClipX, uClipY; out vec4 o;
void main(){
  highp float lx = dot(uClipX, uClipX);
  if (lx > 0.0) {
    highp vec3 d = vW - uClipC;
    if (abs(dot(d, uClipX) / lx) > 0.5 || abs(dot(d, uClipY) / dot(uClipY, uClipY)) > 0.5) discard;
  }
  if (uAd.x >= 0.0) {
    vec2 p = vUV;
    float frame = step(0.474, max(abs(p.x - 0.5), abs(p.y - 0.5)));
    vec2 q = p - vec2(0.26, 0.5);
    float ring = 1.0 - smoothstep(0.008, 0.026, abs(length(q * vec2(1.7, 1.0)) - 0.20));
    float sweep = 0.18 + 0.82 * smoothstep(-0.2, 0.9, sin(atan(q.y, q.x) - uAd.x * 2.0));
    float rows = step(0.77, fract(p.y * 8.0)) * step(0.53, p.x) * step(p.x, 0.88 - 0.08 * sin(floor(p.y * 8.0) * 2.0));
    float scan = 0.65 + 0.35 * sin(p.y * 290.0 + uAd.x * 11.0);
    float light = max(max(frame * 0.45, ring * sweep), rows * 0.64);
    vec3 tint = mix(vec3(0.16, 0.73, 1.0), vec3(1.0, 0.65, 0.29), uAd.y);
    o = vec4(tint, uCol.a * (0.03 + 0.63 * light) * scan);
    return;
  }
  vec4 t = texture(uTex, vUV); o = vec4(t.rgb * uCol.rgb, t.a * uCol.a);
})";

float AixCurve::at(float u) const {
    if (y.empty()) return 0;
    float v;
    if (y.size() == 1) v = y[0];
    else if (byTime) {
        if (u <= x[0]) v = y[0];
        else if (u >= x.back()) v = y.back();
        else {
            size_t i = 1; while (i < x.size() && x[i] < u) i++;
            float d = x[i] - x[i - 1], f = d > 1e-6f ? (u - x[i - 1]) / d : 1.f;
            v = y[i - 1] + (y[i] - y[i - 1]) * f;
        }
    } else {
        float p = std::max(0.f, std::min(1.f, u)) * (y.size() - 1); size_t i = std::min((size_t)p, y.size() - 2);
        v = y[i] + (y[i + 1] - y[i]) * (p - i);
    }
    return byTime ? ymin + v * (ymax - ymin) : v;
}
float AixCurve::atX(float u) const {
    if (x.empty()) return 0.5f;
    if (x.size() == 1 || byTime) return x[0];
    float p = std::max(0.f, std::min(1.f, u)) * (x.size() - 1); size_t i = std::min((size_t)p, x.size() - 2);
    return x[i] + (x[i + 1] - x[i]) * (p - i);
}

static std::string attr(const std::string& tag, const char* k) {
    std::string key = std::string(" ") + k + "=\"";
    size_t p = tag.find(key);
    if (p == std::string::npos) return "";
    p += key.size();
    size_t e = tag.find('"', p);
    return e == std::string::npos ? "" : tag.substr(p, e - p);
}
static bool pair2(const std::string& s, float& a, float& b) { return sscanf(s.c_str(), "(%f,%f)", &a, &b) == 2; }
static std::string lowerS(std::string s) { for (char& c : s) { c = (char)tolower((unsigned char)c); if (c == '\\') c = '/'; } return s; }
static uint32_t hmix(uint32_t a, uint32_t b) { uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u + (a << 6) + (a >> 2)); h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; return h; }
static uint32_t hstr(const std::string& s) { uint32_t h = 2166136261u; for (char c : s) h = (h ^ (uint8_t)c) * 16777619u; return h; }

// атлас animatix: <имя>.hat (строки "x.sprite ... Sprite x y w h", "Texture w h") и _<имя>_output.dds
int Screens::loadAtlas(const std::string& hatIn) {
    std::string hat = lowerS(hatIn);
    size_t sl = hat.find_last_of('/'); if (sl != std::string::npos) hat = hat.substr(sl + 1);
    if (hat.size() > 4 && hat.compare(hat.size() - 4, 4, ".hat") == 0) hat = hat.substr(0, hat.size() - 4);
    for (size_t i = 0; i < atl.size(); i++) if (atl[i].name == hat) return (int)i;
    if ((hat == "button" || hat == "button_ru") && !atl.empty()) return 0;   // кнопки — атлас языка (0)
    if (!arch) return 0;
    std::vector<uint8_t> d;
    if (!arch->read("data/textures/animatix/output/" + hat + ".hat", d)) { LOGI("screens: нет атласа %s", hat.c_str()); return 0; }
    Atlas a; a.name = hat;
    std::string s(d.begin(), d.end());
    for (size_t i = 0; i < s.size();) {
        size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size();
        std::string line = s.substr(i, e - i); i = e + 1;
        size_t k = line.find(" Texture ");
        if (k != std::string::npos) { sscanf(line.c_str() + k + 9, "%f %f", &a.tw, &a.th); continue; }
        size_t dot = line.find(".sprite"); k = line.find(" Sprite ");
        if (dot == std::string::npos || k == std::string::npos) continue;
        Spr r;
        if (sscanf(line.c_str() + k + 8, "%f %f %f %f", &r.x, &r.y, &r.w, &r.h) == 4) a.spr[line.substr(0, dot)] = r;
    }
    std::vector<uint8_t> t; Image img;
    if (!arch->read("data/textures/animatix/output/_" + hat + "_output.dds", t) || !decodeDDS(t, img, 2048)) { LOGI("screens: нет текстуры атласа %s", hat.c_str()); return 0; }
    // координаты спрайтов — в долях исходного размера атласа
    for (auto& kv : a.spr) { kv.second.x /= a.tw; kv.second.y /= a.th; kv.second.w /= a.tw; kv.second.h /= a.th; }
    glGenTextures(1, &a.tex); glBindTexture(GL_TEXTURE_2D, a.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    LOGI("screens: атлас %s — %zu спрайтов", hat.c_str(), a.spr.size());
    atl.push_back(std::move(a));
    boundAtlas = -1;
    return (int)atl.size() - 1;
}

bool Screens::parse(const Archives& A, const std::string& fileIn, AixObj& root, int depth, const std::string& forceStart, int atlas) {
    std::string file = lowerS(fileIn);
    if (file.size() < 4 || file.compare(file.size() - 4, 4, ".aix") != 0) file += ".aix";
    std::string key = file + "|" + forceStart + "|" + std::to_string(atlas);
    auto ci = fileCache.find(key);
    if (ci != fileCache.end()) { root = ci->second; return true; }
    std::vector<uint8_t> d;
    if (file.rfind("data/animatix/", 0) == 0) file.erase(0, 14);
    else if (file.rfind("animatix/", 0) == 0) file.erase(0, 9);
    if (depth > 6 || !A.read("data/animatix/" + file, d)) { if (depth <= 6) LOGI("screens: нет %s", file.c_str()); return false; }
    std::string s(d.begin(), d.end());
    AixCurve* cur = nullptr;
    bool rootSet = false;
    struct Frame { AixObj obj; int order; std::vector<std::pair<int, AixObj>> kids; };
    std::vector<Frame> fs;
    size_t i = 0;
    while ((i = s.find('<', i)) != std::string::npos) {
        size_t e = s.find('>', i); if (e == std::string::npos) break;
        std::string tag = s.substr(i, e - i + 1);
        i = e + 1;
        bool selfClose = tag.size() > 2 && tag[tag.size() - 2] == '/';
        if (tag.rfind("<object", 0) == 0) {
            Frame f; AixObj& o = f.obj;
            std::string v;
            if (fs.empty() && !(v = attr(tag, "atlas")).empty()) atlas = loadAtlas(v);   // свой атлас у сцены
            o.atlas = atlas;
            o.id = attr(tag, "id"); o.sprite = attr(tag, "sprite");
            {   // спрайт бывает путём к исходнику (animatix\holo\x.dds): в атласе он по имени без папки и расширения
                std::string& q = o.sprite; size_t sl = q.find_last_of("\\/"); if (sl != std::string::npos) q = q.substr(sl + 1);
                size_t dt = q.rfind('.'); if (dt != std::string::npos) q = q.substr(0, dt);
            }
            if (!(v = attr(tag, "timeline_start")).empty()) o.start = (float)atof(v.c_str());
            if (!(v = attr(tag, "timeline_length")).empty()) o.len = (float)atof(v.c_str());
            o.loop = attr(tag, "timeline_loop") == "1"; o.kfv = attr(tag, "timeline_keep_final_visible") == "1";
            o.vbs = attr(tag, "timeline_visible_before_start") == "1";
            o.randStart = attr(tag, "timeline_loop_start_random") == "1";
            o.visible = attr(tag, "visible") != "0"; o.render = attr(tag, "sprite_render") != "0";
            v=attr(tag,"sprite_keep_aspect");
            o.keepAspect = v=="1" || v=="y" || v=="x";
            pair2(attr(tag, "base_size"), o.bw, o.bh);
            if (!(v = attr(tag, "color[0]")).empty()) o.col0 = o.col1 = (uint32_t)strtoul(v.c_str(), nullptr, 16);
            if (!(v = attr(tag, "color[1]")).empty()) o.col1 = (uint32_t)strtoul(v.c_str(), nullptr, 16);
            v = attr(tag, "anchor_horizontal"); o.ah = v == "left" ? -1 : v == "right" ? 1 : 0;
            v = attr(tag, "anchor_vertical"); o.av = v == "bottom" ? -1 : v == "top" ? 1 : 0;
            o.sprPool = atoi(attr(tag, "sprite_random_pool").c_str()); o.sprRepeat = attr(tag, "sprite_random_repeat") == "1";
            o.fromParent = attr(tag, "sprite_from_parent") == "1";
            if (!(v = attr(tag, "intensity_power")).empty()) o.inten = (float)atof(v.c_str());
            f.order = atoi(attr(tag, "order").c_str());
            std::string ext = attr(tag, "external_animatix");
            if (!ext.empty()) {
                ext = lowerS(ext);
                std::string fsn = attr(tag, "external_animatix_force_start");
                AixObj sub;
                if (parse(A, ext, sub, depth + 1, fsn, atlas)) o.kids = sub.kids;
                int pool = atoi(attr(tag, "external_animatix_random_pool").c_str());
                o.extRepeat = attr(tag, "external_animatix_random_repeat") == "1";
                if (pool > 1) {   // варианты: имя.aix, имя_1.aix .. имя_{N-1}.aix
                    std::string base = ext.size() > 4 && ext.compare(ext.size() - 4, 4, ".aix") == 0 ? ext.substr(0, ext.size() - 4) : ext;
                    o.extPool.push_back(o.kids);
                    for (int k = 1; k < pool; k++) {
                        AixObj s2;
                        if (parse(A, base + "_" + std::to_string(k) + ".aix", s2, depth + 1, fsn, atlas)) o.extPool.push_back(s2.kids);
                    }
                    if (o.extPool.size() < 2) o.extPool.clear();
                }
            }
            fs.push_back(std::move(f));
            cur = nullptr;
            if (selfClose) goto closeObj;
            continue;
        }
        if (tag.rfind("</object", 0) == 0) {
        closeObj:
            if (fs.empty()) continue;
            {
                Frame f = std::move(fs.back()); fs.pop_back();
                std::sort(f.kids.begin(), f.kids.end(), [](const std::pair<int, AixObj>& a, const std::pair<int, AixObj>& b) { return a.first > b.first; });
                for (auto& k : f.kids) f.obj.kids.push_back(std::move(k.second));
                if (!forceStart.empty() && f.obj.id == forceStart) f.obj.visible = true;
                if (fs.empty()) { root = std::move(f.obj); rootSet = true; }
                else fs.back().kids.push_back({f.order, std::move(f.obj)});
            }
            cur = nullptr;
            continue;
        }
        if (tag.rfind("<curve", 0) == 0 && !fs.empty()) {
            AixCurve c; c.byTime = attr(tag, "use_x_as_time") == "1";
            std::string v;
            if (!(v = attr(tag, "value_y_min")).empty()) c.ymin = (float)atof(v.c_str());
            if (!(v = attr(tag, "value_y_max")).empty()) c.ymax = (float)atof(v.c_str());
            std::string id = attr(tag, "id");
            fs.back().obj.curves[id] = c;
            cur = &fs.back().obj.curves[id];
            continue;
        }
        if (tag.rfind("<node", 0) == 0 && cur) {
            float a, b;
            if (pair2(attr(tag, "position"), a, b)) { cur->x.push_back(a); cur->y.push_back(b); }
        }
    }
    if (rootSet) fileCache[key] = root;
    return rootSet;
}

bool Screens::init(const Archives& A, int lang) {
    arch = &A;
    int a0 = loadAtlas(lang ? "button" : "button_ru");
    if (atl.empty()) a0 = loadAtlas("button");
    if (atl.empty()) return false;
    if (atl[a0].name != "button" && atl[a0].name != "button_ru") return false;
    prog = compileProgram(SVS, SFS);
    uMVP = glGetUniformLocation(prog, "uMVP"); uC = glGetUniformLocation(prog, "uC"); uAx = glGetUniformLocation(prog, "uAx");
    uAy = glGetUniformLocation(prog, "uAy"); uUV = glGetUniformLocation(prog, "uUV"); uCol = glGetUniformLocation(prog, "uCol");
    uAd = glGetUniformLocation(prog, "uAd");
    uClipC = glGetUniformLocation(prog, "uClipC"); uClipX = glGetUniformLocation(prog, "uClipX"); uClipY = glGetUniformLocation(prog, "uClipY");
    float q[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(q), q, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glBindVertexArray(0);
    const char* files[4] = {"env/button_no_power.aix", "env/button_enabled.aix", "env/button_disabled.aix", "env/button_locked.aix"};
    int ok = 0;
    for (int k = 0; k < 4; k++) ok += parse(A, files[k], scene[k], 0, k == 1 ? "_button_activate" : "", 0);
    LOGI("screens: %zu спрайтов, сцен %d", atl[0].spr.size(), ok);
    return true;
}

int Screens::holoScene(const std::string& nameIn) {
    std::string n = lowerS(nameIn);
    if (n.empty()) return -1;
    auto it = holoIdx.find(n);
    if (it != holoIdx.end()) return it->second;
    int r = -1;
    AixObj root;
    if (arch && prog) {
        // имя сцены: "holo\holo1x2_rand.aix" от data/animatix; у рекламы без папки — ещё dlc_1/
        auto hasArt = [&](const auto& inspect, const AixObj& node, const std::string& inherited) -> bool {
            const std::string& sprite = node.fromParent ? inherited : node.sprite;
            if (node.render && !sprite.empty() && node.atlas >= 0 && node.atlas < (int)atl.size()) {
                const auto& sprites = atl[node.atlas].spr;
                if (sprites.count(sprite)) return true;
                for (int i = 1; i < node.sprPool; ++i)
                    if (sprites.count(sprite + "_" + std::to_string(i))) return true;
            }
            for (const auto& child : node.kids) if (inspect(inspect, child, sprite)) return true;
            for (const auto& variant : node.extPool)
                for (const auto& child : variant) if (inspect(inspect, child, sprite)) return true;
            return false;
        };
        if ((parse(*arch, n, root, 0, "", 0) || parse(*arch, "dlc_1/" + n, root, 0, "", 0)) &&
            hasArt(hasArt, root, "")) {
            holos.push_back(std::move(root));
            r = (int)holos.size() - 1;
        }
    }
    holoIdx[n] = r;
    LOGI("screens: голо-сцена %s -> %d", n.c_str(), r);
    return r;
}

static void argb(uint32_t c, float* o) { o[3] = ((c >> 24) & 255) / 255.f; o[0] = ((c >> 16) & 255) / 255.f; o[1] = ((c >> 8) & 255) / 255.f; o[2] = (c & 255) / 255.f; }

void Screens::drawObj(const AixObj& o, float t, const float* c, const float* ex, const float* ey, float pw, float ph, float alpha,
                      const std::string& extra, uint32_t seed, const std::string& parentSpr) {
    float lt = t - o.start;
    if (lt < 0) { if (!o.vbs) return; lt = 0; }
    float u = 0; int cyc = 0;
    if (o.len > 0) {
        if (o.loop) { cyc = (int)floorf(lt / o.len); lt = fmodf(lt, o.len); }
        else if (lt > o.len) { if (!o.kfv) return; lt = o.len; }
        u = lt / o.len;
    }
    bool vis = o.visible;
    std::string sp = o.fromParent ? parentSpr : o.sprite;
    uint32_t oseed = hmix(seed, hstr(o.id));
    if (o.sprPool > 1 && !sp.empty()) {   // sprite_random_pool: sprite, sprite_1 .. sprite_{N-1}
        int k = (int)(hmix(oseed, o.sprRepeat ? (uint32_t)cyc : 0u) % (uint32_t)o.sprPool);
        if (k) sp += "_" + std::to_string(k);
    }
    bool isIcon = o.id.rfind("extra_type_icon", 0) == 0, isText = o.id == "extra_type_text";
    const Atlas& AT = atl[std::min((size_t)o.atlas, atl.size() - 1)];
    if (isIcon) {   // значок ExtraType (дверь, лифт...) — показывает скрипт кнопки
        vis = true;
        size_t p = sp.find("_door_");
        if (p != std::string::npos && !extra.empty() && AT.spr.count(sp.substr(0, p) + "_" + extra + sp.substr(p + 5))) sp = sp.substr(0, p) + "_" + extra + sp.substr(p + 5);
    }
    if (isText && !extra.empty() && AT.spr.count("button_text_btn_" + extra + "_0")) sp = "button_text_btn_" + extra + "_0";
    if (!vis) return;
    auto cv = [&](const char* k, float def) { auto it = o.curves.find(k); return it == o.curves.end() || it->second.y.empty() ? def : it->second.at(u); };   // пустая кривая (<curve/> без узлов) — значение по умолчанию
    float a = alpha * cv("alpha", 1.f);
    if (a <= 0.003f) return;
    auto sit = sp.empty() ? AT.spr.end() : AT.spr.find(sp);
    // base_size: доли осей родителя; отрицательная — как доля другой оси (|v|×), у спрайта с keep_aspect — по пропорциям
    float fw = o.bw, fh = o.bh;
    if (fw < 0 && fh < 0) fw = fh = 1;
    float h, w;
    if (holoMode && !o.keepAspect) {   // реклама: отрицательная сторона — |v| × другая сторона (в метрах), иначе доля родителя
        if (fh < 0) { w = fw * pw; h = -fh * w; }
        else if (fw < 0) { h = fh * ph; w = -fw * h; }
        else { w = fw * pw; h = fh * ph; }
    } else {
    if (fh < 0) fh = -fh * fw;
    h = fh * ph;
    if (sit != AT.spr.end() && (o.keepAspect || (fw < 0 && !holoMode))) w = h * std::fabs(fw < 0 ? fw : 1.f) * (sit->second.w * AT.tw) / std::max(1e-6f, sit->second.h * AT.th);
    else if (fw < 0) w = -fw * fh * pw;
    else w = fw * pw;
    }
    if (!holoMode && o.bw < 0 && sit == AT.spr.end()) w = h;
    float sc = cv("scale", 1.f), sy = cv("scale_y", 1.f);
    w *= sc; h *= sc * sy;
    float px = 0.5f, py = 0.5f;
    auto pit = o.curves.find("position");
    if (pit != o.curves.end() && !pit->second.y.empty()) { px = pit->second.atX(u); py = pit->second.at(u); }
    // единичные оси родителя
    float lx = sqrtf(ex[0] * ex[0] + ex[1] * ex[1] + ex[2] * ex[2]) + 1e-9f, ly = sqrtf(ey[0] * ey[0] + ey[1] * ey[1] + ey[2] * ey[2]) + 1e-9f;
    float ux[3], uy[3], cc[3];
    for (int k = 0; k < 3; k++) { ux[k] = ex[k] / lx; uy[k] = ey[k] / ly; cc[k] = c[k] + ux[k] * (px - 0.5f) * pw + uy[k] * (py - 0.5f) * ph; }
    float rot = cv("rotation", 0.f) * 6.2831853f, cr = cosf(rot), sr = sinf(rot);
    float rx[3], ry[3];
    for (int k = 0; k < 3; k++) { rx[k] = ux[k] * cr + uy[k] * sr; ry[k] = -ux[k] * sr + uy[k] * cr; }
    // якорь: позиция — край объекта, а не центр
    for (int k = 0; k < 3; k++) cc[k] -= rx[k] * o.ah * w * 0.5f + ry[k] * o.av * h * 0.5f;
    float AX[3], AY[3];
    for (int k = 0; k < 3; k++) { AX[k] = rx[k] * w; AY[k] = ry[k] * h; }
    if (o.render && sit != AT.spr.end()) {
        float c0[4], c1[4], col[4];
        argb(o.col0, c0); argb(o.col1, c1);
        float kc = std::max(0.f, std::min(1.f, cv("color", 0.f)));
        for (int k = 0; k < 4; k++) col[k] = c0[k] + (c1[k] - c0[k]) * kc;
        if (o.atlas != boundAtlas) { glBindTexture(GL_TEXTURE_2D, AT.tex); boundAtlas = o.atlas; }
        const Spr& s = sit->second;
        glUniform3fv(uC, 1, cc); glUniform3fv(uAx, 1, AX); glUniform3fv(uAy, 1, AY);
        float hx = 0.5f / AT.tw, hy = 0.5f / AT.th;
        glUniform4f(uUV, s.x + hx, s.y + hy, s.w - 2 * hx, s.h - 2 * hy);
        float ip = holoMode ? std::min(4.f, o.inten) : 1.f;
        glUniform4f(uCol, col[0] * ip, col[1] * ip, col[2] * ip, col[3] * a);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    float kt = o.len > 0 ? lt : t - o.start;
    const std::vector<AixObj>* kids = &o.kids;
    uint32_t kseed = oseed;
    if (!o.extPool.empty()) {   // случайный ролик пула; с random_repeat — новый на каждом круге
        uint32_t k = hmix(oseed, o.extRepeat ? (uint32_t)cyc : 0u) % (uint32_t)o.extPool.size();
        kids = &o.extPool[k]; kseed = hmix(oseed, k * 7919u + (uint32_t)cyc);
    }
    for (auto& k : *kids) drawObj(k, kt, cc, AX, AY, w, h, a, extra, kseed, sp);
}

void Screens::draw(const float* VP, const float* cam, const std::vector<Item>& items, float time) {
    if (!ok() || items.empty()) return;
    holoMode = false;
    glUseProgram(prog); glBindVertexArray(vao);
    glUniformMatrix4fv(uMVP, 1, GL_FALSE, VP);
    glUniform3f(uClipX, 0, 0, 0);
    glUniform2f(uAd, -1, 0);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, atl[0].tex); boundAtlas = 0;
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-2.f, -4.f);
    for (auto& it : items) {
        const float* m = it.m;
        // плоскость экрана X–Z объекта; у мониторов в уровнях лицо бывает и по +Y, и по -Y, поэтому экран
        // повёрнут надписью к зрителю: «вправо» выбирается так, чтобы нормаль (вправо × вверх) смотрела на камеру
        float ex[3] = {m[0], m[1], m[2]}, ey[3] = {m[8], m[9], m[10]}, c[3];
        float ny[3] = {m[4], m[5], m[6]}; float nl = sqrtf(ny[0] * ny[0] + ny[1] * ny[1] + ny[2] * ny[2]) + 1e-9f;
        float nrm[3] = {ex[1] * ey[2] - ex[2] * ey[1], ex[2] * ey[0] - ex[0] * ey[2], ex[0] * ey[1] - ex[1] * ey[0]};
        float tv[3] = {cam[0] - m[12], cam[1] - m[13], cam[2] - m[14]};
        float side = nrm[0] * tv[0] + nrm[1] * tv[1] + nrm[2] * tv[2];
        if (side < 0) continue;   // экран кнопки — только с лица (-Y animatix); сзади корпус, контур не просвечивает
        float toward = (ny[0] * tv[0] + ny[1] * tv[1] + ny[2] * tv[2]) >= 0 ? 1.f : -1.f;
        for (int k = 0; k < 3; k++) c[k] = m[12 + k] + toward * ny[k] / nl * 0.004f;   // чуть к зрителю
        float pw = sqrtf(ex[0] * ex[0] + ex[1] * ex[1] + ex[2] * ex[2]), ph = sqrtf(ey[0] * ey[0] + ey[1] * ey[1] + ey[2] * ey[2]);
        const AixObj& r = scene[std::max(0, std::min(3, it.state))];
        for (auto& k : r.kids) drawObj(k, time, c, ex, ey, pw, ph, 1.f, it.extra, 0, "");
    }
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glBindVertexArray(0);
}

// Read the authored pivot once per mesh. Some panels have an off-centre origin.
const Screens::Frame& Screens::panelFrame(int w, int h) {
    auto key=std::make_pair(w,h);
    auto cached=frames.find(key);
    if(cached!=frames.end()) return cached->second;
    Frame& frame=frames[key];
    frame.width=float(w); frame.height=float(h);
    std::vector<uint8_t> d;
    std::string file="data/meshes/"+std::to_string(w)+"x"+std::to_string(h)+".rhm";
    if(!arch || !arch->read(file,d) || d.size()!=156 || memcmp(d.data(),"RHM ",4)) return frame;
    float lo[3]{},hi[3]{};
    for(int i=0;i<4;i++) {
        float p[3]; memcpy(p,d.data()+16+i*32,sizeof p);
        for(int k=0;k<3;k++){
            if(!std::isfinite(p[k]) || std::fabs(p[k])>32.f) return frame;
            if(!i || p[k]<lo[k]) lo[k]=p[k];
            if(!i || p[k]>hi[k]) hi[k]=p[k];
        }
    }
    if(std::fabs(hi[0]-lo[0]-w)>.05f || std::fabs(hi[2]-lo[2]-h)>.05f || hi[1]-lo[1]>.01f) return frame;
    for(int k=0;k<3;k++) frame.center[k]=(hi[k]+lo[k])*.5f;
    frame.width=hi[0]-lo[0]; frame.height=hi[2]-lo[2];
    LOGI("panel: %s pivot=%.4f,%.4f,%.4f",file.c_str(),frame.center[0],frame.center[1],frame.center[2]);
    return frame;
}

void Screens::drawHolo(const float* VP, const float* cam, const std::vector<Holo>& items, float time) {
    if (!ok() || items.empty()) return;
    holoMode = true;
    glUseProgram(prog); glBindVertexArray(vao);
    glUniformMatrix4fv(uMVP, 1, GL_FALSE, VP);
    glUniform2f(uAd, -1, 0);
    glActiveTexture(GL_TEXTURE0); boundAtlas = -1;
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE);   // голограмма светится: аддитивно
    glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-2.f, -4.f);
    for (auto& it : items) {
        if (it.scene >= (int)holos.size()) continue;
        const float* m = it.m;
        float ex[3],ey[3],c[3];
        const auto& frame=panelFrame(int(it.w),int(it.h));
        for(int k=0;k<3;k++){
            c[k]=m[12+k]+m[k]*frame.center[0]+m[4+k]*frame.center[1]+m[8+k]*frame.center[2];
            ex[k]=m[k]*frame.width; ey[k]=m[8+k]*frame.height;
        }
        // Opposite faces of the same sign share a frame. Never blend their two movies.
        float normal[3]={ex[1]*ey[2]-ex[2]*ey[1],ex[2]*ey[0]-ex[0]*ey[2],ex[0]*ey[1]-ex[1]*ey[0]};
        float facing=0;
        for(int k=0;k<3;k++) facing+=normal[k]*(cam[k]-c[k]);
        if(facing<0) {
            if(it.paired) continue;
            for(float& x:ex) x=-x;
        }
        float pw = sqrtf(ex[0] * ex[0] + ex[1] * ex[1] + ex[2] * ex[2]), ph = sqrtf(ey[0] * ey[0] + ey[1] * ey[1] + ey[2] * ey[2]);
        if (pw < 0.001f || ph < 0.001f) continue;
        glUniform3fv(uClipC, 1, c); glUniform3fv(uClipX, 1, ex); glUniform3fv(uClipY, 1, ey);
        if (it.scene < 0) {
            glUniform2f(uAd, fmodf(time, 60.f) + (it.seed % 512u) / 64.f, (float)((it.seed >> 10) & 1u));
            glUniform3fv(uC, 1, c); glUniform3fv(uAx, 1, ex); glUniform3fv(uAy, 1, ey);
            glUniform4f(uUV, 0, 0, 1, 1);
            glUniform4f(uCol, 1, 1, 1, it.alpha);
            glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            glUniform2f(uAd, -1, 0);
            continue;
        }
        const AixObj& r = holos[it.scene];
        float t = time;
        if (r.randStart && r.len > 0) t += (it.seed % 10007u) / 10007.f * r.len;
        // корень сцены заполняет сетку; дальше — дети по времени корня (цикл корня)
        float lt = t;
        int cyc = 0;
        if (r.len > 0 && r.loop) { cyc = (int)floorf(lt / r.len); lt = fmodf(lt, r.len); }
        const std::vector<AixObj>* kids = &r.kids;
        uint32_t seed = hmix(it.seed, (uint32_t)cyc);
        if (!r.extPool.empty()) kids = &r.extPool[hmix(it.seed, r.extRepeat ? (uint32_t)cyc : 0u) % r.extPool.size()];
        for (auto& k : *kids) drawObj(k, lt, c, ex, ey, pw, ph, it.alpha, "", seed, r.sprite);
    }
    glUniform3f(uClipX, 0, 0, 0);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glBindVertexArray(0);
    holoMode = false;
}

void Screens::destroy() {
    for (auto& a : atl) if (a.tex) glDeleteTextures(1, &a.tex);
    atl.clear(); holos.clear(); holoIdx.clear(); fileCache.clear(); frames.clear();
    if (prog) glDeleteProgram(prog);
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    prog = vbo = vao = 0;
}
