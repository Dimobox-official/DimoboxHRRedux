// HR Redux Mobile — столкновения. Автор: dimobox
#include "collision.h"
#include <algorithm>
#include <cmath>
#include <cstring>

static inline void sub3(const float* a, const float* b, float* r) { r[0] = a[0] - b[0]; r[1] = a[1] - b[1]; r[2] = a[2] - b[2]; }
static inline float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static inline void cross3(const float* a, const float* b, float* r) {
    r[0] = a[1] * b[2] - a[2] * b[1]; r[1] = a[2] * b[0] - a[0] * b[2]; r[2] = a[0] * b[1] - a[1] * b[0];
}

void Collision::clear() {
    tris.clear(); owner.clear(); tag.clear(); grpOff.clear(); cellStart.clear(); cellItems.clear();
    nx = ny = 0; boxes.clear(); stamp.clear(); stampId = 0;
    curOwner = curTag = lastBox = lastOwner = lastTag = -1;
}

bool Collision::alignStairRamp(float* m, const float* mn, const float* mx) const {
    // У части blocker_poch вращение задано в обратном направлении. В mid1
    // такой пандус пересекает лестницу поперёк. Сравниваем обе ориентации
    // с коллизией под всей площадью пандуса до добавления его в мир.
    if (!nx || mx[2] - mn[2] > 0.3f || m[10] < 0.65f || m[10] > 0.97f) return false;
    for (int i = 0; i < 3; ++i)
        if (fabsf(dot3(m+4*i, m+4*i) - 1.f) > 0.002f) return false;
    float alt[16]; memcpy(alt, m, sizeof(alt));
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) alt[4*i+j] = m[4*j+i];
    auto score = [&](const float* a) {
        int hits = 0;
        const float down[3] = {0, 0, -1};
        for (int i = 0; i < 7; ++i) for (int j = 0; j < 3; ++j) {
            float x = mn[0] + (mx[0]-mn[0]) * ((i+0.5f)/7.f);
            float y = mn[1] + (mx[1]-mn[1]) * ((j+0.5f)/3.f);
            float o[3], t;
            for (int k = 0; k < 3; ++k)
                o[k] = a[12+k] + x*a[k] + y*a[4+k] + mx[2]*a[8+k];
            o[2] += 0.18f;
            if (rayStatic(o, down, 0.52f, t) && hitN[2] > 0.7f) ++hits;
        }
        return hits;
    };
    const int corrected = score(alt);
    if (corrected < 13 || corrected < score(m) + 6) return false;
    memcpy(m, alt, sizeof(alt));
    return true;
}

int Collision::addBox(const float* m, const float* mn, const float* mx) {
    Box b{};
    for (int k = 0; k < 3; k++) { b.lc[k] = (mn[k] + mx[k]) * 0.5f; b.le[k] = std::max(0.02f, (mx[k] - mn[k]) * 0.5f); }
    boxes.push_back(b);
    setBox((int)boxes.size() - 1, m);
    return (int)boxes.size() - 1;
}

void Collision::setBox(int id, const float* m) {
    if (id < 0 || id >= (int)boxes.size()) return;
    Box& b = boxes[id];
    if (++b.revision==0) b.revision=1;
    for (int a = 0; a < 3; a++) {
        float l = sqrtf(m[a * 4] * m[a * 4] + m[a * 4 + 1] * m[a * 4 + 1] + m[a * 4 + 2] * m[a * 4 + 2]);
        for (int k = 0; k < 3; k++) b.ax[a][k] = l > 1e-6f ? m[a * 4 + k] / l : (float)(a == k);
        b.e[a] = b.le[a] * l;
    }
    for (int k = 0; k < 3; k++) b.c[k] = m[12 + k] + m[k] * b.lc[0] + m[4 + k] * b.lc[1] + m[8 + k] * b.lc[2];
    for (int k=0;k<3;++k)
        b.extent[k]=fabsf(b.ax[0][k])*b.e[0]+fabsf(b.ax[1][k])*b.e[1]+fabsf(b.ax[2][k])*b.e[2]+.001f;
    if (!b.lt.empty()) {
        b.wt.resize(b.lt.size());
        for (size_t i = 0; i + 2 < b.lt.size(); i += 3) {
            const float* p = &b.lt[i];
            for (int k = 0; k < 3; k++) b.wt[i + k] = m[12 + k] + m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2];
        }
    }
}

// Проверка одного треугольника, общая для статических и подвижных поверхностей.
// Допуск по барицентрическим координатам закрывает щели на общих рёбрах.
static bool rayTriangle(const float* p, const float* o, const float* d, float& t, float* n) {
    float z1 = o[2] + d[2]*t;
    float lo = std::min(o[2], z1), hi = std::max(o[2], z1);
    if ((p[2] < lo && p[5] < lo && p[8] < lo) || (p[2] > hi && p[5] > hi && p[8] > hi)) return false;
    float e1[3], e2[3], pv[3], tv[3], qv[3];
    sub3(p + 3, p, e1); sub3(p + 6, p, e2);
    cross3(d, e2, pv);
    float det = dot3(e1, pv);
    if (fabsf(det) < 1e-9f) return false;
    float inv = 1.f / det;
    sub3(o, p, tv);
    float u = dot3(tv, pv) * inv;
    if (u < -1e-6f || u > 1.000001f) return false;
    cross3(tv, e1, qv);
    float v = dot3(d, qv) * inv;
    if (v < -1e-6f || u + v > 1.000001f) return false;
    float tt = dot3(e2, qv) * inv;
    if (!(tt > 0.001f && tt <= t)) return false;
    t = tt;
    float nn[3]; cross3(e1, e2, nn);
    float l = sqrtf(dot3(nn, nn));
    if (dot3(nn, d) > 0) l = -l;
    for (int k = 0; k < 3; k++) n[k] = nn[k] / l;
    return true;
}

bool Collision::rayBox(const Box& b, const float* o, const float* d, float maxT, float& t, float* n) const {
    if (b.wt.empty()) return rayAabb(b, o, d, maxT, t, n, false);
    float tb;
    if (!rayAabb(b, o, d, maxT, tb, n, true)) return false;   // луч не задевает габарит
    bool hit = false; t = maxT;
    for (size_t i = 0; i + 8 < b.wt.size(); i += 9)
        if (rayTriangle(&b.wt[i], o, d, t, n)) hit = true;
    return hit;
}

bool Collision::rayAabb(const Box& b, const float* o, const float* d, float maxT, float& t, float* n, bool inside) const {
    float t0 = 0, t1 = maxT; int ax = -1; float sg = 1;
    float p[3]; sub3(b.c, o, p);
    for (int a = 0; a < 3; a++) {
        float e = dot3(b.ax[a], p), f = dot3(b.ax[a], d);
        if (fabsf(f) > 1e-7f) {
            float ta = (e - b.e[a]) / f, tb = (e + b.e[a]) / f;
            float s = -1;   // вход через грань -ось
            if (ta > tb) { std::swap(ta, tb); s = 1; }
            if (ta >= t0) { t0 = ta; ax = a; sg = s; }
            if (tb < t1) t1 = tb;
            if (t0 > t1) return false;
        } else if (fabsf(e) > b.e[a]) return false;
    }
    if (ax < 0 && !inside) return false;   // начало внутри
    if (ax < 0) { t = 0; return true; }
    t = t0;
    for (int k = 0; k < 3; k++) n[k] = b.ax[ax][k] * sg;
    return true;
}

void Collision::addTriangle(const float* a, const float* b, const float* c) {
    float e1[3], e2[3], n[3];
    sub3(b, a, e1); sub3(c, a, e2); cross3(e1, e2, n);
    if (dot3(n, n) < 1e-10f) return;   // вырожденный
    tris.insert(tris.end(), a, a + 3); tris.insert(tris.end(), b, b + 3); tris.insert(tris.end(), c, c + 3);
    owner.push_back(curOwner); tag.push_back(curTag);
}

void Collision::cellRange(float x0, float y0, float x1, float y1, int& cx0, int& cy0, int& cx1, int& cy1) const {
    cx0 = std::max(0, std::min(nx - 1, (int)floorf((x0 - ox) / cell)));
    cy0 = std::max(0, std::min(ny - 1, (int)floorf((y0 - oy) / cell)));
    cx1 = std::max(0, std::min(nx - 1, (int)floorf((x1 - ox) / cell)));
    cy1 = std::max(0, std::min(ny - 1, (int)floorf((y1 - oy) / cell)));
}

void Collision::build() {
    size_t n = triCount();
    if (!n) return;
    float mnx = 1e30f, mny = 1e30f, mxx = -1e30f, mxy = -1e30f;
    for (size_t i = 0; i < n * 3; i++) {
        mnx = std::min(mnx, tris[i * 3]); mxx = std::max(mxx, tris[i * 3]);
        mny = std::min(mny, tris[i * 3 + 1]); mxy = std::max(mxy, tris[i * 3 + 1]);
    }
    ox = mnx; oy = mny;
    cell = std::max(4.f, std::max(mxx - mnx, mxy - mny) / 1024.f);
    nx = (int)((mxx - mnx) / cell) + 1; ny = (int)((mxy - mny) / cell) + 1;
    std::vector<uint32_t> cnt((size_t)nx * ny + 1, 0);
    auto range = [&](size_t t, int& a, int& b, int& c, int& d) {
        const float* p = &tris[t * 9];
        float x0 = std::min({p[0], p[3], p[6]}), x1 = std::max({p[0], p[3], p[6]});
        float y0 = std::min({p[1], p[4], p[7]}), y1 = std::max({p[1], p[4], p[7]});
        cellRange(x0, y0, x1, y1, a, b, c, d);
    };
    for (size_t t = 0; t < n; t++) {
        int a, b, c, d; range(t, a, b, c, d);
        for (int y = b; y <= d; y++) for (int x = a; x <= c; x++) cnt[(size_t)y * nx + x]++;
    }
    cellStart.assign((size_t)nx * ny + 1, 0);
    for (size_t i = 0; i < (size_t)nx * ny; i++) cellStart[i + 1] = cellStart[i] + cnt[i];
    cellItems.resize(cellStart.back());
    std::vector<uint32_t> fill(cellStart.begin(), cellStart.end() - 1);
    for (size_t t = 0; t < n; t++) {
        int a, b, c, d; range(t, a, b, c, d);
        for (int y = b; y <= d; y++) for (int x = a; x <= c; x++) cellItems[fill[(size_t)y * nx + x]++] = (uint32_t)t;
    }
    stamp.assign(n, 0);
}

int Collision::boxUnder(float x, float y, float zTop, float zMin) const {
    int best = -1; float bz = zMin;
    for (size_t i = 0; i < boxes.size(); i++) {
        const Box& b = boxes[i];
        if (!b.on || !b.nearXY(x,y)) continue;
        float o[3] = {x, y, zTop}, d[3] = {0, 0, -1}, t, n[3];
        if (rayBox(b, o, d, zTop - zMin, t, n) && n[2] >= 0.45f && (best < 0 || zTop - t > bz)) { bz = zTop - t; best = (int)i; }
    }
    return best;
}

bool Collision::groundBelow(float x, float y, float zTop, float zMin, float& zHit, float& nz,
                            int ignoreBox, int* support) const {
    bool hit = false; zHit = zMin;
    if (support) *support=-1;
    for (int i=0;i<int(boxes.size());++i) {
        const auto& b=boxes[i];
        if (!b.on || i==ignoreBox || !b.nearXY(x,y) || b.c[2]+b.extent[2]<zHit || b.c[2]-b.extent[2]>zTop) continue;
        float o[3] = {x, y, zTop}, d[3] = {0, 0, -1}, t, n[3];
        if (rayBox(b, o, d, zTop - zMin, t, n) && n[2] >= 0.45f && (!hit || zTop - t > zHit)) {
            zHit=zTop-t; nz=n[2]; hit=true;
            if (support) *support=i;
        }
    }
    if (!nx) return hit;
    int cx0, cy0, cx1, cy1;
    cellRange(x, y, x, y, cx0, cy0, cx1, cy1);
    for (uint32_t k = cellStart[(size_t)cy0 * nx + cx0]; k < cellStart[(size_t)cy0 * nx + cx0 + 1]; k++) {
        if (triOff(cellItems[k])) continue;
        const float* p = &tris[cellItems[k] * 9];
        if ((p[2] < zHit && p[5] < zHit && p[8] < zHit) ||
            (p[2] > zTop && p[5] > zTop && p[8] > zTop)) continue;
        // Площади считаем независимо. На общем ребре 1 - l1 - l2 в float
        // могло дать отрицательное число сразу у обеих половин пола.
        const double ax = double(p[0])-x, ay = double(p[1])-y, bx = double(p[3])-x;
        const double by = double(p[4])-y, cx = double(p[6])-x, cy = double(p[7])-y;
        const double a = bx*cy - by*cx, b = cx*ay - cy*ax, c = ax*by - ay*bx;
        if ((a < 0 || b < 0 || c < 0) && (a > 0 || b > 0 || c > 0)) continue;
        const double den = a+b+c;
        if (std::abs(den) < 1e-9) continue;
        float z = float((a*p[2] + b*p[5] + c*p[8]) / den);
        if (z > zTop || z < zHit) continue;
        float e1[3], e2[3], n[3];
        sub3(p + 3, p, e1); sub3(p + 6, p, e2); cross3(e1, e2, n);
        float nl = sqrtf(dot3(n, n));
        float nzz = fabsf(n[2]) / nl;
        if (nzz < 0.45f) continue;   // стена, не пол
        zHit = z; nz = nzz; hit = true;
        if (support) *support=-1;
    }
    return hit;
}

static void closestOnTri(const float* p, const float* a, const float* b, const float* c, float* r) {
    float ab[3], ac[3], ap[3];
    sub3(b, a, ab); sub3(c, a, ac); sub3(p, a, ap);
    float d1 = dot3(ab, ap), d2 = dot3(ac, ap);
    if (d1 <= 0 && d2 <= 0) { memcpy(r, a, 12); return; }
    float bp[3]; sub3(p, b, bp);
    float d3 = dot3(ab, bp), d4 = dot3(ac, bp);
    if (d3 >= 0 && d4 <= d3) { memcpy(r, b, 12); return; }
    float vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { float v = d1 / (d1 - d3); for (int i = 0; i < 3; i++) r[i] = a[i] + v * ab[i]; return; }
    float cp[3]; sub3(p, c, cp);
    float d5 = dot3(ab, cp), d6 = dot3(ac, cp);
    if (d6 >= 0 && d5 <= d6) { memcpy(r, c, 12); return; }
    float vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { float w = d2 / (d2 - d6); for (int i = 0; i < 3; i++) r[i] = a[i] + w * ac[i]; return; }
    float va = d3 * d6 - d5 * d4;
    if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
        float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        for (int i = 0; i < 3; i++) r[i] = b[i] + w * (c[i] - b[i]); return;
    }
    float den = 1.f / (va + vb + vc), v = vb * den, w = vc * den;
    for (int i = 0; i < 3; i++) r[i] = a[i] + ab[i] * v + ac[i] * w;
}

bool Collision::pushSphere(float* c, float r, float* nrm, int ignoreBox) const {
    nrm[0] = nrm[1] = nrm[2] = 0;
    bool any = false;
    for (int id=0;id<int(boxes.size());++id) {
        const auto& b=boxes[id];
        if (!b.on || id==ignoreBox || !b.nearXY(c[0],c[1],r) || fabsf(c[2]-b.c[2])>b.extent[2]+r) continue;
        if (!b.wt.empty()) {   // подвижная модель: сфера против её треугольников (если задевает габарит)
            float p[3]; sub3(c, b.c, p); bool near = true;
            for (int a = 0; a < 3; a++) if (fabsf(dot3(p, b.ax[a])) > b.e[a] + r) near = false;
            if (!near) continue;
            for (size_t i = 0; i + 8 < b.wt.size(); i += 9) {
                const float* tp = &b.wt[i];
                float q[3]; closestOnTri(c, tp, tp + 3, tp + 6, q);
                float d[3]; sub3(c, q, d);
                float dd = dot3(d, d);
                if (dd >= r * r || dd < 1e-12f) continue;
                float l = sqrtf(dd), push = r - l;
                for (int k = 0; k < 3; k++) { c[k] += d[k] / l * push; nrm[k] += d[k] / l; }
                any = true;
            }
            continue;
        }
        float p[3]; sub3(c, b.c, p);
        float q[3] = {b.c[0], b.c[1], b.c[2]}, lp[3]; bool inside = true;
        for (int a = 0; a < 3; a++) {
            lp[a] = dot3(p, b.ax[a]);
            float v = std::max(-b.e[a], std::min(b.e[a], lp[a]));
            if (v != lp[a]) inside = false;
            for (int k = 0; k < 3; k++) q[k] += b.ax[a][k] * v;
        }
        if (inside) {   // центр внутри коробки: наружу через ближайшую грань
            int ba = 0; float best = 1e30f;
            for (int a = 0; a < 3; a++) { float pen = b.e[a] - fabsf(lp[a]); if (pen < best) { best = pen; ba = a; } }
            float sg = lp[ba] >= 0 ? 1.f : -1.f;
            for (int k = 0; k < 3; k++) { c[k] += b.ax[ba][k] * sg * (best + r); nrm[k] += b.ax[ba][k] * sg; }
            any = true; continue;
        }
        float d[3]; sub3(c, q, d);
        float dd = dot3(d, d);
        if (dd >= r * r || dd < 1e-12f) continue;
        float l = sqrtf(dd), push = r - l;
        for (int i = 0; i < 3; i++) { c[i] += d[i] / l * push; nrm[i] += d[i] / l; }
        any = true;
    }
    if (!nx) { if (any) { float l = sqrtf(dot3(nrm, nrm)); if (l > 0) for (int i = 0; i < 3; i++) nrm[i] /= l; } return any; }
    int cx0, cy0, cx1, cy1;
    cellRange(c[0] - r, c[1] - r, c[0] + r, c[1] + r, cx0, cy0, cx1, cy1);
    if (++stampId == 0) { std::fill(stamp.begin(), stamp.end(), 0); stampId = 1; }
    for (int y = cy0; y <= cy1; y++)
        for (int x = cx0; x <= cx1; x++) {
            size_t ci = (size_t)y * nx + x;
            for (uint32_t k = cellStart[ci]; k < cellStart[ci + 1]; k++) {
                uint32_t t = cellItems[k];
                if (stamp[t] == stampId) continue;
                stamp[t] = stampId;
                if (triOff(t)) continue;
                const float* p = &tris[t * 9];
                float q[3]; closestOnTri(c, p, p + 3, p + 6, q);
                float d[3]; sub3(c, q, d);
                float dd = dot3(d, d);
                if (dd >= r * r || dd < 1e-12f) continue;
                // Верхние поверхности ступеней служат опорой через groundBelow.
                // Не выталкиваем из них боком: иначе край проступи ощущается стеной.
                if (d[2] > 0 && d[2] * d[2] > dd * 0.36f) continue;
                float l = sqrtf(dd), push = r - l;
                for (int i = 0; i < 3; i++) { c[i] += d[i] / l * push; nrm[i] += d[i] / l; }
                any = true;
            }
        }
    if (any) { float l = sqrtf(dot3(nrm, nrm)); if (l > 0) for (int i = 0; i < 3; i++) nrm[i] /= l; }
    return any;
}

bool CargoShape::init(const char* mesh,const float* mn,const float* mx) {
    *this=CargoShape{};
    if (!mesh) return false;
    const char* name=strrchr(mesh,'/');
    name=name?name+1:mesh;
    auto starts=[&](const char* s){return strncmp(name,s,strlen(s))==0;};
    const bool drum=starts("barrel_") || starts("emp_barrel");
    // Restrict walkable proxies to compact loads. In particular a cable, a
    // wall-mounted box or a whole box_wall must not become a rectangular wall.
    if (!drum && !starts("carton_") && !starts("cardboard_box_") && !starts("beer_crate_") &&
        !starts("tech_crate_") && !starts("metal_crate_") && !starts("tools_box_") &&
        !starts("pc_case_") && !starts("tv_crt_") && !starts("palette_")) return false;
    for (int k=0;k<3;++k) {
        half[k]=(mx[k]-mn[k])*.5f;
        if (!(half[k]>.05f && half[k]<2.f)) return false;
    }
    if (drum) axis=int(std::max_element(half,half+3)-half);
    solid=true;
    return true;
}

int CargoShape::addTo(Collision& col,const float* m,const float* mn,const float* mx) const {
    if (!solid) return -1;
    const int id=col.addBox(m,mn,mx);
    if (axis<0) return id;
    // Sixteen faces keep the cylinder's ground error below 1 cm on a 1 m drum.
    constexpr int sides=16;
    const int a=(axis+1)%3,b=(axis+2)%3;
    std::vector<float> triangles;
    triangles.reserve(36*sides);
    auto vertex=[&](int side,bool top) {
        float p[3];
        p[axis]=top?mx[axis]:mn[axis];
        float angle=side*(6.283185307f/sides);
        p[a]=(mn[a]+mx[a])*.5f+(side<0?0:half[a]*cosf(angle));
        p[b]=(mn[b]+mx[b])*.5f+(side<0?0:half[b]*sinf(angle));
        triangles.insert(triangles.end(),p,p+3);
    };
    for (int i=0;i<sides;++i) {
        int j=(i+1)%sides;
        vertex(i,0); vertex(j,0); vertex(i,1);
        vertex(j,0); vertex(j,1); vertex(i,1);
        vertex(-1,1); vertex(i,1); vertex(j,1);
        vertex(-1,0); vertex(j,0); vertex(i,0);
    }
    col.setBoxMesh(id,triangles,m);
    return id;
}

float CargoShape::halfHeight(const float* rotation) const {
    float z[3];
    for(int k=0;k<3;k++) z[k]=half[k]*fabsf(rotation[3*k+2]);
    if (axis<0) return z[0]+z[1]+z[2];
    return z[axis]+std::hypot(z[(axis+1)%3],z[(axis+2)%3]);
}

bool CargoShape::roll(const float* rotation,float* vel,float* spin,float dt) const {
    if (axis<0) return false;
    const float* ax=rotation+3*axis;
    float len=sqrtf(dot3(ax,ax)),xy=std::hypot(ax[0],ax[1]);
    if (xy<1.e-5f || fabsf(ax[2])>.42f*len) return false;
    const float ux=ax[0]/xy,uy=ax[1]/xy, radius=halfHeight(rotation)-fabsf(ax[2])*half[axis];
    if (radius<.01f) return false;
    // For a solid cylinder I = mr²/2. Resolve slip at the ground contact,
    // damping rolling less than sliding along the axis. Correct axial tilt.
    float side=vel[0]*uy-vel[1]*ux;
    float angular=dot3(spin,ax)/len;
    float speed=(2*side+angular*radius)/3*expf(-.85f*dt);
    float slide=(vel[0]*ux+vel[1]*uy)*expf(-7*dt);
    vel[0]=ux*slide+uy*speed;
    vel[1]=uy*slide-ux*speed;
    float tilt=-7.f*ax[2]/len;
    spin[0]=ux*speed/radius+uy*tilt;
    spin[1]=uy*speed/radius-ux*tilt;
    spin[2]=0;
    return true;
}

void Player::update(const Collision& col, float dt, const float* wish, bool run, bool jump) {
    const float walk = (run ? 9.0f : 5.5f) * speedMul, gravity = 22.f, step = 0.55f;
    // разгон по земле, слабое управление в воздухе
    float accel = onGround ? 12.f : 2.5f;
    for (int i = 0; i < 2; i++) vel[i] += (wish[i] * walk - vel[i]) * std::min(1.f, accel * dt);
    if (jump && onGround) { vel[2] = 6.2f; onGround = false; }
    vel[2] -= gravity * dt;
    vel[2] = std::max(vel[2], -40.f);

    float total[3] = {vel[0] * dt, vel[1] * dt, vel[2] * dt};
    float len = sqrtf(dot3(total, total));
    int steps = std::max(1, (int)ceilf(len / 0.15f));
    bool grounded = onGround;
    // тело — три сферы выше ступенек; ступеньки и пол — луч вниз
    const float hs[3] = {step + radius, 1.05f, 1.75f - radius};
    auto resolve = [&](float* p, float* v) {
        for (int it = 0; it < 2; it++)
            for (float h : hs) {
                float c[3] = {p[0], p[1], p[2] + h}, n[3];
                if (col.pushSphere(c, radius, n)) {
                    p[0] = c[0]; p[1] = c[1]; p[2] = c[2] - h;
                    float vn = dot3(v, n);
                    if (vn < 0) for (int i = 0; i < 3; i++) v[i] -= vn * n[i];   // скольжение вдоль стены
                }
            }
    };
    for (int s = 0; s < steps; s++) {
        const bool wasGrounded = grounded;
        grounded = false;  // для прыжка важна опора в конце движения, а не в начале кадра
        float d[3] = {total[0] / steps, total[1] / steps, total[2] / steps};
        float p0[3] = {pos[0], pos[1], pos[2]};
        for (int i = 0; i < 3; i++) pos[i] += d[i];
        float v0[3] = {vel[0], vel[1], vel[2]};
        resolve(pos, vel);
        // Автоподъём: пробуем опору на целевой позиции и проверяем там всё тело. Это работает по коллизии
        // текущего уровня, поэтому одинаково обрабатывает лестницы и небольшие перепады на любой карте.
        float want = sqrtf(d[0] * d[0] + d[1] * d[1]);
        if (wasGrounded && want > 1e-4f && vel[2] <= 0.5f) {
            const float dx = d[0] / want, dy = d[1] / want;
            const float progress = (pos[0] - p0[0]) * dx + (pos[1] - p0[1]) * dy;
            if (progress < want * 0.85f) {
                const float fr = radius * 0.8f;
                const float fo[5][2] = {{0, 0}, {fr, 0}, {-fr, 0}, {0, fr}, {0, -fr}};
                float best = -1e30f;
                bool hasStep = false;
                for (auto& f : fo) {
                    float gz, gn;
                    if (col.groundBelow(p0[0] + d[0] + f[0], p0[1] + d[1] + f[1],
                                        p0[2] + step + 0.02f, p0[2] - 0.05f, gz, gn) && gz > best) {
                        best = gz; hasStep = true;
                    }
                }
                if (hasStep && best > p0[2] + 0.015f && best <= p0[2] + step + 0.02f) {
                    float trial[3] = {p0[0] + d[0], p0[1] + d[1], best};
                    float tv[3] = {v0[0], v0[1], v0[2]};
                    resolve(trial, tv);
                    const float trialProgress = (trial[0] - p0[0]) * dx + (trial[1] - p0[1]) * dy;
                    // Если корпус упёрся в стену или потолок, отклоняем пробный подъём.
                    if (trialProgress > progress + 0.01f && fabsf(trial[2] - best) < 0.08f) {
                        pos[0] = trial[0]; pos[1] = trial[1]; pos[2] = best;
                        vel[0] = tv[0]; vel[1] = tv[1];
                        if (vel[2] < 0) vel[2] = 0;
                        grounded = true;
                    }
                }
            }
        }
        float reach = (wasGrounded || grounded) ? step : 0.02f;   // прилипание к полу на спусках и ступеньках
        // опора — пятно стоп (центр и 4 точки вокруг), а не один луч: на ступеньку встаём, как только до неё дотянулась
        // «нога»; иначе тело упиралось в следующий подступенок раньше, чем центр доходил до края ступени
        if (vel[2] <= 0.5f) {
            const float fr = radius * 0.8f, fo[5][2] = {{0, 0}, {fr, 0}, {-fr, 0}, {0, fr}, {0, -fr}};
            float best = -1e30f; bool any = false;
            for (auto& f : fo) {
                float gz, gn;
                if (col.groundBelow(pos[0] + f[0], pos[1] + f[1], pos[2] + step, pos[2] - reach, gz, gn) && gz > best) { best = gz; any = true; }
            }
            if (any) {
                // Опора под краем стопы может поднять игрока уже после resolve.
                // Проверяем подъём головы в двух точках, чтобы не перескочить
                // тонкое перекрытие даже при шаге выше радиуса сферы.
                if (wasGrounded && best > p0[2] + 0.005f) {
                    bool blocked = false;
                    for (int j = 1; j <= 2; ++j) {
                        float z = p0[2] + hs[2] + (best - p0[2]) * (j*0.5f);
                        float head[3] = {pos[0], pos[1], z}, n[3];
                        if (col.pushSphere(head, radius, n) && head[2] < z - 0.001f) { blocked = true; break; }
                    }
                    if (blocked) {
                        memcpy(pos, p0, sizeof(p0));
                        vel[0] = vel[1] = vel[2] = 0;
                        grounded = true;
                        break;
                    }
                }
                pos[2] = best; grounded = true;
                if (vel[2] < 0) vel[2] = 0;
            }
        }
    }
    onGround = grounded;
}

bool Collision::raycast(const float* o, const float* d, float maxT, float& tHit) const {
    bool h1 = rayTris(o, d, maxT, tHit);
    if (maxT <= 0) return false;
    for (size_t i = 0; i < boxes.size(); i++) {
        if (!boxes[i].on) continue;
        float t, n[3];
        if (rayBox(boxes[i], o, d, tHit, t, n) && (!h1 || t < tHit)) {
            tHit = t; h1 = true; memcpy(hitN, n, 12); lastBox = (int)i; lastOwner = lastTag = -1;
        }
    }
    return h1;
}

bool Collision::rayTris(const float* o, const float* d, float maxT, float& tHit) const {
    tHit = maxT;
    lastBox = lastOwner = lastTag = -1;
    if (!nx || maxT <= 0) return false;
    if (++stampId == 0) { std::fill(stamp.begin(), stamp.end(), 0); stampId = 1; }

    // DDA: идём к ближайшей границе ячейки. Фиксированный шаг в пол-ячейки
    // пропускал короткие пересечения у углов, в том числе у тонких стен.
    int x, y, endX, endY;
    cellRange(o[0], o[1], o[0]+d[0]*maxT, o[1]+d[1]*maxT, x, y, endX, endY);
    const int sx = d[0] > 0 ? 1 : -1, sy = d[1] > 0 ? 1 : -1;
    const double dx = x == endX ? 0 : double(cell)/fabsf(d[0]);
    const double dy = y == endY ? 0 : double(cell)/fabsf(d[1]);
    double tx = x == endX ? 0 : (double(ox) - o[0] + (x + (sx>0))*double(cell))/d[0];
    double ty = y == endY ? 0 : (double(oy) - o[1] + (y + (sy>0))*double(cell))/d[1];
    bool hit = false;
    for (;;) {
        int ci = y*nx+x;
        for (uint32_t k = cellStart[ci]; k < cellStart[ci+1]; k++) {
            uint32_t ti = cellItems[k];
            if (stamp[ti] == stampId) continue;
            stamp[ti] = stampId;
            if (triOff(ti)) continue;
            if (rayTriangle(&tris[ti*9], o, d, tHit, hitN)) {
                hit = true; lastOwner = owner[ti]; lastTag = tag[ti];
            }
        }
        if (x == endX && y == endY) break;
        if (x != endX && (y == endY || tx <= ty)) {
            if (hit && tx > tHit) break;
            x += sx; tx += dx;
        } else {
            if (hit && ty > tHit) break;
            y += sy; ty += dy;
        }
    }
    return hit;
}
