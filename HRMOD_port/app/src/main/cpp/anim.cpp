// HR Redux Mobile — распаковка анимаций Havok (сплайны, сжатые кватернионы). Автор: dimobox
#include "anim.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>
#include <android/log.h>
#ifndef LOGI
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)
#endif

void xformMatrix(const Xform& x, float* m) {
    float qx = x.q[0], qy = x.q[1], qz = x.q[2], qw = x.q[3];
    m[0] = (1 - 2 * (qy * qy + qz * qz)) * x.s[0]; m[1] = 2 * (qx * qy + qz * qw) * x.s[0]; m[2] = 2 * (qx * qz - qy * qw) * x.s[0]; m[3] = 0;
    m[4] = 2 * (qx * qy - qz * qw) * x.s[1]; m[5] = (1 - 2 * (qx * qx + qz * qz)) * x.s[1]; m[6] = 2 * (qy * qz + qx * qw) * x.s[1]; m[7] = 0;
    m[8] = 2 * (qx * qz + qy * qw) * x.s[2]; m[9] = 2 * (qy * qz - qx * qw) * x.s[2]; m[10] = (1 - 2 * (qx * qx + qy * qy)) * x.s[2]; m[11] = 0;
    m[12] = x.t[0]; m[13] = x.t[1]; m[14] = x.t[2]; m[15] = 1;
}

void mat4Mul(const float* a, const float* b, float* r) {
    float t[16];
    for (int c = 0; c < 4; c++) for (int i = 0; i < 4; i++)
        t[c * 4 + i] = a[i] * b[c * 4] + a[4 + i] * b[c * 4 + 1] + a[8 + i] * b[c * 4 + 2] + a[12 + i] * b[c * 4 + 3];
    memcpy(r, t, 64);
}

bool mat4Inverse(const float* m, float* inv) {
    float t[16];
    t[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    t[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    t[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    t[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    t[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    t[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    t[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    t[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    t[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    t[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    t[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    t[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    t[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    t[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    t[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    t[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    float det = m[0] * t[0] + m[1] * t[4] + m[2] * t[8] + m[3] * t[12];
    if (fabsf(det) < 1e-12f) return false;
    det = 1.f / det;
    for (int i = 0; i < 16; i++) inv[i] = t[i] * det;
    return true;
}

void Skeleton::computeInvBind() {
    size_t nb = names.size();
    std::vector<float> w(16 * nb);
    invBind.assign(16 * nb, 0);
    for (size_t i = 0; i < nb; i++) {
        float l[16]; xformMatrix(ref[i], l);
        int p = parents[i];
        if (p >= 0 && p < (int)i) mat4Mul(&w[16 * p], l, &w[16 * i]); else memcpy(&w[16 * i], l, 64);
        if (!mat4Inverse(&w[16 * i], &invBind[16 * i])) { float I[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}; memcpy(&invBind[16 * i], I, 64); }
    }
}

void skinPalette(const Skeleton& sk, const std::vector<Xform>& pose, std::vector<float>& world, std::vector<float>& palette) {
    size_t nb = sk.names.size();
    world.resize(16 * nb); palette.resize(16 * nb);
    for (size_t i = 0; i < nb; i++) {
        float l[16]; xformMatrix(pose[i], l);
        int p = sk.parents[i];
        if (p >= 0 && p < (int)i) mat4Mul(&world[16 * p], l, &world[16 * i]); else memcpy(&world[16 * i], l, 64);
        mat4Mul(&world[16 * i], &sk.invBind[16 * i], &palette[16 * i]);
    }
}

static void qnorm(float* q) {
    float n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (n > 1e-9f) for (int i = 0; i < 4; i++) q[i] /= n; else { q[0] = q[1] = q[2] = 0; q[3] = 1; }
}

static void nlerpQ(const float* a, const float* b, float t, float* r) {
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float s = d < 0 ? -1.f : 1.f;
    for (int i = 0; i < 4; i++) r[i] = a[i] * (1 - t) + b[i] * s * t;
    qnorm(r);
}

void Clip::motionAt(float time, float* o) const {
    o[0] = o[1] = o[2] = o[3] = 0;
    size_t n = motion.size() / 4;
    if (n == 0) return;
    if (n == 1) { memcpy(o, motion.data(), 16); return; }
    float d = motionDur > 0 ? motionDur : duration;
    float fp = d > 0 ? std::max(0.f, std::min(1.f, time / d)) * (n - 1) : 0;
    size_t i0 = (size_t)fp, i1 = std::min(i0 + 1, n - 1); float a = fp - i0;
    for (int k = 0; k < 4; k++) o[k] = motion[i0 * 4 + k] + (motion[i1 * 4 + k] - motion[i0 * 4 + k]) * a;
}

void Clip::sample(float time, bool loop, const Skeleton& sk, std::vector<Xform>& pose) const {
    pose = sk.ref;
    if (frames < 1 || tracks < 1) return;
    float fp = time / (frameDur > 0 ? frameDur : 1.f / 30);
    if (loop && frames > 1) { fp = fmodf(fp, (float)(frames - 1)); if (fp < 0) fp += frames - 1; }
    fp = std::max(0.f, std::min(fp, (float)(frames - 1)));
    int f0 = (int)fp, f1 = std::min(f0 + 1, frames - 1);
    float a = fp - f0;
    for (int t = 0; t < tracks; t++) {
        int b = t < (int)trackBone.size() ? trackBone[t] : t;
        if (b < 0 || b >= (int)pose.size()) continue;
        const Xform& x0 = data[f0 * tracks + t];
        const Xform& x1 = data[f1 * tracks + t];
        Xform& r = pose[b];
        for (int k = 0; k < 3; k++) { r.t[k] = x0.t[k] + (x1.t[k] - x0.t[k]) * a; r.s[k] = x0.s[k] + (x1.s[k] - x0.s[k]) * a; }
        nlerpQ(x0.q, x1.q, a, r.q);
    }
}

// ---------- hkaSplineCompressedAnimation ----------
static const int ROT_SIZE[6] = {4, 5, 6, 3, 2, 16};
static const int ROT_ALIGN[6] = {4, 1, 2, 1, 2, 4};
static size_t align(size_t o, size_t a) { return (o + a - 1) / a * a; }

static void finishQ(float x, float y, float z, int shift, bool neg, float* q) {
    float w = sqrtf(std::max(0.f, 1.f - x * x - y * y - z * z));
    if (neg) w = -w;
    float c[3] = {x, y, z}; int j = 0;
    for (int i = 0; i < 4; i++) q[i] = (i == shift) ? w : c[j++];
}

static bool decQuat(int qt, const uint8_t* b, float* q) {
    if (qt == 1) {   // THREECOMP40
        uint64_t v = 0; for (int i = 0; i < 5; i++) v |= (uint64_t)b[i] << (8 * i);
        const float f = 0.000345436f;
        float x = ((int)(v & 0xFFF) - 2047) * f, y = ((int)((v >> 12) & 0xFFF) - 2047) * f, z = ((int)((v >> 24) & 0xFFF) - 2047) * f;
        finishQ(x, y, z, (v >> 36) & 3, (v >> 38) & 1, q); return true;
    }
    if (qt == 2) {   // THREECOMP48
        uint16_t a, bb, c; memcpy(&a, b, 2); memcpy(&bb, b + 2, 2); memcpy(&c, b + 4, 2);
        int shift = ((bb >> 14) & 2) | ((a >> 15) & 1);
        const float f = 0.000043161f;
        float x = ((int)(a & 0x7FFF) - 0x3FFF) * f, y = ((int)(bb & 0x7FFF) - 0x3FFF) * f, z = ((int)(c & 0x7FFF) - 0x3FFF) * f;
        finishQ(x, y, z, shift, (c >> 15) & 1, q); return true;
    }
    if (qt == 5) { memcpy(q, b, 16); return true; }
    if (qt == 0) {   // POLAR32
        uint32_t cv; memcpy(&cv, b, 4);
        const float rfrac = 1.f / 1023.f, phifrac = (float)(M_PI / 2) / 511.f;
        float R = (float)((cv >> 18) & 1023) * rfrac; R = 1.f - R * R;
        float phiTheta = (float)(cv & 0x3FFFF);
        float phi = floorf(sqrtf(phiTheta)), theta = 0;
        if (phi > 0) { theta = (float)(M_PI / 4) * (phiTheta - phi * phi) / phi; phi = phifrac * phi; }
        float mag = sqrtf(std::max(0.f, 1.f - R * R));
        q[0] = sinf(phi) * cosf(theta) * mag; q[1] = sinf(phi) * sinf(theta) * mag; q[2] = cosf(phi) * mag; q[3] = R;
        if (cv & 0x10000000) q[0] = -q[0];
        if (cv & 0x20000000) q[1] = -q[1];
        if (cv & 0x40000000) q[2] = -q[2];
        if (cv & 0x80000000) q[3] = -q[3];
        return true;
    }
    return false;
}

// кривая: узлы + контрольные точки размерности dim
struct Curve {
    std::vector<float> knots;
    int deg = 0, dim = 0;
    std::vector<float> cps;   // n * dim
    void eval(float t, float* out) const {
        int n = (int)cps.size() / dim;
        if (n == 1) { memcpy(out, cps.data(), 4 * dim); return; }
        int p = std::min(deg, n - 1), k;
        if (t >= knots[n]) k = n - 1;
        else { k = p; while (k < n - 1 && !(knots[k] <= t && t < knots[k + 1])) k++; }
        float d[5][4];
        for (int j = 0; j <= p; j++) memcpy(d[j], &cps[(j + k - p) * dim], 4 * dim);
        for (int r = 1; r <= p; r++)
            for (int j = p; j >= r; j--) {
                float den = knots[j + 1 + k - r] - knots[j + k - p];
                float a = den != 0 ? (t - knots[j + k - p]) / den : 0;
                for (int c = 0; c < dim; c++) d[j][c] = (1 - a) * d[j - 1][c] + a * d[j][c];
            }
        memcpy(out, d[p], 4 * dim);
    }
};

struct Chan {   // вектор (позиция/масштаб) или вращение
    bool spline = false;
    Curve c;
    bool spl[3] = {false, false, false};
    float stat[3] = {0, 0, 0}, lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
    float q[4] = {0, 0, 0, 1};
};

struct Rd {
    const std::vector<uint8_t>& b; size_t o;
    bool ok(size_t k) const { return o + k <= b.size(); }
    uint8_t u8() { return o < b.size() ? b[o++] : 0; }
    uint16_t u16() { uint16_t v = 0; if (ok(2)) memcpy(&v, &b[o], 2); o += 2; return v; }
    float f() { float v = 0; if (ok(4)) memcpy(&v, &b[o], 4); o += 4; return v; }
};

static void readVec(Rd& r, uint8_t flags, int qz, float def, Chan& ch) {
    bool any = false;
    for (int i = 0; i < 3; i++) { ch.spl[i] = (flags >> (4 + i)) & 1; any |= ch.spl[i]; }
    bool sta[3]; for (int i = 0; i < 3; i++) sta[i] = (flags >> i) & 1;
    if (any) {
        ch.spline = true;
        int num = r.u16(), deg = r.u8();
        ch.c.deg = deg;
        for (int i = 0; i < num + deg + 2; i++) ch.c.knots.push_back((float)r.u8());
        r.o = align(r.o, 4);
        int dim = 0;
        for (int i = 0; i < 3; i++) {
            if (ch.spl[i]) { ch.lo[i] = r.f(); ch.hi[i] = r.f(); dim++; }
            else if (sta[i]) ch.stat[i] = r.f();
            else ch.stat[i] = def;
        }
        ch.c.dim = dim;
        for (int k = 0; k <= num; k++)
            for (int i = 0; i < 3; i++) if (ch.spl[i]) {
                float v = qz == 0 ? r.u8() / 255.f : r.u16() / 65535.f;
                ch.c.cps.push_back(ch.lo[i] + (ch.hi[i] - ch.lo[i]) * v);
            }
        r.o = align(r.o, 4);
        return;
    }
    for (int i = 0; i < 3; i++) ch.stat[i] = sta[i] ? r.f() : def;
}

static void evalVec(const Chan& ch, float t, float* out) {
    if (!ch.spline) { memcpy(out, ch.stat, 12); return; }
    float v[4]; ch.c.eval(t, v);
    int j = 0;
    for (int i = 0; i < 3; i++) out[i] = ch.spl[i] ? v[j++] : ch.stat[i];
}

static bool readRot(Rd& r, uint8_t flags, int qt, Chan& ch) {
    if (qt < 0 || qt > 5) return false;
    int sz = ROT_SIZE[qt], al = ROT_ALIGN[qt];
    if (flags & 0xF0) {
        ch.spline = true;
        int num = r.u16(), deg = r.u8();
        ch.c.deg = deg; ch.c.dim = 4;
        for (int i = 0; i < num + deg + 2; i++) ch.c.knots.push_back((float)r.u8());
        r.o = align(r.o, al);
        float prev[4] = {0, 0, 0, 1};
        for (int k = 0; k <= num; k++) {
            float q[4] = {0, 0, 0, 1};
            if (r.ok(sz) && !decQuat(qt, &r.b[r.o], q)) return false;
            r.o += sz;
            if (k > 0 && q[0] * prev[0] + q[1] * prev[1] + q[2] * prev[2] + q[3] * prev[3] < 0) for (float& x : q) x = -x;
            memcpy(prev, q, 16);
            ch.c.cps.insert(ch.c.cps.end(), q, q + 4);
        }
        r.o = align(r.o, 4);
        return true;
    }
    if (flags & 0x0F) {
        r.o = align(r.o, al);
        if (r.ok(sz) && !decQuat(qt, &r.b[r.o], ch.q)) return false;
        r.o += sz;
        r.o = align(r.o, 4);
    }
    return true;
}

static bool readSpline(const HkNode& a, Clip& c) {
    int ntr = (int)a.num("numberOfTransformTracks");
    int nframes = (int)a.num("numFrames"), nblocks = (int)a.num("numBlocks"), mfpb = (int)a.num("maxFramesPerBlock");
    const HkNode* dn = a.get("data");
    const HkNode* bo = a.get("blockOffsets");
    if (!dn || dn->kind != HkNode::Bytes || ntr <= 0 || nframes <= 0 || nblocks <= 0 || mfpb < 2) return false;
    const std::vector<uint8_t>& data = dn->bytes;
    std::vector<int64_t> offs = bo && bo->kind == HkNode::Ints ? bo->ints : std::vector<int64_t>{0};
    int mqs = (int)a.num("maskAndQuantizationSize", 0);
    if (mqs <= 0) mqs = 4 * ntr + (int)a.num("numberOfFloatTracks", 0);
    c.tracks = ntr; c.frames = nframes;
    c.frameDur = a.real("frameDuration", 1.f / 30); c.duration = a.real("duration", 0);
    if (getenv("HR_HKTDBG") && a.num("numberOfFloatTracks", 0) > 0) {   // отладка: поля и float-дорожки
        for (auto& m : a.mem) {
            const HkNode& v = m.second;
            if (v.kind == HkNode::Int) LOGI("hkt %s = %lld", m.first.c_str(), (long long)v.i);
            else if (v.kind == HkNode::Real) LOGI("hkt %s = %f", m.first.c_str(), v.f);
            else if (v.kind == HkNode::Ints) { std::string t; for (auto x : v.ints) t += std::to_string(x) + " "; LOGI("hkt %s = [%s]", m.first.c_str(), t.c_str()); }
            else if (v.kind == HkNode::Bytes) LOGI("hkt %s = bytes %zu", m.first.c_str(), v.bytes.size());
            else if (v.kind == HkNode::Floats) { std::string t; for (auto x : v.fl) t += std::to_string(x) + " "; LOGI("hkt %s = {%s}", m.first.c_str(), t.c_str()); }
            else LOGI("hkt %s kind %d", m.first.c_str(), (int)v.kind);
        }
        const HkNode* fb = a.get("floatBlockOffsets");
        if (dn && fb && fb->kind == HkNode::Ints && !fb->ints.empty()) {
            size_t o = (size_t)fb->ints[0]; std::string h; char x[4];
            for (size_t k = 0; k < 96 && o + k < dn->bytes.size(); k++) { snprintf(x, 4, "%02x", dn->bytes[o + k]); h += x; if (k % 4 == 3) h += ' '; }
            LOGI("hkt floatdata@%zu: %s", o, h.c_str());
            std::string hm; for (int k = 0; k < (int)a.num("numberOfFloatTracks", 0); k++) { snprintf(x, 4, "%02x", dn->bytes[4 * ntr + k]); hm += x; }
            LOGI("hkt float masks: %s", hm.c_str());
        }
    }
    c.data.resize((size_t)nframes * ntr);
    std::vector<Chan> P(ntr), R(ntr), S(ntr);
    for (int bi = 0; bi < (int)offs.size() && bi < nblocks; bi++) {
        size_t base = (size_t)offs[bi];
        if (base + 4ull * ntr > data.size()) return false;
        Rd r{data, align(base + mqs, 4)};
        for (int t = 0; t < ntr; t++) {
            const uint8_t* m = &data[base + 4 * t];
            P[t] = Chan(); R[t] = Chan(); S[t] = Chan();
            readVec(r, m[1], m[0] & 3, 0.f, P[t]);
            if (!readRot(r, m[2], (m[0] >> 2) & 0xF, R[t])) return false;
            readVec(r, m[3], (m[0] >> 6) & 3, 1.f, S[t]);
        }
        int f0 = bi * (mfpb - 1), f1 = (bi == nblocks - 1) ? nframes : std::min(nframes, f0 + mfpb - 1);
        if (bi == nblocks - 1) f1 = nframes;
        for (int f = f0; f < f1; f++) {
            float lt = (float)(f - f0);
            for (int t = 0; t < ntr; t++) {
                Xform& x = c.data[(size_t)f * ntr + t];
                evalVec(P[t], lt, x.t);
                if (R[t].spline) { R[t].c.eval(lt, x.q); qnorm(x.q); } else memcpy(x.q, R[t].q, 16);
                evalVec(S[t], lt, x.s);
            }
        }
    }
    return true;
}

static bool readInterleaved(const HkNode& a, Clip& c) {
    int ntr = (int)a.num("numberOfTransformTracks");
    const HkNode* tr = a.get("transforms");
    if (ntr <= 0 || !tr || tr->kind != HkNode::Floats || tr->stride < 11) return false;
    int st = tr->stride;
    int total = (int)(tr->fl.size() / st);
    int nf = total / ntr;
    if (nf < 1) return false;
    c.tracks = ntr; c.frames = nf;
    c.duration = a.real("duration", 0);
    c.frameDur = c.duration / std::max(nf - 1, 1);
    c.data.resize((size_t)nf * ntr);
    for (int i = 0; i < nf * ntr; i++) {
        const float* v = &tr->fl[(size_t)i * st];
        Xform& x = c.data[i];
        memcpy(x.t, v, 12); memcpy(x.q, v + 4, 16); memcpy(x.s, v + 8, 12);
    }
    return true;
}

bool loadHkt(const std::vector<uint8_t>& file, std::vector<Skeleton>* skels, std::vector<Clip>* clips, std::string* err) {
    HkTag tag;
    if (!tag.parse(file)) { if (err) *err = tag.error; return false; }
    if (skels) for (const HkNode* s : tag.find("hkaSkeleton")) {
        Skeleton k;
        const HkNode* nm = s->get("name"); if (nm && nm->kind == HkNode::Str) k.name = nm->s;
        const HkNode* bones = s->get("bones");
        if (bones && bones->kind == HkNode::List)
            for (size_t i = 0; i < bones->list.size(); i++) {
                const HkNode* bn = bones->list[i].get("name");
                k.names.push_back(bn && bn->kind == HkNode::Str ? bn->s : "bone" + std::to_string(i));
            }
        const HkNode* par = s->get("parentIndices");
        for (size_t i = 0; i < k.names.size(); i++) k.parents.push_back(par && par->kind == HkNode::Ints && i < par->ints.size() ? (int)par->ints[i] : -1);
        const HkNode* rp = s->get("referencePose");
        k.ref.resize(k.names.size());
        if (rp && rp->kind == HkNode::Floats && rp->stride >= 11)
            for (size_t i = 0; i < k.names.size() && (i + 1) * rp->stride <= rp->fl.size(); i++) {
                const float* v = &rp->fl[i * rp->stride];
                memcpy(k.ref[i].t, v, 12); memcpy(k.ref[i].q, v + 4, 16); memcpy(k.ref[i].s, v + 8, 12);
            }
        k.computeInvBind();
        skels->push_back(std::move(k));
    }
    if (clips) {
        auto addAnim = [&](const HkNode* a, const HkNode* bind) {
            Clip c;
            bool ok = a->s == "hkaSplineCompressedAnimation" ? readSpline(*a, c) : a->s == "hkaInterleavedUncompressedAnimation" ? readInterleaved(*a, c) : false;
            if (!ok) return;
            const HkNode* tb = bind ? bind->get("transformTrackToBoneIndices") : nullptr;
            if (tb && tb->kind == HkNode::Ints && !tb->ints.empty()) for (auto x : tb->ints) c.trackBone.push_back((int)x);
            else for (int t = 0; t < c.tracks; t++) c.trackBone.push_back(t);
            const HkNode* em = a->get("extractedMotion");   // Dynamic-анимации: смещение тела
            const HkNode* rf = em && em->kind == HkNode::Ref ? tag.obj(em->i) : nullptr;
            const HkNode* rs = rf ? rf->get("referenceFrameSamples") : nullptr;
            if (rs && rs->kind == HkNode::Floats && rs->stride == 4) c.motion = rs->fl;
            else if (rs && rs->kind == HkNode::List)
                for (auto& v : rs->list) if (v.kind == HkNode::Floats && v.fl.size() >= 4) c.motion.insert(c.motion.end(), v.fl.begin(), v.fl.begin() + 4);
            if (rf) c.motionDur = rf->real("duration", c.duration);
            clips->push_back(std::move(c));
        };
        auto binds = tag.find("hkaAnimationBinding");
        for (const HkNode* b : binds) {
            const HkNode* ar = b->get("animation");
            const HkNode* a = ar && ar->kind == HkNode::Ref ? tag.obj(ar->i) : nullptr;
            if (a) addAnim(a, b);
        }
        if (binds.empty()) {
            for (const HkNode* a : tag.find("hkaSplineCompressedAnimation")) addAnim(a, nullptr);
            for (const HkNode* a : tag.find("hkaInterleavedUncompressedAnimation")) addAnim(a, nullptr);
        }
    }
    return true;
}
