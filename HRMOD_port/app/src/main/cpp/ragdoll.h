// HR Redux Mobile — рэгдолл трупов врагов. Автор: dimobox
// Оригинал (Remains) превращает погибшего в Havok-рэгдолл (characters/*/..._rag_*.hkt: таз, бёдра, голени,
// ступни, торс, руки, голова). Здесь — частицы Верле в костях скелета от таза вниз по дереву: связи
// "кость — родитель" и "кость — дед" держат форму, ключевые кости сталкиваются с уровнем. Поворот кости —
// по направлению на её потомка. Разрыв связей (breakAt) разделяет тело на куски: так взрывается мина
// (ExplodeRagdoll в remains_bomb.nut) и разваливается горилла.
#pragma once
#include <string>
#include <vector>
#include "anim.h"

class Collision;

struct Ragdoll {
    int nb = 0, root = -1;
    std::vector<float> p, o, p0, R0, d0, w, D, Dbr;
    std::vector<int> par, piece, ref, coll;
    std::vector<char> sub, brk;
    std::vector<std::vector<int>> kids;
    struct Con { int a, b; float rest; };
    std::vector<Con> cons;
    std::vector<float> pal;     // палитра скиннинга относительно c
    float c[3] = {0, 0, 0};     // центр (таз) — начало координат палитры
    float t = 0, acc = 0, breakT = -1;
    bool asleep = false;

    // world — мировые матрицы костей модели (из skinPalette), M — матрица модели, vel — скорость тела
    bool init(const Skeleton& sk, const std::vector<float>& world, const float* M, const float* vel);
    // разорвать тело у костей с этими именами; куски разлетаются от center со скоростью speed
    void breakAt(const Skeleton& sk, const std::vector<std::string>& names, const float* center, float speed);
    void impulse(const float* dir, float speed, float up);    // толчок всему телу
    void blast(const float* center, float speed);              // от точки взрыва, по кускам
    void wake() { asleep = false; if (t > 2.5f) t = 2.5f; }
    void update(const Collision& col, float dt, const Skeleton& sk);
private:
    void rebuild();
    void palette(const Skeleton& sk);
    void step(const Collision& col);
};
