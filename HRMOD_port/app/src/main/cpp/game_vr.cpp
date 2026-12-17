// HR Redux — VR: руки героя (скелет data/characters/player/player), катана Redux, прицел на оружии,
// рукопашная и предметы. Позы задаёт vrplay.inc. Автор: dimobox
#include "game.h"
#include "level.h"
#include "vr.h"
#include <algorithm>
#include <cmath>
#include <cstring>

static float vfrand() { return (float)rand() / (float)RAND_MAX; }
static float dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void cross3(const float* a, const float* b, float* o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static void norm3(float* v) { float l = sqrtf(dot3(v, v)); if (l > 1e-8f) { v[0] /= l; v[1] /= l; v[2] /= l; } }
// поворот вокруг оси k (единичной) на угол a около точки p: матрица 4x4 по столбцам
static void rotAbout(const float* k, float a, const float* p, float* M) {
    float c = cosf(a), s = sinf(a), t = 1 - c, x = k[0], y = k[1], z = k[2];
    float R[9] = {t * x * x + c, t * x * y + s * z, t * x * z - s * y,
                  t * x * y - s * z, t * y * y + c, t * y * z + s * x,
                  t * x * z + s * y, t * y * z - s * x, t * z * z + c};
    M[0] = R[0]; M[1] = R[1]; M[2] = R[2]; M[3] = 0;
    M[4] = R[3]; M[5] = R[4]; M[6] = R[5]; M[7] = 0;
    M[8] = R[6]; M[9] = R[7]; M[10] = R[8]; M[11] = 0;
    for (int i = 0; i < 3; i++) M[12 + i] = p[i] - (R[i] * p[0] + R[3 + i] * p[1] + R[6 + i] * p[2]);
    M[15] = 1;
}

void Game::setMode(int i) {
    int n = (int)modes[curGun].size();
    if (n <= 0) return;
    i = ((i % n) + n) % n;
    if (i == curMode[curGun]) return;
    switchT = 0;   // выбор колесом: сразу, без ожидания перехода
    int d = i - curMode[curGun];
    nextMode(d);
}
const char* Game::modeKind() const { return modes[curGun][curMode[curGun]].name; }

bool Game::vrPhysGet(int i, float* pos, float& r) const {
    if (i < 0 || i >= (int)phys.size() || phys[i].dead || phys[i].pinned || phys[i].box >= 0) return false;
    memcpy(pos, phys[i].pos, 12); r = std::max(phys[i].r, phys[i].hz);
    return true;
}
void Game::vrPhysSet(int i, const float* pos, const float* vel) {
    if (i < 0 || i >= (int)phys.size()) return;
    PhysObj& o = phys[i];
    if (o.dead || o.pinned) return;
    if (pos) memcpy(o.pos, pos, 12);
    if (vel) memcpy(o.vel, vel, 12);
    o.sleep = 0; o.moved = true;
    for (float& w : o.w) w *= 0.8f;
}
bool Game::vrInEnemy(const float* p, float rad) const {
    for (const Enemy& e : enemies) {
        if (e.state == 4) continue;
        const EnemyDef& d = defs[e.def];
        float dx = p[0] - e.body.pos[0], dy = p[1] - e.body.pos[1], dz = p[2] - e.body.pos[2];
        if (dz < 0 || dz > d.height) continue;
        float rr = d.radius * 0.9f + rad;
        if (dx * dx + dy * dy < rr * rr) return true;
    }
    return false;
}
// ближайшие точки отрезков p1-q1 и p2-q2: квадрат расстояния, точка на первом
static float segSeg(const float* p1, const float* q1, const float* p2, const float* q2, float* c1) {
    float d1[3] = {q1[0] - p1[0], q1[1] - p1[1], q1[2] - p1[2]}, d2[3] = {q2[0] - p2[0], q2[1] - p2[1], q2[2] - p2[2]};
    float r[3] = {p1[0] - p2[0], p1[1] - p2[1], p1[2] - p2[2]};
    float a = dot3(d1, d1), e = dot3(d2, d2), f = dot3(d2, r), s = 0, t = 0;
    if (a <= 1e-8f && e <= 1e-8f) { s = t = 0; }
    else if (a <= 1e-8f) { s = 0; t = std::max(0.f, std::min(1.f, f / e)); }
    else {
        float c = dot3(d1, r);
        if (e <= 1e-8f) { t = 0; s = std::max(0.f, std::min(1.f, -c / a)); }
        else {
            float b = dot3(d1, d2), den = a * e - b * b;
            s = den > 1e-8f ? std::max(0.f, std::min(1.f, (b * f - c * e) / den)) : 0;
            t = (b * s + f) / e;
            if (t < 0) { t = 0; s = std::max(0.f, std::min(1.f, -c / a)); }
            else if (t > 1) { t = 1; s = std::max(0.f, std::min(1.f, (b - c) / a)); }
        }
    }
    float x1[3], x2[3];
    for (int k = 0; k < 3; k++) { x1[k] = p1[k] + d1[k] * s; x2[k] = p2[k] + d2[k] * t; }
    if (c1) memcpy(c1, x1, 12);
    float dd[3] = {x1[0] - x2[0], x1[1] - x2[1], x1[2] - x2[2]};
    return dot3(dd, dd);
}
bool Game::vrEnemyRay(const float* o, const float* d, float maxT, float& t) const {
    bool hit = false; float best = maxT;
    for (const Enemy& e : enemies) {
        if (e.state == 4 || e.hp <= 0) continue;
        const EnemyDef& df = defs[e.def];
        float b[3] = {o[0] + d[0] * best, o[1] + d[1] * best, o[2] + d[2] * best};
        float p2[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 0.25f}, q2[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + df.height - 0.15f}, c[3];
        float rr = df.radius * 0.9f;
        if (segSeg(o, b, p2, q2, c) > rr * rr) continue;
        float tc = (c[0] - o[0]) * d[0] + (c[1] - o[1]) * d[1] + (c[2] - o[2]) * d[2];
        if (tc > 0 && tc < best) { best = tc; hit = true; }
    }
    t = best; return hit;
}

int Game::vrMelee(Level& lvl, const float* a, const float* b, float rad, float dmg, float impulse, const float* dir, float* hitP, bool smallOneHit) {
    if (vrCd.size() != enemies.size()) vrCd.assign(enemies.size(), 0.f);
    int res = 0;
    for (size_t i = 0; i < enemies.size(); i++) {
        Enemy& e = enemies[i];
        if (e.state == 4 || vrCd[i] > 0 || dmg < 1.f) continue;
        const EnemyDef& d = defs[e.def];
        float p2[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + 0.25f}, q2[3] = {e.body.pos[0], e.body.pos[1], e.body.pos[2] + d.height - 0.15f};
        float c[3];
        float rr = rad + d.radius * 0.85f;
        if (segSeg(a, b, p2, q2, c) > rr * rr) continue;
        // удар оружием: мелочь (пауки, дроны — ниже 1.3 м) разбивается сразу
        damageEnemy(lvl, (int)i, smallOneHit && d.height < 1.3f ? 1000.f : dmg, c, dmg >= 25.f || smallOneHit);
        if (e.state != 4 && dir) {   // толчок: враг отшатывается
            float k = impulse * 0.02f;
            e.body.vel[0] += dir[0] * k; e.body.vel[1] += dir[1] * k;
        }
        vrCd[i] = 0.35f;
        if (mix && snd.impactEnemy.ok()) mix->play(snd.impactEnemy.pick(), 0.7f);
        if (hitP) memcpy(hitP, c, 12);
        res = 2;
    }
    for (size_t i = 0; i < phys.size(); i++) {
        PhysObj& o = phys[i];
        if (o.dead || o.hitCd > 0) continue;
        float r = std::max(o.r, o.hz) * 0.85f + rad;
        float c[3];
        if (segSeg(a, b, o.pos, o.pos, c) > r * r) continue;
        float d3[3] = {dir ? dir[0] : 0, dir ? dir[1] : 0, dir ? dir[2] : 0};
        if (dmg < 1.f) {   // касание (катана в покое, медленная рука): только толкает, не ломает
            if (!o.pinned) { float k = impulse * 0.3f / o.mass; for (int j = 0; j < 3; j++) o.vel[j] += d3[j] * k; o.sleep = 0; }
        } else hitPhys(lvl, (int)i, dmg, d3, impulse);
        o.hitCd = 0.25f;
        if (!res) { res = 1; if (hitP) memcpy(hitP, c, 12); }
    }
    return res;
}

void Game::vrDrawQuad(const float* VP, const float* c, const float* ax, const float* ay, int tex, float r, float g, float b, float a) {
    if (!fxProg) return;
    glUseProgram(fxProg);
    glUniformMatrix4fv(fxMVP, 1, GL_FALSE, VP);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glBindVertexArray(fxVao); glBindBuffer(GL_ARRAY_BUFFER, fxVbo);
    fxQuad(c, ax, ay, fxTex[std::max(0, std::min(2, tex))], r, g, b, a);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
    glBindVertexArray(0);
}

void Game::vrDraw(const float* fog) {
    if (!vr) return;
    static const float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float zero[3] = {0, 0, 0};
    rend.begin(vrVPrel, zero, fog, 0.f, 0.f);
    for (int k = 0; k < 3; k++) rend.origin[k] = vrEyeP[k];
    rend.unlit = false; rend.ambBoost = 0.32f;
    if (bodyOk) {
        const Skeleton& sk = bodyModel.sk;
        size_t nb = sk.names.size();
        if (handRefW.size() != nb * 16) { std::vector<float> p; skinPalette(sk, sk.ref, handRefW, p); }
        static const char* FN[5] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
        for (int side = 0; side < 2; side++) {
            const VrHandDraw& H = vrHands[side];
            if (!H.show) continue;
            std::string P = side ? "Right" : "Left";
            int hand = bodyModel.bone(P + "Hand"), keep1 = bodyModel.bone(P + "HandRoll"), keep2 = bodyModel.bone(P + "ForeArmAuxRoll2");
            int fb[5][3];
            bool okb = hand >= 0;
            for (int f = 0; f < 5; f++) for (int j = 0; j < 3; j++) { fb[f][j] = bodyModel.bone(P + "Hand" + FN[f] + std::to_string(j + 1)); okb = okb && fb[f][j] >= 0; }
            if (!okb) continue;
            std::vector<float> W = handRefW;
            auto pos = [&](int b, float* p) { p[0] = W[16 * b + 12]; p[1] = W[16 * b + 13]; p[2] = W[16 * b + 14]; };
            float hp[3], m1[3], i1[3], p1[3], t1[3], t3[3];
            pos(hand, hp); pos(fb[2][0], m1); pos(fb[1][0], i1); pos(fb[4][0], p1); pos(fb[0][0], t1); pos(fb[0][2], t3);
            // рамка кисти по геометрии позы привязки: пальцы, бок (указательный -> мизинец), ладонь (к большому пальцу)
            float fd[3] = {m1[0] - hp[0], m1[1] - hp[1], m1[2] - hp[2]}; norm3(fd);
            float sd[3] = {p1[0] - i1[0], p1[1] - i1[1], p1[2] - i1[2]};
            float k0 = dot3(sd, fd); for (int k = 0; k < 3; k++) sd[k] -= fd[k] * k0; norm3(sd);
            float nd[3]; cross3(fd, sd, nd);
            float tt[3] = {t3[0] - hp[0], t3[1] - hp[1], t3[2] - hp[2]};
            if (dot3(tt, nd) < 0) for (float& v : nd) v = -v;
            // сгибание пальцев: каждый сустав — поворот поддерева вокруг оси, ведущей кончик к ладони
            for (int f = 0; f < 5; f++) {
                float c = std::max(0.f, std::min(1.f, H.curl[f]));
                float dirf[3];
                if (f == 0) { dirf[0] = t3[0] - t1[0]; dirf[1] = t3[1] - t1[1]; dirf[2] = t3[2] - t1[2]; norm3(dirf); }
                else memcpy(dirf, fd, 12);
                float ax[3]; cross3(dirf, nd, ax); norm3(ax);
                const float A[2][3] = {{0.55f, 0.55f, 0.6f}, {1.45f, 1.65f, 1.05f}};
                for (int j = 0; j < 3; j++) {
                    float pv[3]; pos(fb[f][j], pv);
                    float R[16]; rotAbout(ax, A[f ? 1 : 0][j] * c, pv, R);
                    for (int jj = j; jj < 3; jj++) { float T[16]; mat4Mul(R, &W[16 * fb[f][jj]], T); memcpy(&W[16 * fb[f][jj]], T, 64); }
                    // ось следующих суставов поворачивается вместе с пальцем
                    float ax2[3] = {R[0] * ax[0] + R[4] * ax[1] + R[8] * ax[2], R[1] * ax[0] + R[5] * ax[1] + R[9] * ax[2], R[2] * ax[0] + R[6] * ax[1] + R[10] * ax[2]};
                    memcpy(ax, ax2, 12);
                }
            }
            // модель -> мир: [fd sd nd] -> [F S N], запястье -> wrist (относительно глаза)
            float Rw[9];
            for (int r = 0; r < 3; r++) for (int cc = 0; cc < 3; cc++) Rw[cc * 3 + r] = H.F[r] * fd[cc] + H.S[r] * sd[cc] + H.N[r] * nd[cc];
            float T[16] = {Rw[0], Rw[1], Rw[2], 0, Rw[3], Rw[4], Rw[5], 0, Rw[6], Rw[7], Rw[8], 0, 0, 0, 0, 1};
            for (int r = 0; r < 3; r++) T[12 + r] = H.wrist[r] - vrEyeP[r] - (Rw[r] * hp[0] + Rw[3 + r] * hp[1] + Rw[6 + r] * hp[2]);
            std::vector<bool> keep(nb, false);
            keep[hand] = true; if (keep1 >= 0) keep[keep1] = true; if (keep2 >= 0) keep[keep2] = true;
            for (int f = 0; f < 5; f++) for (int j = 0; j < 3; j++) keep[fb[f][j]] = true;
            float cp[3]; pos(keep2 >= 0 ? keep2 : hand, cp);
            float cw[3]; for (int r = 0; r < 3; r++) cw[r] = T[r] * cp[0] + T[4 + r] * cp[1] + T[8 + r] * cp[2] + T[12 + r];
            std::vector<float> P2(nb * 16, 0.f);
            for (size_t b = 0; b < nb; b++) {
                float* o = &P2[16 * b];
                if (keep[b]) { float TW[16]; mat4Mul(T, &W[16 * b], TW); mat4Mul(TW, &sk.invBind[16 * b], o); }
                else { o[12] = cw[0]; o[13] = cw[1]; o[14] = cw[2]; o[15] = 1; }   // остальное тело — в точку на предплечье
            }
            rend.draw(bodyModel, I, P2, 0);
        }
    }
    for (int g = 0; g < 2; g++) {   // оружие в кобуре: модель в покое (ref), стволом вниз
        if (!vrHolsterShow[g] || !gunsOk[g]) continue;
        float M[16]; memcpy(M, vrHolsterM[g], 64);
        for (int k = 0; k < 3; k++) M[12 + k] -= vrEyeP[k];
        skinPalette(guns[g].sk, guns[g].sk.ref, world, pal);
        rend.emScale = g == 0 ? heat * heat : 1.f; rend.draw(guns[g], M, pal, 0); rend.emScale = 1.f;
    }
    if (swordOk && vrHolsterShow[2]) {   // катана за спиной
        float M[16], MF[16]; memcpy(M, vrHolsterM[2], 64);
        for (int k = 0; k < 3; k++) M[12 + k] -= vrEyeP[k];
        mat4Mul(M, swordFix, MF);
        skinPalette(sword.sk, sword.sk.ref, world, pal);
        rend.draw(sword, MF, pal, 0);
    }
    if (swordOk && vrSwordShow) {
        float M[16], MF[16]; memcpy(M, vrSword, 64);
        for (int k = 0; k < 3; k++) M[12 + k] -= vrEyeP[k];
        mat4Mul(M, swordFix, MF);
        skinPalette(sword.sk, sword.sk.ref, world, pal);
        rend.draw(sword, MF, pal, 0);
    }
    rend.ambBoost = 0;
    rend.end();
    // кольца кобур: тусклые всегда, ярче — когда рука рядом (можно взять / убрать)
    for (int h = 0; h < 3; h++) {
        if (h < 2 && !gunsOk[h]) continue;
        if (h == 2 && !swordOk) continue;
        float c[3]; for (int k = 0; k < 3; k++) c[k] = vrHolsterP[h][k] - vrEyeP[k];
        float hot = vrHolsterHot[h], al = 0.22f + 0.78f * hot, R = 0.075f + 0.02f * hot;
        float cr = h == 0 ? 1.f : h == 1 ? 0.3f : 0.9f, cg = h == 0 ? 0.45f : h == 1 ? 0.85f : 0.9f, cb = h == 0 ? 0.1f : 1.f;
        for (int i = 0; i < 14; i++) {
            float a = i * 6.2831853f / 14, p[3] = {c[0] + cosf(a) * R, c[1] + sinf(a) * R, c[2]};
            float a1[3] = {0.012f, 0, 0}, a2[3] = {0, 0, 0.012f}, a3[3] = {0, 0.012f, 0};
            vrDrawQuad(vrVPrel, p, a1, a2, 1, cr, cg, cb, al);
            vrDrawQuad(vrVPrel, p, a3, a2, 1, cr, cg, cb, al);
        }
    }
    // прицел — на точке попадания луча оружия: точка (CLN-очередь), кольцо (дробовик), ромб (NRG); без увеличения
    if (vrReticle >= 0) {
        float c[3]; for (int k = 0; k < 3; k++) c[k] = vrReticleP[k] - vrEyeP[k] + vrReticleN[k] * 0.02f;
        float up[3] = {0, 0, 1}, ax[3], ay[3];
        if (fabsf(vrReticleN[2]) > 0.9f) { up[0] = 1; up[2] = 0; }
        cross3(vrReticleN, up, ax); norm3(ax); cross3(ax, vrReticleN, ay); norm3(ay);
        float sz = vrRetSize;
        bool nrg = curGun == 1;
        float cr = nrg ? 0.3f : 1.f, cg = nrg ? 0.9f : 0.35f, cb = nrg ? 1.f : 0.1f;
        if (vrAimEnemy) { cr = 1.f; cg = 0.12f; cb = 0.1f; sz *= 1.25f; }   // на враге — красный и крупнее
        auto dotAt = [&](float x, float y, float s) {
            float p[3], a1[3], a2[3];
            for (int k = 0; k < 3; k++) { p[k] = c[k] + ax[k] * x + ay[k] * y; a1[k] = ax[k] * s; a2[k] = ay[k] * s; }
            vrDrawQuad(vrVPrel, p, a1, a2, 1, cr, cg, cb, 1.f);
        };
        if (vrReticle == 0) dotAt(0, 0, sz * 0.5f);
        else if (vrReticle == 1) for (int i = 0; i < 12; i++) { float a = i * 6.2831853f / 12; dotAt(cosf(a) * sz * 1.6f, sinf(a) * sz * 1.6f, sz * 0.3f); }
        else { for (int i = 0; i < 4; i++) { float a = i * 1.5707963f; for (int j = 0; j < 3; j++) { float t = j / 3.f, a2 = a + 1.5707963f;
                   dotAt((cosf(a) * (1 - t) + cosf(a2) * t) * sz * 1.5f, (sinf(a) * (1 - t) + sinf(a2) * t) * sz * 1.5f, sz * 0.28f); } }
               dotAt(0, 0, sz * 0.25f); }
    }
}

#ifndef HR_PC   // Android: VR пока только на ПК (OpenXR через Quest Link / SteamVR)
bool vrActive() { return false; }
bool vrBegin(VrFrame&) { return false; }
unsigned vrEyeFbo(int) { return 0; }
void vrEnd() {}
void vrHaptic(int, float, float) {}
void vrRecenter() {}
#endif
