// HR Redux Mobile — шрифты BMFont из data/fonts_unicode. Автор: dimobox
// Формат: "BMF" 3, затем блоки (тип u8, размер u32): 1 info, 2 common (lineHeight u16, base u16, scaleW u16, scaleH u16, pages u16),
// 3 имена страниц, 4 символы по 20 байт (id u32, x y w h u16, xoffset yoffset xadvance s16, page u8, chnl u8).
// Страницы в архиве лежат как .dds рядом с .fnt (в самом .fnt указаны .tga).
#include "font.h"
#include "dds.h"
#include "level.h"
#include <cstring>
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static const char* FVS = R"(#version 300 es
layout(location=0) in vec4 aPos;   // xy — точка в плоскости, zw — uv
uniform mat4 uMVP; out vec2 vUV;
void main(){ vUV = aPos.zw; gl_Position = uMVP * vec4(aPos.xy, 0.0, 1.0); })";
static const char* FFS = R"(#version 300 es
precision mediump float;
in vec2 vUV; uniform sampler2D uTex; uniform vec4 uColor; out vec4 o;
void main(){ vec4 t = texture(uTex, vUV); float a = max(t.a * step(0.01, t.r + t.g + t.b), 0.0); o = vec4(uColor.rgb, uColor.a * t.a); })";

std::vector<uint32_t> utf8Decode(const std::string& s) {
    std::vector<uint32_t> r;
    for (size_t i = 0; i < s.size();) {
        uint8_t c = s[i];
        uint32_t cp; int n;
        if (c < 0x80) { cp = c; n = 1; }
        else if ((c >> 5) == 6) { cp = c & 31; n = 2; }
        else if ((c >> 4) == 14) { cp = c & 15; n = 3; }
        else { cp = c & 7; n = 4; }
        for (int k = 1; k < n && i + k < s.size(); k++) cp = (cp << 6) | (s[i + k] & 63);
        r.push_back(cp); i += n;
    }
    return r;
}

static uint32_t r32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static int r16(const uint8_t* p) { return p[0] | p[1] << 8; }
static int s16(const uint8_t* p) { return (int16_t)(p[0] | p[1] << 8); }

bool Font::parse(const std::vector<uint8_t>& d, std::vector<std::string>& names) {
    if (d.size() < 4 || memcmp(d.data(), "BMF", 3) != 0) return false;
    int npages = 1;
    size_t o = 4;
    while (o + 5 <= d.size()) {
        int type = d[o]; uint32_t sz = r32(&d[o + 1]); o += 5;
        if (o + sz > d.size()) break;
        const uint8_t* b = &d[o];
        if (type == 2) { lineH = r16(b); base = r16(b + 2); texW = r16(b + 4); texH = r16(b + 6); npages = r16(b + 8); }
        else if (type == 3) { for (uint32_t k = 0; k < sz;) { std::string n((const char*)b + k); names.push_back(n); k += n.size() + 1; } }
        else if (type == 4) {
            for (uint32_t k = 0; k + 20 <= sz; k += 20) {
                const uint8_t* c = b + k;
                glyphs[r32(c)] = Glyph{r16(c + 4), r16(c + 6), r16(c + 8), r16(c + 10), s16(c + 12), s16(c + 14), s16(c + 16), c[18]};
            }
        }
        o += sz;
    }
    names.resize(npages);
    return true;
}

void Font::upload(int w, int h, const uint8_t* rgba) {
    GLuint tex = 0;
    glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    pages.push_back(tex);
}

void Font::finishInit() {
    prog = compileProgram(FVS, FFS);
    uMVP = glGetUniformLocation(prog, "uMVP"); uColor = glGetUniformLocation(prog, "uColor"); uTex = glGetUniformLocation(prog, "uTex");
    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 16, nullptr);
    glBindVertexArray(0);
}

bool Font::load(const Archives& A, const std::string& name, int size) {
    std::string base0 = "data/fonts_unicode/" + name + "_" + std::to_string(size);
    std::vector<uint8_t> d; std::vector<std::string> names;
    if (!A.read(base0 + ".fnt", d) || !parse(d, names)) { LOGI("font: нет %s", base0.c_str()); return false; }
    for (size_t p = 0; p < names.size(); p++) {
        std::vector<uint8_t> t; Image img;
        if (A.read(base0 + "_" + std::to_string(p) + ".dds", t) && decodeDDS(t, img, 4096)) upload(img.w, img.h, img.rgba.data());
        else { LOGI("font: нет страницы %zu у %s", p, base0.c_str()); pages.push_back(0); }
    }
    finishInit();
    LOGI("font %s: %zu glyphs, %zu pages, line %d", base0.c_str(), glyphs.size(), names.size(), lineH);
    return true;
}

static bool readAsset(AAssetManager* am, const std::string& path, std::vector<uint8_t>& out) {
    AAsset* a = am ? AAssetManager_open(am, path.c_str(), AASSET_MODE_BUFFER) : nullptr;
    if (!a) return false;
    out.resize(AAsset_getLength(a));
    bool ok = AAsset_read(a, out.data(), out.size()) == (int)out.size();
    AAsset_close(a);
    return ok;
}

bool Font::loadAsset(AAssetManager* am, const std::string& base0) {
    std::vector<uint8_t> d; std::vector<std::string> names;
    if (!readAsset(am, base0 + ".fnt", d) || !parse(d, names)) { LOGI("font: нет asset %s", base0.c_str()); return false; }
    std::string dir = base0.substr(0, base0.find_last_of('/') + 1);
    for (auto& n : names) {
        std::vector<uint8_t> t;
        if (readAsset(am, dir + n, t) && t.size() >= 6 && t[0] == 'A' && t[1] == '8') {
            int w = r16(&t[2]), h = r16(&t[4]);
            if (t.size() < 6 + (size_t)w * h) { pages.push_back(0); continue; }
            std::vector<uint8_t> rgba((size_t)w * h * 4);
            for (size_t i = 0; i < (size_t)w * h; i++) { rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255; rgba[i * 4 + 3] = t[6 + i]; }
            upload(w, h, rgba.data());
        } else pages.push_back(0);
    }
    finishInit();
    LOGI("font asset %s: %zu glyphs, %zu pages, line %d", base0.c_str(), glyphs.size(), names.size(), lineH);
    return true;
}

float Font::width(const std::string& s, float h) const {
    float k = h / lineH, w = 0;
    for (uint32_t c : utf8Decode(s)) { auto it = glyphs.find(c); if (it != glyphs.end()) w += it->second.adv * k * track; }
    return w;
}

void Font::draw(const float* mvp, const std::string& s, float x, float y, float h, float r, float g, float b, float a, int align) {
    if (pages.empty()) return;
    float k = h / lineH;
    if (align) x -= width(s, h) * (align == 1 ? 0.5f : 1.f);
    std::vector<std::vector<float>> byPage(pages.size());
    float cx = x;
    for (uint32_t c : utf8Decode(s)) {
        auto it = glyphs.find(c);
        if (it == glyphs.end()) { it = glyphs.find('?'); if (it == glyphs.end()) continue; }
        const Glyph& gl = it->second;
        if (gl.w > 0 && gl.h > 0 && gl.page < (int)pages.size()) {
            float x0 = cx + gl.xo * k, x1 = x0 + gl.w * k;
            float y0 = y - gl.yo * k, y1 = y0 - gl.h * k;   // y вверх: строка идёт вниз от y
            float u0 = (float)gl.x / texW, u1 = (float)(gl.x + gl.w) / texW, v0 = (float)gl.y / texH, v1 = (float)(gl.y + gl.h) / texH;
            float q[] = {x0, y0, u0, v0, x1, y0, u1, v0, x0, y1, u0, v1, x1, y0, u1, v0, x1, y1, u1, v1, x0, y1, u0, v1};
            byPage[gl.page].insert(byPage[gl.page].end(), q, q + 24);
        }
        cx += gl.adv * k * track;
    }
    glUseProgram(prog);
    glUniformMatrix4fv(uMVP, 1, GL_FALSE, mvp);
    glUniform4f(uColor, r, g, b, a);
    glUniform1i(uTex, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    for (size_t p = 0; p < pages.size(); p++) {
        if (byPage[p].empty()) continue;
        glBindTexture(GL_TEXTURE_2D, pages[p]);
        glBufferData(GL_ARRAY_BUFFER, byPage[p].size() * 4, byPage[p].data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, (GLsizei)(byPage[p].size() / 4));
    }
    glBindVertexArray(0);
}

void Font::destroy() {
    for (GLuint t : pages) if (t) glDeleteTextures(1, &t);
    pages.clear();
    if (prog) glDeleteProgram(prog);
    if (vbo) glDeleteBuffers(1, &vbo);
    if (vao) glDeleteVertexArrays(1, &vao);
    prog = vbo = vao = 0;
}
