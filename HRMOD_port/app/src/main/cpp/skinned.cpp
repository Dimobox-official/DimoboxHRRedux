// HR Redux Mobile — модели со скелетом. Автор: dimobox
// .rhs:  вершины по 32 байта: f16 pos[3] + f16 1.0, u8 normal[4], ..., f16 uv[2] @20, u8 weights[4] @24, u8 joints[4] @28; затем u16 индексы
// .rhsm: 'RHSM', u32 @0x20 — число матриц, 64 байта на матрицу; u32 0, u32 nSub, подсетки как в .metabin;
//        затем u32 n и на каждую подсетку блок материала: u32 nPairs, пары строк ("Diffuse", файл, ..., "Material", имя)
#include "skinned.h"
#include "gorilla_damage.h"
#include <tuple>
#include <chrono>
#include "dds.h"
#include "level.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)

static std::map<std::string, GLuint> g_tex;

GLuint gameTexture(const Archives& A, const std::string& name) {
    std::string key = lower(name);
    auto it = g_tex.find(key);
    if (it != g_tex.end()) return it->second;
    GLuint t = 0;
    std::string p = A.findTexture(key);
    std::vector<uint8_t> d; Image img;
#ifdef HR_PC
    const int maxTex = 2048;   // ПК/VR: руки и оружие вплотную к глазам — без уменьшения текстур
#else
    const int maxTex = 1024;
#endif
    if (!p.empty() && A.read(p, d) && decodeDDS(d, img, maxTex)) {
        glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
        static bool aniso = strstr((const char*)glGetString(GL_EXTENSIONS), "GL_EXT_texture_filter_anisotropic") != nullptr;
        if (aniso) glTexParameterf(GL_TEXTURE_2D, 0x84FE, 8.0f);   // чёткость под углом
    } else LOGI("texture missing: %s", name.c_str());
    g_tex[key] = t;
    return t;
}

static std::map<std::string, GLuint> g_pack;

// куб отражения (textures/cube) с кешем
static std::map<std::string, GLuint> g_cube;
static GLuint gameCube(const Archives& A, const std::string& name) {
    std::string key = lower(name);
    auto it = g_cube.find(key);
    if (it != g_cube.end()) return it->second;
    GLuint t = 0;
    std::string p = A.findTexture(key);
    std::vector<uint8_t> d; Image f[6];
    const bool loaded = !p.empty() && A.read(p, d);
    if (loaded && decodeDDSCube(d, f, 128)) {
        glGenTextures(1, &t); glBindTexture(GL_TEXTURE_CUBE_MAP, t);
        for (int i = 0; i < 6; i++)
            glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA8, f[i].w, f[i].h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f[i].rgba.data());
        glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
    } else if (p.empty()) LOGI("envmap missing: %s", name.c_str());
    else if (!loaded) LOGI("envmap read failed: %s", p.c_str());
    else LOGI("envmap not a supported DDS cubemap: %s", p.c_str());
    g_cube[key] = t;
    return t;
}

GLuint specPack(const Archives& A, const std::string& normal, const std::string& spec, int maxSize) {
    if (normal.empty() && spec.empty()) return 0;
    std::string key = lower(normal) + "|" + lower(spec);
    auto it = g_pack.find(key);
    if (it != g_pack.end()) return it->second;
    Image in, is; bool hn = false, hs = false;
    std::vector<uint8_t> d;
    if (!normal.empty()) { std::string p = A.findTexture(lower(normal)); hn = !p.empty() && A.read(p, d) && decodeDDS(d, in, maxSize); }
    if (!spec.empty()) { std::string p = A.findTexture(lower(spec)); hs = !p.empty() && A.read(p, d) && decodeDDS(d, is, maxSize); }
    GLuint t = 0;
    if (hn || hs) {
        int w = hn ? in.w : is.w, h = hn ? in.h : is.h;
        bool xa = false;   // DXT5nm: X в альфе
        if (hn) { double sr = 0; size_t N = (size_t)w * h; for (size_t i = 0; i < N; i += 7) sr += in.rgba[i * 4]; xa = sr / ((N + 6) / 7) > 245; }
        std::vector<uint8_t> px((size_t)w * h * 4);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            uint8_t* o = &px[((size_t)y * w + x) * 4];
            if (hn) { const uint8_t* s = &in.rgba[((size_t)y * w + x) * 4]; o[0] = xa ? s[3] : s[0]; o[1] = s[1]; } else { o[0] = 128; o[1] = 128; }
            if (hs) {
                const uint8_t* s = &is.rgba[((size_t)(y * is.h / h) * is.w + x * is.w / w) * 4];
                o[2] = (uint8_t)((s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8); o[3] = s[3];
            } else { o[2] = 40; o[3] = 90; }
        }
        glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    g_pack[key] = t;
    return t;
}

static float half2f(uint16_t h) {
    uint32_t s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023, f;
    if (e == 0) { if (m == 0) f = s << 31; else { e = 127 - 15 + 1; while (!(m & 1024)) { m <<= 1; e--; } m &= 1023; f = (s << 31) | (e << 23) | (m << 13); } }
    else if (e == 31) f = (s << 31) | 0x7F800000 | (m << 13);
    else f = (s << 31) | ((e + 112) << 23) | (m << 13);
    float r; memcpy(&r, &f, 4); return r;
}

struct SVert { float p[3]; float n[3]; float uv[2]; uint8_t j[4]; uint8_t w[4]; float t[4]; };

int SkinnedModel::bone(const std::string& name) const {
    for (size_t i = 0; i < sk.names.size(); i++) if (sk.names[i] == name) return (int)i;
    return -1;
}

bool SkinnedModel::load(const Archives& A, const std::string& base, const std::set<std::string>& parts) {
    dir = base.substr(0, base.find_last_of('/') + 1);
    std::vector<uint8_t> d, m, h;
    if (!A.read(base + ".rhs", d) || !A.read(base + ".rhsm", m) || m.size() < 0x2C) { error = "нет " + base + ".rhs/.rhsm"; return false; }
    // скелет: из <base>.hkt, иначе из любого .hkt папки (кроме ragdoll); берём самый большой
    std::vector<Skeleton> sks;
    std::vector<std::string> cand = {base + ".hkt"};
    for (auto& f : A.list(dir.c_str(), ".hkt")) if (f.find('/', dir.size()) == std::string::npos) cand.push_back(f);
    for (auto& f : cand) {
        if (!A.read(f, h)) continue;
        std::vector<Skeleton> s;
        loadHkt(h, &s, nullptr);
        for (auto& k : s) if (lower(k.name).rfind("ragdoll", 0) != 0 && !k.names.empty()) sks.push_back(std::move(k));
        if (!sks.empty()) break;
    }
    if (sks.empty()) { error = "нет скелета " + base; return false; }
    size_t best = 0;
    for (size_t i = 1; i < sks.size(); i++) if (sks[i].names.size() > sks[best].names.size()) best = i;
    sk = std::move(sks[best]);

    // @0x18 — число имён групп (у персонажей 0; у катаны "default", "ingame"), затем u32 64 (размер матрицы), u32 nmat, матрицы
    uint32_t nmat; memcpy(&nmat, &m[0x20], 4);
    size_t o = 0x24 + 64ull * nmat + 4;
    {
        uint32_t nn; memcpy(&nn, &m[0x18], 4);
        if (nn > 0 && nn < 16) {
            size_t q = 0x1C; bool okq = true;
            for (uint32_t i = 0; i < nn && okq; i++) { uint32_t l; if (q + 4 > m.size()) { okq = false; break; } memcpy(&l, &m[q], 4); q += 4 + l; }
            if (okq && q + 8 <= m.size()) { memcpy(&nmat, &m[q + 4], 4); o = q + 8 + 64ull * nmat + 4; }
        }
    }
    if (o + 4 > m.size()) {
        char hx[400]; int p = 0; for (size_t i = 0; i < std::min<size_t>(m.size(), 96) && p < 380; i++) p += snprintf(hx + p, sizeof hx - p, "%02x", m[i]);
        error = "rhsm (" + std::to_string(m.size()) + " байт, nmat " + std::to_string(nmat) + "): " + hx; return false;
    }
    uint32_t ns; memcpy(&ns, &m[o], 4); o += 4;
    uint32_t maxIdx = 0;
    std::vector<std::string> names;
    for (uint32_t i = 0; i < ns && o + 4 <= m.size(); i++) {
        uint32_t l; memcpy(&l, &m[o], 4); o += 4;
        if (o + l + 44 > m.size()) break;
        Sub s{}; s.name.assign((const char*)&m[o], l); o += l + 24;
        memcpy(&s.iStart, &m[o + 4], 4); memcpy(&s.triCount, &m[o + 8], 4); o += 20;
        maxIdx = std::max(maxIdx, s.iStart + 3 * s.triCount);
        std::string ln = lower(s.name);
        size_t c = ln.find(':');
        s.visible = ln.rfind("xray", 0) != 0 && (c == std::string::npos ? true : parts.count(ln.substr(0, c)) > 0);
        subs.push_back(s);
    }
    // материалы подсеток
    if (o + 4 <= m.size()) {
        uint32_t nb; memcpy(&nb, &m[o], 4); o += 4;
        auto rs = [&](std::string& out) {
            if (o + 4 > m.size()) return false;
            uint32_t l; memcpy(&l, &m[o], 4); o += 4;
            if (l > 4096 || o + l > m.size()) return false;
            out.assign((const char*)&m[o], l); o += l; return true;
        };
        for (uint32_t i = 0; i < nb && o + 4 <= m.size(); i++) {
            uint32_t np; memcpy(&np, &m[o], 4); o += 4;
            std::string diff, nrm, spc, emi, mtl, k, v;
            for (uint32_t p = 0; p < np; p++) {
                if (!rs(k) || !rs(v)) break;
                if (k == "Diffuse") diff = v; else if (k == "Normal") nrm = v; else if (k == "Specular") spc = v;
                else if (k == "Emissive") emi = v; else if (k == "Material") mtl = v;
            }
            if (i < subs.size()) {
                subs[i].tex = diff.empty() ? 0 : gameTexture(A, diff);
                subs[i].ntex = specPack(A, nrm, spc, 512);
                if (subs[i].tex && !mats.count(subs[i].tex) && (!emi.empty() || !mtl.empty())) {
                    Mat mt;
                    if (!emi.empty() && !A.findTexture(lower(emi)).empty()) mt.etex = gameTexture(A, emi);
                    std::vector<uint8_t> md;
                    std::string mp = dir + "materials/" + lower(mtl) + ".mat";
                    if (!mtl.empty() && A.read(mp, md)) {
                        mt.fromMat = true;
                        std::map<std::string, std::string> pr;
                        std::string s(md.begin(), md.end());
                        size_t a = 0;
                        while (a < s.size()) {
                            size_t e = s.find('\n', a); if (e == std::string::npos) e = s.size();
                            std::string ln = s.substr(a, e - a); a = e + 1;
                            size_t q = ln.find('=');
                            if (q == std::string::npos) continue;
                            auto tr = [](std::string t) { size_t x = t.find_first_not_of(" \t\r\""), y = t.find_last_not_of(" \t\r\""); return x == std::string::npos ? std::string() : t.substr(x, y - x + 1); };
                            pr[tr(ln.substr(0, q))] = tr(ln.substr(q + 1));
                        }
                        auto vec = [&](const char* key, float* out, int n) {
                            auto it = pr.find(key); if (it == pr.end()) return false;
                            std::string t = it->second; for (auto& ch : t) if (ch == '(' || ch == ')' || ch == ',') ch = ' ';
                            float r[4]; int got = sscanf(t.c_str(), "%f %f %f %f", &r[0], &r[1], &r[2], &r[3]);
                            if (got <= 0) return false;
                            for (int j = 0; j < n; j++) out[j] = r[got == 1 ? 0 : std::min(j, got - 1)];
                            return true;
                        };
                        vec("fEmissiveMultiplier", mt.em, 3);
                        vec("fSpecularMultiplier", &mt.spec, 1);
                        std::string cp = pr["CustomParams"];
                        if (cp.find("USE_ENVMAP") != std::string::npos && !pr["EnvMap"].empty()) {
                            mt.env = gameCube(A, pr["EnvMap"]);
                            float kk[4] = {1, 1, 1, 0};
                            auto it = pr.find("fEnvMapMultiplier");
                            if (it != pr.end() && it->second.find('(') == std::string::npos) kk[0] = (float)atof(it->second.c_str());
                            else vec("fEnvMapMultiplier", kk, 4);
                            mt.envK[0] = kk[0]; mt.envK[1] = std::min(1.f, std::max(0.f, kk[1])); mt.envK[2] = std::max(0.05f, kk[2]);
                            mt.envCol = cp.find("USE_ENVMAP_COLORED") != std::string::npos;
                        }
                    }
                    if (mt.etex || mt.fromMat) mats[subs[i].tex] = mt;
                    LOGI("skin mat %s: emissive %s x%.2f, spec x%.2f, env %s", mtl.c_str(), mt.etex ? "да" : "нет", mt.em[0], mt.spec, mt.env ? "да" : "нет");
                }
            }
        }
    }
    if (2ull * maxIdx > d.size()) { error = "индексы"; return false; }
    size_t V = (d.size() - 2ull * maxIdx) / 32;
    const uint16_t* ind = (const uint16_t*)&d[32 * V];
    std::vector<SVert> vs(V);
    for (int k = 0; k < 3; k++) { bmin[k] = 1e30f; bmax[k] = -1e30f; }
    for (size_t i = 0; i < V; i++) {
        const uint8_t* s = &d[32 * i];
        uint16_t hp[3]; memcpy(hp, s, 6);
        for (int k = 0; k < 3; k++) { vs[i].p[k] = half2f(hp[k]); bmin[k] = std::min(bmin[k], vs[i].p[k]); bmax[k] = std::max(bmax[k], vs[i].p[k]); }
        uint16_t hu[2]; memcpy(hu, s + 20, 4);
        vs[i].uv[0] = half2f(hu[0]); vs[i].uv[1] = half2f(hu[1]);
        memcpy(vs[i].w, s + 24, 4); memcpy(vs[i].j, s + 28, 4);
        for (int k = 0; k < 4; k++) if (vs[i].j[k] >= sk.names.size()) { vs[i].j[k] = 0; vs[i].w[k] = 0; }
        if (!vs[i].w[0] && !vs[i].w[1] && !vs[i].w[2] && !vs[i].w[3]) vs[i].w[0] = 255;
    }
    // нормали по граням (как в музее: в файле они ненадёжны)
    for (uint32_t t = 0; t + 2 < maxIdx; t += 3) {
        uint32_t a = ind[t], b = ind[t + 1], c = ind[t + 2];
        if (a >= V || b >= V || c >= V) continue;
        float e1[3], e2[3], n[3];
        for (int k = 0; k < 3; k++) { e1[k] = vs[b].p[k] - vs[a].p[k]; e2[k] = vs[c].p[k] - vs[a].p[k]; }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1]; n[1] = e1[2] * e2[0] - e1[0] * e2[2]; n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        for (uint32_t q : {a, b, c}) for (int k = 0; k < 3; k++) vs[q].n[k] += n[k];
    }
    for (auto& v : vs) { float l = sqrtf(v.n[0] * v.n[0] + v.n[1] * v.n[1] + v.n[2] * v.n[2]); if (l > 1e-9f) for (float& x : v.n) x /= l; else v.n[2] = 1; }
    {   // тангенты по UV (для карт нормалей): T и B на треугольник, сумма по вершинам, знак — ориентация
        std::vector<float> bt(V * 3, 0.f);
        for (uint32_t t = 0; t + 2 < maxIdx; t += 3) {
            uint32_t a = ind[t], b = ind[t + 1], c = ind[t + 2];
            if (a >= V || b >= V || c >= V) continue;
            float e1[3], e2[3];
            for (int k = 0; k < 3; k++) { e1[k] = vs[b].p[k] - vs[a].p[k]; e2[k] = vs[c].p[k] - vs[a].p[k]; }
            float du1 = vs[b].uv[0] - vs[a].uv[0], dv1 = vs[b].uv[1] - vs[a].uv[1], du2 = vs[c].uv[0] - vs[a].uv[0], dv2 = vs[c].uv[1] - vs[a].uv[1];
            float det = du1 * dv2 - du2 * dv1;
            if (fabsf(det) < 1e-12f) continue;
            float r = 1.f / det, T[3], B[3];
            for (int k = 0; k < 3; k++) { T[k] = (e1[k] * dv2 - e2[k] * dv1) * r; B[k] = (e2[k] * du1 - e1[k] * du2) * r; }
            for (uint32_t q : {a, b, c}) for (int k = 0; k < 3; k++) { vs[q].t[k] += T[k]; bt[q * 3 + k] += B[k]; }
        }
        for (size_t i = 0; i < V; i++) {
            float* t = vs[i].t; const float* n = vs[i].n;
            float d = t[0] * n[0] + t[1] * n[1] + t[2] * n[2];
            for (int k = 0; k < 3; k++) t[k] -= n[k] * d;
            float l = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
            if (l > 1e-9f) for (int k = 0; k < 3; k++) t[k] /= l; else { t[0] = 1; t[1] = 0; t[2] = 0; }
            float c[3] = {n[1] * t[2] - n[2] * t[1], n[2] * t[0] - n[0] * t[2], n[0] * t[1] - n[1] * t[0]};
            t[3] = c[0] * bt[i * 3] + c[1] * bt[i * 3 + 1] + c[2] * bt[i * 3 + 2] < 0 ? -1.f : 1.f;
        }
    }

    glGenVertexArrays(1, &vao); glBindVertexArray(vao);
    glGenBuffers(1, &vbo); glBindBuffer(GL_ARRAY_BUFFER, vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(SVert) * V, vs.data(), GL_STATIC_DRAW);
    vraw.assign((const uint8_t*)vs.data(), (const uint8_t*)vs.data() + sizeof(SVert) * V); vcount = V;
    allInd.assign(ind, ind + maxIdx);
    for (auto& s : subs) {   // центр и главная кость подсетки (для обломков)
        std::vector<float> wsum(sk.names.size() + 1, 0.f);
        double c[3] = {0, 0, 0}; int n = 0;
        for (uint32_t i = s.iStart; i < s.iStart + 3 * s.triCount && i < maxIdx; i++) {
            uint32_t v = ind[i]; if (v >= V) continue;
            for (int k = 0; k < 3; k++) c[k] += vs[v].p[k];
            for (int k = 0; k < 4; k++) if (vs[v].j[k] < wsum.size()) wsum[vs[v].j[k]] += vs[v].w[k];
            n++;
        }
        if (n) for (int k = 0; k < 3; k++) s.c[k] = (float)(c[k] / n);
        s.bone = (int)(std::max_element(wsum.begin(), wsum.end()) - wsum.begin());
    }
    for (auto& s : subs) {   // светящиеся части оружия NRG: FX_1_sphere_mesh..FX_5_torus_knot_mesh, FX_refraction_sphere_mesh
        std::string ln = lower(s.name);
        if (ln.rfind("fx_", 0) != 0) continue;
        bool refr = ln.find("refraction") != std::string::npos;
        s.fx = refr ? 2 : 1;
        s.tex = gameTexture(A, refr ? "FX_refraction_e" : "FX_3_e");
        s.ntex = 0;
    }
    glGenBuffers(1, &ibo);
    rebuild();
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)24);
    glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_BYTE, sizeof(SVert), (void*)32);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SVert), (void*)36);
    glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)40);
    glBindVertexArray(0);
    LOGI("skinned %s: %zu verts, %zu subs, %zu groups, %zu bones (skeleton '%s')", base.c_str(), V, subs.size(), groups.size(), sk.names.size(), sk.name.c_str());
    return true;
}

const Clip* SkinnedModel::clip(const Archives& A, const std::string& name) {
    auto it = clips.find(name);
    if (it != clips.end()) return it->second.get();
    std::unique_ptr<Clip> c;
    std::vector<uint8_t> d;
    std::string p = dir + "animations/" + name + ".hkt";
    if (A.read(p, d)) {
        std::vector<Clip> cl; std::string err;
        loadHkt(d, nullptr, &cl, &err);
        if (!cl.empty()) { c.reset(new Clip(std::move(cl[0]))); c->name = name; }
        else LOGI("anim %s: %s", p.c_str(), err.c_str());
    } else LOGI("anim missing: %s", p.c_str());
    Clip* r = c.get();
    clips[name] = std::move(c);
    return r;
}

static void svertAttribs() {
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)12);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)24);
    glEnableVertexAttribArray(3); glVertexAttribIPointer(3, 4, GL_UNSIGNED_BYTE, sizeof(SVert), (void*)32);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(SVert), (void*)36);
    glEnableVertexAttribArray(5); glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, sizeof(SVert), (void*)40);
}

GLuint SkinnedModel::splitVao(const std::vector<int>& bonePiece) {
    if (!vcount || vraw.size() < sizeof(SVert) * vcount) return 0;
    std::string key; for (int b : bonePiece) { key += std::to_string(b); key += ','; }
    auto it = splits.find(key);
    if (it != splits.end()) return it->second.first;
    if (splits.size() >= 12) return 0;   // разных раскладок немного (голова/руки/ноги); больше — без разрыва
    std::vector<SVert> vs(vcount);
    memcpy(vs.data(), vraw.data(), sizeof(SVert) * vcount);
    auto pc = [&](int j) { return j < (int)bonePiece.size() ? bonePiece[j] : -1; };
    for (SVert& v : vs) {
        int best = -1, bw = -1;
        for (int k = 0; k < 4; k++) {   // кусок с наибольшим суммарным весом
            if (!v.w[k]) continue;
            int P = pc(v.j[k]), s = 0;
            for (int q = 0; q < 4; q++) if (v.w[q] && pc(v.j[q]) == P) s += v.w[q];
            if (s > bw) { bw = s; best = P; }
        }
        if (bw <= 0) continue;
        int sum = 0;
        for (int k = 0; k < 4; k++) { if (pc(v.j[k]) != best) v.w[k] = 0; sum += v.w[k]; }
        if (sum <= 0 || sum == 255) continue;
        int acc = 0, last = -1;
        for (int k = 0; k < 4; k++) if (v.w[k]) { v.w[k] = (uint8_t)(v.w[k] * 255 / sum); acc += v.w[k]; last = k; }
        if (last >= 0) v.w[last] = (uint8_t)(v.w[last] + 255 - acc);
    }
    GLuint a = 0, b = 0;
    glGenVertexArrays(1, &a); glBindVertexArray(a);
    glGenBuffers(1, &b); glBindBuffer(GL_ARRAY_BUFFER, b);
    glBufferData(GL_ARRAY_BUFFER, sizeof(SVert) * vcount, vs.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    svertAttribs();
    glBindVertexArray(0);
    splits[key] = {a, b};
    return a;
}

void SkinnedModel::destroy() {
    for (auto& kv : splits) { glDeleteVertexArrays(1, &kv.second.first); glDeleteBuffers(1, &kv.second.second); }
    splits.clear();
    if (vbo) glDeleteBuffers(1, &vbo);
    if (ibo) glDeleteBuffers(1, &ibo);
    if (vao) glDeleteVertexArrays(1, &vao);
    vao = vbo = ibo = 0;
}

static const int MAX_BONES = 160;

static const char* SVS = R"(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNrm;
layout(location=2) in vec2 aUV;
layout(location=3) in uvec4 aJ;
layout(location=4) in vec4 aW;
layout(location=5) in vec4 aTan;
layout(std140) uniform Bones { mat4 uB[160]; };
uniform mat4 uVP, uModel;
uniform vec3 uCam;
uniform float uFx, uTime;
out vec2 vUV; out vec3 vN; out vec3 vW; out vec4 vT; out vec3 vP;
void main(){
  float s = aW.x + aW.y + aW.z + aW.w;
  vec4 w = aW / max(s, 0.001);
  mat4 sk = uB[aJ.x]*w.x + uB[aJ.y]*w.y + uB[aJ.z]*w.z + uB[aJ.w]*w.w;
  vec3 ap = aPos;
  // fGeometryDistortParams шара: лёгкое колыхание поверхности
  if (uFx > 0.5 && uFx < 1.5) ap += aNrm * (sin(uTime * 7.0 + aPos.x * 60.0 + aPos.z * 45.0) * 0.004);
  vec4 p = uModel * (sk * vec4(ap,1.0));
  gl_Position = uVP * p;
  vN = mat3(uModel) * (mat3(sk) * aNrm);
  vT = vec4(mat3(uModel) * (mat3(sk) * aTan.xyz), aTan.w);
  vUV = aUV; vW = p.xyz; vP = aPos;
})";

static std::string skinFS() {
    return std::string(R"(#version 300 es
precision highp float;
in vec2 vUV; in vec3 vN; in vec3 vW; in vec4 vT; in vec3 vP;
uniform float uMetal;
uniform sampler2D uTex;
uniform sampler2D uNrm; uniform float uHasN;
uniform vec3 uFog, uCam; uniform float uFogD, uFogM, uFlash;
uniform float uFx, uTime;
uniform sampler2D uEmT; uniform vec4 uEm;       // свечение: множитель, есть карта
uniform float uSpecMul;                          // 1.6 без .mat, иначе 1.3 * fSpecularMultiplier (как в шейдере уровня)
uniform samplerCube uEnv; uniform vec4 uEnvK;    // отражение: сила, смешение нормали, степень; есть куб (w>1.5 — цветное)
out vec4 o;
)") + HR_LIGHT_GLSL + R"(
void main(){
  if (uFx > 0.5) {   // свечение (складывается с кадром): EmissiveUVScaleScroll + Fresnel
    vec3 nn = normalize(vN), vv = normalize(uCam - vW);
    float fr = 1.0 - abs(dot(nn, vv));
    if (uFx < 1.5) {
      vec3 e = texture(uTex, vUV + vec2(0.4) * uTime).rgb;
      o = vec4(e * 1.15 + vec3(0.55, 0.8, 1.0) * pow(fr, 9.37) * 1.2, 1.0);
    } else {
      // fx_refraction.mat: молнии FX_refraction_e x8 (fEmissiveMultiplier), прокрутка (0.2, 0.3); без HDR —
      // контраст: дымка гаснет, прожилки ярко; второй слой встречной прокрутки даёт мерцание разрядов
      vec3 e = texture(uTex, vUV + vec2(0.2, 0.3) * uTime).rgb;
      vec3 e2 = texture(uTex, vUV * 1.37 + vec2(-0.27, 0.19) * uTime).rgb;
      vec3 v = e * e * 2.6 + e2 * e2 * e2 * 1.4 * (0.6 + 0.4 * sin(uTime * 23.0));
      o = vec4(min(v, vec3(1.6)) + e * 0.06 + vec3(0.35, 0.6, 1.0) * pow(fr, 2.8) * 0.35, 1.0);
    }
    return;
  }
  vec4 c = texture(uTex, vUV);
  if (c.a < 0.3) discard;
  vec3 n = normalize(vN);
  vec3 n0 = n;
  float envMask = 1.0;
  float dc = length(vW - uCam);
  if (uHasN > 0.5 && dc < HR_SPEC_FAR) {
    vec4 d = texture(uNrm, vUV);
    envMask = d.a;
    vec2 xy = d.rg * 2.0 - 1.0;
    vec3 tn = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy, xy))));
    vec3 T = vT.xyz - n * dot(vT.xyz, n);
    float tl = dot(T, T);
    if (tl > 1e-6) {
      T *= inversesqrt(tl);
      vec3 B = cross(n, T) * vT.w;
      n = normalize(T * tn.x + B * tn.y + n * tn.z);
    }
    gSpecK = d.b * uSpecMul * (1.0 - smoothstep(HR_SPEC_NEAR, HR_SPEC_FAR, dc));
    gSpecP = 8.0 + d.a * d.a * 90.0;
    gView = normalize(uCam - vW);
  }
  if (uMetal > 0.5) {   // почти чёрное на оружии -> потёртый тёмный металл с бликом (шлифовка вдоль ствола + пятна)
    float l = max(c.r, max(c.g, c.b));
    float k = 1.0 - smoothstep(0.035, 0.09, l);
    if (k > 0.0) {
      vec3 q = vP * 38.0;
      float br = fract(sin(dot(floor(vec2(q.y * 9.0, q.z * 9.0)), vec2(12.9898, 78.233))) * 43758.5453);
      float sp = sin(q.x * 1.7 + sin(q.y * 2.3) * 2.0 + q.z * 1.1) * 0.5 + 0.5;
      vec2 cl = floor(vP.xy * 14.0 + vP.z * 7.0);
      float rs = fract(sin(dot(cl, vec2(41.3, 289.1))) * 15731.7);   // пятна ржавчины, как на остальном стволе
      vec3 m = mix(vec3(0.17, 0.165, 0.16), vec3(0.24, 0.17, 0.13), smoothstep(0.55, 0.95, rs) * 0.7) * (0.82 + 0.1 * br + 0.14 * sp);
      c.rgb = mix(c.rgb, m, k);
      gSpecK = mix(gSpecK, 0.45, k); gSpecP = mix(gSpecP, 22.0, k); gView = normalize(uCam - vW);
    }
  }
  if (uEm.w > 0.5) gEmis = texture(uEmT, vUV).rgb * uEm.rgb;
  if (uEnvK.w > 0.5) {   // EnvReflection: reflect(viewDir, N).xzy
    vec3 ne = normalize(mix(n0, n, uEnvK.y));
    vec3 e = pow(texture(uEnv, reflect(normalize(vW - uCam), ne).xzy).rgb, vec3(uEnvK.z)) * uEnvK.x;
    if (uEnvK.w > 1.5) e = dot(e, vec3(0.299, 0.587, 0.114)) * c.rgb;
    gEnv = e * envMask;
  }
  vec3 lit = hrLight(c.rgb, n, vW);
  lit = mix(lit, vec3(1.0,0.35,0.2), uFlash);
  lit = mix(lit, uFog, clamp(1.0 - exp(-uFogD*length(vW - uCam)), 0.0, uFogM));
  o = vec4(lit, 1.0);
})";
}

bool SkinRenderer::init() {
    prog = compileProgram(SVS, skinFS().c_str());
    lu = new LightUniforms(); lu->init(prog);
    uVP = glGetUniformLocation(prog, "uVP"); uModel = glGetUniformLocation(prog, "uModel"); uCam = glGetUniformLocation(prog, "uCam");
    uFog = glGetUniformLocation(prog, "uFog"); uFogD = glGetUniformLocation(prog, "uFogD"); uFogM = glGetUniformLocation(prog, "uFogM");
    uTex = glGetUniformLocation(prog, "uTex"); uFlash = glGetUniformLocation(prog, "uFlash");
    uNrm = glGetUniformLocation(prog, "uNrm"); uHasN = glGetUniformLocation(prog, "uHasN");
    uFx = glGetUniformLocation(prog, "uFx"); uTime = glGetUniformLocation(prog, "uTime"); uMetal = glGetUniformLocation(prog, "uMetal");
    uEmT = glGetUniformLocation(prog, "uEmT"); uEm = glGetUniformLocation(prog, "uEm"); uSpecMul = glGetUniformLocation(prog, "uSpecMul");
    uEnv = glGetUniformLocation(prog, "uEnv"); uEnvK = glGetUniformLocation(prog, "uEnvK");
    GLuint bi = glGetUniformBlockIndex(prog, "Bones");
    glUniformBlockBinding(prog, bi, 0);
    glGenBuffers(1, &ubo); glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    glBufferData(GL_UNIFORM_BUFFER, 64 * MAX_BONES, nullptr, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_UNIFORM_BUFFER, 0);
    return prog != 0;
}

void SkinRenderer::begin(const float* viewProj, const float* cam, const float* fog, float fogD, float fogMax) {
    glUseProgram(prog);
    glUniformMatrix4fv(uVP, 1, GL_FALSE, viewProj);
    glUniform3fv(uCam, 1, cam);
    glUniform3fv(uFog, 1, fog); glUniform1f(uFogD, fogD); glUniform1f(uFogM, fogMax);
    glUniform1i(uTex, 0);
    glUniform1i(uNrm, 1);
    glUniform1i(uEmT, 2); glUniform1i(uEnv, 3);
    glActiveTexture(GL_TEXTURE0);
    glBindBufferBase(GL_UNIFORM_BUFFER, 0, ubo);
    glDisable(GL_BLEND); glDepthMask(GL_TRUE); glDisable(GL_CULL_FACE);
}

// один вызов отрисовки на текстуру: собираем индексы видимых подсеток
void SkinnedModel::rebuild() {
    // A submesh belongs to a single damage group. One shared index buffer
    // serves every instance, regardless of which pieces are still attached.
    std::vector<uint16_t> packed;
    auto buildGroups = [&](std::vector<Group>& out, bool body) {
        std::map<std::tuple<GLuint, GLuint, uint8_t, uint8_t>, std::vector<uint16_t>> byTex;
        for (const auto& s : subs) {
            if (!s.visible || !s.tex || s.fx || (body && s.debris) || s.iStart + 3 * s.triCount > allInd.size()) continue;
            uint8_t views = Standard;
            if (localAvatar) {
                const std::string name = lower(s.name);
                views = FullAvatar;
                if (name == "mesh_body" || name == "mesh_body_lower") views |= Standard;
                if (name == "mesh_body_lower") views |= Legs;
            }
            auto& v = byTex[{s.tex, s.ntex, s.part, views}];
            v.insert(v.end(), allInd.begin() + s.iStart, allInd.begin() + s.iStart + 3 * s.triCount);
        }
        out.clear();
        for (const auto& kv : byTex) {
            out.push_back({std::get<0>(kv.first), (uint32_t)packed.size(), (uint32_t)kv.second.size(), std::get<1>(kv.first), std::get<2>(kv.first), std::get<3>(kv.first)});
            packed.insert(packed.end(), kv.second.begin(), kv.second.end());
        }
    };
    buildGroups(groups, false);
    buildGroups(bodyGroups, true);
    {
        pieces.clear();
        for (size_t i = 0; i < subs.size(); i++) {
            auto& s = subs[i];
            bool separable = s.debris || (s.part & (GorillaDamage::Belly | GorillaDamage::Left | GorillaDamage::Right));
            if (!s.visible || !s.tex || s.fx || !separable || s.iStart + 3 * s.triCount > allInd.size()) continue;
            pieces.push_back({s.tex, s.ntex, (uint32_t)packed.size(), 3 * s.triCount, (int)i});
            packed.insert(packed.end(), allInd.begin() + s.iStart, allInd.begin() + s.iStart + 3 * s.triCount);
        }
    }
    fxGroups.clear();
    for (int pass = 1; pass <= 2; pass++)   // сначала шар, потом стеклянная сфера вокруг
        for (auto& s : subs)
            if (s.visible && s.tex && s.fx == pass && s.iStart + 3 * s.triCount <= allInd.size()) {
                fxGroups.push_back({s.tex, (uint32_t)packed.size(), 3 * s.triCount, s.fx});
                packed.insert(packed.end(), allInd.begin() + s.iStart, allInd.begin() + s.iStart + 3 * s.triCount);
            }
    if (vao) glBindVertexArray(vao);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, 2ll * packed.size(), packed.data(), GL_STATIC_DRAW);
}

void SkinnedModel::setVisibleOnly(const std::set<std::string>& names) {
    if (!vao || names.empty()) return;
    int n = 0;
    for (auto& s : subs) { s.visible = names.count(lower(s.name)) > 0; n += s.visible; }
    rebuild();
    glBindVertexArray(0);
    LOGI("versions: %d of %zu meshes visible", n, subs.size());
}

void SkinnedModel::markDebris(const std::set<std::string>& names) {
    if (!vao) return;
    int n = 0;
    for (auto& s : subs) { s.debris = names.count(lower(s.name)) > 0; n += s.debris && s.visible; }
    rebuild();
    glBindVertexArray(0);
    LOGI("debris: %d of %zu meshes", n, subs.size());
}

void SkinnedModel::setHidden(const std::set<std::string>& meshes) {
    if (!vao) return;
    for (auto& s : subs) {
        std::string ln = lower(s.name);
        s.visible = ln.rfind("xray", 0) != 0 && !meshes.count(ln) && !meshes.count(s.name);
    }
    rebuild();
    glBindVertexArray(0);
}

void SkinRenderer::bindMat(const SkinnedModel& m, GLuint tex) {
    auto it = m.mats.find(tex);
    if (it == m.mats.end() || unlit) {
        glUniform4f(uEm, 0, 0, 0, 0); glUniform1f(uSpecMul, 1.6f); glUniform4f(uEnvK, 0, 0, 1, 0);
        return;
    }
    const SkinnedModel::Mat& mt = it->second;
    if (mt.etex) { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, mt.etex); }
    if (mt.env) { glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_CUBE_MAP, mt.env); }
    glActiveTexture(GL_TEXTURE0);
    glUniform4f(uEm, mt.em[0] * emScale, mt.em[1] * emScale, mt.em[2] * emScale, mt.etex && emScale > 0.001f ? 1.f : 0.f);
    glUniform1f(uSpecMul, mt.fromMat ? 1.3f * mt.spec : 1.6f);
    if (mt.env) glUniform4f(uEnvK, mt.envK[0] * envMul, mt.envK[1], mt.envK[2], mt.envCol ? 2.f : 1.f); else glUniform4f(uEnvK, 0, 0, 1, 0);
}

void SkinRenderer::drawPieces(const SkinnedModel& m, const std::vector<float>& palette, const float* models, const int* idx, int n) {
    if (n <= 0) return;
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, 4 * std::min<size_t>(palette.size(), 16 * MAX_BONES), palette.data());
    glUniform1f(uFlash, 0.f); glUniform1f(uMetal, m.darkMetal ? 1.f : 0.f);
    if (lightLevel && !unlit) {
        lightLevel->applyArea(*lu, origin);
        float c[3] = {models[12] + origin[0], models[13] + origin[1], models[14] + origin[2] + 0.8f};
        lightLevel->applyLightsAt(*lu, c, 3.f);
    } else {
        glUniform1f(lu->lit, 0.f);
        glUniform4f(lu->gains,1.f,1.f,1.f,1.f);
    }
    glBindVertexArray(m.vao);
    GLuint lastT = ~0u;
    for (int i = 0; i < n; i++) {
        const auto& p = m.pieces[idx[i]];
        glUniformMatrix4fv(uModel, 1, GL_FALSE, models + 16 * i);
        if (p.tex != lastT) {
            lastT = p.tex;
            glBindTexture(GL_TEXTURE_2D, p.tex);
            bindMat(m, p.tex);
            if (p.ntex && normalMaps && !unlit) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, p.ntex); glActiveTexture(GL_TEXTURE0); glUniform1f(uHasN, 1.f); }
            else glUniform1f(uHasN, 0.f);
        }
        glDrawElements(GL_TRIANGLES, p.count, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(p.first * 2));
    }
    glBindVertexArray(0);
}

void SkinRenderer::draw(const SkinnedModel& m, const float* model, const std::vector<float>& palette, float flash, bool bodyOnly, GLuint vaoOverride, uint8_t detached, SkinnedModel::View view) {
    glBindBuffer(GL_UNIFORM_BUFFER, ubo);
    glBufferSubData(GL_UNIFORM_BUFFER, 0, 4 * std::min<size_t>(palette.size(), 16 * MAX_BONES), palette.data());
    glUniformMatrix4fv(uModel, 1, GL_FALSE, model);
    glUniform1f(uFlash, flash);
    glUniform1f(uMetal, m.darkMetal ? 1.f : 0.f);
    if (lightLevel && !unlit) {
        lightLevel->applyArea(*lu, origin, std::max(0.f, ambBoost));
        float c[3] = {model[12] + origin[0], model[13] + origin[1], model[14] + origin[2] + 0.8f};
        lightLevel->applyLightsAt(*lu, c, 1.2f);
    } else {
        glUniform1f(lu->lit, 0.f);
        glUniform4f(lu->gains,1.f,1.f,1.f,1.f);
    }
    glBindVertexArray(vaoOverride ? vaoOverride : m.vao);
    for (auto& g : bodyOnly ? m.bodyGroups : m.groups) {
        if (!(g.views & view)) continue;
        if (g.part && !GorillaDamage::visible(g.part, detached)) continue;
        glBindTexture(GL_TEXTURE_2D, g.tex);
        bindMat(m, g.tex);
        if (g.ntex && normalMaps && !unlit) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, g.ntex); glActiveTexture(GL_TEXTURE0); glUniform1f(uHasN, 1.f); }
        else glUniform1f(uHasN, 0.f);
        glDrawElements(GL_TRIANGLES, g.count, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(g.first * 2));
    }
    if (!m.fxGroups.empty()) {
        static const auto t0 = std::chrono::steady_clock::now();
        glUniform1f(uTime, std::chrono::duration<float>(std::chrono::steady_clock::now() - t0).count());
        glEnable(GL_BLEND); glBlendFunc(GL_ONE, GL_ONE); glDepthMask(GL_FALSE);
        for (auto& g : m.fxGroups) {
            glUniform1f(uFx, (float)g.fx);
            glBindTexture(GL_TEXTURE_2D, g.tex);
            glDrawElements(GL_TRIANGLES, g.count, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(g.first * 2));
        }
        glUniform1f(uFx, 0.f);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    }
    glBindVertexArray(0);
}

void SkinRenderer::end() { glBindBuffer(GL_UNIFORM_BUFFER, 0); }

void SkinRenderer::destroy() {
    delete lu; lu = nullptr;
    if (prog) glDeleteProgram(prog);
    if (ubo) glDeleteBuffers(1, &ubo);
    prog = ubo = 0;
}

void gameTexturesReset() {
    for (auto& kv : g_tex) if (kv.second) glDeleteTextures(1, &kv.second);
    g_tex.clear();
    for (auto& kv : g_pack) if (kv.second) glDeleteTextures(1, &kv.second);
    g_pack.clear();
}
