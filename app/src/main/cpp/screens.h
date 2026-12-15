// HR Redux Mobile — экраны кнопок и мониторов дверей как в оригинале: сцены animatix (data/animatix/env/*.aix,
// XML: объекты со спрайтами атласа animatix/output/button[_ru].hat, кривые position/alpha/scale/rotation/color по
// времени, вложенные сцены external_animatix). Состояния: button_no_power (нет питания), button_enabled
// (можно нажать: значок ExtraType — дверь, лифт...), button_disabled (уже нажата).
// Рекламные голо-экраны (animatix_holo_*, animatix_reklama_*): сцена Name шаблона на сетке GeometryName (data/meshes/WxH,
// квадрат в плоскости X–Z), свой атлас сцены (atlas=), случайные пулы роликов и спрайтов, аддитивное свечение. Автор: dimobox
#pragma once
#include <GLES3/gl32.h>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "archive.h"

struct AixCurve {
    std::vector<float> x, y;   // узлы (x — доля времени, если byTime; иначе узлы пути)
    bool byTime = false;
    float ymin = 0, ymax = 1;
    float at(float u) const;   // значение (для position — по y; x пути — отдельно)
    float atX(float u) const;
};

struct AixObj {
    std::string id, sprite;
    float start = 0, len = -1; bool loop = false, kfv = false, vbs = false, visible = true, render = true, keepAspect = false;
    float bw = 1, bh = 1;      // base_size (<0 — доля как у другой оси / по пропорциям спрайта)
    uint32_t col0 = 0xFFFFFFFF, col1 = 0xFFFFFFFF;
    std::map<std::string, AixCurve> curves;
    std::vector<AixObj> kids;  // по убыванию order (сначала задние)
    int atlas = 0;             // атлас сцены (0 — кнопки)
    int ah = 0, av = 0;        // anchor_horizontal (-1 left, 1 right), anchor_vertical (-1 bottom, 1 top)
    int sprPool = 0; bool sprRepeat = false, fromParent = false;   // sprite_random_pool: sprite, sprite_1..; sprite_from_parent
    std::vector<std::vector<AixObj>> extPool; bool extRepeat = false;   // external_animatix_random_pool: варианты детей
    float inten = 1;           // intensity_power
    bool randStart = false;    // timeline_loop_start_random
};

class Screens {
public:
    bool init(const Archives& A, int lang);
    // state: 0 — нет питания, 1 — включена, 2 — нажата, 3 — заблокирована; m — матрица объекта animatix (Scale — размер экрана, м)
    struct Item { float m[16]; int state; std::string extra; };
    void draw(const float* VP, const float* cam, const std::vector<Item>& items, float time);   // cam — позиция камеры
    // рекламный экран: m — матрица animatix, w×h — сетка (м, до масштаба), scene — holoScene(), seed — случайность экземпляра
    struct Holo { float m[16]; float w, h; int scene; uint32_t seed; float alpha = 1; bool paired = false; };
    struct Frame { float center[3]{}, width, height; };
    const Frame& panelFrame(int width, int height);
    int holoScene(const std::string& name);   // -1 — нет такой сцены
    void drawHolo(const float* VP, const float* cam, const std::vector<Holo>& items, float time);
    void destroy();
    bool ok() const { return !atl.empty() && atl[0].tex != 0; }
private:
    struct Spr { float x, y, w, h; };
    struct Atlas { std::string name; GLuint tex = 0; float tw = 1024, th = 1024; std::map<std::string, Spr> spr; };
    std::vector<Atlas> atl;
    const Archives* arch = nullptr;
    AixObj scene[4];   // нет питания, включена, нажата, заблокирована (враги рядом)
    std::vector<AixObj> holos; std::map<std::string, int> holoIdx;
    std::map<std::string, AixObj> fileCache;
    std::map<std::pair<int,int>,Frame> frames;
    GLuint prog = 0, vao = 0, vbo = 0;
    GLint uMVP = -1, uC = -1, uAx = -1, uAy = -1, uUV = -1, uCol = -1, uClipC = -1, uClipX = -1, uClipY = -1;
    GLint uAd = -1;
    int boundAtlas = -1;
    bool holoMode = false;
    int loadAtlas(const std::string& hat);
    bool parse(const Archives& A, const std::string& file, AixObj& root, int depth, const std::string& forceStart, int atlas);
    void drawObj(const AixObj& o, float t, const float* c, const float* ax, const float* ay, float pw, float ph, float alpha,
                 const std::string& extra, uint32_t seed, const std::string& parentSpr);
};
