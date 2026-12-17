// HR Redux Mobile — экраны кнопок и рекламные голо-экраны (animatix). Автор: dimobox
#include "screens.h"
#include <algorithm>
#include <cstddef>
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
layout(location=1) in vec3 aC;
layout(location=2) in vec3 aAx;
layout(location=3) in vec3 aAy;
layout(location=4) in vec4 aUV;
layout(location=5) in vec4 aColor;
layout(location=6) in vec3 aClipX;
layout(location=7) in vec3 aClipY;
layout(location=8) in vec2 aAd;
uniform mat4 uMVP;
out vec2 vUV; out vec2 vPanel;
flat out vec4 vCol; flat out vec2 vAd;
void main(){
  vUV = aUV.xy + vec2(aPos.x, 1.0 - aPos.y) * aUV.zw;
  vec3 local = vec3(aPos-0.5, 1.0);
  vec3 vW = aC + local.x * aAx + local.y * aAy;
  vPanel = vec2(dot(local, aClipX), dot(local, aClipY));
  vCol = aColor; vAd = aAd;
  gl_Position = uMVP * vec4(vW, 1.0);
})";
// aClipX/Y переводят локальную координату спрайта в область обрезки.
static const char* SFS = R"(#version 300 es
precision mediump float;
in highp vec2 vUV; in highp vec2 vPanel; uniform sampler2D uTex;
flat in highp vec4 vCol; flat in highp vec2 vAd; out vec4 o;
void main(){
  if (any(greaterThan(abs(vPanel), vec2(0.5)))) discard;
  if (vAd.x >= 0.0) {
    vec2 p = vUV;
    float frame = step(0.474, max(abs(p.x - 0.5), abs(p.y - 0.5)));
    vec2 q = p - vec2(0.26, 0.5);
    float ring = 1.0 - smoothstep(0.008, 0.026, abs(length(q * vec2(1.7, 1.0)) - 0.20));
    float sweep = 0.18 + 0.82 * smoothstep(-0.2, 0.9, sin(atan(q.y, q.x) - vAd.x * 2.0));
    float rows = step(0.77, fract(p.y * 8.0)) * step(0.53, p.x) * step(p.x, 0.88 - 0.08 * sin(floor(p.y * 8.0) * 2.0));
    float scan = 0.65 + 0.35 * sin(p.y * 290.0 + vAd.x * 11.0);
    float light = max(max(frame * 0.45, ring * sweep), rows * 0.64);
    vec3 tint = mix(vec3(0.16, 0.73, 1.0), vec3(1.0, 0.65, 0.29), vAd.y);
    o = vec4(tint, vCol.a * (0.03 + 0.63 * light) * scan);
    return;
  }
  o = texture(uTex, vUV) * vCol;
})";

static float cubic(float a, float b, float c, float d, float t) {
    float q = 1.f - t;
    return q*q*q*a + 3.f*q*t*(q*b + t*c) + t*t*t*d;
}

float AixCurve::at(float u, float* pathX) const {
    if (keys.empty()) return 0.f;
    float x = keys.front().x, y = keys.front().y;
    if (keys.size() > 1) {
        // position_time задаёт относительную длительность участков пути. Например, на
        // схеме метро 41 единица пути проигрывается за 600 секунд таймлайна объекта.
        const bool timedPath = !byTime && keys.front().time >= 0 && keys.back().time > keys.front().time;
        size_t i = 1;
        float f;
        if (byTime || timedPath) {
            auto time = [this](const Key& k){ return byTime ? k.x : k.time; };
            float t = byTime ? u : keys.front().time + u * (keys.back().time - keys.front().time);
            while (i+1 < keys.size() && time(keys[i]) < t) ++i;
            float a = time(keys[i-1]), b = time(keys[i]);
            f = b > a ? std::clamp((t-a)/(b-a), 0.f, 1.f) : 1.f;
            // У кривых с use_x_as_time ручки Безье меняют и координату времени.
            if (byTime && f > 0 && f < 1 && (keys[i-1].outX || keys[i].inX || keys[i-1].outY || keys[i].inY)) {
                float lo = 0, hi = 1;
                for (int j=0; j<11; ++j) {
                    if (cubic(a, a+keys[i-1].outX, b+keys[i].inX, b, f) < t) lo = f;
                    else hi = f;
                    f = (lo + hi) * .5f;
                }
            }
        } else {
            float p = std::clamp(u, 0.f, 1.f) * (keys.size()-1);
            i = std::min(size_t(p)+1, keys.size()-1);
            f = p - (i-1);
        }
        const Key& a = keys[i-1];
        const Key& b = keys[i];
        if (a.outX || a.outY || b.inX || b.inY) {
            x = cubic(a.x, a.x+a.outX, b.x+b.inX, b.x, f);
            y = cubic(a.y, a.y+a.outY, b.y+b.inY, b.y, f);
        } else {
            x = a.x + (b.x-a.x)*f;
            y = a.y + (b.y-a.y)*f;
        }
    }
    if (pathX) *pathX = x;
    return byTime ? ymin + y * (ymax - ymin) : y;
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
    return (int)atl.size() - 1;
}

Screens::Scene Screens::parse(const Archives& A, const std::string& fileIn, int depth, const std::string& forceStart, int atlas) {
    std::string file = lowerS(fileIn);
    if (file.rfind("data/animatix/", 0) == 0) file.erase(0, 14);
    else if (file.rfind("animatix/", 0) == 0) file.erase(0, 9);
    if (file.size() < 4 || file.compare(file.size() - 4, 4, ".aix") != 0) file += ".aix";
    std::string key = file + "|" + forceStart + "|" + std::to_string(atlas);
    auto ci = fileCache.find(key);
    if (ci != fileCache.end()) return ci->second;
    std::vector<uint8_t> d;
    if (depth > 8 || !A.read("data/animatix/" + file, d)) { if (depth <= 8) LOGI("screens: нет %s", file.c_str()); return {}; }
    fileCache[key] = {}; // Циклическая ссылка не должна рекурсивно читать тот же файл.
    std::string s(d.begin(), d.end());
    AixCurve* cur = nullptr;
    Scene root;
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
            if (fs.empty()) {
                v = attr(tag, "atlas");
                if (!v.empty()) atlas = loadAtlas(v);
                else if (atlas == 0 && file.rfind("holo/",0) == 0) atlas = loadAtlas("holo");
            }
            o.atlas = atlas;
            o.id = attr(tag, "id"); o.sprite = attr(tag, "sprite");
            {   // спрайт бывает путём к исходнику (animatix\holo\x.dds): в атласе он по имени без папки и расширения
                std::string& q = o.sprite; size_t sl = q.find_last_of("\\/"); if (sl != std::string::npos) q = q.substr(sl + 1);
                size_t dt = q.rfind('.'); if (dt != std::string::npos) q = q.substr(0, dt);
                for (size_t p=0; (p=q.find("&amp;",p))!=std::string::npos; ++p) q.replace(p,5,"&");
            }
            if (!(v = attr(tag, "timeline_start")).empty()) o.start = (float)atof(v.c_str());
            if (!(v = attr(tag, "timeline_length")).empty()) o.len = (float)atof(v.c_str());
            o.loop = attr(tag, "timeline_loop") == "1"; o.kfv = attr(tag, "timeline_keep_final_visible") == "1";
            o.vbs = attr(tag, "timeline_visible_before_start") == "1";
            o.randStart = attr(tag, "timeline_loop_start_random") == "1";
            o.visible = attr(tag, "visible") != "0"; o.render = attr(tag, "sprite_render") != "0";
            v=attr(tag,"sprite_keep_aspect");
            o.keepAspect = v=="1" || v=="y" ? 'y' : v=="x" ? 'x' : 0;
            o.loops = atoi(attr(tag,"timeline_loops_repeat").c_str());
            o.randomChild = attr(tag,"random_child_visible") == "1";
            // The square DLC edit clips the same six-slot playlist as the
            // wide sign, but omits its random_child_visible attribute.
            if (file=="dlc_1/reklama1x1_rand.aix" && o.id=="external" && attr(tag,"random_child_visible").empty())
                o.randomChild = true;
            o.clipChildren = attr(tag,"clip_children") == "1";
            o.clipToParent = attr(tag,"clip_to_parent") == "1";
            o.independentScale = attr(tag,"scale_two_dimensions") == "1";
            o.colorFromParent = attr(tag,"color_from_parent") == "1";
            o.differentSprite = attr(tag,"sprite_random_diff") == "1";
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
                int pool = std::clamp(atoi(attr(tag, "external_animatix_random_pool").c_str()), 1, 128);
                o.extRepeat = attr(tag, "external_animatix_random_repeat") == "1";
                if (ext.size() > 4 && ext.compare(ext.size()-4, 4, ".aix") == 0) ext.resize(ext.size()-4);
                for (int k = 0; k < pool; k++) {
                    std::string name = k ? ext + "_" + std::to_string(k) : ext;
                    if (auto sub = parse(A, name, depth+1, fsn, atlas)) o.extPool.push_back(sub);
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
                std::stable_sort(f.kids.begin(), f.kids.end(), [](const std::pair<int, AixObj>& a, const std::pair<int, AixObj>& b) { return a.first > b.first; });
                for (auto& k : f.kids) f.obj.kids.push_back(std::move(k.second));
                if (!forceStart.empty() && f.obj.id == forceStart) f.obj.visible = true;
                if (fs.empty()) root = std::make_shared<AixObj>(std::move(f.obj));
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
            AixCurve::Key k{};
            if (!pair2(attr(tag, "position"), k.x, k.y)) continue;
            auto t = attr(tag,"position_time");
            if (!t.empty()) k.time = (float)atof(t.c_str());
            pair2(attr(tag, "bezier[0]"), k.inX, k.inY);
            pair2(attr(tag, "bezier[1]"), k.outX, k.outY);
            cur->keys.push_back(k);
        }
    }
    return fileCache[key] = root;
}

bool Screens::init(const Archives& A, int lang) {
    arch = &A;
    int a0 = loadAtlas(lang ? "button" : "button_ru");
    if (atl.empty()) a0 = loadAtlas("button");
    if (atl.empty()) return false;
    if (atl[a0].name != "button" && atl[a0].name != "button_ru") return false;
    prog = compileProgram(SVS, SFS);
    uMVP = glGetUniformLocation(prog, "uMVP");
    float q[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(q), q, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, nullptr);
    glGenBuffers(1,&instances);
    glBindBuffer(GL_ARRAY_BUFFER,instances);
    auto perSprite = [](GLuint id, int components, size_t offset) {
        glEnableVertexAttribArray(id);
        glVertexAttribPointer(id,components,GL_FLOAT,GL_FALSE,sizeof(Quad),reinterpret_cast<const void*>(offset));
        glVertexAttribDivisor(id,1);
    };
    perSprite(1,3,offsetof(Quad,c)); perSprite(2,3,offsetof(Quad,ax));
    perSprite(3,3,offsetof(Quad,ay)); perSprite(4,4,offsetof(Quad,uv));
    perSprite(5,4,offsetof(Quad,color)); perSprite(6,3,offsetof(Quad,clipX));
    perSprite(7,3,offsetof(Quad,clipY)); perSprite(8,2,offsetof(Quad,ad));
    glBindVertexArray(0);
    const char* files[4] = {"env/button_no_power.aix", "env/button_enabled.aix", "env/button_disabled.aix", "env/button_locked.aix"};
    int ok = 0;
    for (int k = 0; k < 4; k++) {
        scene[k] = parse(A, files[k], 0, k == 1 ? "_button_activate" : "", 0);
        if (scene[k]) ++ok;
    }
    LOGI("screens: %zu спрайтов, сцен %d", atl[0].spr.size(), ok);
    return true;
}

int Screens::holoScene(const std::string& nameIn) {
    std::string n = lowerS(nameIn);
    if (n.empty()) return -1;
    auto it = holoIdx.find(n);
    if (it != holoIdx.end()) return it->second;
    int r = -1;
    Scene root;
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
                if (inspect(inspect, *variant, sprite)) return true;
            return false;
        };
        root = parse(*arch, n, 0, "", 0);
        if (!root) root = parse(*arch, "dlc_1/" + n, 0, "", 0);
        if (root && hasArt(hasArt, *root, "")) {
            holos.push_back(std::move(root));
            r = (int)holos.size() - 1;
        }
    }
    holoIdx[n] = r;
    LOGI("screens: голо-сцена %s -> %d", n.c_str(), r);
    return r;
}

static void argb(uint32_t c, float* o) { o[3] = ((c >> 24) & 255) / 255.f; o[0] = ((c >> 16) & 255) / 255.f; o[1] = ((c >> 8) & 255) / 255.f; o[2] = (c & 255) / 255.f; }

static float panelDot(const float* a, const float* b) {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

void Screens::submit(Atlas& at, Quad& q, Clip clip, const float* c, const float* ax, const float* ay) {
    if (holoMode) {
        float d[3]={c[0]-center[0],c[1]-center[1],c[2]-center[2]};
        auto inside=[&](const float* axis, float lo, float hi, float* row) {
            float scale=1.f/(hi-lo);
            row[0]=panelDot(ax,axis)*scale;
            row[1]=panelDot(ay,axis)*scale;
            row[2]=(panelDot(d,axis)-.5f*(lo+hi))*scale;
            return fabsf(row[2])<=.5f*(1.f+fabsf(row[0])+fabsf(row[1]));
        };
        if (!inside(dualX,clip.x0,clip.x1,q.clipX) || !inside(dualY,clip.y0,clip.y1,q.clipY)) return;
    }
    std::copy_n(c,3,q.c); std::copy_n(ax,3,q.ax); std::copy_n(ay,3,q.ay);
    at.batch.push_back(q);
}

void Screens::flush() {
    // Buttons share a single atlas and retain their draw order. Holographic
    // layers use additive blending, so atlas order does not affect the result.
    glBindBuffer(GL_ARRAY_BUFFER,instances);
    for (auto& at:atl) {
        if(at.batch.empty()) continue;
        glBindTexture(GL_TEXTURE_2D,at.tex);
        glBufferData(GL_ARRAY_BUFFER,at.batch.size()*sizeof(Quad),at.batch.data(),GL_STREAM_DRAW);
        glDrawArraysInstanced(GL_TRIANGLE_STRIP,0,4,(GLsizei)at.batch.size());
        at.batch.clear();
    }
    glBindBuffer(GL_ARRAY_BUFFER,0);
}

// В игровых AIX маски прямоугольные. Пересекаем их в координатах самой
// панели, чтобы и карты метро, и бегущая строка обрезались при наклоне.
Screens::Clip Screens::childClip(const AixObj& o, Clip clip, const float* c, const float* ax, const float* ay) const {
    float x0=0, y0=0, x1=1, y1=1;
    auto mask = o.curves.find("clipping");
    if (mask!=o.curves.end() && mask->second.keys.size()>=3) {
        const auto& p = mask->second.keys.front();
        x0=x1=p.x; y0=y1=p.y;
        for(const auto& v:mask->second.keys) {
            x0=std::min(x0,v.x); x1=std::max(x1,v.x);
            y0=std::min(y0,v.y); y1=std::max(y1,v.y);
        }
    }
    float d[3];
    for(int k=0;k<3;++k) d[k]=(c[k]-center[k]) + .5f*((x0+x1-1)*ax[k]+(y0+y1-1)*ay[k]);
    auto crop = [&](const float* axis, float& lo, float& hi) {
        float mid = panelDot(d,axis);
        float half = .5f*((x1-x0)*fabsf(panelDot(ax,axis))+(y1-y0)*fabsf(panelDot(ay,axis)));
        lo=std::max(lo,mid-half); hi=std::min(hi,mid+half);
    };
    crop(dualX,clip.x0,clip.x1);
    crop(dualY,clip.y0,clip.y1);
    return clip;
}

void Screens::drawObj(const AixObj& o, float t, const float* c, const float* ex, const float* ey, float pw, float ph, float alpha,
                      const std::string& extra, uint32_t seed, const std::string& parentSpr,
                      Clip clip, float parentTime, const float* parentColor, bool root) {
    if (clip.x0>=clip.x1 || clip.y0>=clip.y1) return;
    uint32_t oseed = hmix(seed, hstr(o.id));
    float lt = t - o.start;
    if (lt < 0) { if (!o.vbs) return; lt = 0; }
    float u = parentTime;
    uint32_t cyc = 0;
    if (o.len > 0) {
        if (o.loop && o.randStart) lt += (oseed % 10007u) / 10007.f * o.len;
        if (o.loop && (!o.loops || lt < o.loops*o.len)) {
            cyc = (uint32_t)floorf(lt / o.len);
            lt = fmodf(lt, o.len);
        } else if (lt > o.len) {
            if (!o.kfv) return;
            if (o.loops>0) cyc = o.loops-1;
            lt = o.len;
        }
        u = lt / o.len;
    }
    const bool isIcon = o.id.rfind("extra_type_icon",0)==0;
    if (!o.visible && !isIcon) return;
    auto cv = [&](const char* k, float def) {
        auto it = o.curves.find(k);
        return it==o.curves.end() || it->second.keys.empty() ? def : it->second.at(u);
    };
    float a = alpha * cv("alpha",1.f);
    if (a<=.003f) return;
    Atlas& AT = atl[std::min((size_t)o.atlas, atl.size()-1)];
    std::string sp = o.fromParent ? parentSpr : o.sprite;
    if (o.sprPool>1 && !sp.empty()) {
        uint32_t k = hmix(oseed,o.sprRepeat ? cyc : 0u) % o.sprPool;
        if (o.differentSprite && o.sprRepeat)
            k = (hmix(oseed,0u) % o.sprPool + cyc) % o.sprPool;
        if (k) {
            auto variant = sp + "_" + std::to_string(k);
            if (AT.spr.count(variant)) sp=std::move(variant);
        }
    }
    if (isIcon) {
        size_t p = sp.find("_door_");
        if (p!=std::string::npos && !extra.empty() && AT.spr.count(sp.substr(0,p)+"_"+extra+sp.substr(p+5)))
            sp=sp.substr(0,p)+"_"+extra+sp.substr(p+5);
    }
    if (o.id=="extra_type_text" && !extra.empty() && AT.spr.count("button_text_btn_"+extra+"_0")) sp="button_text_btn_"+extra+"_0";
    auto sit = sp.empty() ? AT.spr.end() : AT.spr.find(sp);
    auto point = [&](const char* key, float& x, float& y, float at) {
        auto it = o.curves.find(key);
        if (it!=o.curves.end() && !it->second.keys.empty()) y=it->second.at(at,&x);
    };
    float u0=0,v0=0,u1=1,v1=1;
    if (sit!=AT.spr.end()) {
        point("uv_left_top",u0,v0,u);
        point("uv_right_bottom",u1,v1,u);
        // Некоторые строки намеренно зеркальны. Ограничиваем оба конца, сохраняя знак.
        for (float* f:{&u0,&v0,&u1,&v1}) *f=std::clamp(*f,0.f,1.f);
    }
    // Сам экран уже задан размером RHM. Во вложенных роликах отрицательная
    // величина означает отношение к длине другой оси в мировых единицах.
    bool fit = root && !(o.clipChildren && o.curves.count("clipping") && !o.curves.at("clipping").keys.empty());
    float fw = fit ? 1.f : o.bw, fh = fit ? 1.f : o.bh;
    if (fw<0 && fh<0) fw=fh=1;
    float w=fw*pw, h=fh*ph;
    if (fh<0) h=-fh*w;
    if (fw<0) w=-fw*h;
    if (sit!=AT.spr.end() && (o.keepAspect || (!holoMode && fw<0))) {
        const Spr& r = sit->second;
        float aspect = (r.w*AT.tw*std::fabs(u1-u0)) / std::max(1e-6f,r.h*AT.th*std::fabs(v1-v0));
        if (o.keepAspect=='x') h=w/std::max(1e-6f,aspect);
        else w=h*aspect*(fw<0 && !holoMode ? -fw : 1.f);
    }
    float sc = cv("scale",1.f);
    w *= sc; h *= cv("scale_y",1.f)*(o.independentScale ? 1.f : sc);
    if (std::fabs(w)<1e-6f || std::fabs(h)<1e-6f) return;
    float px=.5f, py=.5f;
    point("position",px,py,cv("speed",u));
    float lx=sqrtf(panelDot(ex,ex)), ly=sqrtf(panelDot(ey,ey));
    if (lx<1e-6f || ly<1e-6f) return;
    float rot = cv("rotation",0.f)*6.2831853f, cr=cosf(rot), sr=sinf(rot);
    float AX[3],AY[3],cc[3];
    for(int k=0;k<3;++k) {
        const float ux=ex[k]/lx, uy=ey[k]/ly;
        AX[k]=(ux*cr+uy*sr)*w; AY[k]=(-ux*sr+uy*cr)*h;
        cc[k]=c[k]+ex[k]*(px-.5f)+ey[k]*(py-.5f)-.5f*(AX[k]*o.ah+AY[k]*o.av);
    }
    float col[4];
    if (parentColor && o.colorFromParent) std::copy_n(parentColor,4,col);
    else {
        argb(o.col0,col);
        if (o.col1!=o.col0) {
            float end[4]; argb(o.col1,end);
            float f = std::clamp(cv("color",0.f),0.f,1.f);
            for (int k=0;k<4;++k) col[k]+=(end[k]-col[k])*f;
        }
    }
    if (o.render && sit!=AT.spr.end()) {
        const Spr& s = sit->second;
        float hx=.5f/AT.tw, hy=.5f/AT.th, du=s.w-2*hx, dv=s.h-2*hy;
        Quad q{};
        q.uv[0]=s.x+hx+du*u0; q.uv[1]=s.y+hy+dv*v0;
        q.uv[2]=du*(u1-u0); q.uv[3]=dv*(v1-v0);
        float ip = holoMode ? std::clamp(o.inten*cv("intensity",1.f),0.f,4.f) : 1.f;
        for(int k=0;k<3;++k) q.color[k]=col[k]*ip;
        q.color[3]=col[3]*a; q.ad[0]=-1.f;
        submit(AT,q,clip,cc,AX,AY);
    }
    if (o.kids.empty() && o.extPool.empty()) return;
    Clip crop=clip;
    bool clipped=false;
    auto drawChild = [&](const AixObj& k,uint32_t childSeed) {
        bool needsMask=holoMode && (o.clipChildren || k.clipToParent);
        if (needsMask && !clipped) { crop=childClip(o,clip,cc,AX,AY); clipped=true; }
        drawObj(k,lt,cc,AX,AY,fabsf(w),fabsf(h),a,extra,childSeed,sp,needsMask?crop:clip,u,col);
    };
    // Внешний файл остаётся объектом с собственным таймером. Короткий
    // зацикленный ролик продолжает играть весь 45-секундный слот рекламы.
    if (!o.extPool.empty()) {
        uint32_t k=hmix(oseed,o.extRepeat?cyc:0u)%o.extPool.size();
        drawChild(*o.extPool[k],hmix(oseed,k*7919u+(o.extRepeat?cyc:0u)));
    }
    const uint32_t childSeed=hmix(oseed,cyc);
    if (o.randomChild && !o.kids.empty()) drawChild(o.kids[childSeed%o.kids.size()],childSeed);
    else for (const auto& k:o.kids) drawChild(k,childSeed);
}

void Screens::draw(const float* VP, const float* cam, const std::vector<Item>& items, float time) {
    if (!ok() || items.empty()) return;
    holoMode = false;
    glUseProgram(prog); glBindVertexArray(vao);
    glUniformMatrix4fv(uMVP, 1, GL_FALSE, VP);
    glActiveTexture(GL_TEXTURE0);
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
        const auto& r = scene[std::clamp(it.state,0,3)];
        if (r) for (const auto& k : r->kids) drawObj(k,time,c,ex,ey,pw,ph,1.f,it.extra,0,"",{},0,nullptr);
    }
    flush();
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
    frame.rightX = w==3 && h==2 ? 1.f : -1.f;
    std::vector<uint8_t> d;
    std::string file="data/meshes/"+std::to_string(w)+"x"+std::to_string(h)+".rhm";
    if(!arch || !arch->read(file,d) || d.size()!=156 || memcmp(d.data(),"RHM ",4)) return frame;
    float lo[3]{},hi[3]{};
    int uLo=0, uHi=0;
    for(int i=0;i<4;i++) {
        float p[3]; memcpy(p,d.data()+16+i*32,sizeof p);
        // Координата U хранится как binary16. Для сравнения достаточно
        // монотонного ключа со знаком. UV сетки 3x2 идут в обратную сторону.
        uint16_t bits; memcpy(&bits,d.data()+16+i*32+24,2);
        int u=(bits&0x8000) ? -(bits&0x7fff) : bits;
        if(!i || p[0]<lo[0]) uLo=u;
        if(!i || p[0]>hi[0]) uHi=u;
        for(int k=0;k<3;k++){
            if(!std::isfinite(p[k]) || std::fabs(p[k])>32.f) return frame;
            if(!i || p[k]<lo[k]) lo[k]=p[k];
            if(!i || p[k]>hi[k]) hi[k]=p[k];
        }
    }
    if(std::fabs(hi[0]-lo[0]-w)>.05f || std::fabs(hi[2]-lo[2]-h)>.05f || hi[1]-lo[1]>.01f) return frame;
    for(int k=0;k<3;k++) frame.center[k]=(hi[k]+lo[k])*.5f;
    if(uLo!=uHi) frame.rightX = uLo<uHi ? 1.f : -1.f;
    frame.width=hi[0]-lo[0]; frame.height=hi[2]-lo[2];
    LOGI("panel: %s pivot=%.4f,%.4f,%.4f rightX=%.0f",file.c_str(),frame.center[0],frame.center[1],frame.center[2],frame.rightX);
    return frame;
}

void Screens::drawHolo(const float* VP, const float* cam, const std::vector<Holo>& items, float time) {
    if (!ok() || items.empty()) return;
    holoMode = true;
    glUseProgram(prog); glBindVertexArray(vao);
    glUniformMatrix4fv(uMVP, 1, GL_FALSE, VP);
    glActiveTexture(GL_TEXTURE0);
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
            ex[k]=m[k]*frame.width*frame.rightX; ey[k]=m[8+k]*frame.height;
        }
        // Opposite faces of the same sign share a frame. Never blend their two movies.
        float normal[3]={ex[1]*ey[2]-ex[2]*ey[1],ex[2]*ey[0]-ex[0]*ey[2],ex[0]*ey[1]-ex[1]*ey[0]};
        float facing=0;
        for(int k=0;k<3;k++) facing+=normal[k]*(cam[k]-c[k]);
        float alpha = it.alpha;
        if(facing<0) {
            if(it.paired || it.cull) continue;
            alpha *= std::clamp(it.alphaBack,0.f,1.f);
            for(float& x:ex) x=-x;
        }
        float xx=panelDot(ex,ex), xy=panelDot(ex,ey), yy=panelDot(ey,ey), det=xx*yy-xy*xy;
        if (alpha<=.003f || xx<1e-6f || yy<1e-6f || det<=1e-6f*xx*yy) continue;
        for(int k=0;k<3;++k) {
            center[k]=c[k];
            dualX[k]=(yy*ex[k]-xy*ey[k])/det;
            dualY[k]=(xx*ey[k]-xy*ex[k])/det;
        }
        if (it.scene < 0) {
            Quad q{};
            q.ad[0]=fmodf(time,60.f)+(it.seed%512u)/64.f;
            q.ad[1]=float((it.seed>>10)&1u);
            q.uv[2]=q.uv[3]=1.f; q.color[3]=alpha;
            submit(atl[0],q,{},c,ex,ey);
            continue;
        }
        drawObj(*holos[it.scene],time,c,ex,ey,sqrtf(xx),sqrtf(yy),alpha,"",it.seed,"",{},0,nullptr,true);
    }
    flush();
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glBindVertexArray(0);
    holoMode = false;
}

void Screens::destroy() {
    for (auto& a : atl) if (a.tex) glDeleteTextures(1, &a.tex);
    atl.clear(); holos.clear(); holoIdx.clear(); fileCache.clear(); frames.clear();
    for (auto& r:scene) r.reset();
    arch=nullptr;
    if (prog) glDeleteProgram(prog);
    if (vbo) glDeleteBuffers(1, &vbo);
    if (instances) glDeleteBuffers(1,&instances);
    if (vao) glDeleteVertexArrays(1, &vao);
    prog = vbo = vao = instances = 0;
}
