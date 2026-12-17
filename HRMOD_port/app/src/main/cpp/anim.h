// HR Redux Mobile — скелеты и анимации Havok (hkaSkeleton, hkaSplineCompressedAnimation). Автор: dimobox
#pragma once
#include <string>
#include <vector>
#include "hkt.h"

struct Xform { float t[3] = {0, 0, 0}; float q[4] = {0, 0, 0, 1}; float s[3] = {1, 1, 1}; };   // q: x,y,z,w

struct Skeleton {
    std::string name;
    std::vector<std::string> names;
    std::vector<int> parents;
    std::vector<Xform> ref;          // поза привязки (локальная)
    std::vector<float> invBind;      // 16 float на кость: обратная мировая матрица позы привязки
    void computeInvBind();
};

struct Clip {
    std::string name;
    int frames = 0, tracks = 0;
    float frameDur = 1.f / 30, duration = 0;
    std::vector<int> trackBone;      // дорожка -> кость (-1 — нет)
    std::vector<Xform> data;         // frames * tracks
    // кадры дорожек в позу: pose[кость] (кости без дорожки — из ref)
    void sample(float time, bool loop, const Skeleton& sk, std::vector<Xform>& pose) const;
    // вынесенное движение корня (hkaDefaultAnimatedReferenceFrame): x, y, z, поворот — в пространстве модели
    std::vector<float> motion; float motionDur = 0;
    void motionAt(float time, float* out4) const;
};

// все скелеты и анимации из файла .hkt
bool loadHkt(const std::vector<uint8_t>& file, std::vector<Skeleton>* skels, std::vector<Clip>* clips, std::string* err = nullptr);

void xformMatrix(const Xform& x, float* m);   // матрица 4x4 по столбцам
void mat4Mul(const float* a, const float* b, float* r);
bool mat4Inverse(const float* m, float* inv);
// мировые матрицы костей * обратная привязка -> палитра для скиннинга
void skinPalette(const Skeleton& sk, const std::vector<Xform>& pose, std::vector<float>& world, std::vector<float>& palette);
