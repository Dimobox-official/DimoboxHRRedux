// HR Redux Mobile — столкновения игрока с геометрией уровня. Автор: dimobox
// Оригинал использует Havok (.mopp); здесь — своя сетка треугольников по геометрии уровня.
#pragma once
#include <cstdint>
#include <vector>

class Collision {
public:
    void clear();
    void addTriangle(const float* a, const float* b, const float* c);
    void build();   // раскладывает треугольники по сетке
    // луч вниз из точки (x,y,zTop) — высота ближайшей опоры не ниже zMin; false — опоры нет
    bool groundBelow(float x, float y, float zTop, float zMin, float& zHit, float& nz,
                     int ignoreBox = -1, int* support = nullptr) const;
    // выталкивает сферу из геометрии; возвращает true, если было касание. nrm — средняя нормаль выталкивания
    bool pushSphere(float* c, float r, float* nrm, int ignoreBox = -1) const;
    // луч o + d*t (d — единичный), t в [0, maxT]; true — попадание, t — расстояние
    bool raycast(const float* o, const float* d, float maxT, float& t) const;
    mutable float hitN[3] = {0, 0, 1};   // нормаль треугольника последнего попадания raycast (к лучу)
    size_t triCount() const { return tris.size() / 9; }
    // Scene audit reads this index once; groupTris() per object would rescan the entire map.
    const std::vector<int>& auditOwners() const { return owner; }
    bool auditGroupOn(int g) const { return g >= 0 && (g >= (int)grpOff.size() || !grpOff[g]); }
    int auditBoxCount() const { return (int)boxes.size(); }
    // группы треугольников (экземпляр уровня): скрытый/разрушенный объект не должен оставлять невидимую стену
    int curOwner = -1, curTag = -1;
    size_t groupTris(int g) const { size_t n = 0; for (int o : owner) n += o == g; return n; }
    mutable int lastTag = -1;   // метка (материал) треугольника последнего попадания
    std::vector<int> tag;
    void setGroupOn(int g, bool on) { if (g < 0) return; if (g >= (int)grpOff.size()) grpOff.resize(g + 1, 0); grpOff[g] = on ? 0 : 1; }
    // подвижные коробки (blocker, силовые поля, ворота, двери): m — матрица мира (столбцы — оси с масштабом),
    // mn/mx — коробка в локальных координатах; on — участвует в столкновениях
    int addBox(const float* m, const float* mn, const float* mx);
    // Проверить ориентацию импортированного пандуса по статическим ступеням.
    bool alignStairRamp(float* m, const float* mn, const float* mx) const;
    void setBox(int id, const float* m);
    // подвижный объект сталкивается своими треугольниками (локальные, 9 float на треугольник), а не коробкой по габаритам
    void setBoxMesh(int id, const std::vector<float>& localTris, const float* m) { if (id >= 0 && id < (int)boxes.size() && !localTris.empty()) { boxes[id].lt = localTris; setBox(id, m); } }
    void enableBox(int id, bool on) { if (id >= 0 && id < (int)boxes.size()) boxes[id].on = on; }
    bool boxShaped(int id) const { return id >= 0 && id < (int)boxes.size() && !boxes[id].lt.empty(); }   // по форме модели, а не габарит
    bool boxOn(int id) const { return id >= 0 && id < (int)boxes.size() && boxes[id].on; }
    unsigned boxRevision(int id) const { return boxOn(id)?boxes[id].revision:0; }
    mutable int lastBox = -1, lastOwner = -1;   // lastOwner — группа треугольника последнего попадания rayTris
    int boxUnder(float x, float y, float zTop, float zMin) const;   // коробка-опора под точкой (-1 — нет)
    void boxExt(int id, float* e, float* zax) const { if (id >= 0 && id < (int)boxes.size()) for (int k = 0; k < 3; k++) { e[k] = boxes[id].e[k]; zax[k] = boxes[id].ax[2][k]; } }
    void boxCenter(int id, float* c) const { if (id >= 0 && id < (int)boxes.size()) { c[0] = boxes[id].c[0]; c[1] = boxes[id].c[1]; c[2] = boxes[id].c[2]; } }
    // луч только по геометрии уровня (без коробок предметов)
    bool rayStatic(const float* o, const float* d, float maxT, float& t) const { return rayTris(o, d, maxT, t); }   // коробка последнего попадания raycast (-1 — геометрия)

private:
    std::vector<float> tris;          // 9 float на треугольник
    std::vector<int> owner;           // группа треугольника (-1 — геометрия уровня)
    std::vector<uint8_t> grpOff;
    bool triOff(uint32_t t) const { int g = owner[t]; return g >= 0 && g < (int)grpOff.size() && grpOff[g]; }
    std::vector<uint32_t> cellStart;  // сетка XY
    std::vector<uint32_t> cellItems;
    float ox = 0, oy = 0, cell = 4.f;
    int nx = 0, ny = 0;
    void cellRange(float x0, float y0, float x1, float y1, int& cx0, int& cy0, int& cx1, int& cy1) const;
    mutable std::vector<uint32_t> stamp; mutable uint32_t stampId = 0;
    struct Box {
        float c[3], ax[3][3], e[3], lc[3], le[3], extent[3];
        unsigned revision=0;
        bool on = true;
        std::vector<float> lt, wt; // local/world collision geometry
        bool nearXY(float x,float y,float margin=0) const {
            return (x-c[0])<=extent[0]+margin && (c[0]-x)<=extent[0]+margin &&
                   (y-c[1])<=extent[1]+margin && (c[1]-y)<=extent[1]+margin;
        }
    };
    std::vector<Box> boxes;
    bool rayTris(const float* o, const float* d, float maxT, float& t) const;
    bool rayBox(const Box& b, const float* o, const float* d, float maxT, float& t, float* n) const;
    bool rayAabb(const Box& b, const float* o, const float* d, float maxT, float& t, float* n, bool inside) const;
};

// Simple movable platform shapes authored in model coordinates. A barrel has
// circular end caps and a round side; a box uses its actual three local axes.
struct CargoShape {
    bool solid=false;
    int axis=-1;
    float half[3]={};
    bool init(const char* mesh,const float* mn,const float* mx);
    int addTo(Collision& col,const float* m,const float* mn,const float* mx) const;
    float halfHeight(const float* rotation) const;
    bool roll(const float* rotation,float* vel,float* spin,float dt) const;
};

// игрок: ходьба, гравитация, прыжок, ступеньки
struct Player {
    float pos[3] = {0, 0, 0};   // ступни
    float vel[3] = {0, 0, 0};
    bool onGround = false;
    float speedMul = 1.f;       // множитель скорости (для врагов)
    static constexpr float eye = 1.6f, radius = 0.35f;
    // wish — желаемое направление в плоскости XY (длина 0..1), run — бег
    void update(const Collision& col, float dt, const float* wish, bool run, bool jump);
};
