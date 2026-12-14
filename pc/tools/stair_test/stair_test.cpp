// тест ступенек: игрок идёт по +Y на лестницу (подступенки вертикальные, проступи горизонтальные, боковые стены)
#include "collision.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cmath>
static Collision C;
static void quad(float x0, float y0, float z0, float x1, float y1, float z1, bool vert) {
    // vert: вертикальная грань в плоскости y = y0 от z0 до z1; иначе горизонтальная z = z0
    float a[3], b[3], c[3], d[3];
    if (vert) { float A[3] = {x0, y0, z0}, B[3] = {x1, y0, z0}, Cc[3] = {x1, y0, z1}, D[3] = {x0, y0, z1}; C.addTriangle(A, B, Cc); C.addTriangle(A, Cc, D); }
    else { float A[3] = {x0, y0, z0}, B[3] = {x1, y0, z0}, Cc[3] = {x1, y1, z0}, D[3] = {x0, y1, z0}; C.addTriangle(A, B, Cc); C.addTriangle(A, Cc, D); }
    (void)a; (void)b; (void)c; (void)d;
}
int main(int argc, char** argv) {
    float rises[] = {0.15f, 0.2f, 0.25f, 0.3f, 0.35f, 0.4f, 0.45f, 0.55f, 0.7f};
    if (getenv("ONE")) { rises[0] = 0.35f; }
    float runs[] = {0.2f, 0.25f, 0.3f, 0.4f};
    for (float rr : runs) for (float r : rises) {
        if (argc > 2 && (fabsf(rr - atof(argv[1])) > 1e-3f || fabsf(r - atof(argv[2])) > 1e-3f)) continue;
        C.clear();
        quad(-5, -5, 0, 5, 0, 0, false);   // пол перед лестницей
        int n = 10;
        for (int i = 0; i < n; i++) {
            float y = i * rr;
            quad(-1.5f, y, i * r, 1.5f, 0, (i + 1) * r, true);              // подступенок
            quad(-1.5f, y, (i + 1) * r, 1.5f, y + rr, 0, false);            // проступь
        }
        quad(-5, n * rr, n * r, 5, n * rr + 10, 0, false);                  // площадка
        C.build();
        Player P; P.pos[0] = 0; P.pos[1] = -2; P.pos[2] = 0;
        float wish[2] = {0, 1};
        for (int f = 0; f < 60 * 4; f++) P.update(C, 1.f / 60, wish, false, false);
        printf("run %.2f rise %.2f: y %.2f z %.2f %s\n", rr, r, P.pos[1], P.pos[2], P.pos[1] > n * rr + 1 ? "OK" : "ЗАСТРЯЛ");
    }
}
