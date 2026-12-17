// HR Redux Mobile — рэгдолл трупов врагов (частицы Верле в костях). Автор: dimobox
#include "ragdoll.h"
#include "collision.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

static const float H = 1.f / 45.f;   // шаг симуляции

static float rnd(float a, float b) { return a + (b - a) * (rand() / (float)RAND_MAX); }
static std::string low(std::string s) { for (char& ch : s) ch = (char)tolower((unsigned char)ch); return s; }

// поворот вокруг оси w на угол |w| (3x3 по столбцам)
static void axisAngle(const float* w, float* R) {
    float a = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    if (a < 1e-6f) { float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1}; memcpy(R, I, 36); return; }
    float k[3] = {w[0] / a, w[1] / a, w[2] / a}, c = cosf(a), s = sinf(a), t = 1 - c;
    for (int j = 0; j < 3; j++)
        for (int r = 0; r < 3; r++) {
            float v = t * k[r] * k[j] + (r == j ? c : 0);
            // [k]x: (r,j) = -eps(r,j,m) k[m]
            if (r == 0 && j == 1) v -= s * k[2]; if (r == 1 && j == 0) v += s * k[2];
            if (r == 0 && j == 2) v += s * k[1]; if (r == 2 && j == 0) v -= s * k[1];
            if (r == 1 && j == 2) v -= s * k[0]; if (r == 2 && j == 1) v += s * k[0];
            R[j * 3 + r] = v;
        }
}

// кратчайший поворот a -> b
static void rotFromTo(const float* a, const float* b, float* R) {
    float la = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]), lb = sqrtf(b[0] * b[0] + b[1] * b[1] + b[2] * b[2]);
    if (la < 1e-6f || lb < 1e-6f) { float z[3] = {0, 0, 0}; axisAngle(z, R); return; }
    float x[3] = {a[0] / la, a[1] / la, a[2] / la}, y[3] = {b[0] / lb, b[1] / lb, b[2] / lb};
    float cr[3] = {x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
    float s = sqrtf(cr[0] * cr[0] + cr[1] * cr[1] + cr[2] * cr[2]), c = x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
    float ang = atan2f(s, c);
    if (s < 1e-5f) {
        if (c > 0) { float z[3] = {0, 0, 0}; axisAngle(z, R); return; }
        float pp[3] = {fabsf(x[0]) < 0.9f ? 1.f : 0.f, fabsf(x[0]) < 0.9f ? 0.f : 1.f, 0};
        cr[0] = x[1] * pp[2] - x[2] * pp[1]; cr[1] = x[2] * pp[0] - x[0] * pp[2]; cr[2] = x[0] * pp[1] - x[1] * pp[0];
        s = sqrtf(cr[0] * cr[0] + cr[1] * cr[1] + cr[2] * cr[2]);
    }
    float w[3] = {cr[0] / s * ang, cr[1] / s * ang, cr[2] / s * ang};
    axisAngle(w, R);
}

static void mul3(const float* A, const float* B, float* C) {   // C = A*B (по столбцам)
    for (int j = 0; j < 3; j++)
        for (int r = 0; r < 3; r++) C[j * 3 + r] = A[r] * B[j * 3] + A[3 + r] * B[j * 3 + 1] + A[6 + r] * B[j * 3 + 2];
}

bool Ragdoll::init(const Skeleton& sk, const std::vector<float>& world, const float* M, const float* vel) {
    nb = (int)sk.names.size();
    if (nb == 0 || world.size() < 16u * nb) return false;
    root = -1;
    for (int i = 0; i < nb && root < 0; i++) if (low(sk.names[i]) == "pelvis") root = i;
    for (int i = 0; i < nb && root < 0; i++) if (low(sk.names[i]).find("pelvis") != std::string::npos) root = i;
    for (int i = 0; i < nb && root < 0; i++) if (low(sk.names[i]) == "hips") root = i;   // скелет людей (man_skeleton: Hips)
    if (root < 0) return false;
    par = sk.parents;
    p.assign(3 * nb, 0); o.assign(3 * nb, 0); p0.assign(3 * nb, 0); R0.assign(9 * nb, 0); d0.assign(3 * nb, 0);
    w.assign(3 * nb, 0); D.assign(9 * nb, 0); Dbr.assign(9 * nb, 0);
    piece.assign(nb, -1); ref.assign(nb, -1); coll.assign(nb, 0); sub.assign(nb, 0); brk.assign(nb, 0);
    kids.assign(nb, {});
    static const char* CL[] = {"pelvis", "thigh", "shin", "knee", "foot", "toe", "torso", "torso2", "bicep", "forearm", "hand",
                               "neck", "head", "head_ranged", "head_grenadier", "neck_ranged", "neck_grenadier",
                               // люди и зомби (man_skeleton)
                               "hips", "spine", "spine1", "leftupleg", "rightupleg", "leftleg", "rightleg", "leftfoot", "rightfoot",
                               "lefttoebase", "righttoebase", "leftarm", "rightarm", "leftforearm", "rightforearm", "lefthand", "righthand"};
    for (int i = 0; i < nb; i++) {
        float W[16]; mat4Mul(M, &world[16 * i], W);
        for (int k = 0; k < 3; k++) { p[3 * i + k] = p0[3 * i + k] = W[12 + k]; o[3 * i + k] = p[3 * i + k] - vel[k] * H; }
        for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) R0[9 * i + 3 * j + k] = W[4 * j + k];
        int pa = par[i];
        sub[i] = i == root || (pa >= 0 && pa < nb && sub[pa]);
        if (pa >= 0 && pa < nb) kids[pa].push_back(i);
        std::string n = low(sk.names[i]);
        if (n.size() > 2 && (n[0] == 'l' || n[0] == 'r') && n[1] == '_') n = n.substr(2);
        for (const char* c0 : CL) if (n == c0) coll[i] = 1;
    }
    rebuild();
    palette(sk);
    return true;
}

void Ragdoll::rebuild() {
    for (int i = 0; i < nb; i++) {
        if (!sub[i]) { piece[i] = -1; continue; }
        piece[i] = (i == root || brk[i] || par[i] < 0) ? i : piece[par[i]];
    }
    auto dist0 = [&](int a, int b) {
        float d[3] = {p0[3 * a] - p0[3 * b], p0[3 * a + 1] - p0[3 * b + 1], p0[3 * a + 2] - p0[3 * b + 2]};
        return sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    };
    cons.clear();
    for (int i = 0; i < nb; i++) {
        if (!sub[i] || i == root) continue;
        int pa = par[i];
        if (pa < 0 || !sub[pa] || piece[pa] != piece[i]) continue;
        cons.push_back({i, pa, dist0(i, pa)});
        int gp = par[pa];
        if (gp >= 0 && sub[gp] && piece[gp] == piece[i]) cons.push_back({i, gp, dist0(i, gp)});
    }
    // направляющая кость: ближайший потомок того же куска не в той же точке
    for (int i = 0; i < nb; i++) {
        ref[i] = -1;
        if (!sub[i]) continue;
        std::vector<int> q(kids[i].begin(), kids[i].end());
        for (size_t qi = 0; qi < q.size() && qi < 64; qi++) {
            int j = q[qi];
            if (piece[j] != piece[i]) continue;
            if (dist0(i, j) > 0.03f) { ref[i] = j; break; }
            q.insert(q.end(), kids[j].begin(), kids[j].end());
        }
        if (ref[i] >= 0) for (int k = 0; k < 3; k++) d0[3 * i + k] = p0[3 * ref[i] + k] - p0[3 * i + k];
    }
}

void Ragdoll::breakAt(const Skeleton& sk, const std::vector<std::string>& names, const float* center, float speed) {
    bool any = false;
    for (int i = 0; i < nb; i++) {
        if (!sub[i] || i == root) continue;
        std::string n = low(sk.names[i]);
        for (auto& b : names) if (n == b) { brk[i] = 1; any = true; }
    }
    if (!any) { blast(center, speed); return; }
    Dbr = D;
    rebuild();
    breakT = t;
    for (int i = 0; i < nb; i++) {
        if (!sub[i] || piece[i] != i) continue;
        float a[3] = {rnd(-1, 1), rnd(-1, 1), rnd(-1, 1)}, l = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]) + 1e-4f, m = rnd(4.f, 10.f);
        for (int k = 0; k < 3; k++) w[3 * i + k] = a[k] / l * m;
    }
    blast(center, speed);
}

void Ragdoll::impulse(const float* dir, float speed, float up) {
    for (int i = 0; i < nb; i++) {
        if (!sub[i]) continue;
        float k = rnd(0.85f, 1.15f);
        o[3 * i] -= dir[0] * speed * k * H; o[3 * i + 1] -= dir[1] * speed * k * H; o[3 * i + 2] -= (dir[2] * speed + up) * k * H;
    }
    wake();
}

void Ragdoll::blast(const float* center, float speed) {
    // скорость каждому куску — от центра взрыва к центру куска, вверх с запасом
    std::vector<float> cs(4 * nb, 0.f);
    for (int i = 0; i < nb; i++) if (sub[i]) { int r = piece[i]; for (int k = 0; k < 3; k++) cs[4 * r + k] += p[3 * i + k]; cs[4 * r + 3] += 1; }
    std::vector<float> v(3 * nb, 0.f);
    for (int r = 0; r < nb; r++) {
        if (cs[4 * r + 3] <= 0) continue;
        float d[3];
        for (int k = 0; k < 3; k++) d[k] = cs[4 * r + k] / cs[4 * r + 3] - center[k];
        float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (l < 0.05f) { d[0] = rnd(-1, 1); d[1] = rnd(-1, 1); d[2] = 0.5f; l = sqrtf(d[0] * d[0] + d[1] * d[1] + 0.25f); }
        float m = speed * rnd(0.7f, 1.25f);
        for (int k = 0; k < 3; k++) v[3 * r + k] = d[k] / l * m;
        v[3 * r + 2] += speed * rnd(0.35f, 0.6f);
    }
    for (int i = 0; i < nb; i++) if (sub[i]) { int r = piece[i]; for (int k = 0; k < 3; k++) o[3 * i + k] -= v[3 * r + k] * H; }
    wake();
}

void Ragdoll::step(const Collision& col) {
    for (int i = 0; i < nb; i++) {
        if (!sub[i]) continue;
        float* P = &p[3 * i]; float* O = &o[3 * i];
        for (int k = 0; k < 3; k++) { float v = (P[k] - O[k]) * 0.993f; O[k] = P[k]; P[k] += v; }
        P[2] -= 9.8f * H * H;
    }
    for (int it = 0; it < 5; it++)
        for (const Con& c0 : cons) {
            float* A = &p[3 * c0.a]; float* B = &p[3 * c0.b];
            float d[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]};
            float L = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (L < 1e-6f) continue;
            float f = (L - c0.rest) / L * 0.5f;
            for (int k = 0; k < 3; k++) { A[k] += d[k] * f; B[k] -= d[k] * f; }
        }
    const float R = 0.07f;   // толщина тела у кости
    for (int i = 0; i < nb; i++) {
        if (!sub[i] || !coll[i]) continue;
        float* P = &p[3 * i]; float* O = &o[3 * i];
        float v[3] = {P[0] - O[0], P[1] - O[1], P[2] - O[2]};
        float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        float dir[3] = {0, 0, -1};
        if (l > 1e-5f) for (int k = 0; k < 3; k++) dir[k] = v[k] / l; else l = 0;
        float th;
        if (!col.raycast(O, dir, l + R, th)) continue;
        float tt = std::max(0.f, th - R);
        if (tt > l) continue;
        for (int k = 0; k < 3; k++) P[k] = O[k] + dir[k] * tt;
        const float* n = col.hitN;
        float vn = v[0] * n[0] + v[1] * n[1] + v[2] * n[2];
        for (int k = 0; k < 3; k++) O[k] = P[k] - (v[k] - n[k] * vn) * 0.55f;   // трение, без отскока
    }
}

void Ragdoll::palette(const Skeleton& sk) {
    static const float I[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
    for (int i = 0; i < nb; i++) {
        float* Di = &D[9 * i];
        if (!sub[i]) continue;
        if (ref[i] >= 0) {
            int j = ref[i];
            float d[3] = {p[3 * j] - p[3 * i], p[3 * j + 1] - p[3 * i + 1], p[3 * j + 2] - p[3 * i + 2]};
            rotFromTo(&d0[3 * i], d, Di);
        } else if (piece[i] == i && breakT >= 0) {
            float a[3], S[9], tt = t - breakT;
            for (int k = 0; k < 3; k++) a[k] = w[3 * i + k] * tt;
            axisAngle(a, S);
            mul3(S, &Dbr[9 * i], Di);
        } else if (par[i] >= 0 && sub[par[i]]) memcpy(Di, &D[9 * par[i]], 36);
        else memcpy(Di, I, 36);
    }
    const float* Dr = &D[9 * root];
    for (int i = 0; i < nb; i++) {
        if (sub[i]) continue;
        memcpy(&D[9 * i], Dr, 36);
        float r[3] = {p0[3 * i] - p0[3 * root], p0[3 * i + 1] - p0[3 * root + 1], p0[3 * i + 2] - p0[3 * root + 2]};
        for (int k = 0; k < 3; k++) p[3 * i + k] = p[3 * root + k] + Dr[k] * r[0] + Dr[3 + k] * r[1] + Dr[6 + k] * r[2];
    }
    for (int k = 0; k < 3; k++) c[k] = p[3 * root + k];
    pal.resize(16 * nb);
    for (int i = 0; i < nb; i++) {
        float Rr[9]; mul3(&D[9 * i], &R0[9 * i], Rr);
        float W[16] = {Rr[0], Rr[1], Rr[2], 0, Rr[3], Rr[4], Rr[5], 0, Rr[6], Rr[7], Rr[8], 0,
                       p[3 * i] - c[0], p[3 * i + 1] - c[1], p[3 * i + 2] - c[2], 1};
        mat4Mul(W, &sk.invBind[16 * i], &pal[16 * i]);
    }
}

void Ragdoll::update(const Collision& col, float dt, const Skeleton& sk) {
    if (asleep) return;
    acc += std::min(dt, 0.1f);
    int n = 0;
    while (acc >= H && n < 6) { step(col); acc -= H; n++; }
    if (n == 6) acc = 0;
    t += dt;
    palette(sk);
    if (t > 1.5f) {   // успокоился — дальше не считаем
        float mx = 0;
        for (int i = 0; i < nb; i++) if (sub[i]) for (int k = 0; k < 3; k++) mx = std::max(mx, fabsf(p[3 * i + k] - o[3 * i + k]));
        if (mx < 0.0015f || t > 6.f) asleep = true;
    }
}
