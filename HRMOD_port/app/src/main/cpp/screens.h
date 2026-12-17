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
    struct Key {
        float x, y, time = -1;
        float inX = 0, inY = 0, outX = 0, outY = 0;
    };
    std::vector<Key> keys;
    bool byTime = false;
    float ymin = 0, ymax = 1;
    float at(float u, float* pathX = nullptr) const;
};

struct AixObj {
    std::string id, sprite;
    float start = 0, len = -1; bool loop = false, kfv = false, vbs = false, visible = true, render = true;
    char keepAspect = 0;
    int loops = 0;
    bool randomChild = false, clipChildren = false, clipToParent = false, independentScale = false;
    bool colorFromParent = false, differentSprite = false;
    float bw = 1, bh = 1;      // base_size (<0 — доля как у другой оси / по пропорциям спрайта)
    uint32_t col0 = 0xFFFFFFFF, col1 = 0xFFFFFFFF;
    std::map<std::string, AixCurve> curves;
    std::vector<AixObj> kids;  // по убыванию order (сначала задние)
    int atlas = 0;             // атлас сцены (0 — кнопки)
    int ah = 0, av = 0;        // anchor_horizontal (-1 left, 1 right), anchor_vertical (-1 bottom, 1 top)
    int sprPool = 0; bool sprRepeat = false, fromParent = false;   // sprite_random_pool: sprite, sprite_1..; sprite_from_parent
    // У каждого подключённого AIX свой корень с размером, таймером и собственными пулами.
    std::vector<std::shared_ptr<const AixObj>> extPool; bool extRepeat = false;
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
    struct Holo { float m[16]; float w, h; int scene; uint32_t seed; float alpha = 1; bool paired = false; bool cull=false; float alphaBack=1; };
    struct Frame { float center[3]{}, width, height, rightX = -1; };
    const Frame& panelFrame(int width, int height);
    int holoScene(const std::string& name);   // -1 — нет такой сцены
    void drawHolo(const float* VP, const float* cam, const std::vector<Holo>& items, float time);
    void destroy();
    bool ok() const { return !atl.empty() && atl[0].tex != 0; }
private:
    struct Spr { float x, y, w, h; };
    struct Quad {
        float c[3], ax[3], ay[3], uv[4], color[4], clipX[3], clipY[3], ad[2];
    };
    struct Atlas {
        std::string name; GLuint tex = 0; float tw = 1024, th = 1024;
        std::map<std::string, Spr> spr;
        std::vector<Quad> batch;
    };
    std::vector<Atlas> atl;
    const Archives* arch = nullptr;
    using Scene = std::shared_ptr<const AixObj>;
    Scene scene[4];   // нет питания, включена, нажата, заблокирована (враги рядом)
    std::vector<Scene> holos; std::map<std::string, int> holoIdx;
    std::map<std::string, Scene> fileCache;
    std::map<std::pair<int,int>,Frame> frames;
    GLuint prog = 0, vao = 0, vbo = 0, instances = 0;
    GLint uMVP = -1;
    struct Clip { float x0 = -.5f, y0 = -.5f, x1 = .5f, y1 = .5f; };
    float center[3]{}, dualX[3]{}, dualY[3]{};
    Clip childClip(const AixObj& o, Clip clip, const float* c, const float* ax, const float* ay) const;
    void submit(Atlas& at, Quad& q, Clip clip, const float* c, const float* ax, const float* ay);
    void flush();
    bool holoMode = false;
    int loadAtlas(const std::string& hat);
    Scene parse(const Archives& A, const std::string& file, int depth, const std::string& forceStart, int atlas);
    void drawObj(const AixObj& o, float t, const float* c, const float* ax, const float* ay, float pw, float ph, float alpha,
                 const std::string& extra, uint32_t seed, const std::string& parentSpr,
                 Clip clip, float parentTime, const float* parentColor, bool root = false);
};
